#include "../BindlessAccess.h"
#include "../HostDefinitions.h"
#include "../Constants.h"
import SceneTypes;
import bindless;
import PerFrame.resource;
import ILight;
import RC.RcCommon;
#include "RcLightRank.h"

// Per-pixel traced light visibility (RcTypes.h "Per-pixel traced light
// visibility"). Four steps, all at full resolution:
//   rcDirectTrace     the lights of each pixel that need a shadow ray this frame
//   rcDirectRays      those rays, each at a point of the emitter
//   rcDirectTemporal  per-light accumulation over frames
//   rcDirectSpatial   depth/normal-aware a-trous, per light
// Visibility images, layer 0: x, y the two local lights named by the pixel's
// word, z, w the first two directional lights. Layer 1: x the rest ray (every
// other shadow-casting light, RcTypes.h), y how far it replaces the lobe, z, w
// how much of the two local lights is their own (rcDirectShare).
[vk::binding(62, 2)] RWTexture2D<uint> gRcDirectIdsOut;
[vk::binding(63, 2)] Texture2D<uint> gRcDirectIds;
[vk::binding(64, 2)] Texture2D<uint> gRcDirectIdsPrev;
[vk::binding(65, 2)] Texture2DArray<float4> gRcDirectPrev;
// x: view depth (0: no surface), y, z: history length of the two local
// lights, w: of the directional lights. Layer 1 x: of the rest ray, y, z:
// rcDirectSunFaces of the surface.
[vk::binding(66, 2)] Texture2DArray<float4> gRcDirectMetaPrev;
[vk::binding(67, 2)] RWTexture2DArray<float4> gRcDirectOut;
[vk::binding(68, 2)] RWTexture2DArray<float4> gRcDirectMetaOut;
[vk::binding(75, 2)] Texture2DArray<float4> gRcDirectIn;
// rcDirectShare of the two local lights, this frame.
[vk::binding(79, 2)] RWTexture2D<float4> gRcDirectShareOut;
[vk::binding(80, 2)] Texture2D<float4> gRcDirectShare;
[vk::binding(60, 2)] Texture2D<float2> gRcMotion;

struct RcDirectPush { uint step; };
[vk::push_constant] RcDirectPush gPushConstants HPL_PUSH_CONSTANT_REGISTER;

// Point of the emitter's disk for this pixel, frame and light: an R2 sequence
// over the frames, started per pixel by interleaved gradient noise.
float2 rcDirectSample(uint2 pixel, uint light)
{
    float2 start = float2(rcIgn(float(pixel.x), float(pixel.y)),
                          rcIgn(float(pixel.y) + 47.0f, float(pixel.x) + 113.0f));
    float n = float(gRc.tick & 1023u);
    return frac(start + n * float2(0.7548776662f, 0.5698402910f) + float(light & 63u) * float2(0.6180339887f, 0.4142135624f));
}

