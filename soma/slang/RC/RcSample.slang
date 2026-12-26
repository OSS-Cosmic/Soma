#include "RcCache.h"
#include "RcLightList.h"

// One LOD's interpolation, normalized, falling back towards the coarser
// levels while its confidence (a) is thin: fresh or stale probes must not
// read black. Returns rgb and the confidence actually found (a).
float4 rcLevel(float3 pos, float3 normal, uint lod)
{
    float3 sum = float3(0);
    float weight = 0;
    float need = 1;
    for (uint k = 0; k < 3u && need > 0.0f; ++k)
    {
        float4 l = rcInterpolate(pos,normal,min(lod+k,kRcMaxLod));
        if (l.a > 1e-4f)
        {
            float trust = saturate(l.a / kRcMinConfidence) * need;
            sum += trust * (l.rgb / l.a);
            weight += trust;
            need -= trust;
        }
        if (lod + k >= kRcMaxLod) break;
    }
    return weight > 0 ? float4(sum / weight, weight) : float4(0);
}

// Merged and per-interval directional radiance, read-only (RcWork.h writes it).
[vk::binding(43,2)] StructuredBuffer<uint4> gRcDirections;

uint rcSampleDirOffset(uint slot,uint c)
{
    return rcDirectionStart(c,gRc.baseSlots)+(slot-rcSlotStart(c,gRc.baseSlots))*rcSide(c)*rcSide(c);
}

// Cascade c around pos along dir: trilinear over its probes (`k`, from
// rcCorners for the same lod and c), bilinear over its octahedral direction
// cells, weighted by sample quality. `merged` returns the merged radiance
// (rgb, a = 1); otherwise the raw interval (rgb radiance inside it, a =
// transmittance). `weight` is 0 when nothing was cached.
float4 rcSampleCascadeAt(RcCorners k, uint c, float3 dir, bool merged, out float weight)
{
    uint side = rcSide(c);
    float2 g = clamp(rcOct(dir) * float(side) - 0.5f, 0.0f, float(side - 1u));
    uint2 d0 = min(uint2(g), side - 2u);
    float2 df = g - float2(d0);
    float4 sum = float4(0);
    weight = 0;
    for (uint i = 0; i < 8; ++i)
    {
        uint slot = k.slot[i];
        if (slot == rcMissing) continue;
        float3 tw = lerp(1 - k.f, k.f, float3(int3(i & 1u, (i >> 1u) & 1u, i >> 2u)));
        uint first = rcSampleDirOffset(slot, c);
        for (uint j = 0; j < 4; ++j)
        {
            uint2 dk = uint2(j & 1u, j >> 1u);
            uint2 dc = d0 + dk;
            float2 bw = lerp(1 - df, df, float2(dk));
            uint4 record = gRcDirections[2u * (first + dc.y * side + dc.x) + 1u];
            float4 m = rcUnpack(record.zw);
            float w = tw.x * tw.y * tw.z * bw.x * bw.y * rcQualityWeight(m.a);
            if (!(w > 0)) continue;
            sum += w * (merged ? float4(m.rgb, 1) : rcUnpack(record.xy));
            weight += w;
        }
    }
    return weight > 0 ? sum / weight : float4(0);
}

// rcLevel's confidence fallback, for two directions over shared probe
// lookups. `base` returns the LOD's own corners and `rawR` its unnormalized
// irradiance around R (rcInterpolate), both reused by the specular below.
struct RcLevelPair
{
    float4 n;
    float4 r;
    float4 rawR;
    RcCorners base;
};

void rcLevelAccumulate(float4 l, inout float3 sum, inout float weight, inout float need)
{
    if (!(l.a > 1e-4f)) return;
    float trust = saturate(l.a / kRcMinConfidence) * need;
    sum += trust * (l.rgb / l.a);
    weight += trust;
    need -= trust;
}

RcLevelPair rcLevelPair(float3 pos, float3 N, float3 R, uint lod)
{
    RcLevelPair o;
    float3 sumN = float3(0), sumR = float3(0);
    float weightN = 0, weightR = 0, needN = 1, needR = 1;
    o.base = rcCorners(pos, lod, 0u);
    o.rawR = rcInterpolateAt(o.base, R);
    rcLevelAccumulate(rcInterpolateAt(o.base, N), sumN, weightN, needN);
    rcLevelAccumulate(o.rawR, sumR, weightR, needR);
    for (uint k = 1; k < 3u && lod + k <= kRcMaxLod && (needN > 0.0f || needR > 0.0f); ++k)
    {
        RcCorners c = rcCorners(pos, lod + k, 0u);
        if (needN > 0.0f) rcLevelAccumulate(rcInterpolateAt(c, N), sumN, weightN, needN);
        if (needR > 0.0f) rcLevelAccumulate(rcInterpolateAt(c, R), sumR, weightR, needR);
    }
    o.n = weightN > 0 ? float4(sumN / weightN, weightN) : float4(0);
    o.r = weightR > 0 ? float4(sumR / weightR, weightR) : float4(0);
    return o;
}

// Blend two LODs' normalized values: a level with fewer samples must not pull
// the result towards black.
float3 rcBandBlend(float4 light, float4 next, float t)
{
    return lerp(light.rgb, next.rgb, next.a > 0 ? (light.a > 0 ? t : 1.0f) : 0.0f);
}

