#include "../HostDefinitions.h"
#include "../BindlessAccess.h"
#include "../Constants.h"
import SceneTypes;
import PerFrame.resource;
import bindless;
import MaterialRaster;    // loadDiffuseMaterial: specular gloss for the cascade choice
import MaterialProjected; // materialIsProjected
import Brdf;              // glossToGGXAlpha
import RC.RcCommon;
import RC.RcSample; // rcIndirectAndSpecular, for the indirect denoise below

// Shadow denoiser for the 1-2 ray per pixel visibility (RcShadowCommon.h),
// SVGF-style: temporal accumulation with a per-pixel history length, then
// two edge-aware a-trous passes whose strength falls as the history grows.
//
// History and filtered images are four-layer arrays:
//   layer 0: rgb visibility, a = view depth (0: no shadowed light here)
//   layer 1: world normal, a = history length in frames
//   layer 2: rgb specular visibility (separate ratio, RcShadowCommon.h),
//            a = directional (sun) visibility
//   layer 3: x = luminance variance (SVGF), y = temporal second moment of the
//            raw luminance (history only; the a-trous passes carry x),
//            z = sun visibility variance, w = its temporal second moment

[vk::binding(60, 2)] Texture2D<float2> gRcMotion;
[vk::binding(61, 2)] Texture2DArray<float4> gRcRaw; // 0: diffuse ratio, 1: specular ratio (a: sun)
[vk::binding(62, 2)] Texture2DArray<float4> gRcPrevious;
[vk::binding(63, 2)] RWTexture2DArray<float4> gRcFiltered;
[vk::binding(64, 2)] Texture2DArray<float4> gRcSpatialIn;
[vk::binding(65, 2)] RWTexture2DArray<float4> gRcSpatialOut;

struct RcSpatialPush { uint step; };
[vk::push_constant] RcSpatialPush gPushConstants HPL_PUSH_CONSTANT_REGISTER;

float rcViewDepth(float3 p) { return abs(mul(gPerFrame.viewMat, float4(p, 1)).z); }

// Raw luminance of the group plus a 2-pixel apron; negative: no shadowed light.
static const int kRcApron = 2;
static const int kRcTile = int(kRcGroupSize) + 2 * kRcApron;
groupshared float rcRawTile[kRcTile * kRcTile];
groupshared float rcRawSpecTile[kRcTile * kRcTile];
groupshared float rcRawSunTile[kRcTile * kRcTile];

// History clamped in luminance to mean +- k sigma, keeping its colour.
float3 rcClampHistory(float3 history, float mean, float sigma, float k)
{
    float lum = rcShadowLuminance(history.r, history.g, history.b);
    float bounded = clamp(lum, mean - k * sigma - 0.02f, mean + k * sigma + 0.02f);
    return lum > 1e-4f ? history * (bounded / lum) : float3(bounded);
}

// channel: 0 diffuse, 1 specular, 2 sun.
void rcTileMoments(int2 local, uint channel, out float mean, out float sigma)
{
    float sum = 0, m2 = 0, n = 0;
    for (int y = -2; y <= 2; ++y)
    for (int x = -2; x <= 2; ++x)
    {
        uint t = uint((local.y + y) * kRcTile + local.x + x);
        float v = channel == 2u ? rcRawSunTile[t] : (channel == 1u ? rcRawSpecTile[t] : rcRawTile[t]);
        if (v < 0) continue;
        sum += v; m2 += v * v; n += 1;
    }
    mean = sum / max(n, 1.0f);
    sigma = sqrt(max(m2 / max(n, 1.0f) - mean * mean, 0.0f));
}

