#pragma once
#include "BindlessAccess.h"
#include "LightChange.h"   // light-grid count packing (count / saturated bit)
// Shared direct lighting with optional RC visibility and indirect diffuse.
import PerFrame.resource;
import StandardLighting;
import SceneTypes;
import MaterialRaster;
import bindless;
import ILight;
import Grid;                     // light-grid cell lookup (gridCellPos / gridFlattenCellIndex)
import Brdf;
import Utils.Color.ColorHelpers; // linearToSRGB / sRGBToLinear for the decal fold
import Decal.DecalSurface;       // decalResolveSpecular
import MaterialProjected;
#include "StandardSurfaceSpecular.h"

// Packed light id written by LightGridBuildPass: top 2 bits type, low 30 bits
// slot. Mirrors packLightId / kLightType* in Scene.slang, which this pass does
// not import (it would pull the ray-tracing scene bindings into the resolve).
static const uint kStandardLightSlotBits = 30u;
static const uint kStandardLightTypePoint = 0u;
static const uint kStandardLightTypeSpot = 1u;
static const uint kStandardLightTypeArea = 2u;
// Splits an index over points, spots, areas (RcLightList.h).
void standardLocalLight(uint index, out uint type, out uint slot)
{
    const uint np = gPerFrame.pointLightCount, ns = gPerFrame.spotLightCount;
    type = index < np ? kStandardLightTypePoint
                      : index < np + ns ? kStandardLightTypeSpot : kStandardLightTypeArea;
    slot = index - (index < np ? 0u : index < np + ns ? np : np + ns);
}

[vk::binding(0,2)] Texture2D<float4> standardColorInput;
[vk::binding(1,2)] Texture2D<float4> standardPositionInput;
[vk::binding(2,2)] Texture2D<float4> standardNormalInput;
[vk::binding(3,2)] Texture2D<float4> standardShadingNormalInput;
[vk::binding(4,2)] Texture2D<uint4>  standardSurfaceInput;
[vk::binding(7,2)] ConstantBuffer<StandardLightCounts> standardLightCounts;
#if defined(STANDARD_RC)
import RC.RcCommon;
import RC.RcSample;
// Half-resolution light visibility around each 2x2 block's surface, from the
// cascade probes (RcSample.slang rcLightLobe): 4x4 octahedral directions and
// two directional lights. The lights below are shaded analytically and
// dimmed by it; this is where their shadows come from.
[vk::binding(58,2)] Texture2D<uint4> gRcLightLobe;

struct StandardLightLobe
{
    float bins[kRcVisBins];
    float sun[kRcVisSuns];
};

float2 standardLobeOct(float3 v)
{
    float2 p = v.xy / max(dot(abs(v), float3(1)), 1e-8f);
    if (v.z < 0) p = (1.0f - abs(p.yx)) * select(p < 0, float2(-1), float2(1));
    return p * 0.5f + 0.5f;
}

// Visibility of light arriving along `dir`: the four bins around it.
float standardLobeVisibility(StandardLightLobe lobe, float3 dir)
{
    float2 grid = clamp(standardLobeOct(dir) * float(kRcVisSide) - 0.5f, 0.0f, float(kRcVisSide - 1u));
    uint2 base = min(uint2(grid), kRcVisSide - 2u);
    float2 f = grid - float2(base);
    float top = lerp(lobe.bins[base.y * kRcVisSide + base.x], lobe.bins[base.y * kRcVisSide + base.x + 1u], f.x);
    float bottom = lerp(lobe.bins[(base.y + 1u) * kRcVisSide + base.x],
                        lobe.bins[(base.y + 1u) * kRcVisSide + base.x + 1u], f.x);
    return lerp(top, bottom, f.y);
}

// The half-resolution taps around `pixel` that lie on its surface. The light
// lobe and the indirect upsample both blend these, so they are found once.
struct StandardRcTaps
{
    int2 q[4];
    float4 diffuse[4]; // gRcIndirect layer 0: rgb irradiance, a = view depth
    float weight[4];   // 0: the tap is not on this surface
    float total;
    int nearest;       // the valid tap nearest in depth; -1 when there is none
};

