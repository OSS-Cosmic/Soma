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

[vk::binding(60, 2)] Texture2D<float2> gRcMotion;

struct RcSpatialPush { uint step; uint last; }; // last: the pass the resolve reads
[vk::push_constant] RcSpatialPush gPushConstants HPL_PUSH_CONSTANT_REGISTER;

float rcViewDepth(float3 p) { return abs(mul(gPerFrame.viewMat, float4(p, 1)).z); }

// View-space position of a pixel at view depth `depth` (the history's layer
// 0 alpha): pure ALU, so the a-trous taps need no G-buffer loads.
float3 rcViewPosition(int2 pixel, float depth, float2 size)
{
    float2 uv = (float2(pixel) + 0.5f) / size;
    float4 far = mul(gPerFrame.invProjMat, float4(uv.x * 2 - 1, 1 - uv.y * 2, 1, 1));
    float3 ray = far.xyz / far.w;
    return ray * (depth / max(abs(ray.z), 1e-6f));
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
// rcIndirectTemporal: last frame's image. rcIndirectSpatial: this frame's before
// smoothing, whose layer 1 every pass reads.
[vk::binding(69, 2)] Texture2DArray<float4> gRcIndirectPrev;
[vk::binding(70, 2)] RWTexture2DArray<float4> gRcIndirectHistory;
[vk::binding(71, 2)] Texture2DArray<float4> gRcIndirectIn;
[vk::binding(72, 2)] RWTexture2DArray<float4> gRcIndirectOut;
// Half resolution, beside the indirect image: light visibility around the
// block's surface (RcSample.slang rcLightLobe).
[vk::binding(76, 2)] RWTexture2D<uint4> gRcLightLobeOut;
// The lobe the a-trous passes read (rcIndirectSpatial).
[vk::binding(61, 2)] Texture2D<uint4> gRcLightLobeIn;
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
        gRcLightLobeOut[id.xy] = uint4(0xffffffffu);
        return;
    }
    gRcLightLobeOut[id.xy] = rcLightLobe(s.position, s.normal);
    float4 shading = gRcShadingNormal.Load(int3(pixel, 0));
    float3 N = rcSafeNormalize(mul((float3x3)gPerFrame.invViewRotationMat, shading.xyz), s.normal);
    float3 V = rcSafeNormalize(gPerFrame.posW - s.position, N);
    float3 raw, rawSpec;
    float confidence;
    rcIndirectAndSpecular(s.position, s.normal, reflect(-V, N), rcSurfaceAlpha(pixel, shading.w), raw, rawSpec, confidence);
    confidence = saturate(confidence);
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
    // Probes that are not filled yet say little or nothing: keep what the
    // pixel had. Without history it counts as much as they know, and the
    // spatial passes fill it from its neighbours.
    float len = confidence;
    if (weight > 0.05f)
    {
        len = min(length / weight + confidence, kRcIndirectHistoryMax);
        float blend = confidence / max(len, 1e-3f);
        float3 held = history / weight, heldSpec = historySpec / weight;
        result = lerp(lerp(held, rcIndirectFollow(held, raw), confidence), raw, blend);
        resultSpec = lerp(lerp(heldSpec, rcIndirectFollow(heldSpec, rawSpec), confidence), rawSpec, blend);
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
    float4 meta = gRcIndirectPrev.Load(int4(id.xy, 1, 0));
    if (gPushConstants.last != 0u) gRcIndirectOut[uint3(id.xy, 1)] = meta;
    // The light lobe rides the same taps and edge stops, in the first passes;
    // the later ones leave its images alone.
    int step = int(max(gPushConstants.step, 1u));
    bool smoothLobe = uint(step) <= kRcLobeFilterStep;
    if (center.a <= 0)
    {
        if (smoothLobe) gRcLightLobeOut[id.xy] = gRcLightLobeIn.Load(int3(id.xy, 0));
        gRcIndirectOut[uint3(id.xy, 0)] = center;
        gRcIndirectOut[uint3(id.xy, 2)] = float4(0);
        return;
    }
    float2 fsize = float2(size);
    float3 p = rcViewPosition(int2(id.xy), center.a, fsize);
    float3 n = mul((float3x3)gPerFrame.viewMat, meta.xyz);
    // Half-resolution taps sit twice as far apart in view space.
    float tolerance = 0.01f + center.a * 0.004f;
    float3 sum = float3(0), sumSpec = float3(0);
    float total = 0, lobeTotal = 0;
    float lobe[kRcVisBins + kRcVisSuns];
    for (uint i = 0; i < kRcVisBins + kRcVisSuns; ++i) lobe[i] = 0.0f;
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
    {
        int2 q = int2(id.xy) + int2(x, y) * step;
        if (any(q < 0) || any(q >= int2(size))) continue;
        float4 v = gRcIndirectIn.Load(int4(q, 0, 0));
        if (v.a <= 0) continue;
        float w = rcAtrousTap3(x) * rcAtrousTap3(y);
        // History under a frame: the probes had little to say there.
        float trust = meta.a;
        if (x != 0 || y != 0)
        {
            float4 o = gRcIndirectPrev.Load(int4(q, 1, 0));
            trust = o.a;
            w *= rcEdgeWeight(dot(rcViewPosition(q, v.a, fsize) - p, n), tolerance)
               * rcEdgeWeight(1 - dot(o.xyz, meta.xyz), 0.25f);
        }
        if (!(w > 0)) continue;
        float known = w * saturate(trust);
        sum += known * v.rgb;
        sumSpec += known * gRcIndirectIn.Load(int4(q, 2, 0)).rgb;
        total += known;
        lobeTotal += w;
        if (smoothLobe)
        {
            uint4 packed = gRcLightLobeIn.Load(int3(q, 0));
            for (uint k = 0; k < kRcVisBins; ++k) lobe[k] += w * rcLobeBin(packed[k >> 2u], k & 3u);
            for (uint d = 0; d < kRcVisSuns; ++d) lobe[kRcVisBins + d] += w * rcLobeSun(packed[d]);
        }
    }
    if (smoothLobe)
    {
        // The centre tap always counts: lobeTotal > 0.
        uint4 lobeOut = uint4(0);
        for (uint k = 0; k < kRcVisBins; ++k)
            lobeOut[k >> 2u] |= rcLobeEncode(lobe[k] / lobeTotal, 63u) << (6u * (k & 3u));
        for (uint d = 0; d < kRcVisSuns; ++d)
            lobeOut[d] |= rcLobeEncode(lobe[kRcVisBins + d] / lobeTotal, 255u) << 24u;
        gRcLightLobeOut[id.xy] = lobeOut;
    }
    gRcIndirectOut[uint3(id.xy, 0)] = float4(total > 0 ? sum / total : center.rgb, center.a);
    gRcIndirectOut[uint3(id.xy, 2)] = float4(total > 0 ? sumSpec / total : gRcIndirectIn.Load(int4(id.xy, 2, 0)).rgb, 0);
}