[shader("compute")]
[numthreads(kRcGroupSize,kRcGroupSize,1)]
void rcTemporal(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
    uint2 size = uint2(gRc.screenWidth, gRc.screenHeight);
    int2 origin = int2(gid.xy * kRcGroupSize) - kRcApron;
    for (uint t = gi; t < uint(kRcTile * kRcTile); t += kRcGroupSize * kRcGroupSize)
    {
        int2 q = clamp(origin + int2(int(t) % kRcTile, int(t) / kRcTile), int2(0), int2(size) - 1);
        float4 v = gRcRaw.Load(int4(q, 0, 0));
        float4 sp = gRcRaw.Load(int4(q, 1, 0));
        // Only this frame's checkerboard holds fresh samples.
        bool fresh = v.a > 0 && rcCheckerTraced(uint(q.x), uint(q.y), gRc.tick);
        rcRawTile[t] = fresh ? rcShadowLuminance(v.r, v.g, v.b) : -1.0f;
        rcRawSpecTile[t] = fresh ? rcShadowLuminance(sp.r, sp.g, sp.b) : -1.0f;
        rcRawSunTile[t] = fresh ? sp.a : -1.0f;
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(id.xy >= size)) return;
    float4 raw = gRcRaw.Load(int4(id.xy, 0, 0));
    float4 rawSpecSun = gRcRaw.Load(int4(id.xy, 1, 0));
    float3 rawSpec = rawSpecSun.rgb;
    float rawSun = rawSpecSun.a;
    RcSurface s = rcLoadSurface(id.xy, gPerFrame.invViewRotationMat);
    // Not traced this frame (checkerboard): rebuild the sample from the four
    // traced cross neighbours on the same surface, and count it half.
    bool traced = rcCheckerTraced(id.x, id.y, gRc.tick);
    if (!traced && s.valid)
    {
        float3 sum = float3(0), sumSpec = float3(0);
        float total = 0, present = 0, sumSun = 0;
        float tolerance = 0.005f + rcViewDepth(s.position) * 0.002f;
        const int2 cross[4] = { int2(1,0), int2(-1,0), int2(0,1), int2(0,-1) };
        for (uint k = 0; k < 4; ++k)
        {
            int2 q = int2(id.xy) + cross[k];
            if (any(q < 0) || any(q >= int2(size))) continue;
            float4 v = gRcRaw.Load(int4(q, 0, 0));
            if (v.a <= 0) continue;
            RcSurface o = rcLoadSurface(uint2(q), gPerFrame.invViewRotationMat);
            if (!o.valid) continue;
            float w = rcEdgeWeight(dot(o.position - s.position, s.normal), tolerance)
                    * rcEdgeWeight(1 - dot(o.normal, s.normal), 0.15f) + 1e-4f;
            sum += w * v.rgb;
            float4 sp = gRcRaw.Load(int4(q, 1, 0));
            sumSpec += w * sp.rgb;
            sumSun += w * sp.a;
            total += w;
            present = 1;
        }
        raw = float4(total > 0 ? sum / total : raw.rgb, present);
        rawSpec = total > 0 ? sumSpec / total : rawSpec;
        rawSun = total > 0 ? sumSun / total : rawSun;
    }
    if (!s.valid || raw.a == 0)
    {
        gRcFiltered[uint3(id.xy, 0)] = float4(raw.rgb, 0);
        gRcFiltered[uint3(id.xy, 1)] = float4(s.normal, 0);
        gRcFiltered[uint3(id.xy, 2)] = float4(rawSpec, rawSun);
        gRcFiltered[uint3(id.xy, 3)] = float4(1, 0, 1, 0);
        return;
    }
    float depth = rcViewDepth(s.position);

    // 5x5 luminance moments of the raw signal bound the history. A 3x3 of
    // 1-3 binary samples is often uniform (sigma 0) and would reset history
    // to this frame's noise every frame.
    int2 local = int2(id.xy) - origin;
    float mean, sigma, meanSpec, sigmaSpec, meanSun, sigmaSun;
    rcTileMoments(local, 0u, mean, sigma);
    rcTileMoments(local, 1u, meanSpec, sigmaSpec);
    rcTileMoments(local, 2u, meanSun, sigmaSun);

    // Bilinear reprojection; each tap must be the same surface.
    float3 history = float3(0), historySpec = float3(0);
    float length = 0, weight = 0, moment2 = 0, historySun = 0, moment2Sun = 0;
    if (gRc.historyWeight > 0)
    {
        float2 uv = (float2(id.xy) + 0.5f) / float2(size) - gRcMotion.Load(int3(id.xy, 0))
                  + float2(gPerFrame.jitterX - gPerFrame.prevJitterX, gPerFrame.jitterY - gPerFrame.prevJitterY);
        float2 at = uv * float2(size) - 0.5f;
        int2 base = int2(floor(at));
        float2 f = at - float2(base);
        float expected = abs(mul(gPerFrame.prevViewMat, float4(s.position, 1)).z);
        for (uint i = 0; i < 4; ++i)
        {
            int2 c = int2(i & 1u, i >> 1u);
            int2 q = base + c;
            if (any(q < 0) || any(q >= int2(size))) continue;
            float2 b = lerp(1 - f, f, float2(c));
            float4 old = gRcPrevious.Load(int4(q, 0, 0));
            if (old.a <= 0) continue;
            float4 meta = gRcPrevious.Load(int4(q, 1, 0));
            float w = b.x * b.y * rcHistoryConfidence(old.a - expected, expected, dot(meta.xyz, s.normal), 0.0f);
            if (!(w > 0)) continue;
            history += w * old.rgb;
            float4 oldSpec = gRcPrevious.Load(int4(q, 2, 0));
            float4 oldMoments = gRcPrevious.Load(int4(q, 3, 0));
            historySpec += w * oldSpec.rgb;
            historySun += w * oldSpec.a;
            moment2 += w * oldMoments.y;
            moment2Sun += w * oldMoments.w;
            length += w * meta.a;
            weight += w;
        }
    }
    float3 result = raw.rgb, resultSpec = rawSpec;
    float len = 1;
    float rawLum = rcShadowLuminance(raw.r, raw.g, raw.b);
    float m2 = rawLum * rawLum;
    float resultSun = rawSun, m2Sun = rawSun * rawSun;
    if (weight > 0.05f)
    {
        float previousLength = length / weight;
        // Tight right after a disocclusion, wide once converged so a still
        // image keeps averaging.
        float k = rcClampWidth(previousLength);
        len = min(previousLength + (traced ? 1.0f : 0.5f), kRcHistoryMax);
        float a = rcHistoryBlend(len) * (traced ? 1.0f : 0.5f);
        result = lerp(rcClampHistory(history / weight, mean, sigma, k), raw.rgb, a);
        resultSpec = lerp(rcClampHistory(historySpec / weight, meanSpec, sigmaSpec, k), rawSpec, a);
        m2 = lerp(moment2 / weight, rawLum * rawLum, a);
        float sunHistory = clamp(historySun / weight, meanSun - k * sigmaSun - 0.02f,
                                 meanSun + k * sigmaSun + 0.02f);
        resultSun = lerp(sunHistory, rawSun, a);
        m2Sun = lerp(moment2Sun / weight, rawSun * rawSun, a);
    }
    // SVGF: the temporal moments give the per-pixel noise once a few frames
    // are held; before that, the 5x5 spatial spread stands in.
    float resultLum = rcShadowLuminance(result.r, result.g, result.b);
    float variance = len < 4.0f ? sigma * sigma : max(m2 - resultLum * resultLum, 0.0f);
    float varianceSun = len < 4.0f ? sigmaSun * sigmaSun : max(m2Sun - resultSun * resultSun, 0.0f);
    gRcFiltered[uint3(id.xy, 0)] = float4(result, min(depth, 65504.0f));
    gRcFiltered[uint3(id.xy, 1)] = float4(s.normal, len);
    gRcFiltered[uint3(id.xy, 2)] = float4(resultSpec, resultSun);
    gRcFiltered[uint3(id.xy, 3)] = float4(variance, m2, varianceSun, m2Sun);
}

