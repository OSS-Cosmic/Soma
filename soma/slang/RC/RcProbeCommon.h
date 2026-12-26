#pragma once
// Gameplay illumination sensor for the Standard backend (cLightProbeQuery),
// answered with the radiance cascades' data, so the player's darkness/sanity follows what is
// rendered. Direct: every light's radiance times one traced shadow ray (no
// surface cosine: a point sensor integrates the sphere). Indirect: 64 fixed
// Fibonacci rays shaded like a cascade ray hit (rcShadeHit), times 4pi/64.
// Fixed directions and pick keep a still sensor still.
//
// RC_PROBE_DIRECT (RcProbeDirect.cs) is the same sensor without the indirect
// term, for frames with no cascade cache (GI quality 0): it needs only the
// shadow pass's inputs, so gameplay keeps a reading at every quality.
#ifdef RC_PROBE_DIRECT
#include "../BindlessAccess.h"
#include "../HostDefinitions.h"
#include "../Constants.h"
import SceneTypes;
import bindless;
import PerFrame.resource;
import ILight;
import RC.RcCommon;
#include "RcTriangles.h"
#else
#include "RcSplit.h"
#endif

[vk::binding(0, 2)] StructuredBuffer<LightProbeRequest> gProbeRequests;
[vk::binding(1, 2)] RWStructuredBuffer<LightProbeResult> gProbeResults;
// Object probes only (resultsPerProbe 4): the requests to answer, entries
// probeBase..probeBase+probeCount-1. Gameplay answers every request in order.
[vk::binding(2, 2)] StructuredBuffer<uint> gProbeList;

struct RcProbePush
{
    uint probeBase;
    uint probeCount;
    uint resultsPerProbe;
};
[vk::push_constant] RcProbePush gPushConstants HPL_PUSH_CONSTANT_REGISTER;

// First-order RGB spherical harmonics in Cartesian form. Keep the
// unweighted integral first so particles and gameplay retain their readings.
groupshared float3 rcProbeSamples[4][kLightProbeSampleCount];

static const float kRcProbeNoPeak = 3.402823466e+38f;

// Corners of a tetrahedron, whose mean is the centre.
static const float3 kRcProbePoints[4] = {
    float3(1, 1, 1), float3(1, -1, -1), float3(-1, 1, -1), float3(-1, -1, 1)
};

float3 rcProbeDirection(uint i)
{
    float z = 1.0f - 2.0f * (float(i) + 0.5f) / float(kLightProbeSampleCount);
    float phi = float(i) * 2.399963229728653f;
    float r = sqrt(max(0.0f, 1.0f - z * z));
    return float3(r * cos(phi), r * sin(phi), z);
}

// Light `index` in RC order (points, spots, areas, directionals) as seen from
// `pos`, shadow-tested with one centre ray. Zero when it is the sensor's
// excluded light (packLightId) or culled.
float3 rcProbeLight(uint index, float3 pos, uint excludeId, bool limitPeak, out float3 direction)
{
    direction = float3(0);
    uint np = gPerFrame.pointLightCount, ns = gPerFrame.spotLightCount;
    uint total = np + ns + gPerFrame.areaLightCount;
    // Only read once `ok` (set by a short-circuited sample()) is true, but
    // Slang cannot see through the && and warns (E41035) without this.
    LightSample ls = {};
    bool ok = false, casts = false;
    float reach = 0;
    float3 peak = float3(kRcProbeNoPeak);
    uint type, slot, exclude;
    if (index < np)
    {
        type = 0u; slot = index;
        PointLight l = gPointLights[slot];
        // sample() has no direction, so no light, exactly on the lamp.
        if (all(pos == l.position)) pos.y += 1.0e-4f;
        ok = l.radius > 0 && l.sample(pos, 0.0f, ls); casts = l.castsShadow(); reach = l.radius;
        exclude = l.excludeList;
        peak = l.color * (l.intensity * kLegacyLightRadianceScale / l.radius);
    }
    else if (index < np + ns)
    {
        type = 1u; slot = index - np;
        SpotLight l = gSpotLights[slot];
        ok = l.radius > 0 && l.sample(pos, 0.0f, ls); casts = l.castsShadow(); reach = l.radius;
        exclude = l.excludeList;
        peak = l.color * (l.intensity * kLegacyLightRadianceScale / l.radius);
    }
    else if (index < total)
    {
        type = 2u; slot = index - np - ns;
        RectLight l = gAreaLights[slot];
        ok = l.radius > 0 && l.sample(pos, 0.0f, ls); casts = l.castsShadow(); reach = l.radius;
        exclude = l.excludeList;
    }
    else
    {
        type = 3u; slot = index - total;
        DirectionalLight l = gDirectionalLights[slot];
        ok = l.radius > 0 && l.sample(pos, 0.0f, ls); casts = l.castsShadow(); reach = 0;
        exclude = l.excludeList;
    }
    if (!ok || excludeId == ((type << 30u) | (slot & 0x3fffffffu))) return float3(0);
    casts = gPerFrame.allLightsCastShadows != 0u || casts;
    // A point sensor: face the light so the ray leaves straight towards it.
    RcSurface s;
    s.position = pos;
    s.valid = true;
    // The light's sample behind one shadow ray, the same every frame: the
    // sensor's answer must not flicker.
    s.normal = ls.dir;
    if (casts && rcTriangleVisibility(s, ls, reach, 0.0f, float2(0.5f), exclude, true) == 0) return float3(0);
    direction = ls.dir;
    float3 li = select(isfinite(ls.Li), max(ls.Li, 0.0f), float3(0));
    // Gameplay sensors sit right on lamps: SOMA's player script keeps a faint
    // one at the camera, where 1/d^2 reads hundreds of times its strength. Never
    // more than the lamp's retail falloff, which peaks at colour * brightness.
    // The same light is centimetres from whatever the player holds.
    return limitPeak ? min(li, peak) : li;
}

