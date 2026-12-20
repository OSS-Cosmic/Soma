#pragma once
// Volumetric fog, pass 1 (cStandardVolumetricFogPass): medium and single
// scattering at one jittered point per froxel, blended with the reprojected
// history. Output: gVolumetricScatter[cur] = (in-scatter rgb, extinction lum)
// and gVolumetricExtinction[cur] = (extinction rgb, density weight).
//
// Lights come from the frame's light arrays (point, spot, area, directional
// in gPerFrame order). Each 4x4x4 group culls them against its world bounds
// into groupshared memory; every froxel then picks VolumetricConstants.lightSamples
// lights by RIS over Li * phase and, with VOLUMETRIC_SHADOWS, traces one
// shadow ray each with the radiance-cascade tracer (rcTraceGeometry). Li from
// ILight.sample already carries the medium's light-path transmittance
// (underwaterLightTransmission).
#include "VolumetricCommon.h"
#include "../BindlessAccess.h"
import SceneTypes;
import bindless;
import PerFrame.resource;
import ILight;
import FogBindings;
import Fog;
#if defined(VOLUMETRIC_SHADOWS)
import RC.RcCommon;
#include "../RC/RcTriangles.h"
#endif

[vk::binding(81, 2)] RWTexture3D<float4> gVolumetricScatter;      // this frame
[vk::binding(82, 2)] RWTexture3D<float4> gVolumetricExtinction;   // this frame
[vk::binding(83, 2)] Texture3D<float4> gVolumetricHistory;        // last frame's scatter
[vk::binding(86, 2)] Texture3D<float4> gVolumetricHistoryExtinction;

groupshared uint gsLightCount;
groupshared uint gsLights[kVolumetricLightCapacity];
groupshared float3 gsCorner[8];

struct Medium
{
    float3 sigmaS;
    float3 sigmaE;  // total extinction (rgb)
    float3 emission; // sum of sigma_e * far-field radiance (scene units)
    float phaseG;   // extinction-weighted
};

void addMedium(inout Medium m, float3 sigmaS, float sigmaT, float3 sigmaA, float g, float3 farField)
{
    m.emission += (sigmaT + sigmaA) * farField;
    float w = sigmaT + dot(sigmaA, 1.0f / 3.0f);
    float total = dot(m.sigmaE, 1.0f / 3.0f) + w;
    m.phaseG = total > 0.0f ? lerp(m.phaseG, g, w / total) : g;
    m.sigmaS += sigmaS;
    m.sigmaE += sigmaT + sigmaA;
}

// Medium at posW, `dist` from the camera along unit `dir`. Density is zero
// nearer than the authored start: world fog measures from the camera, a fog
// box from where the view ray enters it.
Medium sampleMedium(float3 posW, float3 dir, float dist)
{
    Medium m;
    m.sigmaS = 0.0f;
    m.sigmaE = 0.0f;
    m.emission = 0.0f;
    m.phaseG = 0.0f;
    if (gPerFrame.fogEnabled != 0u && dist > gPerFrame.worldFogStart)
        addMedium(m, gPerFrame.fogSigmaS, gPerFrame.fogSigmaT, gPerFrame.fogSigmaA, gPerFrame.fogPhaseG,
                  worldFarField(dir));
    uint count = gPerFrame.fogAreaCount;
    for (uint i = 0u; i < count; ++i)
    {
        FogAreaParams fa = gFogAreas[gPerFrame.fogAreaIndices[i >> 2u][i & 3u]];
        float3 local = mul(fa.invModelMat, float4(posW, 1.0f)).xyz;
        if (any(abs(local) > 0.5f)) continue;
        float3 o = mul(fa.invModelMat, float4(gPerFrame.posW, 1.0f)).xyz;
        float3 d = mul(fa.invModelMat, float4(dir, 0.0f)).xyz;
        float3 inv = select(abs(d) > 1.0e-6f, 1.0f / d, float3(1.0e30f));
        float3 t0 = (-0.5f - o) * inv, t1 = (0.5f - o) * inv;
        float entry = max(max(max(min(t0.x, t1.x), min(t0.y, t1.y)), min(t0.z, t1.z)), 0.0f);
        if (dist - entry <= fa.start) continue;
        float3 far = ((fa.flags & 8u) != 0u && gPerFrame.fogCubeIndex != kInvalidTextureIndex)
                         ? fogSky(dir) : fa.color;
        addMedium(m, fa.sigmaS, fa.sigmaT, fa.sigmaA, fa.phaseG, far / kSceneRadianceUnit);
    }
    return m;
}

