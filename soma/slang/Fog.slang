// Camera fog and ray segments use the same ordered layers. Visibility is
// scalar for blend coverage. The RGB multiplier accounts for selective
// absorption, which happens before the scattering pass in SOMA.
#include "Constants.h"
#include "FogNoise.h"
import SceneTypes;
import FogBindings;
import PerFrame.resource;
import Standard.StandardEnvironmentBindings;
import Utils.Color.ColorHelpers;
import Underwater;

struct FogResult {
    float visibility;
    float3 absorption;
    float3 color; // premultiplied in authored linear units
};

FogResult clearFog()
{
    FogResult r;
    r.visibility = 1.0f;
    r.absorption = float3(1.0f);
    r.color = float3(0.0f);
    return r;
}

void compositeFog(inout FogResult r, float3 absorption, float3 scatter, float coverage)
{
    coverage = saturate(coverage);
    r.color = lerp(r.color * absorption, scatter, coverage);
    r.absorption *= absorption;
    r.visibility *= 1.0f - coverage;
}

float3 fogSky(float3 rayDir)
{
    float3 texel = sampleEnvironmentCube(gPerFrame.fogCubeIndex, rayDir, 0.0f).rgb;
    return sRGBToLinear(max(texel * gPerFrame.skyBoxColor.rgb, 0.0f));
}

// Retail draws the noise in the fog pass only, not on transparent surfaces.
// `origin` is the camera there.
float fogNoisePixel()
{
    return 2.0f * tan(gPerFrame.cameraFov * 0.5f) / max(gPerFrame.viewportSize.y, 1.0f);
}

void accumulateWorldFog(inout FogResult r, float3 rayDir, float nearDist, float farDist,
                        bool transparent, bool useNoise)
{
    if (gPerFrame.worldFogLength <= 0.0f || farDist <= nearDist) return;
    bool water = (gPerFrame.fogFlags & 1u) != 0u;
    bool smoothNear = water && !transparent;
    float x0 = fogRamp(nearDist, gPerFrame.worldFogStart, gPerFrame.worldFogLength,
                       gPerFrame.fogFalloffExp, smoothNear);
    float noise = useNoise ? fogNoise(gPerFrame.posW, rayDir, gPerFrame.worldFogStart, gPerFrame.worldFogLength,
                                      farDist, gPerFrame.fogNoise, gPerFrame.fogNoiseScale.x, fogNoisePixel())
                           : 0.0f;
    float x = fogRamp(farDist, gPerFrame.worldFogStart, gPerFrame.worldFogLength,
                      gPerFrame.fogFalloffExp, smoothNear, noise);
    float4 fog = gPerFrame.worldFogColor;
    float3 absorption = float3(1.0f);
    if (water) {
        // The transparent shader uses normalize(sqrt(linearTint))^2.64,
        // equivalent to the normalized squared tint raised to 1.32.
        absorption = waterAbsorption(gPerFrame.fogAbsorption, (x - x0) * (transparent ? 1.1f : 1.0f));
    }

    float4 secondary = gPerFrame.secondaryFogColor;
    if ((gPerFrame.fogFlags & 2u) != 0u && gPerFrame.fogCubeIndex != kInvalidTextureIndex) {
        float3 sky = fogSky(rayDir);
        fog = lerp(fog, float4(sky, gPerFrame.skyBoxColor.a), x);
        secondary.rgb = lerp(secondary.rgb, sky, x);
    }

    // For a secondary ray take only the fraction left after the near end.
    float coverage = saturate((x - x0) * fog.a / max(1.0f - x0 * fog.a, 1.0e-6f));
    if (gPerFrame.secondaryFogLength > 0.0f) {
        float y0 = fogRamp(nearDist, gPerFrame.secondaryFogStart, gPerFrame.secondaryFogLength,
                           gPerFrame.secondaryFogFalloffExp, smoothNear);
        float y = fogRamp(farDist, gPerFrame.secondaryFogStart, gPerFrame.secondaryFogLength,
                          gPerFrame.secondaryFogFalloffExp, smoothNear, noise);
        float other = saturate((y - y0) * secondary.a / max(1.0f - y0 * secondary.a, 1.0e-6f));
        // deferred_fog_frag blends the two RGBA values before the alpha pass.
        float4 combined = lerp(float4(secondary.rgb, other), float4(fog.rgb, coverage), coverage);
        fog.rgb = combined.rgb;
        coverage = combined.a;
    }
    compositeFog(r, absorption, fog.rgb, coverage);
}

