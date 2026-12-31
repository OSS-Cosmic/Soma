#include "../BindlessAccess.h"
import SceneTypes;
import bindless;
import ILight;                  // also areaBeamTouchesBox (AreaLightBeam.h)
import Grid;                    // cone / projection cell tests
#include "RcWork.h"
#include "RcVoxel.h"
#include "../LightGridBlocks.h"
#include "../LightGridCulling.h"

// Voxel radiance cache upkeep (RcVoxel.h): clear every entry when the probe
// cache resets (world, settings or history change), else free entries no ray
// has used for kRcVoxelLifetime frames. Freed entries are zeroed whole, which
// ends probe runs through them early; a lookup that misses re-inserts.
[shader("compute")]
[numthreads(128,1,1)]
void rcVoxelAge(uint3 id : SV_DispatchThreadID)
{
    uint entry = id.x;
    if (entry >= kRcVoxelEntries) return;
    uint at = entry * kRcVoxelWords;
    // A reset clears unconditionally: a new buffer holds garbage.
    if (gRc.geometry.w != 0u && (gRcVoxels[at] == 0u || gRc.tick - gRcVoxels[at + 6] < kRcVoxelLifetime))
        return;
    for (uint i = 0; i < kRcVoxelWords; ++i) gRcVoxels[at + i] = 0u;
}

[shader("compute")]
[numthreads(128,1,1)]
void rcAge(uint3 id : SV_DispatchThreadID)
{
    uint slot = id.x;
    if (slot >= gRc.slots) return;
    if (slot == 0)
    {
        for (uint l=0; l<kRcLists; ++l)
        {
            gRcDispatch[rcListArgs(l)] = gRcDispatch[rcListArgs(l)+3u] = 0u;
            gRcDispatch[rcListArgs(l)+1u] = gRcDispatch[rcListArgs(l)+2u] = 1u;
        }
        gRcPixelArgs[0] = gRcPixelArgs[3] = 0;
        gRcPixelArgs[1] = gRcPixelArgs[2] = 1;
        gRcDirectArgs[0] = kRcDirectRowGroups;
        gRcDirectArgs[1] = gRcDirectArgs[3] = 0;
        gRcDirectArgs[2] = 1;
        for (uint i=0; i<4; ++i) gRcCache[rcStats()+i] = 0;
    }
    uint p = slot*8;
    bool reset = gRc.geometry.w == 0;
    if (reset)
    {
        if (slot < gRc.baseSlots)
            for (uint v=0; v<kRcVisWords; ++v) gRcCache[rcVis(slot)+v] = 0u;
        gRcCache[p] = 0u;
        gRcCache[p+3] = 0u;
        uint c = 0;
        while (slot >= rcSlotStart(c+1u,gRc.baseSlots)) ++c;
        uint first = rcDirOffset(slot,c);
        for (uint j=0; j<rcSide(c)*rcSide(c); ++j)
            rcDirStore(2*(first+j),uint4(0));
    }
    else if (gRc.tick-gRcCache[p+3] >= rcLifetime(gRc.pixelStride) && gRcCache[p] != 0u)
        gRcCache[p] = 2u; // deleted, continue searching through this slot
    gRcCache[p+7] = gRcCache[p];
    gRcCache[p+4] = rcMissing;
    gRcCache[p+5] = 0;
    if (slot < gRc.baseSlots) gRcCache[rcSecondary(slot,gRc.tick&1u)+3] = 0;
}

// Only the claimant writes the full key. Registration reads the immutable
// previous table to avoid duplicates behind expired entries. Full keys are
// checked again after the registration barrier before tracing or depositing.
void rcRegister(int3 cell,uint lod,uint c,uint request)
{
    if (any(cell < -262144) || any(cell > 262143)) return;
    uint2 key = rcKey(cell,lod);
    uint tag = rcTag(key);
    uint p = rcMissing;
    for (uint i=0; i<rcAttempts; ++i)
    {
        uint slot = rcAddress(tag,c,i);
        uint old = gRcCache[slot*8+7];
        if (old == 0u) break;
        if (old == tag && rcMatches(slot,key)) { p = slot*8; break; }
    }
    if (p == rcMissing)
    {
        for (uint i=0; i<rcAttempts; ++i)
        {
            uint at = rcAddress(tag,c,i)*8;
            uint empty = gRcCache[at+7];
            if (empty != 0u && empty != 2u) continue;
            uint old;
            InterlockedCompareExchange(gRcCache[at],empty,tag,old);
            if (old == empty)
            {
                gRcCache[at+1] = key.x;
                gRcCache[at+2] = key.y;
                gRcCache[at+6] = 0u;
            }
            if (old == empty || old == tag) { p = at; break; }
        }
    }
    // Table full here: replace a probe that is no longer in use. Only visible
    // surfaces may, a hit record's probe is not worth one that was seen.
    // Marked deleted (word 7), so the slot counts as claimed this frame
    // everywhere and its history is dropped.
    if (rcPrimary(request))
    for (uint pass=0; pass<kRcEvictPasses && p == rcMissing; ++pass)
    {
        uint age = rcEvictAge(pass,gRc.pixelStride);
        for (uint i=0; i<rcAttempts; ++i)
        {
            uint at = rcAddress(tag,c,i)*8;
            uint held = gRcCache[at+7];
            if (held <= 2u || gRc.tick-gRcCache[at+3] < age) continue;
            uint old;
            InterlockedCompareExchange(gRcCache[at],held,tag,old);
            if (old == held)
            {
                gRcCache[at+1] = key.x;
                gRcCache[at+2] = key.y;
                gRcCache[at+6] = 0u;
                gRcCache[at+7] = 2u;
            }
            if (old == held || old == tag) { p = at; break; }
        }
    }
    if (p == rcMissing) { InterlockedAdd(gRcCache[rcStats()+1],1u); return; }
    InterlockedMin(gRcCache[p+4],request);
    InterlockedAdd(gRcCache[p+5],1u);
}