// Last frame's answers at this surface and the four pixels around it, for
// the rays that can be skipped (RcTypes.h "Settled answers").
struct RcDirectPrior
{
    bool valid;
    uint word[5];     // 0: the surface's pixel, 1..4: its neighbours
    float4 value[5];
    float3 length;    // history: the two local slots, the directional lights
};
RcDirectPrior rcDirectPrior(uint2 pixel, RcSurface s)
{
    RcDirectPrior p = {};
    if (gRc.directSettle == 0u || rcDirectSettleTraced(pixel.x, pixel.y, gRc.tick)) return p;
    int2 size = int2(gRc.screenWidth, gRc.screenHeight);
    float2 uv = (float2(pixel) + 0.5f) / float2(size) - gRcMotion.Load(int3(pixel, 0))
              + float2(gPerFrame.jitterX - gPerFrame.prevJitterX, gPerFrame.jitterY - gPerFrame.prevJitterY);
    int2 q = int2(floor(uv * float2(size)));
    if (any(q < 1) || any(q >= size - 1)) return p;
    float4 meta = gRcDirectMetaPrev.Load(int4(q, 0, 0));
    float expected = abs(mul(gPerFrame.prevViewMat, float4(s.position, 1)).z);
    // The same surface: well inside the depth tolerance the temporal pass fades over.
    if (meta.x <= 0 || rcHistoryConfidence(meta.x - expected, expected, 1.0f, 0.0f) < 0.5f) return p;
    static const int2 kAround[5] = { int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1) };
    for (uint i = 0; i < 5u; ++i)
    {
        p.word[i] = gRcDirectIdsPrev.Load(int3(q + kAround[i], 0));
        p.value[i] = gRcDirectPrev.Load(int4(q + kAround[i], 0, 0));
    }
    p.length = meta.yzw;
    p.valid = true;
    return p;
}
// True when local light `id` (or, with id = kRcDirectNone, directional light
// `sun`) needs no ray this frame; `lit` is then its answer.
bool rcDirectSettled(RcDirectPrior p, uint id, uint sun, out bool lit)
{
    lit = true;
    if (!p.valid) return false;
    int settled = -1;
    for (uint i = 0; i < 5u; ++i)
    {
        uint j = id < kRcDirectNone ? rcDirectSlot(p.word[i], id) : kRcDirectLights + sun;
        if (id < kRcDirectNone && j >= kRcDirectLights) return false;
        int v = rcDirectSettledValue(p.value[i][j]);
        if (v < 0 || (i > 0u && v != settled)) return false;
        if (i == 0u)
        {
            if (p.length[min(j, 2u)] < kRcDirectHistoryMax - 0.5f) return false;
            settled = v;
        }
    }
    lit = settled == 1;
    return true;
}

// 1 per directional light (of the first kRcVisSuns) that can light surface s,
// so its ray answer there means something.
float2 rcDirectSunFaces(RcSurface s)
{
    float2 faces = float2(0);
    for (uint d = 0; d < kRcVisSuns; ++d)
        if (s.valid && d < gPerFrame.directionalLightCount && (s.twoSided || dot(s.normal, -gDirectionalLights[d].direction) > 0.0f))
            faces[d] = 1.0f;
    return faces;
}
// The same for pixel q with word `word`: only flagged pixels need their surface.
float2 rcDirectSunFacesAt(uint2 q, uint word)
{
    if ((word & kRcDirectSunAway) == 0u) return float2(1);
    return rcDirectSunFaces(rcLoadSurface(q, gPerFrame.invViewRotationMat));
}

// The reservoir's random number for this pixel and frame (rcRankLightsDirect).
float rcDirectPick(uint2 pixel)
{
    return frac(rcIgn(float(pixel.x) + 71.0f, float(pixel.y) + 29.0f) + float(gRc.tick & 1023u) * 0.6180339887f);
}

// Shadow ray to a directional light: a point of its disk at the distance its
// sample sits.
float rcDirectSunRay(RcSurface s, DirectionalLight l, LightSample ls, float2 u)
{
    s = rcFaceLight(s, ls.dir);
    float cr = clamp(l.cosAngularRadius, 1.0e-3f, 1.0f);
    float radius = ls.distance * sqrt(max(1.0f - cr * cr, 0.0f)) / cr;
    return rcTriangleVisibility(s, ls, l.radius, radius, u, l.excludeList);
}

