#include "BindlessAccess.h"
/// Copyright 2023 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// Sorted water surfaces use two interleaved draws. The first tints the
// background (MUL), or samples and tints a per-surface scene copy when
// refractive (REPLACE). The second adds denoised ray-traced reflection and fog.
// Each scene copy includes the preceding surfaces, including their reflections.

#include "../HostDefinitions.h"
#include "../Constants.h"

import SceneTypes;
import Scene;
import Material;             // loadWaterMaterial
import bindless;
import PerFrame.resource;
import Fog;                  // computeFog — fade the water surface into world/area fog
import Water.WaterSurface;
import Water.WaterReflectionSample;
import Translucent.WaterCommon;
import Utils.Color.ColorHelpers;

[vk::binding(0, 2)] Texture2D<float4> gWaterReflectionSpecular;
[vk::binding(1, 2)] Texture2D<float4> gWaterReflectionGuidePosViewZ;
[vk::binding(2, 2)] Texture2D<float4> gWaterReflectionGuideNormalWeight;
[vk::binding(3, 2)] Texture2D<float4> sceneColorInput;
[vk::binding(4, 2)] Texture2D<float> sceneDepthInput;
[vk::binding(5, 2)] SamplerState sceneColorSampler;

struct WaterPC
{
    uint pass;   // 0 = tint (MUL), 1 = reflection (ADD), 2 = particle occlusion depth
    uint reflectionAvailable;
    uint refractive;
    uint _p2;
};
[vk::push_constant] WaterPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct WaterVSOut
{
    [vk::location(0)] float3 posW                    : TEXCOORD0;
    [vk::location(1)] float3 normalW                 : TEXCOORD1;
    [vk::location(2)] float3 tangentW                : TEXCOORD2;
    [vk::location(3)] float2 uv                      : TEXCOORD3;
    [vk::location(4)] nointerpolation uint objectId  : TEXCOORD4;
    float4 posH                    : SV_POSITION;
};

// The opaque scene blends fog linearly in HDR (applyFog). Water composites
// with fixed-function MUL/ADD, so the same blend splits into a transmission
// (MUL pass) and the premultiplied fog colour (ADD pass).
float waterFogTransmission(float visibility)
{
    return saturate(visibility);
}

float3 waterFogAdd(FogResult fog)
{
    return max(fog.color, 0.0f) / kSceneRadianceUnit;
}

