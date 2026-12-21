#pragma once
#include "../BindlessAccess.h"
#include "../HostDefinitions.h"
#include "../Constants.h"
import SceneTypes;
import MaterialProjected;   // SOMA projectedUV albedo
import bindless;
import PerFrame.resource;
import ILight;
import RC.RcCommon;
#include "RcTriangles.h"
#include "RcWork.h"
#include "RcVoxel.h"

// Unshadowed diffuse light at a ray hit. Shadowing is applied afterwards to
// one picked light (rcShadeHit), not traced per light.
float3 rcBounceLight(RcSurface s, LightSample ls)
{
    float cosine = saturate(dot(s.normal,ls.dir));
    if (cosine <= 0) return float3(0);
    // A hit on top of a light can sample an unbounded falloff.
    float3 li = select(isfinite(ls.Li), max(ls.Li,0.0f), float3(0));
    return li * (cosine/kRcPi);
}

// One shadowed light at a hit, kept by the reservoir in rcShadeHit.
struct RcBounceLight
{
    LightSample ls;
    float reach;
    float3 light;
    float weight;
    uint exclude;   // the light's excludeList (shadow boxes)
    bool valid;
};

void rcBouncePick(inout RcPick pick, inout RcBounceLight chosen, RcBounceLight candidate)
{
    pick = rcPickAdd(pick, candidate.weight);
    if (pick.taken != 0u) chosen = candidate;
}

// The strongest shadow-casting light at the hit is always traced; every other
// one goes through the pick (one more traced, divided by its probability). A
// light that loses the strongest role is handed to the pick then, so each
// light is seen by exactly one of the two. One coin flip no longer decides
// whether the dominant light's shadow lands, which showed as blotchy,
// crawling bounce light.
void rcBouncePush(inout RcPick pick, inout RcBounceLight chosen, inout RcBounceLight strongest,
                  LightSample ls, float reach, float3 contribution, bool shadowed,
                  uint exclude)
{
    if (!shadowed) return;
    RcBounceLight candidate;
    candidate.ls = ls;
    candidate.exclude = exclude;
    candidate.reach = reach;
    candidate.light = contribution;
    candidate.weight = rcShadowLuminance(contribution.x, contribution.y, contribution.z);
    candidate.valid = candidate.weight > 0.0f;
    if (!candidate.valid) return;
    if (!strongest.valid || candidate.weight > strongest.weight)
    {
        if (strongest.valid) rcBouncePick(pick, chosen, strongest);
        strongest = candidate;
    }
    else
        rcBouncePick(pick, chosen, candidate);
}

// Reconstruct the actual triangle hit, including animated material UVs.
// The light a caller must not see at bounce hits: the player's light sensor
// (RcProbe.cs) hides the lantern, or it would light the walls and count as the
// environment. Packed as Scene.slang packLightId (type << 30 | GPU slot);
// kLightProbeNoExclude for everyone else.
static uint gRcExcludeId = kLightProbeNoExclude;

bool rcLightExcluded(uint type, uint slot)
{
    return gRcExcludeId == ((type << 30u) | (slot & 0x3fffffffu));
}

// Bounce lighting uses each light's recent peak (SceneTypes bounce*,
// iLight::GetSteadyLight): a flickering lamp's direct light animates, its
// indirect light stays steady instead of every probe trailing the flicker at
// its own rate.
PointLight rcSteady(PointLight l) { l.color = l.bounceColor; l.intensity = l.bounceIntensity; l.radius = l.bounceRadius; return l; }
SpotLight rcSteady(SpotLight l) { l.color = l.bounceColor; l.intensity = l.bounceIntensity; l.radius = l.bounceRadius; return l; }
RectLight rcSteady(RectLight l) { l.color = l.bounceColor; l.intensity = l.bounceIntensity; l.radius = l.bounceRadius; return l; }

// World position and normal (facing the ray) of a hit, from its triangle.
RcSurface rcHitSurface(UniformObject obj, RcHit hit, float3 dir,
                       StandardRasterVertex a, StandardRasterVertex b, StandardRasterVertex c)
{
    RcSurface s;
    float3 ab = b.position-a.position, ac = c.position-a.position;
    s.valid = true;
    s.position = mul(obj.modelMat,float4(a.position+hit.bary.x*ab+hit.bary.y*ac,1)).xyz;
    // Degenerate triangles have no normal; NaN here would poison the
    // fixed-point deposits and spread through merge and secondary bounce.
    s.normal = rcSafeNormalize(cross(mul((float3x3)obj.modelMat,ab),mul((float3x3)obj.modelMat,ac)),-dir);
    if (dot(s.normal,dir) > 0) s.normal = -s.normal;
    return s;
}