// Light visibility at pos, interpolated from the base probes around it and
// packed for the light resolve (RcTypes.h rcLobeBin / rcLobeSun). A direction
// no probe has light from is unshadowed: nothing there to dim.
public uint4 rcLightLobe(float3 pos, float3 normal)
{
    float sum[kRcVisBins+kRcVisSuns], weight[kRcVisBins+kRcVisSuns];
    for (uint i = 0; i < kRcVisBins+kRcVisSuns; ++i) { sum[i] = 0; weight[i] = 0; }
    if (gRc.visibilityEnabled != 0u)
    {
        float2 band = rcLodBlend(rcLod(pos));
        uint lod = uint(band.x);
        rcVisAccumulate(rcCorners(pos, lod, 0u), normal, 1.0f - band.y, sum, weight);
        if (band.y > 0) rcVisAccumulate(rcCorners(pos, lod + 1u, 0u), normal, band.y, sum, weight);
        // Probes this fine have nothing yet (just uncovered): ask coarser ones.
        float found = 0;
        for (uint j = 0; j < kRcVisBins+kRcVisSuns; ++j) found += weight[j];
        if (!(found > 0) && lod + 2u <= kRcMaxLod)
            rcVisAccumulate(rcCorners(pos, lod + 2u, 0u), normal, 1.0f, sum, weight);
    }
    uint4 lobe = uint4(0);
    for (uint k = 0; k < kRcVisBins; ++k)
        lobe[k >> 2u] |= rcLobeEncode(weight[k] > 0 ? sum[k] / weight[k] : 1.0f, 63u) << (6u * (k & 3u));
    for (uint d = 0; d < kRcVisSuns; ++d)
        lobe[d] |= rcLobeEncode(weight[kRcVisBins+d] > 0 ? sum[kRcVisBins+d] / weight[kRcVisBins+d] : 1.0f, 255u) << 24u;
    return lobe;
}

public float3 rcIndirect(float3 pos, float3 normal)
{
    if (gRc.indirectEnabled == 0u) return float3(0);
    float2 band = rcLodBlend(rcLod(pos));
    uint lod = uint(band.x);
    float4 light = rcLevel(pos,normal,lod);
    if (band.y > 0)
        return rcBandBlend(light, rcLevel(pos,normal,lod+1u), band.y);
    return light.rgb;
}

// Debug view 11: white = the base level's own probes are confident; red =
// rescued by coarser fallback levels; black = no probe data at all.
public float3 rcConfidenceView(float3 pos, float3 normal)
{
    if (gRc.indirectEnabled == 0u) return float3(0);
    uint lod = uint(rcLodBlend(rcLod(pos)).x);
    float own = saturate(rcInterpolate(pos,normal,lod).a / kRcMinConfidence);
    float found = rcLevel(pos,normal,lod).a;
    return float3(found, own, own);
}

// Indirect radiance arriving along the reflection vector R, for a GGX lobe of
// `alpha`. As chandra's specular: the merged radiance of the cascade whose
// angular cells match the lobe, behind the raw intervals of the nearer
// cascades. Where that cascade holds nothing, the cosine-convolved irradiance
// around R stands in. Multiply by rcEnvBrdf for the reflected radiance.
float3 rcSpecularAt(float3 pos, float3 R, float alpha, uint lod, RcLevelPair level)
{
    uint k = rcSpecularCascade(alpha, gRc.cascadeCount);
    float weight;
    float3 light = rcSampleCascadeAt(k == 0u ? level.base : rcCorners(pos, lod, k), k, R, true, weight).rgb;
    if (!(weight > 0))
        light = level.rawR.rgb / max(level.rawR.a, 0.005f);
    for (uint c = k; c-- > 0;)
    {
        float4 interval = rcSampleCascadeAt(c == 0u ? level.base : rcCorners(pos, lod, c), c, R, false, weight);
        if (weight > 0) light = interval.rgb + saturate(interval.a) * light;
    }
    return select(isfinite(light), max(light, 0.0f), float3(0));
}

// Indirect diffuse irradiance around N (rcIndirect) and indirect specular
// radiance along R in one pass: both read the same base probes, so each is
// looked up once.
public void rcIndirectAndSpecular(float3 pos, float3 N, float3 R, float alpha,
                                  out float3 diffuse, out float3 specular)
{
    diffuse = float3(0);
    specular = float3(0);
    if (gRc.indirectEnabled == 0u) return;
    float2 band = rcLodBlend(rcLod(pos));
    uint lod = uint(band.x);
    RcLevelPair a = rcLevelPair(pos, N, R, lod);
    diffuse = a.n.rgb;
    float3 around = a.r.rgb;
    float3 light = rcSpecularAt(pos, R, alpha, lod, a);
    if (band.y > 0)
    {
        RcLevelPair b = rcLevelPair(pos, N, R, lod + 1u);
        diffuse = rcBandBlend(a.n, b.n, band.y);
        around = rcBandBlend(a.r, b.r, band.y);
        light = lerp(light, rcSpecularAt(pos, R, alpha, lod + 1u, b), band.y);
    }
    // Specular occlusion: coarse cascades span walls and can reflect light
    // seen from behind the geometry. The finest probes, fed from this
    // surface's own pixels, bound what may arrive around R.
    specular = min(light, around * kRcSpecularLeak);
}
