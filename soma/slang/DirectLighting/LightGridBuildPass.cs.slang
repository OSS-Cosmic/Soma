#include "BindlessAccess.h"
// LightGridBuildPass — builds the coarse, camera-centered world-space light
// grid used by the Standard lighting passes and the radiance cascades.
//
//   binLights : ONE THREAD PER CELL, one group per 4x4x4 block. The group drops
//               the lights that cannot reach its block, then each cell walks
//               the rest of every light type's stable SLOT CAPACITY (gPerFrame.{point,spot,area}LightCount are
//               host high-water slot counts, sparse — zeroed holes have radius 0
//               and are skipped) and keeps the TOP-kLightsPerCellMax lights by
//               estimated maximum contribution within the cell, writing both the
//               packed light id (packLightId(type, slot) — the same value
//               getLight() decodes, so a reservoir's persisted id stays valid
//               across frames) and a sampling CDF. The cell owns its count +
//               list slots, so there are no atomics, no inter-thread contention,
//               and the per-cell count is written unconditionally (no host
//               zero-clear).
//
// Per-cell gather (vs the old per-light scatter): work is uniform across threads
// — a single large light can't stall a whole wave. The light reach is precomputed
// on the host (pl/sl.radius), and the sphere/cell test compares squared distance,
// so the inner loop has no sqrt. Point lights are omnidirectional so the reach
// sphere is exact; spotlights additionally get an angular cull matching
// SpotLight.sample: a rectangular projection for gobos, or a circular cone for
// analytic spots. Binning stays conservative, including wide gobos and
// projection corners.
//
// TOP-K, NOT FIRST-K. The cap used to drop whatever came last in index order,
// which is arbitrary with respect to how much a light actually matters here.
// Now each candidate gets a cheap contribution estimate over the cell and
// the list keeps the best K, sorted descending, with a running CDF in
// gLightGridWeight. That buys two things:
//   * the one-sample NEE in PathTraceCommon can importance-sample the cell
//     (pdf = w_i / wTotal) instead of picking uniformly (pdf = 1/count). With a
//     uniform pick the odds of drawing the light that matters are 1/count, and
//     every miss still pays a full BVH shadow-ray traversal — which is how light
//     density turned into frame time without adding a single ray;
//   * K can be small (8 instead of 128), so the enumerating walkers
//     (buildDirectReservoir, the probe) get shorter lists and the two grid
//     buffers drop from 16 MB to 1 MB each.
// The dropped tail is by construction the dimmest lights at this cell, so K is a
// quality knob rather than a correctness cliff.
//
// Cell positions are relative to gPerFrame.lightGridOriginW (the camera snapped
// to a whole cell), NOT raw posW — see the SceneConstants comment. getCellLights
// must use the same origin or it reads a cell this pass filled for another one.
//
// Dispatched each frame in cStandardRenderer::Draw ahead of every consumer of
// the grid, followed by a storage-write barrier.

#include "../Constants.h"
#include "../LightGridBlocks.h"

import bindless;
import SceneTypes;
import Scene;                   // packLightId / kLightType* / LightChange.h helpers
import ILight;                  // lightReachWindow (same window ILight.sample shades with)
import PerFrame.resource;
import Grid;                    // gridUnflattenCellIndex / sphereIntersectsGridCell

// Bounded top-K list, kept sorted descending by weight. K is small and the
// arrays are indexed only by unrolled loop counters, so this stays in registers.
struct TopK
{
    float w[kLightsPerCellMax];
    uint  id[kLightsPerCellMax];
    uint  count;
    bool  saturated;   // a positive-weight candidate arrived with the list full

    [mutating]
    void init() { count = 0u; saturated = false; [unroll] for (uint i = 0u; i < kLightsPerCellMax; ++i) { w[i] = 0.f; id[i] = 0u; } }

    // Insertion sort against the current tail. A candidate that can't beat the
    // weakest kept light when the list is full is rejected without touching it.
    // Fully unrolled, so every array index is a compile-time constant and the
    // whole thing stays in registers rather than spilling to scratch.
    [mutating]
    void insert(uint lightId, float weight)
    {
        if (weight <= 0.f) return;
        if (count == kLightsPerCellMax) saturated = true;   // something gets dropped
        if (count == kLightsPerCellMax && weight <= w[kLightsPerCellMax - 1u]) return;

        uint last = min(count, kLightsPerCellMax - 1u);   // slot the new entry may land in
        bool placed = false;
        [unroll]
        for (uint i = kLightsPerCellMax - 1u; i > 0u; --i)
        {
            if (i > last || placed) continue;   // past the live tail, or already seated
            if (w[i - 1u] < weight) { w[i] = w[i - 1u]; id[i] = id[i - 1u]; }   // shift down
            else                    { w[i] = weight;    id[i] = lightId; placed = true; }
        }
        if (!placed) { w[0] = weight; id[0] = lightId; }   // new maximum
        count = min(count + 1u, kLightsPerCellMax);
    }
};