// View-space position of a pixel at view depth `depth` (the history's layer
// 0 alpha): pure ALU, so the a-trous taps need no G-buffer loads.
float3 rcViewPosition(int2 pixel, float depth, float2 size)
{
    float2 uv = (float2(pixel) + 0.5f) / size;
    float4 far = mul(gPerFrame.invProjMat, float4(uv.x * 2 - 1, 1 - uv.y * 2, 1, 1));
    float3 ray = far.xyz / far.w;
    return ray * (depth / max(abs(ray.z), 1e-6f));
}

[shader("compute")]
[numthreads(kRcGroupSize,kRcGroupSize,1)]
void rcSpatial(uint3 id : SV_DispatchThreadID)
{
    uint2 size = uint2(gRc.screenWidth, gRc.screenHeight);
    if (any(id.xy >= size)) return;
    float4 center = gRcSpatialIn.Load(int4(id.xy, 0, 0));
    float4 meta = gRcSpatialIn.Load(int4(id.xy, 1, 0));
    float4 centerSpecSun = gRcSpatialIn.Load(int4(id.xy, 2, 0));
    float3 centerSpec = centerSpecSun.rgb;
    float centerSun = centerSpecSun.a;
    float4 moments = gRcSpatialIn.Load(int4(id.xy, 3, 0));
    float variance = moments.x;
    gRcSpatialOut[uint3(id.xy, 1)] = meta;
    if (center.a <= 0)
    {
        gRcSpatialOut[uint3(id.xy, 0)] = center;
        gRcSpatialOut[uint3(id.xy, 2)] = centerSpecSun;
        gRcSpatialOut[uint3(id.xy, 3)] = moments;
        return;
    }
    float centerLum = rcShadowLuminance(center.r, center.g, center.b);
    float lumScale = 1.0f / (kRcLumSigma * sqrt(max(variance, 0.0f)) + 1e-3f);
    float sunScale = 1.0f / (kRcLumSigma * sqrt(max(moments.z, 0.0f)) + 1e-3f);
    // Depth and normal come from the history itself (layer 0 a, layer 1 xyz).
    float2 fsize = float2(size);
    float3 p = rcViewPosition(int2(id.xy), center.a, fsize);
    float3 n = mul((float3x3)gPerFrame.viewMat, meta.xyz);
    int step = int(max(gPushConstants.step, 1u));
    float tolerance = 0.005f + center.a * 0.002f;
    float3 sum = float3(0), sumSpec = float3(0);
    float total = 0, sumVariance = 0, sumSun = 0, sumVarianceSun = 0;
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
    {
        int2 q = int2(id.xy) + int2(x, y) * step;
        if (any(q < 0) || any(q >= int2(size))) continue;
        float4 v = gRcSpatialIn.Load(int4(q, 0, 0));
        if (v.a <= 0) continue;
        float4 specSun = gRcSpatialIn.Load(int4(q, 2, 0));
        float w = rcAtrousTap3(x) * rcAtrousTap3(y);
        if (x != 0 || y != 0)
        {
            float3 o = gRcSpatialIn.Load(int4(q, 1, 0)).xyz;
            // The sun has its own stop: with no local shadowed light the
            // diffuse ratio is flat 1 and would blur sun shadow edges away.
            w *= rcEdgeWeight(dot(rcViewPosition(q, v.a, fsize) - p, n), tolerance)
               * rcEdgeWeight(1 - dot(o, meta.xyz), 0.15f)
               * exp(-abs(rcShadowLuminance(v.r, v.g, v.b) - centerLum) * lumScale
                     - abs(specSun.a - centerSun) * sunScale);
        }
        if (!(w > 0)) continue;
        float4 m = gRcSpatialIn.Load(int4(q, 3, 0));
        sum += w * v.rgb;
        sumSpec += w * specSun.rgb;
        sumSun += w * specSun.a;
        sumVariance += w * w * m.x;
        sumVarianceSun += w * w * m.z;
        total += w;
    }
    // Always filter (SVGF): the luminance stop keeps real edges, so converged
    // pixels need no fade-out. Variance follows with the weights squared.
    float3 filtered = total > 0 ? sum / total : center.rgb;
    float3 filteredSpec = total > 0 ? sumSpec / total : centerSpec;
    float filteredVariance = total > 0 ? sumVariance / (total * total) : variance;
    float filteredSun = total > 0 ? sumSun / total : centerSun;
    float filteredVarianceSun = total > 0 ? sumVarianceSun / (total * total) : moments.z;
    gRcSpatialOut[uint3(id.xy, 0)] = float4(filtered, center.a);
    gRcSpatialOut[uint3(id.xy, 2)] = float4(filteredSpec, filteredSun);
    gRcSpatialOut[uint3(id.xy, 3)] = float4(filteredVariance, moments.y, filteredVarianceSun, moments.w);
}

