#pragma once
// Light reaching a point off the opaque surfaces: translucent meshes and
// particles. The world's lights are summed analytically and dimmed by the
// radiance cascades' cached light visibility, and the bounce light comes from
// the same cache. Nothing is traced here, except by a caller that brings an
// IStandardSunTrace.
#include "BindlessAccess.h"
#include "../Constants.h"
#include "../LightChange.h"   // light-grid count packing (count / saturated bit)
import SceneTypes;
import PerFrame.resource;
import bindless;
import ILight;
import Grid;
import StandardLighting;
import RC.RcCommon;
import RC.RcSample;

// Packed grid light id: top 2 bits type, low 30 bits slot (Scene.slang
// packLightId; same constants as StandardLightResolve.h).
static const uint kLevelLightSlotBits = 30u;
static const uint kLevelLightTypePoint = 0u;
static const uint kLevelLightTypeSpot = 1u;
static const uint kLevelLightTypeArea = 2u;

// IStandardLightSink.add's `sun` for a local light.
public static const uint kStandardLocalLight = 0xffffffffu;
static const float kStandardNoPeak = 3.402823466e+38f;

public interface IStandardLightSink
{
    // One light that reaches the point, unshadowed. sun: index of a directional
    // light, else kStandardLocalLight. peak: the most the lamp's retail falloff
    // ever gives.
    [mutating] public void add(LightSample ls, uint sun, float3 peak);
};

// Before a light is loaded whole: is `p` inside its reach? Most lights of a
// cell fail here. `reach` includes the emitter's own half span.
bool standardInReach(float3 light, float reach, float3 p)
{
    const float3 to = light - p;
    return dot(to, to) < reach * reach;
}

void standardAddPoint<S : IStandardLightSink>(inout S sink, uint slot, float3 p, float footprint)
{
    if (!(gPointLights[slot].radius > 0.0f) ||
        !standardInReach(gPointLights[slot].position, gPointLights[slot].radius + gPointLights[slot].shapeHalfSpan(), p)) return;
    PointLight l = gPointLights[slot];
    // sample() has no direction, so no light, exactly on the lamp.
    if (all(p == l.position)) p.y += 1.0e-4f;
    LightSample ls;
    if (l.radius > 0.0f && l.sample(p, footprint, ls))
        sink.add(ls, kStandardLocalLight, l.color * (l.intensity * kLegacyLightRadianceScale / l.radius));
}
void standardAddSpot<S : IStandardLightSink>(inout S sink, uint slot, float3 p, float footprint)
{
    if (!(gSpotLights[slot].radius > 0.0f) ||
        !standardInReach(gSpotLights[slot].position, gSpotLights[slot].radius, p)) return;
    SpotLight l = gSpotLights[slot];
    LightSample ls;
    if (l.radius > 0.0f && l.sample(p, footprint, ls))
        sink.add(ls, kStandardLocalLight, l.color * (l.intensity * kLegacyLightRadianceScale / l.radius));
}
void standardAddArea<S : IStandardLightSink>(inout S sink, uint slot, float3 p, float footprint)
{
    if (!(gAreaLights[slot].radius > 0.0f) ||
        !standardInReach(gAreaLights[slot].position, gAreaLights[slot].radius + gAreaLights[slot].shapeHalfSpan(), p)) return;
    RectLight l = gAreaLights[slot];
    LightSample ls;
    if (l.radius > 0.0f && l.sample(p, footprint, ls))
        sink.add(ls, kStandardLocalLight, float3(kStandardNoPeak));
}

// Every light that reaches `p`. `grid`: kStandardLightGrid*, which of the
// frame's lists hold the lights of a cell. A cell that overflowed, or a point
// outside the lists, takes every light, so the sum is exact either way.
public void standardGatherLights<S : IStandardLightSink>(inout S sink, float3 p, float footprint, uint grid)
{
    const uint np = gPerFrame.pointLightCount, ns = gPerFrame.spotLightCount;
    const bool cascadeLists = grid == kStandardLightGridCascades;
    bool useGrid = false;
    uint gridFlat = 0u, gridCount = 0u;
    RcLightList cascadeList = {};
    if (cascadeLists)
    {
        cascadeList = rcLightList(p, 0u);
        gridCount = cascadeList.count;
        useGrid = !cascadeList.full;
    }
    else if (grid == kStandardLightGridWorld)
    {
        const int3 cell = gridCellPos(p, gPerFrame.lightGridOriginW, kLightGridUnit);
        if (gridCellValid(cell, kLightGridDim))
        {
            gridFlat = gridFlattenCellIndex(cell, kLightGridDim);
            const uint packed = BINDLESS_LIGHT_GRID_COUNT(gridFlat);
            gridCount = min(lightGridUnpackCount(packed), kLightsPerCellMax);
            useGrid = !lightGridUnpackSaturated(packed);
        }
    }
    if (useGrid)
    {
        for (uint k = 0u; k < gridCount; ++k)
        {
            uint slot, type;
            if (cascadeLists)
            {
                // An index over points, spots, areas.
                const uint index = cascadeList.at(k);
                type = index < np ? kLevelLightTypePoint : index < np + ns ? kLevelLightTypeSpot : kLevelLightTypeArea;
                slot = index - (index < np ? 0u : index < np + ns ? np : np + ns);
            }
            else
            {
                const uint id = BINDLESS_LIGHT_GRID_LIST(gridFlat * kLightsPerCellMax + k);
                slot = id & ((1u << kLevelLightSlotBits) - 1u);
                type = id >> kLevelLightSlotBits;
            }
            if (type == kLevelLightTypePoint) standardAddPoint(sink, slot, p, footprint);
            else if (type == kLevelLightTypeSpot) standardAddSpot(sink, slot, p, footprint);
            else if (type == kLevelLightTypeArea) standardAddArea(sink, slot, p, footprint);
        }
    }
    else
    {
        for (uint i = 0u; i < np; ++i) standardAddPoint(sink, i, p, footprint);
        for (uint i = 0u; i < ns; ++i) standardAddSpot(sink, i, p, footprint);
        for (uint i = 0u; i < gPerFrame.areaLightCount; ++i) standardAddArea(sink, i, p, footprint);
    }
    // Directional lights reach everywhere and are not binned.
    for (uint i = 0u; i < gPerFrame.directionalLightCount; ++i)
    {
        DirectionalLight l = gDirectionalLights[i];
        LightSample ls;
        if (l.radius > 0.0f && l.sample(p, footprint, ls))
            sink.add(ls, i, float3(kStandardNoPeak));
    }
}