StandardRcTaps standardRcTaps(uint2 pixel, float depth, float3 normal)
{
    StandardRcTaps taps;
    uint w, h, layers;
    gRcIndirect.GetDimensions(w, h, layers);
    float2 at = (float2(pixel) + 0.5f) * 0.5f - 0.5f;
    int2 base = int2(floor(at));
    float2 f = at - float2(base);
    float tolerance = depth * 0.02f + 0.02f;
    taps.total = 0;
    taps.nearest = -1;
    float nearestError = 1e30f;
    [unroll]
    for (uint i = 0; i < 4; ++i)
    {
        int2 c = int2(i & 1u, i >> 1u);
        int2 q = clamp(base + c, int2(0), int2(int(w) - 1, int(h) - 1));
        float4 v = gRcIndirect.Load(int4(q, 0, 0));
        taps.q[i] = q;
        taps.diffuse[i] = v;
        taps.weight[i] = 0;
        if (v.a <= 0) continue;
        float error = abs(v.a - depth);
        if (error < nearestError) { nearestError = error; taps.nearest = int(i); }
        float2 b = lerp(1 - f, f, float2(c));
        float wt = max(b.x * b.y, 1e-3f) * rcEdgeWeight(error, tolerance)
                 * rcEdgeWeight(1 - dot(gRcIndirect.Load(int4(q, 1, 0)).xyz, normal), 0.5f);
        if (!(wt > 0)) continue;
        taps.weight[i] = wt;
        taps.total += wt;
    }
    return taps;
}

// The lobe over `taps`; the nearest tap's when none passes the edge test.
StandardLightLobe standardRcLightLobe(StandardRcTaps taps)
{
    StandardLightLobe lobe;
    for (uint i = 0; i < kRcVisBins; ++i) lobe.bins[i] = 0.0f;
    for (uint i = 0; i < kRcVisSuns; ++i) lobe.sun[i] = 0.0f;
    [unroll]
    for (uint t = 0; t < 4; ++t)
    {
        float wt = taps.weight[t];
        if (!(wt > 0)) continue;
        uint4 packed = gRcLightLobe.Load(int3(taps.q[t], 0));
        for (uint k = 0; k < kRcVisBins; ++k) lobe.bins[k] += wt * rcLobeBin(packed[k >> 2u], k & 3u);
        for (uint d = 0; d < kRcVisSuns; ++d) lobe.sun[d] += wt * rcLobeSun(packed[d]);
    }
    bool blended = taps.total > 1e-5f;
    uint4 nearest = uint4(0xffffffffu);
    if (!blended && taps.nearest >= 0)
        nearest = gRcLightLobe.Load(int3(taps.q[taps.nearest], 0));
    for (uint k = 0; k < kRcVisBins; ++k)
        lobe.bins[k] = blended ? lobe.bins[k] / taps.total : rcLobeBin(nearest[k >> 2u], k & 3u);
    for (uint d = 0; d < kRcVisSuns; ++d)
        lobe.sun[d] = blended ? lobe.sun[d] / taps.total : rcLobeSun(nearest[d]);
    return lobe;
}
// Per-pixel traced visibility (RC/RcDirect.cs.slang): the pixel's word names
// two local lights; layer 0 x, y are their visibility, z, w the first two
// directional lights'. Layer 1: x the visibility every other shadow-casting
// light shares (the rest ray), y how far it has replaced the lobe, z, w how much
// of the two local lights is their own (RcTypes.h rcDirectShare). Read only
// when gRc.directEnabled.
[vk::binding(62,2)] Texture2DArray<float4> gRcDirect;
[vk::binding(63,2)] Texture2D<uint> gRcDirectIds;