// Shadow ray to a ranked light, at a point of the emitter's own shape
// (ILight sampleSourcePoint: along a tube, on a box's visible faces, across a
// rectangle), so the filtered penumbra has the emitter's shape. An emitter
// with no size keeps a narrow disk.
float rcDirectRay(RcSurface s, RcVisLight l, uint2 pixel)
{
    s = rcFaceLight(s, l.ls.dir);
    uint np = gPerFrame.pointLightCount, ns = gPerFrame.spotLightCount;
    if (l.id >= kRcDirectSunId)
        return rcDirectSunRay(s, gDirectionalLights[l.id - kRcDirectSunId], l.ls,
                              rcDirectSample(pixel, 59u));
    float2 u = rcDirectSample(pixel, l.id);
    float3 target;
    bool sized;
    if (l.id < np)
    {
        PointLight p = gPointLights[l.id];
        sized = p.isBox() || p.tubeLength() > 0.0f || p.sourceRadius >= kRcMinEmitterRadius;
        target = p.sampleSourcePoint(s.position, l.ls.dir, u);
    }
    else if (l.id < np + ns)
    {
        SpotLight p = gSpotLights[l.id - np];
        sized = p.sourceRadius >= kRcMinEmitterRadius;
        target = p.sampleSourcePoint(s.position, l.ls.dir, u);
    }
    else
    {
        RectLight p = gAreaLights[l.id - np - ns];
        sized = true;
        target = p.sampleSourcePoint(s.position, l.ls.dir, u);
    }
    if (!sized) return rcTriangleVisibility(s, l.ls, l.reach, kRcMinEmitterRadius, u, l.exclude);
    float3 toPoint = target - s.position;
    float distance = length(toPoint);
    if (!(distance > 1.0e-5f) || !isfinite(distance)) return 1.0f;
    float3 dir = toPoint / distance;
    // A part of the emitter behind the surface's horizon: the shading's
    // cosine already leaves it out, so it must not count as shadow too.
    if (!(dot(s.normal, dir) > 0.0f)) return 1.0f;
    return rcTriangleVisibilityTo(s, dir, distance, l.reach, l.exclude);
}

[shader("compute")]
[numthreads(kRcGroupSize, kRcGroupSize, 1)]
void rcDirectTrace(uint3 id : SV_DispatchThreadID)
{
    uint2 size = uint2(gRc.screenWidth, gRc.screenHeight);
    if (any(id.xy >= size)) return;
    RcSurface s = rcLoadSurface(id.xy, gPerFrame.invViewRotationMat);
    if (!s.valid)
    {
        gRcDirectIdsOut[id.xy] = rcDirectPack(kRcDirectNone, kRcDirectNone, kRcDirectBitMask) | kRcDirectSunAway;
        gRcDirectShareOut[id.xy] = float4(1);
        return;
    }
    RcVisLight top[kRcDirectLights];
    RcVisLight rest;
    float restSum;
    float2 share;
    rcRankLightsDirect(s, rcDirectPick(id.xy), top, rest, restSum, share);
    gRcDirectShareOut[id.xy] = float4(share, 0, 0);
    // A light that gives under kRcDirectRestMinShare of the pixel's
    // unshadowed light gets no ray (lit): its shadow could change the pixel
    // by no more. It keeps its slot, so the lobe is not read for it either.
    float topSum = share.x * max(top[0].weight, 0.0f) + share.y * max(top[1].weight, 0.0f);
    float floorWeight = kRcDirectRestMinShare * (topSum + restSum);
    RcDirectPrior prior = rcDirectPrior(id.xy, s);
    // The answers that need a ray go to the list (`rays`); their bits stay
    // set until rcDirectRays finds them shadowed.
    uint ids[kRcDirectLights];
    uint bits = 0u, rays = 0u;
    for (uint k = 0; k < kRcDirectLights; ++k)
    {
        ids[k] = kRcDirectNone;
        bool lit = true;
        if (top[k].weight > 0.0f && top[k].id < kRcDirectNone)
        {
            ids[k] = top[k].id;
            if (top[k].weight > floorWeight && !rcDirectSettled(prior, top[k].id, 0u, lit))
                rays |= 1u << k;
        }
        if (lit) bits |= 1u << k;
    }
    bool allCast = gPerFrame.allLightsCastShadows != 0u;
    LightSample ls;
    float2 faces = rcDirectSunFaces(s);
    uint away = 0u;
    for (uint d = 0; d < kRcVisSuns; ++d)
    {
        bool lit = true;
        if (d < gPerFrame.directionalLightCount && faces[d] == 0.0f) away = kRcDirectSunAway;
        if (d < gPerFrame.directionalLightCount)
        {
            DirectionalLight l = gDirectionalLights[d];
            if (l.radius > 0 && (l.castsShadow() || allCast) && l.sample(s.position, gRc.baseInterval, ls) &&
                dot(rcFaceLight(s, ls.dir).normal, ls.dir) > 0.0f && !rcDirectSettled(prior, kRcDirectNone, d, lit))
                rays |= 1u << (kRcDirectLights + d);
        }
        if (lit) bits |= 1u << (kRcDirectLights + d);
    }
    // No other light, or too little of the pixel's light to matter
    // (kRcDirectRestMinShare): lit. Half the pixels a frame
    // (rcDirectRestTraced); the temporal pass ignores the bit of the others.
    if (gRc.directRestEnabled != 0u && rest.weight > 0.0f && rcDirectRestTraced(id.x, id.y, gRc.tick) &&
        restSum > floorWeight)
        rays |= 1u << kRcDirectRestBit;
    bits |= 1u << kRcDirectRestBit;
    gRcDirectIdsOut[id.xy] = rcDirectPack(ids[0], ids[1], bits) | away;
    if (rays == 0u) return;
    uint at;
    InterlockedAdd(gRcDirectArgs[3], 1u, at);
    if (at >= size.x * size.y) return;
    InterlockedMax(gRcDirectArgs[1], rcDirectItemRows(at + 1u));
    gRcDirectItems[at] = uint2(rcDirectItemPixel(id.x, id.y), rcDirectItemRays(rays, rest.id));
}