// Settles a directional light where the probes have not measured it: glass and
// sheets have none of their own, and guessing "unshadowed" lets the sun into dark
// rooms.
public interface IStandardSunTrace
{
    public static bool blocked(float3 p, float3 dir, float reach, uint exclude);
}

// Keeps the guess (no ray queries, or too many points to trace).
public struct StandardNoSunTrace : IStandardSunTrace
{
    public static bool blocked(float3 p, float3 dir, float reach, uint exclude) { return false; }
}

// Sum of the lights behind the cached visibility, each weighted by
// base + slope * (N dot L).
public struct StandardLevelSink<SunTrace : IStandardSunTrace> : IStandardLightSink
{
    RcLobe lobe;
    float unknownSun[kRcVisSuns];
    float3 pos;
    float3 sum;
    float3 normal;
    float base;
    float slope;
    bool limitPeak;

    [mutating] public void add(LightSample ls, uint sun, float3 peak)
    {
        float3 li = select(isfinite(ls.Li), max(ls.Li, 0.0f), float3(0));
        // SOMA's player script keeps a faint light at the camera, centimetres
        // from what the player holds, where 1/d^2 reads hundreds of times its
        // strength: never more than the lamp's retail falloff there.
        if (limitPeak) li = min(li, peak);
        float visibility = sun == kStandardLocalLight ? rcLobeVisibility(lobe, ls.dir)
                         : sun < kRcVisSuns ? lobe.sun[sun] : 1.0f;
        if (sun < kRcVisSuns && unknownSun[sun] > 0.01f &&
            SunTrace::blocked(pos, ls.dir, ls.distance, gDirectionalLights[sun].excludeList))
            visibility = saturate(visibility - unknownSun[sun]);
        sum += li * (visibility * (base + slope * dot(normal, ls.dir)));
    }
};

float3 standardShadowedLights<SunTrace : IStandardSunTrace>(float3 p, float3 lobeNormal, float3 normal, float base, float slope,
                              bool limitPeak, float footprint, uint grid)
{
    StandardLevelSink<SunTrace> sink;
    sink.lobe = rcLightLobeOffSurface(p, lobeNormal, sink.unknownSun);
    sink.pos = p;
    sink.sum = float3(0);
    sink.normal = normal;
    sink.base = base;
    sink.slope = slope;
    sink.limitPeak = limitPeak;
    standardGatherLights(sink, p, footprint, grid);
    return sink.sum;
}

float3 standardFiniteLight(float3 light)
{
    return select(isfinite(light), max(light, 0.0f), float3(0));
}

// The cascades hold this frame's light. Without them nothing measures the
// light, and AffectedByLightLevel materials draw at full level.
bool standardHasCascades() { return gRc.visibilityEnabled != 0u; }

// RGB light on a surface facing `normal`, in authored linear units. Retail Lit
// evaluates the first two bands of the clamped cosine, 1/4 + (N dot L)/2.
public float3 standardSurfaceLight<SunTrace : IStandardSunTrace>(float3 p, float3 normal, bool held, float footprint, uint grid)
{
    if (!standardHasCascades()) return float3(1);
    const float3 direct = standardShadowedLights<SunTrace>(p, normal, normal, 0.25f, 0.5f, held, footprint, grid);
    return standardFiniteLight((direct / 3.14159265f + rcIndirectOffSurface(p, normal)) * kSceneRadianceUnit);
}

// Retail GetLightLevelAtBV for an emitter centred at `p`: luminance of the light
// from all around, each light's distance term halved.
// `limitPeak`: see StandardLevelSink.
public float standardEmitterLightLevel(float3 p, uint grid, bool limitPeak = false)
{
    if (!standardHasCascades()) return 1.0f;
    float3 rgb = standardShadowedLights<StandardNoSunTrace>(p, float3(0), float3(0), 1.0f, 0.0f, limitPeak, 0.0f, grid);
    rgb = standardFiniteLight(rgb + 12.56637061f * rcIndirectMean(p));
    return saturate(0.5f * dot(rgb, float3(0.2126f, 0.7153f, 0.0721f)));
}
