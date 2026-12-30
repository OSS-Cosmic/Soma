#include "RcWork.h"

// Cache diffuse irradiance for a 4x4 octahedral grid of surface normals.
// Reuse the merged directional samples across all sixteen convolutions.
groupshared float4 samples[16]; // a: rcMergedWeight
groupshared float qualities[16];
groupshared float4 directions[16];
// Light visibility (RcTypes.h): each lane's bin and directional light.
groupshared uint visibility[16];
groupshared uint sunVisibility[16];

[shader("compute")]
[numthreads(16,1,1)]
void rcGather(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    if (group.x >= gRcCache[rcStats()]) return;
    uint slot = gRcCache[rcActive(group.x)];
    float3 v = rcDecode((float2(lane&3u,lane>>2u)+0.5f)*0.25f);
    float inv = rsqrt(dot(v,v));
    directions[lane] = float4(v*inv,inv*inv*inv);
    uint2 merged = rcDirLoad(2*(rcDirOffset(slot,0)+lane)+1).zw;
    samples[lane] = float4(rcUnpack(merged).rgb,rcMergedWeight(rcMergedBits(merged)));
    qualities[lane] = rcMergedQuality(rcMergedBits(merged));
    // Two bins share a history word, so each lane folds its own and the even
    // lanes write the pair after the barrier.
    uint vis = rcVis(slot);
    bool claimed = gRcCache[slot*8+7] <= 2u;
    visibility[lane] = rcVisBlend((gRcCache[vis+kRcVisHistoryAt+lane/2u] >> (16u*(lane&1u))) & 65535u,
                                  gRcCache[vis+lane],claimed);
    gRcCache[vis+lane] = 0u;
    sunVisibility[lane] = 0u;
    if (lane < kRcVisSuns)
    {
        sunVisibility[lane] = rcVisBlend((gRcCache[vis+kRcVisSunHistoryAt] >> (16u*lane)) & 65535u,
                                         gRcCache[vis+kRcVisBins+lane],claimed);
        gRcCache[vis+kRcVisBins+lane] = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    if ((lane & 1u) == 0u)
        gRcCache[vis+kRcVisHistoryAt+lane/2u] = visibility[lane] | (visibility[lane+1u] << 16u);
    if (lane == 0u)
    {
        gRcCache[vis+kRcVisSunHistoryAt] = sunVisibility[0] | (sunVisibility[1] << 16u);
        // Mean normal of the surfaces that fed the probe (rcVisAgreement).
        uint count = gRcCache[vis+kRcVisNormalAt+1u];
        uint held = claimed ? 0u : gRcCache[vis+kRcVisNormalAt+2u];
        if (count > 0u)
        {
            float3 mean = rcVisNormalMean(gRcCache[vis+kRcVisNormalAt],count);
            held = rcVisNormalPack(held == 0u ? mean : lerp(rcVisNormalUnpack(held),mean,0.25f));
        }
        gRcCache[vis+kRcVisNormalAt+2u] = held;
        gRcCache[vis+kRcVisNormalAt] = 0u;
        gRcCache[vis+kRcVisNormalAt+1u] = 0u;
    }
    float4 result = float4(0);
    float total = 0;
    for (uint i=0; i<16; ++i)
    {
        float w = saturate(dot(directions[lane].xyz,directions[i].xyz))*directions[i].w;
        total += w;
        result += w*samples[i].a*float4(samples[i].rgb,1);
    }
    uint2 packed = rcPack(float4(result.rgb/max(result.a,1e-5f),result.a/total));
    uint at = rcIrr(slot)+2*lane;
    gRcCache[at] = packed.x;
    gRcCache[at+1] = packed.y;
    if (lane == 0)
    {
        // Ray budget class (rcProbeClass): mean history of the cells rays reach.
        float quality = 0, fed = 0;
        for (uint j=0; j<16; ++j)
        {
            float q = qualities[j];
            if (q > 0) { quality += q; fed += 1; }
        }
        uint previous = gRcCache[slot*8+6];
        bool disturbed = gRcCache[slot*8+7] <= 2u || (previous & kRcProbeChanged) != 0u;
        gRcCache[slot*8+6] = rcProbeClass(previous,quality/max(fed,1.0f),rcMergeCap(0u),disturbed);
    }
}