RcSurface rcHitSurface(RcHit hit, float3 dir)
{
    UniformObject obj = BINDLESS_SCENE_OBJECTS(hit.slot);
    uint i = hit.primitive * 3u;
    return rcHitSurface(obj, hit, dir, fetchStandardRasterVertex(obj,i),
                        fetchStandardRasterVertex(obj,i+1), fetchStandardRasterVertex(obj,i+2));
}

// Shade a hit whose triangle (a, b, c) and surface s are already fetched.
float3 rcShadeHit(UniformObject obj, RcHit hit, RcSurface s, StandardRasterVertex a,
                  StandardRasterVertex b, StandardRasterVertex c, float pickU)
{
    float2 uv = a.uv+(b.uv-a.uv)*hit.bary.x+(c.uv-a.uv)*hit.bary.y;
    uv = mul(obj.uvMat,float4(uv,0,1)).xy;
    DiffuseMaterial m = loadDiffuseMaterial(obj.materialID);
    float3 albedo = materialIsProjected(m)
        ? evalProjectedSurface(m,s.position,s.normal,projectedLodLevel(2.0f),false).albedo
        : (m.tex[0] == kInvalidTextureIndex ? float3(0.5f) : sampleBindless2DLevel(m.tex[0],uv,2).rgb);
    albedo *= obj.colorMul.rgb;
    float3 emission = float3(0);
    // giEmissionMul (IllumLightMul) scales how much the glow lights the scene;
    // a lamp's bulb (0) is already its analytic light: a few rays hitting the
    // small bright mesh, different ones every frame, crawled as splotches.
    if (gRc.emissionEnabled != 0u && obj.giEmissionMul > 0.0f &&
        m.tex[5] != kInvalidTextureIndex && obj.illuminationAmount > 0)
    {
        // illumColor: rgb = tint, a = brightness. A prop's brightness is
        // display-only (eRenderableFlag_GiIgnoreIllumBrightness): GI glows in
        // the tint's hue at full strength.
        float3 giIllumTint = (obj.renderFlags & kObjectFlagGiIgnoreIllumBrightness) != 0u
            ? obj.illumColor.rgb : obj.illumColor.rgb * obj.illumColor.a;
        emission = sampleBindless2DLevel(m.tex[5],uv,2).rgb * obj.illuminationAmount * m.illuminationMul * giIllumTint
                 * obj.giEmissionMul / kSceneRadianceUnit;
    }
    float3 light = float3(0);
    LightSample ls;
    // Every light lands unshadowed; the strongest shadow-casting light is
    // traced, plus one of the rest picked by contribution whose occluded share
    // is removed divided by its pick probability. Two rays per hit at most
    // instead of one per light; the probe's moving average absorbs the rest.
    RcPick pick = rcPickStart(pickU);
    RcBounceLight chosen = {};
    chosen.valid = false;
    RcBounceLight strongest = {};
    strongest.valid = false;
    float3 contribution;
    uint np = gPerFrame.pointLightCount, ns = gPerFrame.spotLightCount;
    uint total = np+ns+gPerFrame.areaLightCount;
    int3 cell = rcLightCell(s.position);
    uint offset = rcLightOffset(uint3(clamp(cell,0,15)));
    uint count = gRcLights[offset];
    bool full = any(cell < 0) || any(cell >= 16) || count > kRcLightCapacity;
    if (full) count = total;
    for (uint j = 0; j < count + gPerFrame.directionalLightCount; ++j)
    {
        uint index;
        if (j >= count) index = total+(j-count);
        else if (full) index = j;
        else index = gRcLights[offset+1+j];
        bool allCast = gPerFrame.allLightsCastShadows != 0u;
        if (gRcExcludeId != kLightProbeNoExclude)
        {
            uint type = index < np ? 0u : (index < np+ns ? 1u : (index < total ? 2u : 3u));
            uint slot = index - (type == 0u ? 0u : (type == 1u ? np : (type == 2u ? np+ns : total)));
            if (rcLightExcluded(type, slot)) continue;
        }
        if (index < np)
        {
            PointLight l = rcSteady(gPointLights[index]);
            if (l.radius > 0 && !lightExcluded(l.excludeList,s.position,kLightExcludeBounce) &&
                l.sample(s.position,gRc.baseInterval,ls))
            {
                contribution = rcBounceLight(s,ls);
                light += contribution;
                rcBouncePush(pick,chosen,strongest,ls,l.radius,contribution,l.castsShadow() || allCast,
                             l.excludeList);
            }
        }
        else if (index < np+ns)
        {
            SpotLight l = rcSteady(gSpotLights[index-np]);
            if (l.radius > 0 && !lightExcluded(l.excludeList,s.position,kLightExcludeBounce) &&
                l.sample(s.position,gRc.baseInterval,ls))
            {
                contribution = rcBounceLight(s,ls);
                light += contribution;
                rcBouncePush(pick,chosen,strongest,ls,l.radius,contribution,l.castsShadow() || allCast,
                             l.excludeList);
            }
        }
        else if (index < total)
        {
            RectLight l = rcSteady(gAreaLights[index-np-ns]);
            if (l.radius > 0 && !lightExcluded(l.excludeList,s.position,kLightExcludeBounce) &&
                l.sample(s.position,gRc.baseInterval,ls))
            {
                contribution = rcBounceLight(s,ls);
                light += contribution;
                rcBouncePush(pick,chosen,strongest,ls,l.radius,contribution,l.castsShadow() || allCast,
                             l.excludeList);
            }
        }
        else
        {
            DirectionalLight l = gDirectionalLights[index-total];
            if (l.radius > 0 && !lightExcluded(l.excludeList,s.position,kLightExcludeBounce) &&
                l.sample(s.position,gRc.baseInterval,ls))
            {
                // Own ray, outside the pool: a pooled sun is tested only when
                // picked, and its unremoved share lit whole interiors.
                if ((l.castsShadow() || allCast) &&
                    rcTriangleVisibility(s, ls, l.radius, 0.0f, float2(0.5f), l.excludeList) == 0)
                    continue;
                light += rcBounceLight(s,ls);
            }
        }
    }
    float3 occluded = float3(0);
    if (strongest.valid && rcTriangleVisibility(s,strongest.ls,strongest.reach,0.0f,float2(0.5f),strongest.exclude) == 0)
        occluded += strongest.light;
    if (chosen.valid && rcTriangleVisibility(s,chosen.ls,chosen.reach,0.0f,float2(0.5f),chosen.exclude) == 0)
        occluded += chosen.light * (pick.total / chosen.weight);
    light = max(light - occluded, 0.0f);
    if (gRc.secondary != 0u && gRc.geometry.w != 0u)
    {
        uint lod = min(7u,uint(rcLod(s.position))+2u);
        float4 prev = rcInterpolate(s.position,s.normal,lod);
        light += min(prev.rgb/max(prev.a,0.05f),float3(4));
    }
    return clamp(emission + albedo * light, 0.0f, 16.0f);
}

