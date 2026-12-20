#include "BindlessAccess.h"
/// Copyright © 2009-2020 Frictional Games
/// Copyright 2023 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// Hybrid particle pass. Standard uses the same material opacity and rejection rules.
import Particle.ParticleFade;

#include "../Constants.h"   // kMaterialFlagAffectedByLightLevel

import bindless;
import SceneTypes;
import PerFrame.resource;
import Scene;
import Material;             // load*Material / materialAlphaTest / traceShadowRay / traceReflectionHit
import Fog;          // computeFog — shared world + fog-area visibility
import BlendModes;   // authored modulation and premultiplication
import TranslucentFade;
import Utils.Color.ColorHelpers;

// Mirrors the `PushBlock` written from cHybridRenderer::Draw at the per-
// particle-draw site (uint blendMode, float sceneAlpha). Fragment-only push
// range — matches VK_SHADER_STAGE_FRAGMENT_BIT on the vkCmdPushConstants
// call.
struct ParticlePushConstants
{
    uint  blendMode;
    float sceneAlpha;
};

[vk::push_constant]
ParticlePushConstants gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct ParticleVSOut
{
    [vk::location(0)] float3 viewPos                 : TEXCOORD0;
    [vk::location(1)] float2 uv                      : TEXCOORD1;
    [vk::location(2)] float4 color                   : TEXCOORD2;
    [vk::location(3)] nointerpolation uint objectId  : TEXCOORD3;
    float4 posH                    : SV_POSITION;
};

[shader("fragment")]
float4 psMain(ParticleVSOut psIn) : SV_TARGET
{
    UniformObject       obj = BINDLESS_SCENE_OBJECTS(psIn.objectId);
    // Particle materials are all Type="translucent", so the material blob is
    // tagged MATERIAL_TYPE_TRANSLUCENT. Read them the same way Translucent.frag does.
    TranslucentMaterial material = loadTranslucentMaterial(obj.materialID);

    float4 sample = float4(0.0f, 0.0f, 0.0f, 1.0f);
    uint diffuseTex = material.tex[0];
    bool smoothHalo = gPushConstants.blendMode == kBlendModeAdd &&
        (material.materialConfig & kMaterialFlagSmoothHalo) != 0u;
    if (!smoothHalo && diffuseTex != kInvalidTextureIndex)
        sample = sampleBindless2D(diffuseTex, psIn.uv);
    // Linear colour blended straight into the HDR scene, as HPL3 and the
    // mesh translucents (Translucent.frag) do: the same sample preparation,
    // including the SOMA additive rule (vertex alpha scales the emission).
    float4 source = smoothHalo
        ? smoothHaloLinearSample(psIn.uv, psIn.color)
        : translucentLinearSample(sample, psIn.color, gPushConstants.blendMode,
                                  (material.materialConfig & kMaterialFlagDiffuseIsMask) != 0u);

    float3 surfacePosW = mul(gPerFrame.invViewMat, float4(psIn.viewPos, 1.0f)).xyz;
    FogResult fog = computeFog(surfacePosW, gPerFrame.posW, true);
    float opacity = gPushConstants.sceneAlpha * saturate(material.particleOpacityScale);
    float lightLevel = 1.0f;
    if ((material.materialConfig & kMaterialFlagAffectedByLightLevel) != 0u)
        lightLevel = lightLevelAt(surfacePosW);
    lightLevel *= max(material.particleBrightnessScale, 0.0f);

    if (!particleContributes(gPushConstants.blendMode, source, opacity, lightLevel))
        discard;
    if (translucentHasSoftFade(material))
    {
        float deviceDepth = gSceneDepth.Load(int3(int2(psIn.posH.xy), 0)).r;
        float sceneDepth = translucentLinearDepth(deviceDepth, gPerFrame.zNear,
            gPerFrame.zFar, gPerFrame.orthographicCamera != 0u);
        opacity *= translucentSoftFade(material, -psIn.viewPos.z, sceneDepth,
                                       source.a * opacity, gPerFrame.zNear);
    }
    else if (opacity <= 0.01f)
        discard;

    float4 modulated = applyBlendModulation(gPushConstants.blendMode, source, opacity, lightLevel);
    modulated = encodeStandardBlendSource(gPushConstants.blendMode, modulated);
    modulated.rgb = translucentApplyFog(gPushConstants.blendMode, modulated.rgb * fog.absorption,
                                        fog.visibility, fog.color, material.fogWeight);
    return encodeBlendOutputLinear(gPushConstants.blendMode, modulated);
}