// One listed pixel: its rays, and the bits of the shadowed ones cleared.
[shader("compute")]
[numthreads(kRcDirectRayGroup, 1, 1)]
void rcDirectRays(uint3 id : SV_DispatchThreadID)
{
    uint item = id.x + id.y * kRcDirectRowItems;
    if (item >= min(gRcDirectArgs[3], gRc.screenWidth * gRc.screenHeight)) return;
    uint2 packed = gRcDirectItems[item];
    uint2 pixel = uint2(packed.x & 0xffffu, packed.x >> 16u);
    uint rays = rcDirectItemMask(packed.y);
    RcSurface s = rcLoadSurface(pixel, gPerFrame.invViewRotationMat);
    if (!s.valid) return;
    uint word = gRcDirectIdsOut[pixel];
    uint shadowed = 0u;
    RcVisLight l;
    for (uint k = 0; k < kRcDirectLights; ++k)
        if ((rays & (1u << k)) != 0u && rcDirectLight(s, rcDirectId(word, k), l) &&
            rcDirectRay(s, l, pixel) == 0.0f)
            shadowed |= 1u << k;
    for (uint d = 0; d < kRcVisSuns; ++d)
        if ((rays & (1u << (kRcDirectLights + d))) != 0u && rcDirectLight(s, kRcDirectSunId + d, l) &&
            rcDirectSunRay(s, gDirectionalLights[d], l.ls, rcDirectSample(pixel, 61u + d)) == 0.0f)
            shadowed |= 1u << (kRcDirectLights + d);
    if ((rays & (1u << kRcDirectRestBit)) != 0u && rcDirectLight(s, rcDirectItemRest(packed.y), l) &&
        rcDirectRay(s, l, pixel) == 0.0f)
        shadowed |= 1u << kRcDirectRestBit;
    if (shadowed != 0u) gRcDirectIdsOut[pixel] = rcDirectClear(word, shadowed);
}

// The words of the group's pixels and the two around them: the 5x5 windows of
// neighbouring pixels overlap, so each word is loaded once.
static const uint kRcDirectBorder = 2u;
static const uint kRcDirectWindow = kRcGroupSize + 2u * kRcDirectBorder;
groupshared uint gsDirectWords[kRcDirectWindow * kRcDirectWindow];