[shader("fragment")]
float4 psMain(WaterVSOut psIn) : SV_TARGET
{
    // Independent of reflection validity, Fresnel, fog and wave shading.
    // MIN blending records the nearest rasterized water surface per pixel.
    if (gPushConstants.pass == 2u)
        return float4(-mul(gPerFrame.viewMat, float4(psIn.posW, 1.0f)).z, 0, 0, 0);

    float2 dBaseUvDx = ddx(psIn.uv);
    float2 dBaseUvDy = ddy(psIn.uv);
    float3 dpdx = ddx(psIn.posW);
    float3 dpdy = ddy(psIn.posW);
    UniformObject obj   = BINDLESS_SCENE_OBJECTS(psIn.objectId);
    WaterMaterial water = loadWaterMaterial(obj.materialID);

    // Transmission and reflection share visibility; the ADD pass contributes
    // fog once after the MUL/REPLACE pass attenuates the background.
    FogResult fog = computeFog(psIn.posW, gPerFrame.posW);
    float3 fogTransmission = fog.absorption * waterFogTransmission(fog.visibility);

    // Shared by refraction and reflection; derivatives were captured above.
    float3 eye = normalize(psIn.posW - gPerFrame.posW);
    WaterSurfaceFrame frame = waterSurfaceFrame(dpdx, dpdy, dBaseUvDx, dBaseUvDy, eye);
    float3 tangentNormal = waterSurfaceNormalTangent(water, psIn.uv,
        dBaseUvDx, dBaseUvDy, gPerFrame.afT);
    float3 waveN = normalize(tangentNormal.x * frame.T + tangentNormal.y * frame.B
                             + tangentNormal.z * frame.N);
    if (dot(eye, waveN) > 0.0f) waveN = -waveN;

    // SOMA transparency: shore fade against the opaque depth behind the
    // surface, and the near-plane fade. It scales the surface colour, the
    // refraction offset and the reflection (water_surface_frag).
    float2 uv = psIn.posH.xy * gPerFrame.viewTexel;
    float surfaceViewZ = min(mul(gPerFrame.viewMat, float4(psIn.posW, 1.0f)).z, -1.0e-3f);
    float depthDiff = 1.0e6f;
    {
        float sceneZ = sceneDepthInput.SampleLevel(sceneColorSampler, uv, 0);
        if (isfinite(sceneZ) && sceneZ < 1.0f)
            depthDiff = gPerFrame.zNear * gPerFrame.zFar /
                        (gPerFrame.zFar - sceneZ * (gPerFrame.zFar - gPerFrame.zNear)) + surfaceViewZ;
    }
    float transparency = waterSurfaceTransparency(water, depthDiff, surfaceViewZ, gPerFrame.zNear);

    // pass 1 — Fresnel-weighted denoised reflection (ADD).
    float fresnel = waterFresnelTerm(water, eye, waveN);

    // Distance fade: fade the reflection out with view depth. Only when a real
    // fade range is authored — without this guard a 0 reflectionFadeEnd makes
    // fadeLen ~1e-6 and saturate()→1, which zeroes the reflection everywhere.
    float viewZ = -mul(gPerFrame.viewMat, float4(psIn.posW, 1.0f)).z;
    fresnel *= waterDistanceFade(water, viewZ);

    // Reflection normal: calmer than refraction (blend wave normal toward flat).
    float3 reflN = waterReflectionNormal(frame, waveN);

    float3 sampledReflection = float3(0.0f);
    bool reflectionValid = false;
    if (gPushConstants.reflectionAvailable != 0u)
    {
        WaterReflectionSample s = sampleWaterReflectionHalfRes(
            gWaterReflectionSpecular,
            gWaterReflectionGuidePosViewZ,
            gWaterReflectionGuideNormalWeight,
            uint2(psIn.posH.xy),
            psIn.posW,
            frame.N,
            reflN);
        if (s.valid)
        {
            sampledReflection = s.radiance;
            reflectionValid = true;
        }
    }

    fresnel = waterReflectionWeight(fresnel, 1.0f, reflectionValid);

    if (gPushConstants.pass == 0u)
    {
        // SOMA: refraction * surface, surface = lerp(1, tint, transparency),
        // faded to zero as fog thickens (the ADD pass adds the fog colour).
        float3 tint = float3(1.f);
        uint   diffuseTex = water.tex[0];
        if (diffuseTex != kInvalidTextureIndex)
            tint = max(sampleBindless2D(diffuseTex, psIn.uv).rgb, 0.0f);
        float3 multiplier = lerp(float3(1.0f), tint, transparency)
                          * kWaterRefractionExposure * fogTransmission;
        if (gPushConstants.refractive != 0u)
        {
            float aspect = gPerFrame.viewTexel.y / gPerFrame.viewTexel.x;
            float2 distorted = uv + waterRefractionOffset(tangentNormal.xy, water.refractionScale,
                                                          surfaceViewZ, aspect, transparency);
            if (!all(isfinite(distorted)) || any(distorted < 0.0f) || any(distorted > 1.0f))
                distorted = uv;
            else
            {
                // Edge check: a nearer surface at the distorted sample is not refracted.
                float sceneZ = sceneDepthInput.SampleLevel(sceneColorSampler, distorted, 0);
                if (!isfinite(sceneZ) || sceneZ < psIn.posH.z - 1.0e-3f)
                    distorted = uv;
            }
            return float4(sceneColorInput.SampleLevel(sceneColorSampler, distorted, 0).rgb
                          * multiplier, 1.0f);
        }
        return float4(multiplier, 1.0f);
    }

    // SOMA: + reflection * fresnel (reflection scaled by the transparency),
    // faded by fog visibility, then the fog colour added exactly once (the MUL
    // pass already zeroed the surface at full fog). Fog is blended linearly
    // (waterFogAdd/waterFogTransmission) to match opaque geometry.
    // Alpha 0: this blend is additive in alpha too (srcAlpha=ONE, dstAlpha=ONE),
    // so 0 is the identity that preserves the a = 1 the composite wrote.
    float3 reflection = sampledReflection * kWaterReflectionExposure * fresnel * transparency;
    return float4(reflection * fogTransmission + waterFogAdd(fog), 0.0f);
}