// Far-field radiance of the world medium (scene units): the fog sky when the
// fog uses the skybox, an authored AmbientColor when set, else the fog colour.
float3 worldFarField(float3 dir)
{
    if ((gPerFrame.fogFlags & 2u) != 0u && gPerFrame.fogCubeIndex != kInvalidTextureIndex)
        return fogSky(dir) / kSceneRadianceUnit;
    if (any(gPerFrame.fogAmbient > 0.0f))
        return gPerFrame.fogAmbient;
    return gPerFrame.worldFogColor.rgb / kSceneRadianceUnit;
}

uint lightTotal()
{
    return gPerFrame.pointLightCount + gPerFrame.spotLightCount + gPerFrame.areaLightCount +
           gPerFrame.directionalLightCount;
}

bool lightTouches(uint index, float3 low, float3 high)
{
    float3 pos;
    float radius;
    if (index < gPerFrame.pointLightCount)
    {
        PointLight l = gPointLights[index];
        pos = l.position; radius = l.radius;
    }
    else if ((index -= gPerFrame.pointLightCount) < gPerFrame.spotLightCount)
    {
        SpotLight l = gSpotLights[index];
        pos = l.position; radius = l.radius;
    }
    else if ((index -= gPerFrame.spotLightCount) < gPerFrame.areaLightCount)
    {
        RectLight l = gAreaLights[index];
        pos = l.position; radius = l.radius;
    }
    else
        return gDirectionalLights[index - gPerFrame.areaLightCount].radius > 0.0f;
    float3 d = pos - clamp(pos, low, high);
    return radius > 0.0f && dot(d, d) <= radius * radius;
}

bool sampleLight(uint index, float3 posW, out LightSample ls, out uint exclude, out bool shadowed)
{
    ls = {};
    if (index < gPerFrame.pointLightCount)
    {
        PointLight l = gPointLights[index];
        exclude = l.excludeList; shadowed = l.castsShadow();
        return l.sample(posW, 0.0f, ls);
    }
    if ((index -= gPerFrame.pointLightCount) < gPerFrame.spotLightCount)
    {
        SpotLight l = gSpotLights[index];
        exclude = l.excludeList; shadowed = l.castsShadow();
        return l.sample(posW, 0.0f, ls);
    }
    if ((index -= gPerFrame.spotLightCount) < gPerFrame.areaLightCount)
    {
        RectLight l = gAreaLights[index];
        exclude = l.excludeList; shadowed = l.castsShadow();
        return l.sample(posW, 0.0f, ls);
    }
    DirectionalLight l = gDirectionalLights[index - gPerFrame.areaLightCount];
    exclude = l.excludeList; shadowed = l.castsShadow();
    return l.sample(posW, 0.0f, ls);
}

float lightVisibility(float3 posW, LightSample ls, uint exclude, bool shadowed)
{
#if defined(VOLUMETRIC_SHADOWS)
    if (gVolumetric.shadowsEnabled == 0u || !(shadowed || gPerFrame.allLightsCastShadows != 0u))
        return 1.0f;
    float end = isfinite(ls.distance) ? min(ls.distance, kDirectionalLightReach) : kDirectionalLightReach;
    // A medium point has no surface: no bias, but stop short of the emitter.
    end = max(end * 0.999f - 0.01f, 0.0f);
    RcHit hit;
    return rcTraceGeometry(posW, ls.dir, end, true, hit, exclude) ? 0.0f : 1.0f;
#else
    return 1.0f;
#endif
}