[shader("compute")]
[numthreads(kRcGroupSize, kRcGroupSize, 1)]
void rcDirectTemporal(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID,
                      uint3 inGroup : SV_GroupThreadID, uint lane : SV_GroupIndex)
{
    uint2 size = uint2(gRc.screenWidth, gRc.screenHeight);
    for (uint i = lane; i < kRcDirectWindow * kRcDirectWindow; i += kRcGroupSize * kRcGroupSize)
    {
        int2 q = int2(group.xy * kRcGroupSize + uint2(i % kRcDirectWindow, i / kRcDirectWindow)) - int(kRcDirectBorder);
        // Outside the image: never read below.
        gsDirectWords[i] = any(q < 0) || any(q >= int2(size)) ? 0u : gRcDirectIds.Load(int3(q, 0));
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(id.xy >= size)) return;
    uint word = gRcDirectIds.Load(int3(id.xy, 0));
    RcSurface s = rcLoadSurface(id.xy, gPerFrame.invViewRotationMat);
    if (!s.valid)
    {
        gRcDirectOut[uint3(id.xy, 0u)] = float4(1);
        gRcDirectMetaOut[uint3(id.xy, 0u)] = float4(0);
        gRcDirectOut[uint3(id.xy, 1u)] = float4(1, 0, 1, 1);
        gRcDirectMetaOut[uint3(id.xy, 1u)] = float4(0);
        return;
    }
    bool restOn = gRc.directRestEnabled != 0u;
    // Without directional lights their answers are never read: they stay lit.
    bool suns = gPerFrame.directionalLightCount > 0u;
    float rawRest = rcDirectBit(word, kRcDirectRestBit);
    float4 raw = float4(rcDirectBit(word, 0u), rcDirectBit(word, 1u), rcDirectBit(word, 2u), rcDirectBit(word, 3u));

    // Mean of this frame's rays around the pixel, per light: what the history
    // is held to (kRcDirectFollow).
    float4 mean = float4(0), meanWeight = float4(0);
    float restMean = 0.0f, restMeanWeight = 0.0f;
    for (int y = -2; y <= 2; ++y)
    for (int x = -2; x <= 2; ++x)
    {
        int2 q = int2(id.xy) + int2(x, y);
        if (any(q < 0) || any(q >= int2(size))) continue;
        uint2 near = inGroup.xy + uint2(int2(x, y) + int(kRcDirectBorder));
        uint tap = gsDirectWords[near.y * kRcDirectWindow + near.x];
        for (uint k = 0; k < kRcDirectLights; ++k)
        {
            uint j = rcDirectSlot(tap, rcDirectId(word, k));
            if (j < kRcDirectLights) { mean[k] += rcDirectBit(tap, j); meanWeight[k] += 1.0f; }
        }
        // A surface facing away from a directional light has no answer for it.
        float2 faces = suns ? rcDirectSunFacesAt(uint2(q), tap) : float2(0);
        mean.zw += faces * float2(rcDirectBit(tap, 2u), rcDirectBit(tap, 3u));
        meanWeight.zw += faces;
        // Only the pixels that traced the rest ray this frame; of those,
        // only surfaces with a light of their own (the background stores
        // every bit set).
        if (restOn && rcDirectRestTraced(uint(q.x), uint(q.y), gRc.tick) && rcDirectId(tap, 0u) != kRcDirectNone)
        {
            restMean += rcDirectBit(tap, kRcDirectRestBit);
            restMeanWeight += 1.0f;
        }
    }
    mean = select(meanWeight > 0.0f, mean / max(meanWeight, 1.0f), raw);
    // Nor has this pixel: it takes its neighbours', so its history stays
    // harmless to pixels that reproject onto it.
    float2 sunFaces = rcDirectSunFacesAt(id.xy, word);
    raw.zw = lerp(mean.zw, raw.zw, sunFaces);
    restMean = restMeanWeight > 0.0f ? restMean / restMeanWeight : rawRest;

    float4 history = float4(0), weight = float4(0);
    float4 length = float4(0);
    float restHistory = 0.0f, restLength = 0.0f, restWeight = 0.0f;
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
            float4 meta = gRcDirectMetaPrev.Load(int4(q, 0, 0));
            if (meta.x <= 0) continue;
            float2 b = lerp(1 - f, f, float2(c));
            float w = b.x * b.y * rcHistoryConfidence(meta.x - expected, expected, 1.0f, 0.0f);
            if (!(w > 0)) continue;
            float4 old = gRcDirectPrev.Load(int4(q, 0, 0));
            uint oldWord = gRcDirectIdsPrev.Load(int3(q, 0));
            // A light keeps its history whichever slot it held last frame.
            for (uint k = 0; k < kRcDirectLights; ++k)
            {
                uint j = rcDirectSlot(oldWord, rcDirectId(word, k));
                if (j >= kRcDirectLights) continue;
                history[k] += w * old[j];
                length[k] += w * meta[1u + j];
                weight[k] += w;
            }
            // A surface that faced away from a directional light has no answer
            // to hand on: the wall round the corner is at the same depth.
            float4 metaRest = suns || restOn ? gRcDirectMetaPrev.Load(int4(q, 1, 0)) : float4(0);
            float2 lent = w * metaRest.yz;
            history.zw += lent * old.zw;
            length.zw += lent * meta.w;
            weight.zw += lent;
            if (restOn)
            {
                restHistory += w * gRcDirectPrev.Load(int4(q, 1, 0)).x;
                restLength += w * metaRest.x;
                restWeight += w;
            }
        }
    }

    float4 result = raw;
    float4 len = float4(1);
    for (uint k = 0; k < 4u; ++k)
    {
        if (!(weight[k] > 0.05f)) continue;
        len[k] = min(length[k] / weight[k] + 1.0f, kRcDirectHistoryMax);
        float held = clamp(history[k] / weight[k], mean[k] - kRcDirectFollow, mean[k] + kRcDirectFollow);
        result[k] = lerp(held, raw[k], 1.0f / len[k]);
    }
    // The directional lights share one stored length: the shorter of those
    // the surface faces.
    float2 sunLen = select(sunFaces > 0.0f, len.zw, float2(kRcDirectHistoryMax));
    float sunLength = any(sunFaces > 0.0f) ? min(sunLen.x, sunLen.y) : 1.0f;
    gRcDirectOut[uint3(id.xy, 0u)] = saturate(result);
    gRcDirectMetaOut[uint3(id.xy, 0u)] = float4(min(abs(mul(gPerFrame.viewMat, float4(s.position, 1)).z), 65504.0f), len.xy, sunLength);

    // The rest ray: one value for every light without a slot, so nothing to
    // match by light. Off: lit, and no trust, so the resolve keeps the lobe.
    // A pixel without a ray this frame keeps its history as it is, or starts
    // from its neighbours' rays.
    bool restTraced = rcDirectRestTraced(id.x, id.y, gRc.tick);
    float restNew = restTraced ? rawRest : restMean;
    float rest = restOn ? restNew : 1.0f;
    float restLen = restOn && (restTraced || restMeanWeight > 0.0f) ? 1.0f : 0.0f;
    if (restOn && restWeight > 0.05f)
    {
        float old = restLength / restWeight;
        float held = restHistory / restWeight;
        if (restMeanWeight > 0.0f) held = clamp(held, restMean - kRcDirectFollow, restMean + kRcDirectFollow);
        restLen = min(old + (restTraced ? 1.0f : 0.0f), kRcDirectRestHistoryMax);
        rest = restTraced || old < 1.0f ? lerp(held, restNew, 1.0f / max(restLen, 1.0f)) : held;
        restLen = max(restLen, restMeanWeight > 0.0f ? 1.0f : 0.0f);
    }
    gRcDirectOut[uint3(id.xy, 1u)] = float4(saturate(rest), saturate(restLen / kRcDirectRestTrust),
                                         gRcDirectShare.Load(int3(id.xy, 0)).xy);
    gRcDirectMetaOut[uint3(id.xy, 1u)] = float4(restLen, sunFaces, 0);
}

