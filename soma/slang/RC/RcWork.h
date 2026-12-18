#pragma once
#define RC_WRITE 1
#include "RcCache.h"

// One fixed-point accumulation record and one packed history/merge record
// per direction. The latter holds interval RGBA, merged RGB and quality.
[vk::binding(43,2)] RWStructuredBuffer<uint4> gRcDirections;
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
uint rcDirOffset(uint slot,uint c)
{
    return rcDirectionStart(c,gRc.baseSlots)+(slot-rcSlotStart(c,gRc.baseSlots))*rcSide(c)*rcSide(c);
}
uint rcLightOffset(uint3 p) { return (p.x+16u*(p.y+16u*p.z))*(kRcLightCapacity+1u); }
int3 rcLightCell(float3 pos) { return int3(floor(pos/2.0f))-int3(floor(gPerFrame.posW/2.0f))+8; }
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
    InterlockedAdd(gRcDirections[at].w,add,prior);
    if ((prior & 65535u) >= kRcDepositCap)
    {
        InterlockedAdd(gRcDirections[at].w,0u-add);
        return;
    }
    if (!clear)
    {
        // Dark hits are common; skip the empty adds.
        uint3 q = uint3(round(energy*2048.0f));
        if (q.x != 0u) InterlockedAdd(gRcDirections[at].x,q.x);
        if (q.y != 0u) InterlockedAdd(gRcDirections[at].y,q.y);
        if (q.z != 0u) InterlockedAdd(gRcDirections[at].z,q.z);
    }
}
