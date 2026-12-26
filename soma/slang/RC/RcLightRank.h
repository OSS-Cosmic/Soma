#pragma once
import ILight;
import PerFrame.resource;
import RC.RcCommon;
#include "RcTriangles.h"
#include "RcWork.h"

// Steady reach of a point light from its position: a tube or a box reaches
// its radius from anywhere on its shape.
float rcPointReach(uint index)
{
    float r = gPointLights[index].bounceRadius;
    return r > 0.0f ? r + gPointLights[index].shapeHalfSpan() : 0.0f;
}
// The same for an area light: from anywhere on its panel.
float rcAreaReach(uint index)
{
    float r = gAreaLights[index].bounceRadius;
    return r > 0.0f ? r + gAreaLights[index].shapeHalfSpan() : 0.0f;
}

// Unshadowed diffuse light at a ray hit: the rank of a light there. The
// light is shadowed by one ray (rcBounceTrace).
float3 rcBounceLight(RcSurface s, LightSample ls)
{
    float cosine = saturate(dot(s.normal,ls.dir));
    if (cosine <= 0) return float3(0);
    // A hit on top of a light can sample an unbounded falloff.
    float3 li = select(isfinite(ls.Li), max(ls.Li,0.0f), float3(0));
    return li * (cosine/kRcPi);
}

// The shadow-casting local lights that contribute most at a surface, strongest
// first: the ones worth a shadow ray, for the probes' visibility bins
// (RcSplit.h rcDepositLightVisibility). The per-pixel rays rank with
// rcRankLightsDirect below. No random choice: the same lights every frame. Steady
// light values: a lamp's flicker must not change the ranking.
static const uint kRcVisLightRays = 4u;
struct RcVisLight
{
    float weight;
    float reach;
    float radius; // emitter's bounding radius, for a penumbra
    uint id;      // index over points, spots, areas (as the light lists)
    uint exclude;
    LightSample ls;
};
void rcVisRank(inout RcVisLight top[kRcVisLightRays], RcSurface s, LightSample ls, float reach,
               uint exclude, uint id, float radius)
{
    if (!(dot(s.normal,ls.dir) > 0.0f)) return;
    float3 light = rcBounceLight(s,ls);
    RcVisLight l;
    l.weight = dot(light,float3(0.2126f,0.7152f,0.0722f));
    l.reach = reach;
    l.radius = radius;
    l.id = id;
    l.exclude = exclude;
    l.ls = ls;
    if (!(l.weight > top[kRcVisLightRays-1u].weight)) return;
    // Insertion into the short sorted list.
    for (uint k = 0; k < kRcVisLightRays; ++k)
    {
        if (l.weight > top[k].weight)
        {
            RcVisLight held = top[k];
            top[k] = l;
            l = held;
        }
    }
}
// Fills `top` from the light cell around s (the full list outside the grid
// or when the cell overflowed). Unused entries have weight 0.
void rcRankLights(RcSurface s, out RcVisLight top[kRcVisLightRays])
{
    LightSample ls;
    for (uint k = 0; k < kRcVisLightRays; ++k)
    {
        top[k].weight = 0.0f; top[k].reach = 0.0f; top[k].radius = 0.0f; top[k].id = 0u;
        top[k].exclude = 0u; top[k].ls = (LightSample)0;
    }
    uint np = gPerFrame.pointLightCount, ns = gPerFrame.spotLightCount;
    uint total = np+ns+gPerFrame.areaLightCount;
    RcLightList list = rcLightList(s.position,total);
    uint count = list.count;
    bool full = list.full;
    bool allCast = gPerFrame.allLightsCastShadows != 0u;
    for (uint j = 0; j < count; ++j)
    {
        uint index = full ? j : list.at(j);
        if (index < np)
        {
            if (!rcLightReaches(gPointLights[index].position,rcPointReach(index),s.position,s.normal)) continue;
            PointLight l = rcSteady(gPointLights[index]);
            if (l.radius > 0 && (l.castsShadow() || allCast) && l.sample(s.position,gRc.baseInterval,ls))
                rcVisRank(top,s,ls,l.radius,l.excludeList,index,l.isBox() ? l.shapeHalfSpan() : l.sourceRadius);
        }
        else if (index < np+ns)
        {
            if (!rcLightReaches(gSpotLights[index-np].position,gSpotLights[index-np].bounceRadius,s.position,s.normal)) continue;
            SpotLight l = rcSteady(gSpotLights[index-np]);
            if (l.radius > 0 && (l.castsShadow() || allCast) && l.sample(s.position,gRc.baseInterval,ls))
                rcVisRank(top,s,ls,l.radius,l.excludeList,index,l.sourceRadius);
        }
        else if (index < total)
        {
            if (!rcLightReaches(gAreaLights[index-np-ns].position,rcAreaReach(index-np-ns),s.position,s.normal)) continue;
            RectLight l = rcSteady(gAreaLights[index-np-ns]);
            if (l.radius > 0 && (l.castsShadow() || allCast) && l.sample(s.position,gRc.baseInterval,ls))
                rcVisRank(top,s,ls,l.radius,l.excludeList,index,0.5f*length(float2(l.width,l.height)));
        }
    }
}