// ---------------------------------------------------------------------------
// Indirect denoise. The probe cache is interpolated in world space;
// probe-to-probe noise shows as blotches the size of a probe. Evaluate it at
// half resolution (one G-buffer sample per 2x2 block), accumulate it
// temporally, then smooth it with depth- and normal-aware a-trous passes (no
// luminance stop: the blotches ARE luminance differences, and indirect light
// has no sharp edges of its own). The resolve upsamples it bilaterally.
//
// Three-layer half-resolution images:
//   layer 0 rgb diffuse irradiance, a = view depth (0: no surface)
//   layer 1 world normal (geometric), a = history length in frames
//   layer 2 rgb specular radiance along the reflection vector (rcSpecular)
[vk::binding(69, 2)] Texture2DArray<float4> gRcIndirectPrev;
[vk::binding(70, 2)] RWTexture2DArray<float4> gRcIndirectHistory;
[vk::binding(71, 2)] Texture2DArray<float4> gRcIndirectIn;
[vk::binding(72, 2)] RWTexture2DArray<float4> gRcIndirectOut;
// Packed surface (object, material, uv) and the shading normal (view space,
// w = uv footprint) the resolve lights with: the reflection vector and the
// gloss that picks the specular cascade.
[vk::binding(59, 2)] Texture2D<uint4> gRcSurface;
[vk::binding(74, 2)] Texture2D<float4> gRcShadingNormal;