[shader("compute")]
[numthreads(kRcGroupSize, kRcGroupSize, 1)]
void rcDirectSpatial(uint3 id : SV_DispatchThreadID)
{
    uint2 size = uint2(gRc.screenWidth, gRc.screenHeight);
    if (any(id.xy >= size)) return;
    float4 center = gRcDirectIn.Load(int4(id.xy, 0, 0));
    float4 centerLayer = gRcDirectIn.Load(int4(id.xy, 1, 0));
    float2 centerRest = centerLayer.xy;
    uint word = gRcDirectIds.Load(int3(id.xy, 0));
    int step = int(max(gPushConstants.step, 1u));
    // Off: the shared ray's layer is the same everywhere.
    bool restOn = gRc.directRestEnabled != 0u;
    // Most of the image is fully lit or fully shadowed. Where every tap holds
    // the centre's value for the centre's lights, no weight can change it: the
    // surfaces need not be loaded.
    bool same = true;
    for (uint i = 0; i < 9u && same; ++i)
    {
        int2 q = int2(id.xy) + (int2(i % 3u, i / 3u) - 1) * step;
        if (i == 4u || any(q < 0) || any(q >= int2(size))) continue;
        uint tap = gRcDirectIds.Load(int3(q, 0));
        float4 v = gRcDirectIn.Load(int4(q, 0, 0));
        for (uint k = 0; k < kRcDirectLights; ++k)
        {
            uint j = rcDirectSlot(tap, rcDirectId(word, k));
            if (j < kRcDirectLights && v[j] != center[k]) same = false;
        }
        if (any(v.zw != center.zw)) same = false;
        if (restOn && any(gRcDirectIn.Load(int4(q, 1, 0)).xy != centerRest)) same = false;
    }
    if (same)
    {
        gRcDirectOut[uint3(id.xy, 0u)] = center;
        gRcDirectOut[uint3(id.xy, 1u)] = centerLayer;
        return;
    }
    RcSurface s = rcLoadSurface(id.xy, gPerFrame.invViewRotationMat);
    if (!s.valid)
    {
        gRcDirectOut[uint3(id.xy, 0u)] = center;
        gRcDirectOut[uint3(id.xy, 1u)] = centerLayer;
        return;
    }
    float depth = abs(mul(gPerFrame.viewMat, float4(s.position, 1)).z);
    float tolerance = 0.01f + depth * 0.004f * float(step);
    float4 sum = float4(0), total = float4(0);
    float2 restSum = float2(0);
    float restTotal = 0.0f;
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
    {
        int2 q = int2(id.xy) + int2(x, y) * step;
        if (any(q < 0) || any(q >= int2(size))) continue;
        float w = rcAtrousTap3(x) * rcAtrousTap3(y);
        uint tap = word;
        float4 v = center;
        float2 r = centerRest;
        if (x != 0 || y != 0)
        {
            RcSurface o = rcLoadSurface(uint2(q), gPerFrame.invViewRotationMat);
            if (!o.valid) continue;
            w *= rcEdgeWeight(dot(o.position - s.position, s.normal), tolerance)
               * rcEdgeWeight(1 - dot(o.normal, s.normal), 0.25f);
            if (!(w > 0)) continue;
            tap = gRcDirectIds.Load(int3(q, 0));
            v = gRcDirectIn.Load(int4(q, 0, 0));
            if (restOn) r = gRcDirectIn.Load(int4(q, 1, 0)).xy;
        }
        // Only a neighbour's value for the same light may be mixed in.
        for (uint k = 0; k < kRcDirectLights; ++k)
        {
            uint j = rcDirectSlot(tap, rcDirectId(word, k));
            if (j < kRcDirectLights) { sum[k] += w * v[j]; total[k] += w; }
        }
        float2 faces = rcDirectSunFacesAt(uint2(q), tap);
        sum.zw += w * faces * v.zw;
        total.zw += w * faces;
        restSum += w * r;
        restTotal += w;
    }
    gRcDirectOut[uint3(id.xy, 0u)] = select(total > 0.0f, sum / max(total, 1e-6f), center);
    gRcDirectOut[uint3(id.xy, 1u)] = float4(restTotal > 0.0f ? restSum / restTotal : centerRest, centerLayer.zw);
}