// How much of the cell's lighting moved since last frame (LightChange.h).
// Summed over every light that reaches the cell, not just the kept top-K: a
// light that switches on can enter the list and push one out in the same frame.
struct CellChange
{
    float sumDelta;
    float sumCur;
    float sumPrev;

    [mutating]
    void init() { sumDelta = 0.f; sumCur = 0.f; sumPrev = 0.f; }

    [mutating]
    void add(float weight, float prevWeight)
    {
        sumDelta += abs(weight - prevWeight);
        sumCur   += weight;
        sumPrev  += prevWeight;
    }

    float fraction() { return lightChangeFraction(sumDelta, sumCur, sumPrev); }
};

// Cheap estimate of how much this light contributes anywhere in the cell, used
// only to rank, to build the sampling pdf and to measure lighting change — it
// never scales radiance, so it can be crude. Mirrors the shape of ILight.sample
// (windowed softened inverse-square on the brightest channel) at the nearest
// point of the cell. `power` is lightChangePower's brightest channel ×
// intensity, so last frame's weight comes from the stamped prevPower /
// prevRadius. The source-radius term already prevents singularities. Using the
// centre or flooring distance to the cell radius can zero lights that
// illuminate part of the cell, even when there is room for them in the list.
// `halfSpan`: the emitter's half size; the distance is taken from its edge.
float cellLightWeight(float3 lightPos, float halfSpan, float power, float radius, float3 cellCenter)
{
    if (radius <= 0.f)
        return 0.f;
    float3 delta = max(abs(lightPos - cellCenter) - kLightGridUnit * 0.5f,
                       float3(0.0f));
    float d = max(length(delta) - halfSpan, 0.f);
    return power * lightReachWindow(d, radius) / (d * d + kPointLightSourceRadiusSq);
}

// Point/spot weight on the same radial model the shading uses.
float cellPointLightWeight(float3 lightPos, float power, float radius, float falloff, float3 cellCenter,
                           float3 maskCenter, float3 maskHalfExtent)
{
    if (radius <= 0.f)
        return 0.f;
    if (!lightMaskOverlapsBox(cellCenter, float3(kLightGridUnit * 0.5f), maskCenter, maskHalfExtent))
        return 0.f; // cell is outside the light's mask box: nothing lit here
    float3 delta = max(abs(lightPos - cellCenter) - kLightGridUnit * 0.5f, float3(0.0f));
    return power * pointLightAtten(length(delta), radius, falloff);
}

// Cylinder (tube) light weight: the same radial model, measured from the
// nearest point of the tube segment to the cell, which is what PointLight.sample
// shades from. halfLength <= 0 is the plain point-light weight.
float cellTubeLightWeight(float3 lightPos, float3 axis, float halfLength, float power, float radius, float falloff,
                          float3 cellCenter, float3 maskCenter, float3 maskHalfExtent)
{
    if (halfLength <= 0.f)
        return cellPointLightWeight(lightPos, power, radius, falloff, cellCenter, maskCenter, maskHalfExtent);
    if (radius <= 0.f)
        return 0.f;
    if (!lightMaskOverlapsBox(cellCenter, float3(kLightGridUnit * 0.5f), maskCenter, maskHalfExtent))
        return 0.f;
    float d2 = lightGridSegmentBoxDistSq(lightPos - axis * halfLength, lightPos + axis * halfLength,
                                         cellCenter, kLightGridUnit * 0.5f);
    return power * pointLightAtten(sqrt(d2), radius, falloff);
}

float lightMaxChannel(float3 c) { return max(c.x, max(c.y, c.z)); }

// Survivors of the block test, one bit per slot (LightGridBlocks.h).
groupshared uint gsPointMask[kLightBlockMaskWords];
groupshared uint gsSpotMask[kLightBlockMaskWords];
groupshared uint gsAreaMask[kLightBlockMaskWords];

