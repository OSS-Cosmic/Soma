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
            uint bits = rcMergedBits(record.zw);
            // The interval alone is complete whatever lies behind it.
            float w = tw.x * tw.y * tw.z * bw.x * bw.y * (merged ? rcMergedWeight(bits) : saturate(rcMergedQuality(bits)));
            if (!(w > 0)) continue;
            sum += w * (merged ? float4(rcUnpack(record.zw).rgb, 1) : rcUnpack(record.xy));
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

// rcLightLobe unpacked: 4x4 octahedral directions and two directional lights.
public struct RcLobe
{
    public float bins[kRcVisBins];
    public float sun[kRcVisSuns];
};
public RcLobe rcUnpackLobe(uint4 packed)
{
    RcLobe lobe;
    for (uint k = 0; k < kRcVisBins; ++k) lobe.bins[k] = rcLobeBin(packed[k >> 2u], k & 3u);
    for (uint d = 0; d < kRcVisSuns; ++d) lobe.sun[d] = rcLobeSun(packed[d]);
    return lobe;
}

// Light visibility at a point no surface pixel feeds probes for: glass, a sheet,
// a particle. The probes around it belong to nearby surfaces and end somewhere in
// mid-air, where rcLightLobe holds its value up to the last cell and then steps to
// "unshadowed". Here a probe counts only as far as it has measured the light (one
// that has not would let the sun into a dark room), coarser levels stand in where
// finer ones know little, and where the probes run out the light fades to
// unshadowed across the cell. A sun is far stronger than what it leaks into, so
// it is believed blocked until its measurements have nearly run out.
// unknownSun: the share of each sun's visibility that is that "unshadowed" guess.
public RcLobe rcLightLobeOffSurface(float3 pos, float3 normal, out float unknownSun[kRcVisSuns])
{
    static const uint kBins = kRcVisBins+kRcVisSuns;
    static const uint kLevels = 3u;     // a pixel feeds lod and lod+1, a hit record lod+2 (RcPrepare)
    static const float kSunFade = 4.0f; // a sun fades over the last 1/kSunFade of a cell
    static const float kCoarser = 0.1f; // weight of a level against the next finer one
    float sum[kBins], weight[kBins], open[kBins];
    for (uint i = 0; i < kBins; ++i) { sum[i] = 0; weight[i] = 0; open[i] = 1; }
    if (gRc.visibilityEnabled != 0u)
    {
        float2 band = rcLodBlend(rcLod(pos));
        uint lod = uint(band.x);
        float fine = 1.0f - band.y, next = 0.0f; // the level's weight from lod and from lod+1
        for (uint k = 0; k <= kLevels && lod + k <= kRcMaxLod; ++k)
        {
            if (k == kLevels) fine = 0.0f;
            float scale = fine + next;
            float present = k == 0u ? 1.0f - band.y : k == kLevels ? band.y : 1.0f;
            if (scale > 0.0f)
            {
                float covered[kBins];
                for (uint i = 0; i < kBins; ++i) covered[i] = 0;
                rcVisAccumulateMeasured(rcCorners(pos, lod + k, 0u), normal, scale, sum, weight, covered);
                for (uint i = 0; i < kBins; ++i) open[i] *= 1.0f - present * saturate(covered[i] * (i < kRcVisBins ? 1.0f : kSunFade));
            }
            next = k == 0u ? band.y : next * kCoarser;
            fine *= kCoarser;
        }
    }
    for (uint i = 0; i < kBins; ++i)
    {
        if (!(weight[i] > 0)) open[i] = 1;
        sum[i] = open[i] < 1 ? saturate(lerp(sum[i] / weight[i], 1.0f, open[i])) : 1.0f;
    }
    RcLobe o;
    for (uint b = 0; b < kRcVisBins; ++b) o.bins[b] = sum[b];
    for (uint d = 0; d < kRcVisSuns; ++d)
    {
        o.sun[d] = sum[kRcVisBins+d];
        unknownSun[d] = open[kRcVisBins+d];
    }
    return o;
}

