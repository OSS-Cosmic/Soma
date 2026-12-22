// Reinterleave quarter-resolution ambient occlusion to full resolution.
// Input is a 16-slice 2D array texture (each quarter-res pixel has 16 samples
// representing a 4x4 sub-region of full-resolution). Outputs full-resolution AO.

#include "../HostDefinitions.h"
#include "../StandardAo.h"
import StandardAmbientOcclusion;
import PerFrame.resource;

// Positive linear view depth, same layout as the AO array. Used as the
// bilateral guide so the resolve averages within a surface and not across a
// silhouette.
[vk::binding(12, 2)]
RWTexture2DArray<float> aoPreparedDepthTexture;

// Read as a storage image: it stays in GENERAL from the coarse pass.
[vk::binding(13, 2)]
RWTexture2DArray<float> aoQuarterTexture;

[vk::binding(14, 2)]
RWTexture2D<float> aoTexture;

// Resolve footprint, in full-resolution pixels either side of the centre. The
// deinterleave gives each of the 16 pixels in a 4x4 block its own sample
// rotation, so the noise has a period of one block; a radius of 2 covers a full
// period on both axes and averages the rotations out. A smaller radius leaves
// visible speckle, a larger one costs taps for little extra smoothing.
static const int RESOLVE_RADIUS = kStandardAoResolveRadius;
static const int TILE = int(kStandardAoResolveGroup) + 2 * RESOLVE_RADIUS;
groupshared float tileDepth[TILE * TILE];
groupshared float tileAO[TILE * TILE];

// How far apart two view depths may be, as a fraction of the centre depth,
// before they stop being treated as the same surface. Relative rather than
// absolute because view depth is linear: a fixed epsilon that behaves at one
// metre bleeds across silhouettes at twenty.
static const float DEPTH_TOLERANCE = 0.02f;

[shader("compute")]
[numthreads(kStandardAoResolveGroup, kStandardAoResolveGroup, 1)]
void csMain(uint3 pixel : SV_DispatchThreadID, uint3 local : SV_GroupThreadID,
            uint index : SV_GroupIndex)
{
    int2 size = int2(gPerFrame.viewportSize.xy);
    int2 origin = int2(pixel.xy - local.xy) - RESOLVE_RADIUS;
    // Include the halo even for partial groups. All lanes reach the barrier.
    for (uint i = index; i < uint(TILE * TILE); i += kStandardAoResolveGroup * kStandardAoResolveGroup)
    {
        int2 offset = int2(i % TILE, i / TILE);
        uint2 p = uint2(clamp(origin + offset, int2(0), size - 1));
        uint3 src = uint3(standardAoPixelQuarter(p), standardAoPixelSlice(p));
        tileDepth[i] = aoPreparedDepthTexture[src];
        tileAO[i] = aoQuarterTexture[src];
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(pixel.xy >= uint2(size))) return;

    int center = (int(local.y) + RESOLVE_RADIUS) * TILE + int(local.x) + RESOLVE_RADIUS;
    float centerDepth = tileDepth[center];
    float allowed = max(max(centerDepth, 1e-4f) * DEPTH_TOLERANCE, 1e-6f);
    float aoSum = 0.0f;
    float weightSum = 0.0f;
    [unroll]
    for (int dy = -RESOLVE_RADIUS; dy <= RESOLVE_RADIUS; ++dy)
    [unroll]
    for (int dx = -RESOLVE_RADIUS; dx <= RESOLVE_RADIUS; ++dx)
    {
        int tap = center + dy * TILE + dx;
        float weight = saturate(1.0f - abs(tileDepth[tap] - centerDepth) / allowed);
        if (weight <= 0.0f) continue;
        aoSum += tileAO[tap] * weight;
        weightSum += weight;
    }
    aoTexture[pixel.xy] = saturate(weightSum > 0.0f ? aoSum / weightSum : tileAO[center]);
}
