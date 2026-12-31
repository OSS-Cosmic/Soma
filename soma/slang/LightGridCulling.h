#pragma once

#include "HostDefinitions.h"

HOST_NAMESPACE_BEGIN

SLANG_PUBLIC inline float lightGridAbs(float value)
{
    return value < 0.0f ? -value : value;
}

// Maximum inward-plane distance over an axis-aligned cubic cell. Keep cells
// touching a plane, including roundoff from translated projection matrices.
// Scalar arithmetic is shared with headless C++ geometry regression tests.
SLANG_PUBLIC inline bool lightGridPlaneIntersectsBox(float4 plane, float3 center, float halfSize)
{
    float nx = lightGridAbs(plane.x);
    float ny = lightGridAbs(plane.y);
    float nz = lightGridAbs(plane.z);
    float support = halfSize * (nx + ny + nz);
    float upper = plane.x * center.x + plane.y * center.y + plane.z * center.z
                + plane.w + support;
    float tolerance = 1.0e-5f * (nx * (lightGridAbs(center.x) + 1.0f)
                              + ny * (lightGridAbs(center.y) + 1.0f)
                              + nz * (lightGridAbs(center.z) + 1.0f)
                              + lightGridAbs(plane.w) + support);
    return upper >= -tolerance;
}

// Rows of the world-to-texture projection used by SpotLight.sample. Its
// support is w > 0, 0 <= x <= w, 0 <= y <= w. Shading also cuts at the near
// clip plane (retail z term); the grid keeps the conservative test without
// it. Radial reach is handled separately by the grid builder.
SLANG_PUBLIC inline bool lightGridProjectionIntersectsBox(
    float4 rowX, float4 rowY, float4 rowW, float3 center, float halfSize)
{
    float4 right = float4(rowW.x - rowX.x, rowW.y - rowX.y,
                          rowW.z - rowX.z, rowW.w - rowX.w);
    float4 top = float4(rowW.x - rowY.x, rowW.y - rowY.y,
                        rowW.z - rowY.z, rowW.w - rowY.w);
    return lightGridPlaneIntersectsBox(rowW, center, halfSize)
        && lightGridPlaneIntersectsBox(rowX, center, halfSize)
        && lightGridPlaneIntersectsBox(right, center, halfSize)
        && lightGridPlaneIntersectsBox(rowY, center, halfSize)
        && lightGridPlaneIntersectsBox(top, center, halfSize);
}

// Squared distance from the point a + (b - a)·t to an axis-aligned cubic cell.
SLANG_PUBLIC inline float lightGridPointBoxDistSq(float3 a, float3 b, float t, float3 center, float halfSize)
{
    float px = a.x + (b.x - a.x) * t;
    float py = a.y + (b.y - a.y) * t;
    float pz = a.z + (b.z - a.z) * t;
    float dx = lightGridAbs(px - center.x) - halfSize; dx = dx > 0.0f ? dx : 0.0f;
    float dy = lightGridAbs(py - center.y) - halfSize; dy = dy > 0.0f ? dy : 0.0f;
    float dz = lightGridAbs(pz - center.z) - halfSize; dz = dz > 0.0f ? dz : 0.0f;
    return dx * dx + dy * dy + dz * dz;
}

// Squared distance from the segment [a, b] (a cylinder light's emitter line) to
// an axis-aligned cubic cell. The distance from a point to a convex box is
// convex along the segment, so a ternary search on t converges to the minimum;
// 16 rounds shrink the bracket to (2/3)^16 ≈ 0.15% of the segment. A degenerate
// segment (a == b) returns the plain point-to-box distance.
SLANG_PUBLIC inline float lightGridSegmentBoxDistSq(float3 a, float3 b, float3 center, float halfSize)
{
    float lo = 0.0f;
    float hi = 1.0f;
    for (int i = 0; i < 16; ++i)
    {
        float m1 = lo + (hi - lo) * (1.0f / 3.0f);
        float m2 = hi - (hi - lo) * (1.0f / 3.0f);
        if (lightGridPointBoxDistSq(a, b, m1, center, halfSize) <= lightGridPointBoxDistSq(a, b, m2, center, halfSize))
            hi = m2;
        else
            lo = m1;
    }
    float best = lightGridPointBoxDistSq(a, b, 0.5f * (lo + hi), center, halfSize);
    // The ends are checked exactly so a cell past a tube end is never overestimated.
    float ea = lightGridPointBoxDistSq(a, b, 0.0f, center, halfSize);
    float eb = lightGridPointBoxDistSq(a, b, 1.0f, center, halfSize);
    best = ea < best ? ea : best;
    return eb < best ? eb : best;
}

// Whether a handheld light's beam in front of its near clip plane may touch a
// cell. SpotLight.sample keeps that part as wide as at the plane, outside the
// projection tested above. Any beam up to 90 degrees fits in 2 * nearClip.
SLANG_PUBLIC inline bool spotNearTouchesBox(uint handheld, float nearClip, float3 position,
                                            float3 center, float halfSize)
{
    return handheld != 0u
        && lightGridPointBoxDistSq(position, position, 0.0f, center, halfSize) <= 4.0f * nearClip * nearClip;
}

// Whether a light's reach sphere may touch a cubic block of cells. The grid
// builder rejects lights per block before the exact per-cell tests, so this must
// accept every sphere sphereIntersectsGridCell accepts for a cell inside the
// block: the box is grown slightly to cover roundoff.
SLANG_PUBLIC inline bool lightGridSphereTouchesBlock(float3 center, float radius, float3 blockCenter, float halfSize)
{
    float grow = halfSize * 1.0e-3f + 1.0e-6f * (lightGridAbs(blockCenter.x) + lightGridAbs(blockCenter.y)
                                                 + lightGridAbs(blockCenter.z));
    return lightGridPointBoxDistSq(center, center, 0.0f, blockCenter, halfSize + grow) <= radius * radius;
}

HOST_NAMESPACE_END