// Visibility of local light `id` (index over points, spots, areas): its own
// rays where the pixel traced it; otherwise the rest ray's, or `lobe` (the
// probes) while that has no history. A light close to losing its slot takes
// part of both. rest: gRcDirect layer 1.
float standardDirectVisibility(uint word, float4 traced, uint id, float lobe, float4 rest)
{
    uint k = rcDirectSlot(word, id);
    float shared = lerp(lobe, rest.x, rest.y);
    return k < kRcDirectLights ? lerp(shared, traced[k], rest[2u + k]) : shared;
}
// Denoised half-resolution indirect (RcFilter.cs.slang rcIndirect*): layer 0
// rgb diffuse irradiance, a = view depth; layer 1 world normal; layer 2 rgb
// specular radiance along the reflection vector.
[vk::binding(73,2)] Texture2DArray<float4> gRcIndirect;

// Depth- and normal-aware upsample of gRcIndirect over `taps`. Returns diffuse
// (rgb) and specular; the nearest tap's when none passes the edge test.
float3 standardRcIndirect(StandardRcTaps taps, out float3 specular)
{
    float3 sum = float3(0), sumSpec = float3(0);
    [unroll]
    for (uint i = 0; i < 4; ++i)
    {
        float wt = taps.weight[i];
        if (!(wt > 0)) continue;
        sum += wt * taps.diffuse[i].rgb;
        sumSpec += wt * gRcIndirect.Load(int4(taps.q[i], 2, 0)).rgb;
    }
    if (taps.total > 1e-5f)
    {
        specular = sumSpec / taps.total;
        return sum / taps.total;
    }
    specular = float3(0);
    if (taps.nearest < 0) return float3(0);
    specular = gRcIndirect.Load(int4(taps.q[taps.nearest], 2, 0)).rgb;
    return taps.diffuse[taps.nearest].rgb;
}
#endif
[vk::binding(12,2)] Texture2D<float> standardAmbientOcclusionInput;
// Type="Decal" mesh accumulators: multiply (cleared white), add (cleared black).
[vk::binding(14,2)] Texture2D<float4> standardDecalMulInput;
[vk::binding(15,2)] Texture2D<float4> standardDecalAddInput;
// Standard.decal.3d target 2: premultiplied decal specular (xy) and coverage
// (w). Only read when standardLightCounts.decalSurface is set.
[vk::binding(16,2)] Texture2D<float4> standardDecalSpecularInput;

struct LightAccum
{
    float3 diffuse;
    float3 specular;
};

// `specularScale`: the light's legacy specular amount (authored diffuse
// alpha). Fill lights authored with 0 must not add highlights.
// Cheap test before a light is loaded whole: the surface is inside its reach
// and does not face away from all of it. `reach` includes the emitter's own
// half span: shading measures the radius from the emitter's nearest point.
bool standardLightReaches(float3 lightPosition, float reach, float3 position, float3 N, float3 vertexN, bool twoSided)
{
    float3 to = lightPosition - position;
    float margin = 0.25f * reach;
    return dot(to, to) < reach * reach && (twoSided || max(dot(to, N), dot(to, vertexN)) > -margin);
}

// Light through leaves, cloth and flesh (deferred_light_frag.hpsl,
// UseTranslucency): scattered light on the far side, plus a glow when looking
// towards the light. Retail scales it by 0.5 * translucency^2 of the light,
// and no shipped light changes that from 1.
static const float kStandardTranslucency = 0.5f / 3.14159265f; // with the diffuse 1/pi
float standardBackScatter(float3 N, float3 V, float3 L)
{
    float through = pow(saturate(-dot(V, L + N * 0.2f)), 16.0f);
    return min(2.0f, through * 16.0f) + max(-dot(L, N), 0.0f);
}