void volumetricInjectBody(uint3 id, uint lane, uint3 groupId)
{
    uint3 grid = gVolumetric.grid;
    float far = gPerFrame.volumetricFar;

    // Group bounds: 8 corners of the 4x4x4 froxel block.
    if (lane < 8u)
    {
        uint3 corner = groupId * kVolumetricGroup + uint3(lane & 1u, (lane >> 1) & 1u, (lane >> 2) & 1u) * kVolumetricGroup;
        float2 uv = float2(min(corner.xy, grid.xy)) / float2(grid.xy);
        float depth = volumetricSliceDepth(float(min(corner.z, grid.z)) / float(grid.z), gPerFrame.zNear, far);
        float3 dir;
        gsCorner[lane] = volumetricWorldPos(uv, depth, dir);
    }
    if (lane == 0u) gsLightCount = 0u;
    GroupMemoryBarrierWithGroupSync();
    float3 low = gsCorner[0], high = gsCorner[0];
    [unroll] for (uint c = 1u; c < 8u; ++c) { low = min(low, gsCorner[c]); high = max(high, gsCorner[c]); }
    uint total = lightTotal();
    for (uint i = lane; i < total; i += kVolumetricGroup * kVolumetricGroup * kVolumetricGroup)
    {
        if (!lightTouches(i, low, high)) continue;
        uint slot;
        InterlockedAdd(gsLightCount, 1u, slot);
        if (slot < kVolumetricLightCapacity) gsLights[slot] = i;
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(id >= grid)) return;

    // Jittered point inside the froxel.
    uint seed = volumetricHash(id.x + grid.x * (id.y + grid.y * id.z)) ^ volumetricHash(gVolumetric.frame);
    float3 jitter = float3(volumetricRandom(seed), volumetricRandom(seed), volumetricRandom(seed));
    float2 uv = (float2(id.xy) + jitter.xy) / float2(grid.xy);
    float depth = volumetricSliceDepth((float(id.z) + jitter.z) / float(grid.z), gPerFrame.zNear, far);
    float3 viewDir;
    float3 posW = volumetricWorldPos(uv, depth, viewDir);
    float dist = length(posW - gPerFrame.posW);

    Medium m = sampleMedium(posW, viewDir, dist);
    float3 scatter = m.emission;
    if (any(m.sigmaS > 0.0f))
    {
        float3 radiance = 0.0f;
        // RIS over the group's lights, target Li * phase (luminance).
        uint count = min(gsLightCount, kVolumetricLightCapacity);
        for (uint s = 0u; s < gVolumetric.lightSamples && count > 0u; ++s)
        {
            float sum = 0.0f, chosenWeight = 0.0f;
            float3 chosenLi = 0.0f;
            LightSample chosen = {};
            uint chosenExclude = 0u;
            bool chosenShadowed = false;
            for (uint k = 0u; k < count; ++k)
            {
                LightSample ls;
                uint exclude;
                bool shadowed;
                if (!sampleLight(gsLights[k], posW, ls, exclude, shadowed)) continue;
                float3 li = select(isfinite(ls.Li), max(ls.Li, 0.0f), float3(0.0f));
                // ls.dir points to the light; light travels -ls.dir, viewer is -viewDir.
                float3 f = li * volumetricPhaseHG(dot(-ls.dir, -viewDir), m.phaseG);
                float w = volumetricLuminance(f);
                if (!(w > 0.0f)) continue;
                sum += w;
                if (volumetricRandom(seed) * sum < w)
                {
                    chosen = ls; chosenLi = f; chosenWeight = w;
                    chosenExclude = exclude; chosenShadowed = shadowed;
                }
            }
            if (chosenWeight > 0.0f)
                radiance += chosenLi * (sum / chosenWeight) *
                            lightVisibility(posW, chosen, chosenExclude, chosenShadowed) /
                            float(gVolumetric.lightSamples);
        }
        scatter += m.sigmaS * radiance;
    }

    float4 current = float4(scatter, volumetricLuminance(m.sigmaE));
    float4 extinction = float4(m.sigmaE, 1.0f);

    // Temporal: reproject this froxel's centre into last frame's grid.
    if (gVolumetric.historyValid != 0u)
    {
        float2 cuv = (float2(id.xy) + 0.5f) / float2(grid.xy);
        float cdepth = volumetricSliceDepth((float(id.z) + 0.5f) / float(grid.z), gPerFrame.zNear, far);
        float3 cdir;
        float3 centre = volumetricWorldPos(cuv, cdepth, cdir);
        float4 prev = volumetricFroxelCoord(centre, gPerFrame.prevViewMat, gPerFrame.prevProjMat, grid, far);
        float3 p = prev.xyz - 0.5f;
        if (all(p >= -0.5f) && all(p <= float3(grid) - 0.5f))
        {
            int3 q = clamp(int3(round(p)), int3(0), int3(grid) - 1);
            float4 hs = gVolumetricHistory.Load(int4(q, 0));
            float4 he = gVolumetricHistoryExtinction.Load(int4(q, 0));
            if (all(isfinite(hs)) && all(isfinite(he)))
            {
                float a = gVolumetric.historyBlend;
                current = lerp(hs, current, a);
                extinction = lerp(he, extinction, a);
            }
        }
    }
    gVolumetricScatter[id] = current;
    gVolumetricExtinction[id] = extinction;
}
