#pragma once
#include "RcCache.h"

// Reading the light lists per world cell (RcTypes.h "Light lists per world
// cell", written by RcPrepare.cs.slang rcLightGrid): the tail of the probe
// cache, which every reader binds already. The cells surround gPerFrame.posW,
// the camera of the frame that built them: a view with another camera cannot
// use them. The opaque resolve and lit translucents get
// this through `import RC.RcSample`.
uint rcLightWord(uint at) { return rcCacheLightStart(gRc.slots,gRc.baseSlots) + at; }

// The lights that can reach `pos` (RcTypes.h "Light lists per world cell").
// full: every light of the world, 0..count-1; otherwise at(j).
public struct RcLightList
{
    public uint first;
    public uint count;
    public bool full;
    public bool outside; // of the grid; otherwise a full list means the cell overflowed
    // Entry j of a list that is not full: a light index over points, spots, areas.
    public uint at(uint j) { return gRcCache[rcLightWord(first+j)]; }
};
public RcLightList rcLightList(float3 pos, uint total)
{
    RcLightList list;
    list.outside = true;
    for (uint level = 0; level < kRcLightLevels; ++level)
    {
        int3 cell = int3(rcLightCellAxis(pos.x,gPerFrame.posW.x,level),
                         rcLightCellAxis(pos.y,gPerFrame.posW.y,level),
                         rcLightCellAxis(pos.z,gPerFrame.posW.z,level));
        if (any(cell < 0) || any(cell >= 16)) continue;
        list.outside = false;
        uint offset = rcLightCellOffset(uint(cell.x),uint(cell.y),uint(cell.z),level);
        uint count = gRcCache[rcLightWord(offset)];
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