uint2 rcHalfSize(uint2 full) { return (full + 1u) / 2u; }

// Follow a real change (a lamp switched): keep the history within a factor of
// this frame's value, in luminance, keeping its colour.
float3 rcIndirectFollow(float3 history, float3 raw)
{
    float lumH = rcShadowLuminance(history.r, history.g, history.b);
    float lumR = rcShadowLuminance(raw.r, raw.g, raw.b);
    float bounded = clamp(lumH, lumR / kRcIndirectFollow - 0.002f, lumR * kRcIndirectFollow + 0.002f);
    return lumH > 1e-5f ? history * (bounded / lumH) : float3(bounded);
}

// GGX alpha of the surface's specular map, only to choose the cascade
// (rcSpecularCascade). Surfaces without a gloss map (or projected, or given
// one by a decal) count as rough.
float rcSurfaceAlpha(uint2 pixel, float footprint)
{
    uint4 packed = gRcSurface.Load(int3(pixel, 0));
    DiffuseMaterial m = loadDiffuseMaterial(packed.y);
    if (m.tex[3] == kInvalidTextureIndex || (m.materialConfig & kMaterialFlagEnableSpecular) == 0u ||
        materialIsProjected(m))
        return 1.0f;
    float d = isfinite(footprint) ? max(footprint, 0.0f) : 0.0f;
    float gloss = sampleBindless2DGrad(m.tex[3], asfloat(packed.zw), float2(d, 0), float2(0, d)).y;
    return clamp(glossToGGXAlpha(gloss), kMinRough, 1.0f);
}

[shader("compute")]
[numthreads(kRcGroupSize,kRcGroupSize,1)]
void rcIndirectTemporal(uint3 id : SV_DispatchThreadID)
{
    uint2 full = uint2(gRc.screenWidth, gRc.screenHeight);
    uint2 size = rcHalfSize(full);
    if (any(id.xy >= size)) return;
    // The block's first pixel with a surface represents it.
    uint2 pixel = min(id.xy * 2u, full - 1u);
    RcSurface s = rcLoadSurface(pixel, gPerFrame.invViewRotationMat);
    for (uint k = 1u; k < 4u && !s.valid; ++k)
    {
        pixel = min(id.xy * 2u + uint2(k & 1u, k >> 1u), full - 1u);
        s = rcLoadSurface(pixel, gPerFrame.invViewRotationMat);
    }
    if (!s.valid)
    {
        gRcIndirectHistory[uint3(id.xy, 0)] = float4(0);
        gRcIndirectHistory[uint3(id.xy, 1)] = float4(0, 1, 0, 0);
        gRcIndirectHistory[uint3(id.xy, 2)] = float4(0);
        return;
    }
    float4 shading = gRcShadingNormal.Load(int3(pixel, 0));
    float3 N = rcSafeNormalize(mul((float3x3)gPerFrame.invViewRotationMat, shading.xyz), s.normal);
    float3 V = rcSafeNormalize(gPerFrame.posW - s.position, N);
    float3 raw, rawSpec;
    rcIndirectAndSpecular(s.position, s.normal, reflect(-V, N), rcSurfaceAlpha(pixel, shading.w), raw, rawSpec);
    raw = select(isfinite(raw), max(raw, 0.0f), float3(0));
    rawSpec = select(isfinite(rawSpec), max(rawSpec, 0.0f), float3(0));
    float depth = rcViewDepth(s.position);

    float3 history = float3(0), historySpec = float3(0);
    float length = 0, weight = 0;
    if (gRc.historyWeight > 0)
    {
        float2 uv = (float2(pixel) + 0.5f) / float2(full) - gRcMotion.Load(int3(pixel, 0))
                  + float2(gPerFrame.jitterX - gPerFrame.prevJitterX, gPerFrame.jitterY - gPerFrame.prevJitterY);
        float2 at = uv * float2(size) - 0.5f;
        int2 base = int2(floor(at));
        float2 f = at - float2(base);
        float expected = abs(mul(gPerFrame.prevViewMat, float4(s.position, 1)).z);
        for (uint i = 0; i < 4; ++i)
        {
            int2 c = int2(i & 1u, i >> 1u);
            int2 q = base + c;
            if (any(q < 0) || any(q >= int2(size))) continue;
            float2 b = lerp(1 - f, f, float2(c));
            float4 old = gRcIndirectPrev.Load(int4(q, 0, 0));
            if (old.a <= 0) continue;
            float4 meta = gRcIndirectPrev.Load(int4(q, 1, 0));
            float w = b.x * b.y * rcHistoryConfidence(old.a - expected, expected, dot(meta.xyz, s.normal), 0.0f);
            if (!(w > 0)) continue;
            history += w * old.rgb;
            historySpec += w * gRcIndirectPrev.Load(int4(q, 2, 0)).rgb;
            length += w * meta.a;
            weight += w;
        }
    }

    float3 result = raw, resultSpec = rawSpec;
    float len = 1;
    if (weight > 0.05f)
    {
        len = min(length / weight + 1.0f, kRcIndirectHistoryMax);
        result = lerp(rcIndirectFollow(history / weight, raw), raw, 1.0f / len);
        resultSpec = lerp(rcIndirectFollow(historySpec / weight, rawSpec), rawSpec, 1.0f / len);
    }
    gRcIndirectHistory[uint3(id.xy, 0)] = float4(result, min(depth, 65504.0f));
    gRcIndirectHistory[uint3(id.xy, 1)] = float4(s.normal, len);
    gRcIndirectHistory[uint3(id.xy, 2)] = float4(min(resultSpec, 65504.0f), 0);
}