float3 rcShadeHit(RcHit hit, float3 dir, float pickU, out RcSurface s)
{
    UniformObject obj = BINDLESS_SCENE_OBJECTS(hit.slot);
    uint i = hit.primitive * 3u;
    StandardRasterVertex a = fetchStandardRasterVertex(obj,i);
    StandardRasterVertex b = fetchStandardRasterVertex(obj,i+1);
    StandardRasterVertex c = fetchStandardRasterVertex(obj,i+2);
    s = rcHitSurface(obj, hit, dir, a, b, c);
    return rcShadeHit(obj, hit, s, a, b, c, pickU);
}

// Rays a base probe traces this frame: more where more pixels see it.
// Settled probes (rcProbeClass, slot word 6 as rcGather left it) trace half.
uint rcRayBudget(uint demand, uint probeClass)
{
    uint budget = min(gRc.rays, 4u + 2u*demand);
    return gRc.adaptive != 0u ? rcAdaptiveBudget(budget, probeClass) : budget;
}

// Direction k of a probe's scrambled R2 sequence this frame, on the hemisphere
// of `normal`.
float3 rcProbeRayDir(uint slot, uint k, float3 normal)
{
    uint claim = gRcCache[slot*8];
    float2 shift = float2(claim&65535u,claim>>16)/65536.0f;
    float2 u = frac(shift + float((gRc.tick&4095u)*gRc.rays+k)*float2(0.754877666f,0.569840296f));
    float z = 2*u.x-1;
    float phi = u.y*(2*kRcPi);
    float3 dir = float3(float2(cos(phi),sin(phi))*sqrt(saturate(1-z*z)),z);
    return dot(dir,normal) < 0 ? -dir : dir;
}