void accumulateFogAreas(float3 originW, float3 rayDir, float segLen, float viewDepthScale,
                        bool transparent, bool useNoise, inout FogResult r)
{
    uint count = gPerFrame.fogAreaCount;
    for (uint i = 0u; i < count; ++i) {
        FogAreaParams fa = gFogAreas[gPerFrame.fogAreaIndices[i >> 2u][i & 3u]];

        // Move the ray into the box's unit-cube local space. Point uses w=1
        // (translation applied), direction uses w=0 (rotation+scale only).
        float3 boxCamOrigin = mul(fa.invModelMat, float4(originW, 1.0f)).xyz;
        float3 boxRayDir    = mul(fa.invModelMat, float4(rayDir,     0.0f)).xyz;

        // Slab method against [-0.5, 0.5]^3. Guard divide-by-zero on
        // axis-aligned rays by replacing tiny denominators with a large
        // value — the slab will then trivially pass on that axis.
        float3 invDir = float3(
            abs(boxRayDir.x) > 1.0e-6f ? 1.0f / boxRayDir.x : 1.0e30f,
            abs(boxRayDir.y) > 1.0e-6f ? 1.0f / boxRayDir.y : 1.0e30f,
            abs(boxRayDir.z) > 1.0e-6f ? 1.0f / boxRayDir.z : 1.0e30f);
        float3 t1 = (float3(-0.5f) - boxCamOrigin) * invDir;
        float3 t2 = (float3( 0.5f) - boxCamOrigin) * invDir;
        float3 tmin = min(t1, t2);
        float3 tmax = max(t1, t2);
        float  tEntry = max(max(tmin.x, tmin.y), tmin.z);
        float  tExit  = min(min(tmax.x, tmax.y), tmax.z);

        // No intersection with the slab volume.
        if (tExit < 0.0f || tExit < tEntry) continue;

        bool originInside = all(abs(boxCamOrigin) <= float3(0.5f));

        // Outside-box but ray ends before reaching the box -> contributes
        // nothing (the surface is in front of the fog volume).
        if (!originInside && segLen < tEntry) continue;

        bool showBackInside  = (fa.flags & 1u) != 0u;
        bool showBackOutside = (fa.flags & 2u) != 0u;

        // Distance the eye→surface ray spends inside the box. Mirrors the
        // legacy GetFogAreaVisibilityForObject branch table.
        float fogDist;
        if (originInside) {
            fogDist = showBackInside ? min(tExit, segLen) : segLen;
        } else {
            fogDist = showBackOutside
                          ? min(tExit - tEntry, segLen - tEntry)
                          : (segLen - tEntry);
        }


        bool water = (fa.flags & 4u) != 0u;
        if (!water) fogDist *= viewDepthScale;
        if (fogDist <= fa.start) continue;
        float amount = fogRamp(fogDist, fa.start, fa.end - fa.start, fa.falloffExp,
                               water && !transparent,
                               useNoise ? fogNoise(originW, rayDir, fa.start, fa.end - fa.start, fogDist, fa.noise,
                                                   fa.noiseScale.x, fogNoisePixel())
                                        : 0.0f);
        float3 absorption = water ? waterAbsorption(fa.absorption, amount) : float3(1.0f);
        float3 scatter = fa.color;
        if ((fa.flags & 8u) != 0u && gPerFrame.fogCubeIndex != kInvalidTextureIndex)
            scatter = lerp(scatter, fogSky(rayDir), amount);
        compositeFog(r, absorption, scatter, amount * fa.colorA);
    }
}

FogResult fogOnRay(float3 origin, float3 ray, bool secondaryRay, bool transparent)
{
    FogResult r = clearFog();
    if (gPerFrame.worldFogLength <= 0.0f && gPerFrame.fogAreaCount == 0u) return r;
    float segLen = length(ray);
    if (segLen <= 0.0f) return r;
    float3 rayDir = ray / segLen;
    float viewScale = abs(mul(gPerFrame.viewMat, float4(rayDir, 0.0f)).z);
    bool water = (gPerFrame.fogFlags & 1u) != 0u;
    float nearDist = 0.0f;
    float farDist = water ? segLen : segLen * viewScale;
    if (secondaryRay) {
        nearDist = water ? length(origin - gPerFrame.posW)
                         : abs(mul(gPerFrame.viewMat, float4(origin, 1.0f)).z);
        farDist = water ? length(origin + ray - gPerFrame.posW)
                        : abs(mul(gPerFrame.viewMat, float4(origin + ray, 1.0f)).z);
    }
    const bool useNoise = !secondaryRay && !transparent;
    bool afterAreas = (gPerFrame.fogFlags & 4u) != 0u;
    if (!afterAreas) accumulateWorldFog(r, rayDir, nearDist, farDist, transparent, useNoise);
    accumulateFogAreas(origin, rayDir, segLen, viewScale, transparent, useNoise, r);
    if (afterAreas) accumulateWorldFog(r, rayDir, nearDist, farDist, transparent, useNoise);
    return r;
}

FogResult computeFog(float3 surfacePosW, float3 cameraPosW, bool transparent = false)
{
    return fogOnRay(cameraPosW, surfacePosW - cameraPosW, false, transparent);
}

FogResult computeFogSegment(float3 a, float3 b)
{
    return fogOnRay(a, b - a, true, false);
}

float3 applyFog(float3 sceneColor, float3 surfacePosW, float3 cameraPosW)
{
    FogResult fog = computeFog(surfacePosW, cameraPosW);
    return max(sceneColor, 0.0f) * fog.absorption * fog.visibility + fog.color / kSceneRadianceUnit;
}