[shader("compute")]
[numthreads(kRcGroupSize,kRcGroupSize,1)]
void rcIndirectSpatial(uint3 id : SV_DispatchThreadID)
{
    uint2 size = rcHalfSize(uint2(gRc.screenWidth, gRc.screenHeight));
    if (any(id.xy >= size)) return;
    float4 center = gRcIndirectIn.Load(int4(id.xy, 0, 0));
    float4 meta = gRcIndirectIn.Load(int4(id.xy, 1, 0));
    gRcIndirectOut[uint3(id.xy, 1)] = meta;
    if (center.a <= 0)
    {
        gRcIndirectOut[uint3(id.xy, 0)] = center;
        gRcIndirectOut[uint3(id.xy, 2)] = float4(0);
        return;
    }
    float2 fsize = float2(size);
    float3 p = rcViewPosition(int2(id.xy), center.a, fsize);
    float3 n = mul((float3x3)gPerFrame.viewMat, meta.xyz);
    int step = int(max(gPushConstants.step, 1u));
    // Half-resolution taps sit twice as far apart in view space.
    float tolerance = 0.01f + center.a * 0.004f;
    float3 sum = float3(0), sumSpec = float3(0);
    float total = 0;
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
    {
        int2 q = int2(id.xy) + int2(x, y) * step;
        if (any(q < 0) || any(q >= int2(size))) continue;
        float4 v = gRcIndirectIn.Load(int4(q, 0, 0));
        if (v.a <= 0) continue;
        float w = rcAtrousTap3(x) * rcAtrousTap3(y);
        if (x != 0 || y != 0)
        {
            float3 o = gRcIndirectIn.Load(int4(q, 1, 0)).xyz;
            w *= rcEdgeWeight(dot(rcViewPosition(q, v.a, fsize) - p, n), tolerance)
               * rcEdgeWeight(1 - dot(o, meta.xyz), 0.25f);
        }
        if (!(w > 0)) continue;
        sum += w * v.rgb;
        sumSpec += w * gRcIndirectIn.Load(int4(q, 2, 0)).rgb;
        total += w;
    }
    gRcIndirectOut[uint3(id.xy, 0)] = float4(total > 0 ? sum / total : center.rgb, center.a);
    gRcIndirectOut[uint3(id.xy, 2)] = float4(total > 0 ? sumSpec / total : gRcIndirectIn.Load(int4(id.xy, 2, 0)).rgb, 0);
}