// Probe of each cascade above the base one that a cell deposits into, found
// on first use and kept across the rays one thread traces from that cell.
static const uint rcUnresolved = 0xfffffffeu;
struct RcDepositProbes { uint probe[kRcMaxCascades]; };
RcDepositProbes rcDepositProbes(uint slot)
{
    RcDepositProbes p;
    [unroll]
    for (uint c = 0; c < kRcMaxCascades; ++c) p.probe[c] = c == 0u ? slot : rcUnresolved;
    return p;
}

// Trace one ray from surface s for base probe `slot` (LOD lod, cell) and
// deposit it into every cascade it crosses. `record` stores the hit as next
// frame's secondary bounce source.
void rcTraceAndDeposit(uint slot, uint lod, int3 cell, RcSurface s, float3 dir, uint k, bool record,
                       inout RcDepositProbes probes)
{
    float r0 = rcSpacing(lod)*0.5f;
    float distance = rcIntervalEnd(gRc.cascadeCount-1u,r0);
    RcHit hit;
    float3 energy = float3(0);
    bool found = rcTraceGeometry(s.position+s.normal*0.001f,dir,distance,false,hit);
    if (found)
    {
        bool recordHit = record && gRc.secondary != 0u;
        // Static surfaces reuse their voxel's cached radiance (RcVoxel.h).
        // The ray that records next frame's secondary source needs the full
        // hit surface, so it always shades.
        // One vertex fetch serves both the voxel lookup and the shading.
        UniformObject obj = BINDLESS_SCENE_OBJECTS(hit.slot);
        uint i = hit.primitive * 3u;
        StandardRasterVertex a = fetchStandardRasterVertex(obj,i);
        StandardRasterVertex b = fetchStandardRasterVertex(obj,i+1);
        StandardRasterVertex c = fetchStandardRasterVertex(obj,i+2);
        RcSurface bounce = rcHitSurface(obj, hit, dir, a, b, c);
        uint voxel = rcVoxelNone;
        bool cached = false;
        if (gRc.voxelCache != 0u && !recordHit && (obj.renderFlags & kObjectFlagStatic) != 0u)
        {
            voxel = rcVoxelFind(bounce.position,bounce.normal);
            if (voxel != rcVoxelNone) cached = rcVoxelRead(voxel,energy);
        }
        if (!cached)
        {
            energy = rcShadeHit(obj,hit,bounce,a,b,c,float(rcHash(slot*kRcMaxRays+k ^ gRc.tick*0x9e3779b9u))*(1.0f/4294967296.0f));
            if (!all(isfinite(energy))) energy = float3(0);
            if (voxel != rcVoxelNone) rcVoxelWrite(voxel,energy);
        }
        if (recordHit)
        {
            uint at = rcSecondary(slot,gRc.tick&1u);
            uint2 n = uint2(round(rcOct(bounce.normal)*65535.0f));
            gRcCache[at] = asuint(bounce.position.x);
            gRcCache[at+1] = asuint(bounce.position.y);
            gRcCache[at+2] = asuint(bounce.position.z);
            gRcCache[at+3] = max(1u,n.x | (n.y<<16));
        }
    }
    uint stop = rcHitLevel(distance,r0,gRc.cascadeCount);
    for (uint c=0; c<=stop; ++c)
    {
        if (probes.probe[c] == rcUnresolved) probes.probe[c] = rcFind(rcKey(cell>>c,lod),c);
        uint probe = probes.probe[c];
        if (probe == rcMissing) continue;
        uint side = rcSide(c);
        uint2 d = min(uint2(rcOct(dir)*float(side)),side-1u);
        rcDeposit(2u*(rcDirOffset(probe,c)+d.y*side+d.x),!found || c<stop,energy);
    }
}

// Secondary probes (seeded by last frame's hits, no pixel sees them): rays
// from their representative record. Visible probes take rays from
// rcPixelRayClaimBody / rcPixelRayTraceBody instead.
void rcSplitBody(uint3 group, uint lane)
{
    if (group.x >= gRcCache[rcStats()]) return;
    uint slot = gRcCache[rcActive(group.x)];
    uint p = slot*8;
    uint request = gRcCache[p+4];
    if (rcPrimary(request)) return;
    if (lane >= 2u) return;
    uint lod = gRcCache[p+2] >> 25;
    RcSurface s = rcSource(request);
    int3 cell = int3(floor(s.position/rcSpacing(lod)));
    if (!rcMatches(slot,rcKey(cell,lod))) return;
    if (lane == 0) InterlockedAdd(gRcCache[rcStats()+3],2u);
    RcDepositProbes probes = rcDepositProbes(slot);
    rcTraceAndDeposit(slot,lod,cell,s,rcProbeRayDir(slot,lane,s.normal),lane,false,probes);
}