// The lights of the per-pixel rays (RcDirect.cs.slang): `top`, the
// kRcDirectLights strongest local lights as rcRankLights orders them, and
// `rest`, one light drawn from every other shadow-casting light of the surface
// with probability proportional to its weight (RcTypes.h rcReservoirTake).
// Each light is in exactly one of the two sets. rest.weight is 0 when there
// is no other light. rest.id >= kRcDirectSunId: directional light
// (id - kRcDirectSunId); those past kRcVisSuns have no ray of their own.
// `sum`: the weights of the lights `rest` was drawn from. `share`: how much of
// each top light is its own (rcDirectShare); the remainder is part of `sum`.
// The record rcRankLightsDirect gives light `id` at `s` (weight aside), for a
// pass that has only the id. False when the light no longer reaches.
bool rcDirectLight(RcSurface s, uint id, out RcVisLight l)
{
    l = {};
    l.id = id;
    l.weight = 1.0f;
    uint np = gPerFrame.pointLightCount, ns = gPerFrame.spotLightCount, na = gPerFrame.areaLightCount;
    bool ok = false;
    if (id >= kRcDirectSunId)
    {
        if (id - kRcDirectSunId >= gPerFrame.directionalLightCount) return false;
        DirectionalLight d = gDirectionalLights[id - kRcDirectSunId];
        ok = d.radius > 0 && d.sample(s.position,gRc.baseInterval,l.ls);
        l.reach = d.radius; l.exclude = d.excludeList;
    }
    else if (id < np)
    {
        PointLight p = rcSteady(gPointLights[id]);
        ok = p.radius > 0 && p.sample(s.position,gRc.baseInterval,l.ls);
        l.reach = p.radius; l.exclude = p.excludeList;
    }
    else if (id < np+ns)
    {
        SpotLight p = rcSteady(gSpotLights[id-np]);
        ok = p.radius > 0 && p.sample(s.position,gRc.baseInterval,l.ls);
        l.reach = p.radius; l.exclude = p.excludeList;
    }
    else if (id < np+ns+na)
    {
        RectLight p = rcSteady(gAreaLights[id-np-ns]);
        ok = p.radius > 0 && p.sample(s.position,gRc.baseInterval,l.ls);
        l.reach = p.radius; l.exclude = p.excludeList;
    }
    return ok && dot(rcFaceLight(s,l.ls.dir).normal,l.ls.dir) > 0.0f;
}
void rcDirectRank(inout RcVisLight top[kRcDirectLights], inout RcVisLight rest, inout float sum, inout float next,
                  inout float u, RcSurface s, LightSample ls, float reach, uint exclude, uint id)
{
    // From behind, half as strong (StandardLightResolve.h kStandardTranslucency).
    float side = dot(s.normal,ls.dir) < 0.0f ? 0.5f : 1.0f;
    s = rcFaceLight(s,ls.dir);
    if (!(dot(s.normal,ls.dir) > 0.0f)) return;
    RcVisLight l;
    l.weight = side*dot(rcBounceLight(s,ls),float3(0.2126f,0.7152f,0.0722f));
    l.reach = reach;
    l.radius = 0.0f;
    l.id = id;
    l.exclude = exclude;
    l.ls = ls;
    if (!(l.weight > 0.0f)) return;
    // Only a light the pixel's word can name may hold a top place.
    if (id < kRcDirectNone)
    {
        for (uint k = 0; k < kRcDirectLights; ++k)
        {
            if (l.weight > top[k].weight)
            {
                RcVisLight held = top[k];
                top[k] = l;
                l = held;
            }
        }
        // `l` is now the light that holds no top place (none: weight 0).
        if (!(l.weight > 0.0f)) return;
        next = max(next,l.weight);
    }
    sum += l.weight;
    if (rcReservoirTake(sum,u,l.weight)) rest = l;
    u = rcReservoirNext(sum,u,l.weight);
}
bool rcDirectReaches(float3 lightPosition, float reach, RcSurface s)
{
    return rcLightReaches(lightPosition,reach,s.position,rcFaceLight(s,lightPosition-s.position).normal);
}
void rcRankLightsDirect(RcSurface s, float u, out RcVisLight top[kRcDirectLights], out RcVisLight rest,
                        out float sum, out float2 share)
{
    LightSample ls;
    RcVisLight none;
    none.weight = 0.0f; none.reach = 0.0f; none.radius = 0.0f; none.id = kRcDirectNone;
    none.exclude = 0u; none.ls = (LightSample)0;
    for (uint k = 0; k < kRcDirectLights; ++k) top[k] = none;
    rest = none;
    sum = 0.0f;
    float next = 0.0f; // the strongest light that could take a slot but has none
    uint np = gPerFrame.pointLightCount, ns = gPerFrame.spotLightCount;
    uint total = np+ns+gPerFrame.areaLightCount;
    RcLightList list = rcLightList(s.position,total);
    uint count = list.count;
    bool full = list.full;
    bool allCast = gPerFrame.allLightsCastShadows != 0u;
    for (uint j = 0; j < count; ++j)
    {
        uint index = full ? j : list.at(j);
        if (index < np)
        {
            if (!rcDirectReaches(gPointLights[index].position,rcPointReach(index),s)) continue;
            PointLight l = rcSteady(gPointLights[index]);
            if (l.radius > 0 && (l.castsShadow() || allCast) && l.sample(s.position,gRc.baseInterval,ls))
                rcDirectRank(top,rest,sum,next,u,s,ls,l.radius,l.excludeList,index);
        }
        else if (index < np+ns)
        {
            if (!rcDirectReaches(gSpotLights[index-np].position,gSpotLights[index-np].bounceRadius,s)) continue;
            SpotLight l = rcSteady(gSpotLights[index-np]);
            if (l.radius > 0 && (l.castsShadow() || allCast) && l.sample(s.position,gRc.baseInterval,ls))
                rcDirectRank(top,rest,sum,next,u,s,ls,l.radius,l.excludeList,index);
        }
        else if (index < total)
        {
            if (!rcDirectReaches(gAreaLights[index-np-ns].position,rcAreaReach(index-np-ns),s)) continue;
            RectLight l = rcSteady(gAreaLights[index-np-ns]);
            if (l.radius > 0 && (l.castsShadow() || allCast) && l.sample(s.position,gRc.baseInterval,ls))
                rcDirectRank(top,rest,sum,next,u,s,ls,l.radius,l.excludeList,index);
        }
    }
    for (uint d = kRcVisSuns; d < gPerFrame.directionalLightCount; ++d)
    {
        DirectionalLight l = gDirectionalLights[d];
        if (l.radius > 0 && (l.castsShadow() || allCast) && l.sample(s.position,gRc.baseInterval,ls))
            rcDirectRank(top,rest,sum,next,u,s,ls,l.radius,l.excludeList,kRcDirectSunId+d);
    }
    // The part of a slot's light that is not its own joins the rest.
    for (uint k = 0; k < kRcDirectLights; ++k)
    {
        share[k] = rcDirectShare(top[k].weight,next);
        float w = (1.0f-share[k])*max(top[k].weight,0.0f);
        if (!(w > 0.0f)) continue;
        sum += w;
        if (rcReservoirTake(sum,u,w)) { rest = top[k]; rest.weight = w; }
        u = rcReservoirNext(sum,u,w);
    }
}
