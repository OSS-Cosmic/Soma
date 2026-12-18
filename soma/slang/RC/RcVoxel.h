#pragma once
// Static-surface voxel radiance cache for cascade bounce hits.
//
// rcShadeHit (RcSplit.h) is the expensive part of a bounce ray: vertex fetch,
// albedo/emission texture, the light loop and up to two shadow rays. Static
// geometry is lit by steady bounce lights (rcSteady), so its result changes
// slowly: cache it per voxel of the hit position and facing axis, and reuse
// it while it is fresh. Each side of a thin wall gets its own entry (the
// axis is part of the key), so light does not leak through it.
//
// The table is open-addressed like the probe cache (RcCache.h), filled on
// demand by the rays themselves; rcVoxelAge (RcPrepare.cs) frees entries no
// ray has touched for kRcVoxelLifetime frames, and clears all of them when
// the probe cache resets. Entry words (kRcVoxelWords):
//   0 claim tag (0: empty)   1 check hash (0: insert in progress)
//   2 rg radiance (f16 x2)   3 b radiance (f16)
//   4 sample count           5 frame last shaded
//   6 frame last used        7 unused
#include "RcCache.h"

[vk::binding(47, 2)] RWStructuredBuffer<uint> gRcVoxels;

static const uint rcVoxelNone = 0xffffffffu;

// Facing axis of a normal: 0..5 for +x, -x, +y, -y, +z, -z.
uint rcVoxelAxis(float3 n)
{
    float3 a = abs(n);
    uint axis = (a.x >= a.y && a.x >= a.z) ? 0u : (a.y >= a.z ? 1u : 2u);
    return axis * 2u + (n[axis] < 0.0f ? 1u : 0u);
}

// The surface's entry, inserted if new. rcVoxelNone when the probe run is
// full or another thread is still inserting the same voxel (shade uncached).
uint rcVoxelFind(float3 pos, float3 normal)
{
    uint lod = uint(rcLod(pos));
    int3 cell = int3(floor(pos / (rcSpacing(lod) * kRcVoxelScale)));
    uint2 key = rcKey(cell, lod);
    uint axis = rcVoxelAxis(normal);
    uint tag = rcHash(key.x ^ rcHash(key.y ^ (axis * 0x9e3779b9u))) | 1u;
    uint check = rcHash(key.y + rcHash(key.x ^ (axis + 0x85ebca6bu))) | 1u;
    for (uint i = 0; i < kRcVoxelProbes; ++i)
    {
        uint entry = ((tag >> 1u) + i) & (kRcVoxelEntries - 1u);
        uint at = entry * kRcVoxelWords;
        uint claim = gRcVoxels[at];
        if (claim == 0u)
        {
            InterlockedCompareExchange(gRcVoxels[at], 0u, tag, claim);
            if (claim == 0u)
            {
                // Freed entries are zeroed whole (rcVoxelAge): count starts at 0.
                gRcVoxels[at + 1] = check;
                return entry;
            }
        }
        if (claim != tag) continue;
        uint found = gRcVoxels[at + 1];
        if (found == check) return entry;
        if (found == 0u) return rcVoxelNone;
    }
    return rcVoxelNone;
}

// Cached radiance of `entry`; true when it can be used without reshading.
bool rcVoxelRead(uint entry, out float3 radiance)
{
    uint at = entry * kRcVoxelWords;
    uint rg = gRcVoxels[at + 2];
    radiance = float3(f16tof32(rg), f16tof32(rg >> 16u), f16tof32(gRcVoxels[at + 3]));
    if (gRcVoxels[at + 6] != gRc.tick) gRcVoxels[at + 6] = gRc.tick;
    return rcVoxelFresh(gRcVoxels[at + 4], gRc.tick - gRcVoxels[at + 5], entry);
}

// Blend a freshly shaded sample in (running mean over the last
// kRcVoxelMaxCount samples). Concurrent writers to one entry race; the loser's
// sample is dropped, which only slows convergence.
void rcVoxelWrite(uint entry, float3 radiance)
{
    uint at = entry * kRcVoxelWords;
    uint count = min(gRcVoxels[at + 4] + 1u, kRcVoxelMaxCount);
    float3 old;
    rcVoxelRead(entry, old);
    float3 value = count > 1u ? old + (radiance - old) / float(count) : radiance;
    value = select(isfinite(value), clamp(value, 0.0f, 16.0f), float3(0));
    gRcVoxels[at + 2] = f32tof16(value.r) | (f32tof16(value.g) << 16u);
    gRcVoxels[at + 3] = f32tof16(value.b);
    gRcVoxels[at + 4] = count;
    gRcVoxels[at + 5] = gRc.tick;
}
