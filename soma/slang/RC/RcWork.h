#pragma once
#define RC_WRITE 1
#include "RcCache.h"

// One fixed-point accumulation record and one packed history/merge record
// per direction. The latter holds interval RGBA, merged RGB and quality.
// Access goes through rcDirLoad/rcDirStore/rcDirAdd. Metal cannot take the
// address of a vector element for an atomic, so there the same memory is
// viewed as a flat uint array (four words per record).
#if defined(METAL)
[vk::binding(43,2)] RWStructuredBuffer<uint> gRcDirections;
uint4 rcDirLoad(uint i)
{
    return uint4(gRcDirections[4u*i],gRcDirections[4u*i+1u],gRcDirections[4u*i+2u],gRcDirections[4u*i+3u]);
}
void rcDirStore(uint i,uint4 v)
{
    gRcDirections[4u*i] = v.x; gRcDirections[4u*i+1u] = v.y;
    gRcDirections[4u*i+2u] = v.z; gRcDirections[4u*i+3u] = v.w;
}
void rcDirAdd(uint i,uint c,uint v) { InterlockedAdd(gRcDirections[4u*i+c],v); }
void rcDirAdd(uint i,uint c,uint v,out uint prior) { InterlockedAdd(gRcDirections[4u*i+c],v,prior); }
#else
[vk::binding(43,2)] RWStructuredBuffer<uint4> gRcDirections;
uint4 rcDirLoad(uint i) { return gRcDirections[i]; }
void rcDirStore(uint i,uint4 v) { gRcDirections[i] = v; }
void rcDirAdd(uint i,uint c,uint v) { InterlockedAdd(gRcDirections[i][c],v); }
void rcDirAdd(uint i,uint c,uint v,out uint prior) { InterlockedAdd(gRcDirections[i][c],v,prior); }
#endif
[vk::binding(44,2)] RWStructuredBuffer<uint> gRcLights;
[vk::binding(45,2)] RWStructuredBuffer<uint> gRcDispatch;
// Rays handed out per base slot this frame (rcPixelRayClaim); index k of a probe's
// R2 sequence, so rays from different pixels stay stratified.
[vk::binding(46,2)] RWStructuredBuffer<uint> gRcRayCount;
// Rays claimed by rcPixelRayClaim, one item per ray, traced by rcPixelRayTrace
// (RcSplit.h). x: request index; y: slot | k << 16 | lod << 20.
[vk::binding(51,2)] RWStructuredBuffer<uint2> gRcRayItems;
// rcPixelRayTrace indirect args (x, y, z) and the item count in word 3.
[vk::binding(52,2)] RWStructuredBuffer<uint> gRcPixelArgs;
// Per-pixel light rays of the frame (RcTypes.h "The rays of a frame are traced
// from a list"), and rcDirectRays' indirect args (x, y, z) with the item count
// in word 3.
[vk::binding(77,2)] RWStructuredBuffer<uint2> gRcDirectItems;
[vk::binding(78,2)] RWStructuredBuffer<uint> gRcDirectArgs;
uint rcDirOffset(uint slot,uint c)
{
    return rcDirectionStart(c,gRc.baseSlots)+(slot-rcSlotStart(c,gRc.baseSlots))*rcSide(c)*rcSide(c);
}
// The lights that can reach `pos` (RcTypes.h "Light lists per world cell").
// full: every light of the world, 0..count-1; otherwise gRcLights[first+j].
struct RcLightList { uint first; uint count; bool full; };
RcLightList rcLightList(float3 pos, uint total)
{
    RcLightList list;
    for (uint level = 0; level < kRcLightLevels; ++level)
    {
        int3 cell = int3(rcLightCellAxis(pos.x,gPerFrame.posW.x,level),
                         rcLightCellAxis(pos.y,gPerFrame.posW.y,level),
                         rcLightCellAxis(pos.z,gPerFrame.posW.z,level));
        if (any(cell < 0) || any(cell >= 16)) continue;
        uint offset = rcLightCellOffset(uint(cell.x),uint(cell.y),uint(cell.z),level);
        uint count = gRcLights[offset];
        if (count > rcLightLevelCapacity(level)) continue;
        list.first = offset+1u;
        list.count = count;
        list.full = false;
        return list;
    }
    list.first = 0u;
    list.count = total;
    list.full = true;
    return list;
}
// Before a local light is loaded whole: is the surface inside its reach, and
// not facing away from all of it. `reach` includes the emitter's own span.
// Most lights of a cell fail here.
bool rcLightReaches(float3 lightPosition, float reach, float3 position, float3 normal)
{
    float3 to = lightPosition - position;
    return dot(to,to) < reach*reach && dot(to,normal) > -0.25f*reach;
}
uint rcRequestGrid() { return rcRequestCount(gRc.screenWidth,gRc.screenHeight,gRc.pixelStride); }
bool rcPrimary(uint request) { return rcRequestIndex(request) < rcRequestGrid(); }
// Pixel a registration index visits this frame (jittered inside its cell).
uint2 rcRequestPixel(uint index)
{
    uint stride = gRc.pixelStride;
    uint width = rcProbeCount(gRc.screenWidth,stride);
    uint2 px = uint2(index%width,index/width)*stride + rcStrideJitter(gRc.tick,stride);
    return min(px,uint2(gRc.screenWidth,gRc.screenHeight)-1u);
}
RcSurface rcSource(uint request)
{
    uint index = rcRequestIndex(request);
    uint count = rcRequestGrid();
    if (index < count)
        return rcLoadSurface(rcRequestPixel(index),gPerFrame.invViewRotationMat);
    uint p = rcSecondary(index-count,(gRc.tick^1u)&1u);
    RcSurface s;
    s.position = asfloat(uint3(gRcCache[p],gRcCache[p+1],gRcCache[p+2]));
    uint n = gRcCache[p+3];
    s.normal = normalize(rcDecode(float2(n&65535u,n>>16)/65535.0f));
    s.valid = n != 0u;
    return s;
}