[shader("compute")]
[numthreads(128,1,1)]
void rcRegisterProbes(uint3 id : SV_DispatchThreadID)
{
    id.x += id.y * kRcRequestGroupsX * 128u;
    uint count = rcRequestGrid();
    bool primary = id.x < count;
    if (!primary && (gRc.secondary == 0 || gRc.geometry.w == 0 || id.x-count >= gRc.baseSlots)) return;
    // Smallest word wins the representative: a fresh hash every frame, with
    // the top bit set for secondary records so a visible pixel always wins.
    uint pick = rcHash(id.x ^ (gRc.tick*0x9e3779b9u));
    pick = primary ? (pick & 0x7fffffffu) : (pick | 0x80000000u);
    uint request = rcPackRequest(id.x, pick);
    RcSurface s = rcSource(request);
    if (!s.valid) return;
    float level = rcLod(s.position);
    // Secondary hits use a coarser grid and draw their own smaller ray budget.
    if (!primary)
    {
        uint lod = min(7u,uint(level)+2u);
        int3 cell = int3(floor(s.position/rcSpacing(lod)));
        for (uint c=0; c<gRc.cascadeCount; ++c) rcRegister(cell >> c,lod,c,request);
        return;
    }
    // A pixel feeds its own LOD, and inside the transition band the next one
    // as well, so the probes the sampler blends towards exist.
    float2 band = rcLodBlend(level);
    uint levels = band.y > 0.0f ? 2u : 1u;
    for (uint k=0; k<levels; ++k)
    {
        uint lod = uint(band.x)+k;
        int3 cell = int3(floor(s.position/rcSpacing(lod)));
        for (uint c=0; c<gRc.cascadeCount; ++c) rcRegister(cell >> c,lod,c,request);
    }
}

[shader("compute")]
[numthreads(128,1,1)]
void rcCompact(uint3 id : SV_DispatchThreadID)
{
    uint slot = id.x;
    if (slot >= gRc.slots || gRcCache[slot*8+5] == 0) return;
    gRcCache[slot*8+3] = gRc.tick;
    if (slot >= gRc.baseSlots) return;
    gRcRayCount[slot] = 0u;
    uint index;
    InterlockedAdd(gRcCache[rcStats()],1u,index);
    gRcCache[rcActive(index)] = slot;
    InterlockedAdd(gRcDispatch[rcListArgs(kRcListActive)],1u);
    // No pixel sees it: its rays leave from its hit record.
    if (rcPrimary(gRcCache[slot*8+4])) return;
    InterlockedAdd(gRcDispatch[rcListArgs(kRcListSecondary)+3u],1u,index);
    gRcRayCount[rcSecondaryList(gRc.baseSlots)+index] = slot;
    InterlockedMax(gRcDispatch[rcListArgs(kRcListSecondary)],rcDepositGroups(index+1u));
}

groupshared uint gsLightMask[kLightBlockMaskWords];

// Light i over points, spots, areas: where it is and how far it reaches.
void rcGridLight(uint i, out float3 pos, out float radius)
{
    // The lists feed bounce shading, which uses each light's recent peak
    // (SceneTypes bounce*), and direct shading, which uses its current state:
    // take the longer reach. Readers test their own reach per light.
    // A tube or a panel reaches its radius from anywhere on it: grow by its half span.
    uint np = gPerFrame.pointLightCount, ns = gPerFrame.spotLightCount;
    float span = 0.0f;
    if (i < np) { PointLight l = gPointLights[i]; pos = l.position; radius = max(l.radius,l.bounceRadius); span = l.shapeHalfSpan(); }
    else if (i < np+ns) { SpotLight l = gSpotLights[i-np]; pos = l.position; radius = max(l.radius,l.bounceRadius); }
    else { RectLight l = gAreaLights[i-np-ns]; pos = l.position; radius = max(l.radius,l.bounceRadius); span = l.shapeHalfSpan(); }
    if (radius > 0) radius += span;
}