// chandra trace.rs compute_rays: every request-grid pixel traces from its own
// surface for the probes it registered with (one LOD, two in the band). Each
// probe hands out consecutive indices of its R2 sequence, so the rays of one
// probe are stratified even though they leave different pixels. A probe seen
// by few pixels gives each of them several rays to meet its budget.
//
// Two passes: rcPixelRayClaimBody hands out the rays per pixel and appends one
// item per ray; rcPixelRayTraceBody traces one item per thread. Most pixels
// get no ray (a probe's budget is spread over the first pixels to ask), so
// tracing per pixel left most lanes of a wave idle beside the few that traced.
static const uint kRcClaimGroup = 128u;
static const uint kRcTraceGroup = 128u;
groupshared uint gsRcClaimCount;
groupshared uint gsRcClaimBase;

uint rcRayItemCapacity() { return gRc.baseSlots * kRcMaxRays; }

void rcPixelRayClaimBody(uint index, uint lane)
{
    if (lane == 0u) gsRcClaimCount = 0u;
    GroupMemoryBarrierWithGroupSync();

    uint slots[2] = { rcMissing, rcMissing };
    uint firsts[2] = { 0u, 0u };
    uint lasts[2] = { 0u, 0u };
    uint lods[2] = { 0u, 0u };
    uint total = 0u;
    if (index < rcRequestGrid())
    {
        RcSurface s = rcLoadSurface(rcRequestPixel(index),gPerFrame.invViewRotationMat);
        if (s.valid)
        {
            float2 band = rcLodBlend(rcLod(s.position));
            uint levels = band.y > 0.0f ? 2u : 1u;
            for (uint level=0; level<levels; ++level)
            {
                uint lod = uint(band.x)+level;
                int3 cell = int3(floor(s.position/rcSpacing(lod)));
                uint slot = rcFind(rcKey(cell,lod),0u);
                if (slot == rcMissing || slot >= gRc.baseSlots) continue;
                uint demand = max(gRcCache[slot*8+5],1u);
                uint budget = rcRayBudget(demand,gRcCache[slot*8+6]);
                uint share = (budget + demand - 1u) / demand;
                uint first;
                InterlockedAdd(gRcRayCount[slot],share,first);
                if (first >= budget) continue;
                slots[level] = slot;
                firsts[level] = first;
                lasts[level] = min(first+share,budget);
                lods[level] = lod;
                total += lasts[level]-first;
            }
        }
    }
    uint offset = 0u;
    if (total != 0u) InterlockedAdd(gsRcClaimCount,total,offset);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u)
    {
        uint count = gsRcClaimCount;
        uint base = 0u;
        if (count != 0u)
        {
            InterlockedAdd(gRcPixelArgs[3],count,base);
            uint end = min(base+count,rcRayItemCapacity());
            InterlockedMax(gRcPixelArgs[0],(end+kRcTraceGroup-1u)/kRcTraceGroup);
            InterlockedAdd(gRcCache[rcStats()+3],count);
        }
        gsRcClaimBase = base;
    }
    GroupMemoryBarrierWithGroupSync();
    if (total == 0u) return;
    uint at = gsRcClaimBase + offset;
    uint capacity = rcRayItemCapacity();
    [unroll]
    for (uint level=0; level<2u; ++level)
    {
        if (slots[level] == rcMissing) continue;
        for (uint k=firsts[level]; k<lasts[level]; ++k, ++at)
            if (at < capacity)
                gRcRayItems[at] = uint2(index, slots[level] | (k << 16u) | (lods[level] << 20u));
    }
}

void rcPixelRayTraceBody(uint item)
{
    if (item >= min(gRcPixelArgs[3],rcRayItemCapacity())) return;
    uint2 packed = gRcRayItems[item];
    uint slot = packed.y & 0xffffu;
    uint k = (packed.y >> 16u) & 15u;
    uint lod = (packed.y >> 20u) & 7u;
    RcSurface s = rcLoadSurface(rcRequestPixel(packed.x),gPerFrame.invViewRotationMat);
    int3 cell = int3(floor(s.position/rcSpacing(lod)));
    RcDepositProbes probes = rcDepositProbes(slot);
    rcTraceAndDeposit(slot,lod,cell,s,rcProbeRayDir(slot,k,s.normal),k,k == 0u,probes);
}