[numthreads(4, 4, 4)]
void binLights(uint3 groupId: SV_GroupID, uint3 inGroup: SV_GroupThreadID, uint threadIndex: SV_GroupIndex)
{
    // This coarse dispatch names world-space light-grid cells, not screen
    // pixels. It never indexes gPackedHitInfo, reconstructs a camera ray, or
    // produces a UV for NRD, so no primary-raster jitter or own-grid offset
    // applies here.
    // The dispatch is one row of groups, one per block.
    const uint blocksPerAxis = kLightGridDim / kLightBlockDim;
    uint3  block   = uint3(groupId.x % blocksPerAxis, (groupId.x / blocksPerAxis) % blocksPerAxis,
                           groupId.x / (blocksPerAxis * blocksPerAxis));
    int3   cellPos = int3(block * kLightBlockDim + inGroup) - int(kLightGridDim / 2u);
    uint   flat    = gridFlattenCellIndex(cellPos, kLightGridDim);
    // Snapped origin, shared with getCellLights — never raw gPerFrame.posW.
    float3 gridOrigin = gPerFrame.lightGridOriginW;
    float3 cellCenter = cellPos * kLightGridUnit + gridOrigin;
    uint   nPoint  = gPerFrame.pointLightCount;   // per-type slot capacities (sparse, zeroed holes)
    uint   nSpot   = gPerFrame.spotLightCount;
    uint   nArea   = gPerFrame.areaLightCount;

    float3 blockCenter = (float3(int3(block * kLightBlockDim) - int(kLightGridDim / 2u)) + 0.5f * float(kLightBlockDim - 1u))
                       * kLightGridUnit + gridOrigin;
    const float blockHalf = 0.5f * float(kLightBlockDim) * kLightGridUnit;
    if (threadIndex < kLightBlockMaskWords)
    {
        gsPointMask[threadIndex] = 0u;
        gsSpotMask[threadIndex]  = 0u;
        gsAreaMask[threadIndex]  = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i = threadIndex; i < min(nPoint, kLightBlockMaskBits); i += 64u)
    {
        PointLight pl = gPointLights[i];
        float reach = max(pl.radius, pl.prevRadius);
        if (reach > 0.f && lightGridSphereTouchesBlock(pl.position, reach + pl.shapeHalfSpan(), blockCenter, blockHalf))
            InterlockedOr(gsPointMask[i >> 5u], 1u << (i & 31u));
    }
    for (uint i = threadIndex; i < min(nSpot, kLightBlockMaskBits); i += 64u)
    {
        SpotLight sl = gSpotLights[i];
        float reach = max(sl.radius, sl.prevRadius);
        if (reach > 0.f && lightGridSphereTouchesBlock(sl.position, reach, blockCenter, blockHalf))
            InterlockedOr(gsSpotMask[i >> 5u], 1u << (i & 31u));
    }
    for (uint i = threadIndex; i < min(nArea, kLightBlockMaskBits); i += 64u)
    {
        RectLight al = gAreaLights[i];
        float reach = max(al.radius, al.prevRadius);
        if (reach > 0.f && lightGridSphereTouchesBlock(al.position, reach + al.shapeHalfSpan(), blockCenter, blockHalf))
            InterlockedOr(gsAreaMask[i >> 5u], 1u << (i & 31u));
    }
    GroupMemoryBarrierWithGroupSync();

    TopK top;
    top.init();
    CellChange change;
    change.init();

    // Point lights — omnidirectional, reach sphere is exact.
    for (uint p = nextBlockLight(gsPointMask, 0u, nPoint); p < nPoint; p = nextBlockLight(gsPointMask, p + 1u, nPoint))
    {
        PointLight pl = gPointLights[p];
        // Radius 0 ⇒ invisible / dim-to-skip / unused slot hole. A light that
        // was lit last frame is still visited so its loss counts as change.
        float reach = max(pl.radius, pl.prevRadius);
        if (reach <= 0.f)
            continue;
        // A tube reaches `reach` from any point of its segment: the bounding
        // sphere grows by half the length (the weight below does the exact test).
        // A box emitter reaches `reach` from anywhere inside it: approximate it as
        // a tube along its X axis with its half diagonal as the half length
        // (conservative for the bin test; the weight only ranks lights).
        float halfLength = pl.shapeHalfSpan();
        if (!sphereIntersectsGridCell(pl.position, reach + halfLength, cellPos, gridOrigin, kLightGridDim, kLightGridUnit))
            continue;
        float w = cellTubeLightWeight(pl.position, pl.shapeAxisX, halfLength, lightMaxChannel(pl.color) * pl.intensity, pl.radius, pl.falloff, cellCenter, pl.maskCenter, pl.maskHalfExtent);
        if (pl.radius > 0.f)
            top.insert(packLightId(kLightTypePoint, p), w);
        change.add(w, cellTubeLightWeight(pl.position, pl.shapeAxisX, halfLength, pl.prevPower, pl.prevRadius, pl.falloff, cellCenter, pl.maskCenter, pl.maskHalfExtent));
    }

    // Spot lights — reach sphere + the shading path's angular footprint.
    for (uint s = nextBlockLight(gsSpotMask, 0u, nSpot); s < nSpot; s = nextBlockLight(gsSpotMask, s + 1u, nSpot))
    {
        SpotLight sl = gSpotLights[s];
        float reach = max(sl.radius, sl.prevRadius);
        if (reach <= 0.f)
            continue;
        if (!sphereIntersectsGridCell(sl.position, reach, cellPos, gridOrigin, kLightGridDim, kLightGridUnit))
            continue;
        // Gobo and retail (spotFalloffPow) spots shade over the projected
        // rectangle, which an Aspect != 1 widens past the circular cone.
        if (spotNearTouchesBox(sl.handheld, sl.nearClip, sl.position, cellCenter, kLightGridUnit * 0.5f))
        {
            // The handheld beam's near part, outside its projection.
        }
        else if (sl.goboTextureIndex != kInvalidTextureIndex || sl.spotFalloffPow > 0.f)
        {
            if (!projectionIntersectsGridCell(sl.viewProjection, cellPos, gridOrigin,
                                              kLightGridDim, kLightGridUnit))
                continue;
        }
        else if (!coneIntersectsGridCell(sl.position, sl.direction, sl.cosOuterAngle,
                                         cellPos, gridOrigin, kLightGridDim, kLightGridUnit))
        {
            continue;
        }
        // The conservative footprint test above owns angular rejection. A
        // centre-only cone weight would drop partially illuminated cells.
        float w = cellPointLightWeight(sl.position, lightMaxChannel(sl.color) * sl.intensity, sl.radius, sl.falloff, cellCenter, sl.maskCenter, sl.maskHalfExtent);
        if (sl.radius > 0.f)
            top.insert(packLightId(kLightTypeSpot, s), w);
        change.add(w, cellPointLightWeight(sl.position, sl.prevPower, sl.prevRadius, sl.falloff, cellCenter, sl.maskCenter, sl.maskHalfExtent));
    }

    // Area lights — planar emitters; the reach sphere is a conservative bound
    // (the exact rect + barn-door cull stays in RectLight.sample).
    for (uint a = nextBlockLight(gsAreaMask, 0u, nArea); a < nArea; a = nextBlockLight(gsAreaMask, a + 1u, nArea))
    {
        RectLight al = gAreaLights[a];
        float reach = max(al.radius, al.prevRadius);
        if (reach <= 0.f)
            continue;
        if (!lightMaskOverlapsBox(cellCenter, float3(kLightGridUnit * 0.5f), al.maskCenter, al.maskHalfExtent))
            continue; // cell outside the light's mask box
        // The panel reaches `reach` from anywhere on it.
        float halfSpan = al.shapeHalfSpan();
        if (!sphereIntersectsGridCell(al.position, reach + halfSpan, cellPos, gridOrigin, kLightGridDim, kLightGridUnit))
            continue;
        // RectLight.sample divides intensity by the emitter area (UE semantics),
        // so rank on the same quantity or a large panel outranks everything.
        float area = max(al.width * al.height * (al.disk != 0u ? 0.78539816f : 1.0f), 1.0e-4f);
        float w = cellLightWeight(al.position, halfSpan, lightMaxChannel(al.color) * al.intensity / area, al.radius, cellCenter);
        if (al.radius > 0.f)
            top.insert(packLightId(kLightTypeArea, a), w);
        change.add(w, cellLightWeight(al.position, halfSpan, al.prevPower, al.prevRadius, cellCenter));
    }

    // Publish the list plus its running CDF. Entry k holds the sum over 0..k, so
    // the last valid entry is the total and a pick is a scan for the first entry
    // >= u * total. Writing the CDF rather than raw weights keeps the sampler
    // branch-free and saves it a second pass to find the total.
    float running = 0.f;
    for (uint k = 0u; k < top.count; ++k)
    {
        running += top.w[k];
        BINDLESS_LIGHT_GRID_LIST(flat * kLightsPerCellMax + k)   = top.id[k];
        BINDLESS_LIGHT_GRID_WEIGHT(flat * kLightsPerCellMax + k) = running;
    }

    // Every cell written → no host clear. The change fraction rides in the
    // spare high bits; readers unpack through getCellLights.
    BINDLESS_LIGHT_GRID_COUNT(flat) = lightGridMarkSaturated(
        lightGridPackCount(top.count, change.fraction()), top.saturated);
}