// Visibility of light arriving along `dir`: the four bins around it.
public float rcLobeVisibility(RcLobe lobe, float3 dir)
{
    float2 grid = clamp(rcOct(dir) * float(kRcVisSide) - 0.5f, 0.0f, float(kRcVisSide - 1u));
    uint2 base = min(uint2(grid), kRcVisSide - 2u);
    float2 f = grid - float2(base);
    float top = lerp(lobe.bins[base.y * kRcVisSide + base.x], lobe.bins[base.y * kRcVisSide + base.x + 1u], f.x);
    float bottom = lerp(lobe.bins[(base.y + 1u) * kRcVisSide + base.x],
                        lobe.bins[(base.y + 1u) * kRcVisSide + base.x + 1u], f.x);
    return lerp(top, bottom, f.y);
}

// Mean of rcIndirect over all normals, at one LOD: four normals share each
// level's probe lookups.
public float3 rcIndirectMean(float3 pos)
{
    if (gRc.indirectEnabled == 0u) return float3(0);
    static const float3 kNormals[4] = {
        float3(0.57735f, 0.57735f, 0.57735f), float3(0.57735f, -0.57735f, -0.57735f),
        float3(-0.57735f, 0.57735f, -0.57735f), float3(-0.57735f, -0.57735f, 0.57735f)
    };
    uint lod = uint(rcLodBlend(rcLod(pos)).x);
    float3 sum = float3(0);
    float weight = 0, need = 1;
    for (uint k = 0; k < 3u && lod + k <= kRcMaxLod && need > 0.0f; ++k)
    {
        RcCorners corners = rcCorners(pos, lod + k, 0u);
        float4 light = float4(0);
        for (uint i = 0; i < 4u; ++i) light += rcInterpolateAt(corners, kNormals[i]);
        rcLevelAccumulate(light * 0.25f, sum, weight, need);
    }
    return weight > 0 ? sum / weight : float3(0);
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

float3 rcIndirectChain(RcCorners corners[4], float3 normal, uint first)
{
    float3 sum = float3(0);
    float need = 1;
    for (uint k = first; k < first + 3u && need > 0.0f; ++k)
    {
        float4 l = rcInterpolateAt(corners[k], normal);
        if (!(l.a > 1e-4f)) continue;
        float trust = min(saturate(l.a / kRcMinConfidence), rcCoverage(corners[k])) * need;
        sum += trust * (l.rgb / l.a);
        need -= trust;
    }
    return sum;
}

// rcIndirect at a point no surface pixel feeds probes for (rcLightLobeOffSurface):
// where the probes run out it fades to nothing instead of stepping there.
public float3 rcIndirectOffSurface(float3 pos, float3 normal)
{
    if (gRc.indirectEnabled == 0u) return float3(0);
    float2 band = rcLodBlend(rcLod(pos));
    uint lod = uint(band.x);
    RcCorners corners[4];
    for (uint k = 0; k < (band.y > 0 ? 4u : 3u); ++k) corners[k] = rcCorners(pos, min(lod + k, kRcMaxLod), 0u);
    float3 light = rcIndirectChain(corners, normal, 0u);
    return band.y > 0 ? lerp(light, rcIndirectChain(corners, normal, 1u), band.y) : light;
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
// looked up once. `confidence`: 0 where no probe had data (both are then 0,
// which is not darkness), 1 where they had enough.
public void rcIndirectAndSpecular(float3 pos, float3 N, float3 R, float alpha,
                                  out float3 diffuse, out float3 specular, out float confidence)
{
    confidence = 1.0f; // switched off: dark is the answer
    diffuse = float3(0);
    specular = float3(0);
    if (gRc.indirectEnabled == 0u) return;
    float2 band = rcLodBlend(rcLod(pos));
    uint lod = uint(band.x);
    RcLevelPair a = rcLevelPair(pos, N, R, lod);
    diffuse = a.n.rgb;
    confidence = a.n.a;
    float3 around = a.r.rgb;
    float3 light = rcSpecularAt(pos, R, alpha, lod, a);
    if (band.y > 0)
    {
        RcLevelPair b = rcLevelPair(pos, N, R, lod + 1u);
        diffuse = rcBandBlend(a.n, b.n, band.y);
        confidence = max(confidence, b.n.a);
        around = rcBandBlend(a.r, b.r, band.y);
        light = lerp(light, rcSpecularAt(pos, R, alpha, lod + 1u, b), band.y);
    }
    // Specular occlusion: coarse cascades span walls and can reflect light
    // seen from behind the geometry. The finest probes, fed from this
    // surface's own pixels, bound what may arrive around R.
    specular = min(light, around * kRcSpecularLeak);
}