void rcProbeBody(uint probe, uint lane)
{
    // Uniform across the group, so no lane skips a barrier.
    if (probe >= gPushConstants.probeCount) return;
    probe += gPushConstants.probeBase;
    const bool directional = gPushConstants.resultsPerProbe == 4u;
    if (directional) probe = gProbeList[probe];
    float3 pos = gProbeRequests[probe].posW;
    uint excludeId = gProbeRequests[probe].excludeId;

    // Direct: lanes split the world's lights.
    // One ray per light is all or nothing: a shadow edge crossing the object
    // would switch it. Four points inside its bounds fade it instead.
    const float3 spread = gProbeRequests[probe].halfExtent * 0.5f;
    const uint points = directional && any(spread > 0.0f) ? 4u : 1u;
    const bool limitPeak = !directional || (gProbeRequests[probe].flags & kLightProbeFlagHeld) != 0u;
    float3 sum = float3(0);
    float3 mx = float3(0), my = float3(0), mz = float3(0);
    uint lights = gPerFrame.pointLightCount + gPerFrame.spotLightCount +
                  gPerFrame.areaLightCount + gPerFrame.directionalLightCount;
    for (uint i = lane; i < lights; i += kLightProbeSampleCount)
    {
        float3 dir;
        for (uint k = 0; k < points; ++k)
        {
            float3 li = rcProbeLight(i, pos + kRcProbePoints[k] * spread, excludeId, limitPeak, dir) / float(points);
            sum += li;
            if (directional)
            {
                mx += li * dir.x;
                my += li * dir.y;
                mz += li * dir.z;
            }
        }
    }

#ifndef RC_PROBE_DIRECT
    // Indirect: one fixed direction per lane, shaded like a cascade hit. Needs
    // this frame's RC light grid (indirect enabled).
    gRcExcludeId = excludeId;
    if (gRc.indirectEnabled != 0u)
    {
        float3 dir = rcProbeDirection(lane);
        float distance = 1.0e4f;
        RcHit hit;
        if (rcTraceGeometry(pos, dir, distance, false, hit, 0u, true))
        {
            RcSurface bounce;
            float3 radiance = rcShadeHit(hit, dir, 0.5f, bounce);
            if (all(isfinite(radiance)))
            {
                float3 li = radiance * (12.566370614359172f / float(kLightProbeSampleCount));
                sum += li;
                if (directional)
                {
                    mx += li * dir.x;
                    my += li * dir.y;
                    mz += li * dir.z;
                }
            }
        }
    }
#endif
    if (directional)
    {
        rcProbeSamples[1][lane] = mx;
        rcProbeSamples[2][lane] = my;
        rcProbeSamples[3][lane] = mz;
    }
    rcProbeSamples[0][lane] = select(isfinite(sum), max(sum, 0.0f), float3(0));
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = kLightProbeSampleCount / 2u; stride > 0u; stride >>= 1u)
    {
        if (lane < stride)
            for (uint j = 0; j < gPushConstants.resultsPerProbe; ++j)
                rcProbeSamples[j][lane] += rcProbeSamples[j][lane + stride];
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane < gPushConstants.resultsPerProbe)
    {
        LightProbeResult r;
        r.irradiance = rcProbeSamples[lane][0];
        r.padding = 0.0f;
        gProbeResults[probe * gPushConstants.resultsPerProbe + lane] = r;
    }
}