void accumulateLight(inout LightAccum acc, SurfaceBRDF s, float3 V,
                     LightSample ls, float visibility, float specularScale)
{
    float NoL = dot(s.N, ls.dir);
    if (NoL <= 0.0f || visibility <= 0.0f) return;
    float3 LiNoL = ls.Li * (NoL * visibility);
    acc.diffuse += LiNoL * evalDiffuseDemodulated(s.N, V, ls.dir, kDefaultDiffuseRoughness);
    if (s.hasSpecular && specularScale > 0.0f)
        // Legacy light highlights had no Fresnel term: constant F0, GGX shape.
        acc.specular += LiNoL * (evalSpecularNoFresnel(s, V, ls.dir) * specularScale);
}

struct V { float4 posH : SV_POSITION; float2 uv : TEXCOORD0; };

V standardLightVertex(uint id)
{
    V v;
    v.uv = float2(float((id << 1) & 2), float(id & 2));
    v.posH = float4(v.uv * 2.0f - 1.0f, 0.0f, 1.0f);
    return v;
}

float4 standardLightPixel(V v)
{
    uint2 pixel = uint2(v.posH.xy);
    float4 position = standardPositionInput.Load(int3(pixel, 0));
    float3 projPosDx = ddx(position.xyz);
    float3 projPosDy = ddy(position.xyz);
    if (position.w <= 0.0f) return float4(0.0f);
    float4 color = standardColorInput.Load(int3(pixel, 0));
    float4 normal = standardNormalInput.Load(int3(pixel, 0));
    uint4 packed = standardSurfaceInput.Load(int3(pixel, 0));

    uint materialID = packed.y;
    float2 uv = asfloat(packed.zw);
    DiffuseMaterial material = loadDiffuseMaterial(materialID);
    // Every material texture read in this fullscreen pass takes the surface's
    // own UV footprint, written by the G-buffer pass into the .w of the two
    // normal targets (|dUV/dx|, |dUV/dy|; reconstruct from the triangle,
    // fallback from hardware derivatives). Implicit derivatives would
    // differentiate across a silhouette, and a neighbour-pixel guess fails on
    // thin parts; both pick the coarsest mip and paint the texture's average
    // along the edge. Axis-aligned: the mip is exact, only the anisotropy
    // direction is approximated.
    float2 uvDx, uvDy;
    float4 shadingNormalInput = standardShadingNormalInput.Load(int3(pixel, 0));
    standardUvFootprint(normal.w, shadingNormalInput.w, uvDx, uvDy);
    float3 vertexW = mul((float3x3)gPerFrame.invViewRotationMat, normal.xyz);
    float3 shadingW = mul((float3x3)gPerFrame.invViewRotationMat, shadingNormalInput.xyz);
    float4 decalSpecular = float4(0.0f);
    // Standard.decal.3d target 2; a stand-in is bound without a decal pass.
    if (standardLightCounts.decalSurface != 0u)
        decalSpecular = standardDecalSpecularInput.Load(int3(pixel, 0));
    float specularScale;
    bool isTerrain;
    float2 specular = standardSurfaceSpecular(
        material, materialID, uv, position.xyz, vertexW, shadingW,
        uvDx, uvDy, projPosDx, projPosDy, decalSpecular, specularScale, isTerrain);

    StandardLightSurface surface;
    // Base game order on its gamma G-buffer colour: Type="Decal" meshes blend
    // in, then SSAO multiplies it (eDeferredSSAO_OnColorBuffer), then lights
    // read it. Do both in display space. Untouched pixels skip the round trip
    // so plain surfaces keep exact albedo.
    float3 decalMul = float3(1.0f);
    float3 decalAdd = float3(0.0f);
    if ((standardLightCounts.meshDecalMask & 1u) != 0u)
        decalMul = standardDecalMulInput.Load(int3(pixel, 0)).rgb;
    if ((standardLightCounts.meshDecalMask & 2u) != 0u)
        decalAdd = standardDecalAddInput.Load(int3(pixel, 0)).rgb;
    // Clamp so the 1x1 "unoccluded" fallback reads its only texel.
    uint aoWidth, aoHeight;
    standardAmbientOcclusionInput.GetDimensions(aoWidth, aoHeight);
    uint2 aoPixel = min(pixel, uint2(max(aoWidth, 1u) - 1u, max(aoHeight, 1u) - 1u));
    float surfaceAo = standardAmbientOcclusionInput.Load(int3(aoPixel, 0)).x;
#if defined(STANDARD_RC)
    // RC traces exact direct shadows and occludes indirect at cascade scale, so
    // AO only attenuates the indirect terms below; folding it into albedo would
    // darken lit surfaces and double the cascades' large-scale occlusion.
    const float albedoAo = 1.0f;
#else
    // No-RC fallback has no indirect term: keep the base game's albedo multiply.
    const float albedoAo = surfaceAo;
#endif
    float3 albedo = color.rgb;
    bool decalTouched = any(decalMul != float3(1.0f)) || any(decalAdd != float3(0.0f));
    if (decalTouched || albedoAo != 1.0f)
    {
        float3 albedoDisplay = linearToSRGB(max(albedo, 0.0f));
        if (decalTouched)
            albedoDisplay = saturate(albedoDisplay * decalMul + decalAdd);
        albedo = sRGBToLinear(albedoDisplay * albedoAo);
    }
    surface.color = albedo; // pre-light material color, decals (and fallback AO) applied
    surface.position = position.xyz;
    surface.uv = uv;
    surface.specular = specular;
    surface.specularScale = specularScale;
    surface.normal = shadingW;

    float footprint = max(length(projPosDx), length(projPosDy));
    if (!isfinite(footprint)) footprint = 0.0f;

    float3 V = standardSafeNormalize(gPerFrame.posW - surface.position,
                                     surface.normal);
    SurfaceBRDF brdf = standardSpecularBrdf(material, surface.normal, surface.specular,
                                            surface.specularScale);

    // The counts are slot capacities: holes and lights this renderer must not
    // draw carry radius 0.
    float translucency = 0.0f;
    if (position.w > 1.5f)
    {
        float4 map = sampleBindless2DGrad(material.translucencyTex, uv, uvDx, uvDy);
        translucency = kStandardTranslucency * (material.translucencyInRed != 0u ? map.r : map.a);
    }
    const bool twoSided = translucency > 0.0f;

    LightAccum acc;
    acc.diffuse = float3(0.0f);
    acc.specular = float3(0.0f);
    bool allCast = gPerFrame.allLightsCastShadows != 0u;
    LightSample ls;
    // Terminator fade and the cascade lookups use the vertex normal: the
    // normal-mapped brdf.N can face a light where the surface itself does not.
    float3 vertexNormalW = standardSafeNormalize(vertexW, brdf.N);
    // Local lights need the fade as much as the sun: a light behind the surface
    // is not ranked (RcLightRank.h), so it gets no ray and the fallback
    // visibility would light the bumps that lean towards it.
#define STANDARD_TERMINATOR(dir) smoothstep(0.0f, 0.05f, dot(vertexNormalW, dir))
    // Every light is shaded analytically. With the cascades, a shadow-casting
    // light is dimmed by its own per-pixel rays when it is one of the pixel's
    // strongest (RcDirect.cs.slang), else by the ray the pixel's other lights
    // share, or the probes' visibility in its direction (shadows at probe
    // resolution) until that has history; without them local lights are
    // unshadowed.
#if defined(STANDARD_RC)
    float viewDepth = abs(mul(gPerFrame.viewMat, float4(surface.position, 1.0f)).z);
    StandardRcTaps rcTaps = standardRcTaps(pixel, viewDepth, vertexNormalW);
    StandardLightLobe lobe = standardRcLightLobe(rcTaps);
    uint directWord = rcDirectPack(kRcDirectNone, kRcDirectNone, kRcDirectBitMask);
    float4 direct = float4(1.0f);
    float4 directRest = float4(1.0f, 0.0f, 1.0f, 1.0f);
    if (gRc.directEnabled != 0u)
    {
        directWord = gRcDirectIds.Load(int3(pixel, 0));
        direct = gRcDirect.Load(int4(pixel, 0, 0));
        directRest = gRcDirect.Load(int4(pixel, 1, 0));
    }
#define STANDARD_LIGHT_VISIBILITY(light, id) \
    ((allCast || (light).castsShadow())      \
         ? standardDirectVisibility(directWord, direct, id, standardLobeVisibility(lobe, ls.dir), directRest) : 1.0f)
    // The probes only know the side they are on: from behind, no ray means dark.
#define STANDARD_BACK_VISIBILITY(light, id)                                                     \
    ((allCast || (light).castsShadow())                                                         \
         ? standardDirectVisibility(directWord, direct, id, dot(vertexNormalW, ls.dir) > 0.0f   \
               ? standardLobeVisibility(lobe, ls.dir) : 0.0f, directRest) : 1.0f)
#else
#define STANDARD_BACK_VISIBILITY(light, id) 1.0f
#define STANDARD_LIGHT_VISIBILITY(light, id) 1.0f
#endif
    // Before a light is loaded whole: is the surface inside its reach, and
    // not facing away from all of it (two fields; most lights of a cell or of
    // the full list fail here). `span`: the emitter's half size.
#define STANDARD_LIGHT_REACHES(list, at, span)                                                     \
    ((list)[at].radius > 0.0f &&                                                                   \
     standardLightReaches((list)[at].position, (list)[at].radius + (span), surface.position, brdf.N, vertexNormalW, twoSided))
    // One body for every local light, whichever list it comes from. `id`: its
    // index over points, spots, areas.
#define STANDARD_SHADE_LOCAL_LIGHT(light, id)                                                        \
    if ((light).radius > 0.0f && (light).sample(surface.position, footprint, ls))                  \
    {                                                                                              \
        float terminator = dot(brdf.N, ls.dir) > 0.0f ? STANDARD_TERMINATOR(ls.dir) : 0.0f;          \
        if (terminator > 0.0f)                                                                       \
            accumulateLight(acc, brdf, V, ls, terminator * STANDARD_LIGHT_VISIBILITY(light, id),     \
                            (light).getSpecularScale());                                             \
        if (twoSided)                                                                                \
            acc.diffuse += ls.Li * (translucency * standardBackScatter(brdf.N, V, ls.dir) * \
                                    STANDARD_BACK_VISIBILITY(light, id));                            \
    }

    // Local lights through a camera-centred grid: only the lights whose reach
    // touches this pixel's cell. With the cascades, the lists they built this
    // frame; otherwise LightGridBuildPass, dispatched by cStandardRenderer before
    // this pass. A cell that dropped lights over its capacity, or a pixel outside
    // the grid, takes every light instead, so the sum stays exact either way.
    const int3 gridCell = gridCellPos(surface.position, gPerFrame.lightGridOriginW, kLightGridUnit);
    bool useGrid = standardLightCounts.useLightGrid == kStandardLightGridWorld &&
                   gridCellValid(gridCell, kLightGridDim);
    uint gridFlat = 0u;
    uint gridCount = 0u;
    if (useGrid)
    {
        gridFlat = gridFlattenCellIndex(gridCell, kLightGridDim);
        const uint packed = BINDLESS_LIGHT_GRID_COUNT(gridFlat);
        gridCount = min(lightGridUnpackCount(packed), kLightsPerCellMax);
        useGrid = !lightGridUnpackSaturated(packed);
    }
#if defined(STANDARD_RC)
    const bool cascadeLists = standardLightCounts.useLightGrid == kStandardLightGridCascades;
    RcLightList cascadeList = {};
    if (cascadeLists)
    {
        cascadeList = rcLightList(surface.position, 0u);
        gridCount = cascadeList.count;
        useGrid = !cascadeList.full;
    }
#endif
    if (useGrid)
    {
        for (uint k = 0u; k < gridCount; ++k)
        {
            uint slot, type;
#if defined(STANDARD_RC)
            if (cascadeLists)
                standardLocalLight(cascadeList.at(k), type, slot);
            else
#endif
            {
                const uint id = BINDLESS_LIGHT_GRID_LIST(gridFlat * kLightsPerCellMax + k);
                slot = id & ((1u << kStandardLightSlotBits) - 1u);
                type = id >> kStandardLightSlotBits;
            }
            if (type == kStandardLightTypePoint)
            {
                if (!STANDARD_LIGHT_REACHES(gPointLights, slot, gPointLights[slot].shapeHalfSpan())) continue;
                PointLight light = gPointLights[slot];
                STANDARD_SHADE_LOCAL_LIGHT(light, slot)
            }
            else if (type == kStandardLightTypeSpot)
            {
                if (!STANDARD_LIGHT_REACHES(gSpotLights, slot, 0.0f)) continue;
                SpotLight light = gSpotLights[slot];
                STANDARD_SHADE_LOCAL_LIGHT(light, gPerFrame.pointLightCount + slot)
            }
            else if (type == kStandardLightTypeArea)
            {
                if (!STANDARD_LIGHT_REACHES(gAreaLights, slot, gAreaLights[slot].shapeHalfSpan())) continue;
                RectLight light = gAreaLights[slot];
                STANDARD_SHADE_LOCAL_LIGHT(light, gPerFrame.pointLightCount + gPerFrame.spotLightCount + slot)
            }
        }
    }
    else
    {
        for (uint i = 0u; i < gPerFrame.pointLightCount; ++i)
        {
            if (!STANDARD_LIGHT_REACHES(gPointLights, i, gPointLights[i].shapeHalfSpan())) continue;
            PointLight light = gPointLights[i];
            STANDARD_SHADE_LOCAL_LIGHT(light, i)
        }
        for (uint i = 0u; i < gPerFrame.spotLightCount; ++i)
        {
            if (!STANDARD_LIGHT_REACHES(gSpotLights, i, 0.0f)) continue;
            SpotLight light = gSpotLights[i];
            STANDARD_SHADE_LOCAL_LIGHT(light, gPerFrame.pointLightCount + i)
        }
        for (uint i = 0u; i < gPerFrame.areaLightCount; ++i)
        {
            if (!STANDARD_LIGHT_REACHES(gAreaLights, i, gAreaLights[i].shapeHalfSpan())) continue;
            RectLight light = gAreaLights[i];
            STANDARD_SHADE_LOCAL_LIGHT(light, gPerFrame.pointLightCount + gPerFrame.spotLightCount + i)
        }
    }
#undef STANDARD_SHADE_LOCAL_LIGHT
#undef STANDARD_LIGHT_REACHES
#undef STANDARD_LIGHT_VISIBILITY
#undef STANDARD_BACK_VISIBILITY
    // Directional (sun / moon) lights have their own visibility in the probes.
    for (uint i = 0u; i < gPerFrame.directionalLightCount; ++i)
    {
        DirectionalLight light = gDirectionalLights[i];
        if (light.radius <= 0.0f || !light.sample(surface.position, footprint, ls))
            continue;
        float terminator = STANDARD_TERMINATOR(ls.dir);
        bool casts = allCast || light.castsShadow();
#if defined(STANDARD_RC)
        // Directional lights past the two traced entries share the rest ray
        // (unshadowed without it).
        float sunVisibility = 1.0f;
        if (casts && i < kRcVisSuns)
            sunVisibility = gRc.directEnabled != 0u ? direct[kRcDirectLights + i] : lobe.sun[i];
        else if (casts)
            sunVisibility = lerp(1.0f, directRest.x, directRest.y);
        accumulateLight(acc, brdf, V, ls, terminator * sunVisibility, light.getSpecularScale());
        if (twoSided && (!casts || gRc.directEnabled != 0u))
            acc.diffuse += ls.Li * (translucency * standardBackScatter(brdf.N, V, ls.dir) * sunVisibility);
#else
        // No tracer here: a shadow-casting sun would light every interior it
        // faces. Directional lights are ray-traced only (LightParameters.h),
        // so only non-shadowing fill directionals shade this variant.
        if (!casts) accumulateLight(acc, brdf, V, ls, terminator, light.getSpecularScale());
#endif
    }

#if defined(STANDARD_RC)
    // Screen-space AO supplies contact occlusion below the cascade cell size.
    float3 cascadeSpecular;
    float3 indirect = standardRcIndirect(rcTaps, cascadeSpecular) * surfaceAo;
    // Indirect specular from the cascades along the reflection vector. Cubemap
    // materials already fold their reflection into the G-buffer colour.
    float3 indirectSpecular = float3(0);
    if (brdf.hasSpecular && (material.materialConfig & kMaterialFlagEnableCubeMap) == 0u)
    {
        float noV = saturate(dot(brdf.N, V));
        float2 sb = rcEnvBrdfScaleBias(noV, brdf.rough);
        float3 env = saturate(brdf.F0 * sb.x + sb.y);
        // Specular occlusion from AO (Lagarde & de Rousiers 2014).
        float specularAo = saturate(pow(noV + surfaceAo, exp2(-16.0f * sqrt(brdf.rough) - 1.0f)) - 1.0f + surfaceAo);
        // Radiance along R, evaluated with the indirect diffuse (RcFilter.cs).
        indirectSpecular = cascadeSpecular * env * specularAo;
    }
    // Debug views: 12 sun visibility, 7 least local visibility, 8 indirect,
    // 9 direct specular, 10 indirect specular, 11 probe confidence, 13 traced
    // visibility (two local lights, first sun), 14 the rest ray (r) and its
    // trust (g), any other direct diffuse.
    if (gRc.shadowDebug == 7u)
    {
        float least = 1.0f;
        for (uint k = 0; k < kRcVisBins; ++k) least = min(least, lobe.bins[k]);
        return float4(float3(least), 1.0f);
    }
    if (gRc.shadowDebug == 8u) return float4(indirect, 1.0f);
    if (gRc.shadowDebug == 9u) return float4(acc.specular, 1.0f);
    if (gRc.shadowDebug == 10u) return float4(indirectSpecular, 1.0f);
    if (gRc.shadowDebug == 11u) return float4(rcConfidenceView(surface.position, brdf.N), 1.0f);
    if (gRc.shadowDebug == 12u) return float4(float3(lobe.sun[0]), 1.0f);
    if (gRc.shadowDebug == 13u) return float4(direct.rgb, 1.0f);
    if (gRc.shadowDebug == 14u) return float4(directRest.xy, 0.0f, 1.0f);
    if (gRc.shadowDebug != 0u) return float4(acc.diffuse, 1.0f);

    acc.diffuse += indirect;
    acc.specular += indirectSpecular;
#endif // STANDARD_RC

    acc.specular *= max(standardLightCounts.specularIntensity, 0.0f);

    // Same combine as the ray-traced composite: albedo once over the
    // demodulated diffuse, specular on top, then emission.
    float3 result = max(surface.color, 0.0f) * max(acc.diffuse, 0.0f)
                  + acc.specular;

    // Emission as the ray-traced composite adds it: illumination texel times the
    // object's glow, linear, in scene radiance units (an unlit colour c is
    // c / kSceneRadianceUnit, Constants.h) like every other unlit colour.
    if (!isTerrain && material.tex[5] != kInvalidTextureIndex)
    {
        UniformObject object = BINDLESS_SCENE_OBJECTS(packed.x);
        if (isfinite(object.illuminationAmount) && object.illuminationAmount > 0.0f)
            result += max(sampleBindless2DGrad(material.tex[5], uv, uvDx, uvDy).rgb, 0.0f) *
                      object.illuminationAmount * material.illuminationMul * object.illumColor.rgb *
                      object.illumColor.a / kSceneRadianceUnit;
    }

    // Scene radiance, the same quantity the ray-traced composite writes.
    return float4(result, 1.0f);
}