// One shadow ray's answer for a probe's visibility bin (0..15 direction, 16+
// directional light): `share` of the surface's light came from there.
void rcVisDeposit(uint slot,uint bin,float share,bool visible)
{
    uint lit = uint(round(saturate(share)*255.0f));
    if (lit == 0u) return;
    InterlockedAdd(gRcCache[rcVis(slot)+bin],(lit << 16u) | (visible ? lit : 0u));
}
// A local light's answer goes to the four bins around its direction, with
// the weights the resolve reads them back with (StandardLightResolve.h
// standardLobeVisibility): a bin read for a light always holds its data.
void rcVisDepositDir(uint slot,float3 dir,float share,bool visible)
{
    float2 grid = clamp(rcOct(dir)*float(kRcVisSide)-0.5f,0.0f,float(kRcVisSide-1u));
    uint2 base = min(uint2(grid),kRcVisSide-2u);
    float2 f = grid-float2(base);
    for (uint i = 0; i < 4u; ++i)
    {
        uint2 c = uint2(i&1u,i>>1u);
        float2 w = lerp(1.0f-f,f,float2(c));
        rcVisDeposit(slot,(base.y+c.y)*kRcVisSide+base.x+c.x,share*w.x*w.y,visible);
    }
}

// Split one full-length ray into transparent intervals and a single hit.
// Count in the low half and clear samples in the high half of the fourth
// word. A sample is reserved with one add before its RGB is added, bounding
// integer accumulation: past kRcDepositCap the add is taken back. (A cell the
// merge never visits keeps accumulating, so the bound is needed.)
static const uint kRcDepositCap = 32768u;
void rcDeposit(uint at,bool clear,float3 energy)
{
    uint add = clear ? 65537u : 1u;
    uint prior;
    rcDirAdd(at,3u,add,prior);
    if ((prior & 65535u) >= kRcDepositCap)
    {
        rcDirAdd(at,3u,0u-add);
        return;
    }
    if (!clear)
    {
        // Dark hits are common; skip the empty adds.
        uint3 q = uint3(round(energy*2048.0f));
        if (q.x != 0u) rcDirAdd(at,0u,q.x);
        if (q.y != 0u) rcDirAdd(at,1u,q.y);
        if (q.z != 0u) rcDirAdd(at,2u,q.z);
    }
}