// Light i's sphere touches the cell: does its shape? The tests binLights makes
// (LightGridBuildPass.cs.slang): the mask box, a spot's cone or projection, and
// the distance to a tube's segment. Also an area light's beam. Conservative.
bool rcGridLightShape(uint i, float3 center, float size)
{
    const float3 halfSize = float3(0.5f*size);
    uint np = gPerFrame.pointLightCount, ns = gPerFrame.spotLightCount;
    if (i < np)
    {
        PointLight l = gPointLights[i];
        if (!lightMaskOverlapsBox(center,halfSize,l.maskCenter,l.maskHalfExtent)) return false;
        if (!l.isCapsule()) return true;
        float3 along = l.shapeAxisX*l.shapeHalfSpan();
        float reach = max(l.radius,l.bounceRadius);
        return lightGridSegmentBoxDistSq(l.position-along,l.position+along,center,0.5f*size) <= reach*reach;
    }
    if (i < np+ns)
    {
        SpotLight l = gSpotLights[i-np];
        if (!lightMaskOverlapsBox(center,halfSize,l.maskCenter,l.maskHalfExtent)) return false;
        if (spotNearTouchesBox(l.handheld,l.nearClip,l.position,center,0.5f*size)) return true;
        // Gobo and retail (spotFalloffPow) spots light a projected rectangle.
        if (l.goboTextureIndex != kInvalidTextureIndex || l.spotFalloffPow > 0.0f)
            return projectionIntersectsGridCell(l.viewProjection,int3(0),center,2u,size);
        return coneIntersectsGridCell(l.position,l.direction,l.cosOuterAngle,int3(0),center,2u,size);
    }
    RectLight l = gAreaLights[i-np-ns];
    if (!lightMaskOverlapsBox(center,halfSize,l.maskCenter,l.maskHalfExtent)) return false;
    return l.beamTan <= 0.0f ||
        areaBeamTouchesBox(center-l.position,0.5f*size,l.right,l.up,l.normal,l.width,l.height,l.beamTan);
}

// Conservative light cells, two levels (RcTypes.h "Light lists per world
// cell"). An overflowed cell passes its surfaces to the coarser level, and a
// visible surface beyond both takes the complete world list, so culling cannot
// remove a contribution there. One group per 4x4x4 block of cells (LightGridBlocks.h); the
// dispatch is one row of groups, a level after the other.
[shader("compute")]
[numthreads(4,4,4)]
void rcLightGrid(uint3 group : SV_GroupID, uint3 inGroup : SV_GroupThreadID, uint thread : SV_GroupIndex)
{
    const uint blocks = 16u/kLightBlockDim, blocksPerLevel = blocks*blocks*blocks;
    uint level = group.x/blocksPerLevel;
    uint3 block = uint3(group.x%blocks,(group.x/blocks)%blocks,(group.x/(blocks*blocks))%blocks)*kLightBlockDim;
    uint3 cell = block+inGroup;
    float size = rcLightCellSize(level);
    uint capacity = rcLightLevelCapacity(level);
    float3 origin = floor(gPerFrame.posW/size);
    float3 center = (origin+float3(cell)-7.5f)*size;
    float3 blockCenter = (origin+float3(block)+0.5f*float(kLightBlockDim-1u)-7.5f)*size;
    float blockHalf = 0.5f*float(kLightBlockDim)*size;
    uint total = gPerFrame.pointLightCount+gPerFrame.spotLightCount+gPerFrame.areaLightCount;
    float3 pos;
    float radius;
    if (thread < kLightBlockMaskWords) gsLightMask[thread] = 0u;
    GroupMemoryBarrierWithGroupSync();
    for (uint i=thread; i<min(total,kLightBlockMaskBits); i+=64u)
    {
        rcGridLight(i,pos,radius);
        if (radius > 0 && lightGridSphereTouchesBlock(pos,radius,blockCenter,blockHalf))
            InterlockedOr(gsLightMask[i>>5u],1u<<(i&31u));
    }
    GroupMemoryBarrierWithGroupSync();
    uint offset = rcLightCellOffset(cell.x,cell.y,cell.z,level), n = 0;
    for (uint i=nextBlockLight(gsLightMask,0u,total); i<total; i=nextBlockLight(gsLightMask,i+1u,total))
    {
        rcGridLight(i,pos,radius);
        float3 d = max(abs(pos-center)-0.5f*size,0.0f);
        if (radius <= 0 || dot(d,d) > radius*radius || !rcGridLightShape(i,center,size)) continue;
        if (n < capacity) gRcCache[rcLightWord(offset+1+n)] = i;
        ++n;
    }
    // Counted at the coarsest level only: those surfaces take the full list.
    if (n > capacity && level+1u == kRcLightLevels) InterlockedAdd(gRcCache[rcStats()+2],1u);
    gRcCache[rcLightWord(offset)] = n;
}
