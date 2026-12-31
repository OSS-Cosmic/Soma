#pragma once

#include "HostDefinitions.h"

HOST_NAMESPACE_BEGIN

// An area light with a Beam Spread (RectLight.beamTan > 0) shines like a window
// with a sun behind it: parallel light, softened by the spread angle, that does
// not fade with the square of the distance. A point sees the sun as a disk of
// radius depth * beamTan on the panel, straight up the beam from it; the part of
// that disk on the panel is what lights it.
//
// Points are in the panel's frame (RectLight.toLightLocal): x along its width, y
// along its height, z out of its lit side. Scalar arithmetic, shared with the C++
// tests (tests/graphics/area_light_beam.cpp).

// Keeps a point on the panel itself from dividing by zero.
SHARED_CONST float kAreaBeamMinBlur = 1.0e-4f;

// The part of the panel a point sees. centerX/Y and halfX/Y span a rectangle, or
// for a disk panel an ellipse, on the panel; coverage is the visible share of the
// sun, 0 outside the beam.
SLANG_PUBLIC struct AreaBeam
{
    SLANG_PUBLIC float centerX;
    SLANG_PUBLIC float centerY;
    SLANG_PUBLIC float halfX;
    SLANG_PUBLIC float halfY;
    SLANG_PUBLIC float coverage;
};

SLANG_PUBLIC inline float areaBeamMin(float a, float b) { return a < b ? a : b; }
SLANG_PUBLIC inline float areaBeamMax(float a, float b) { return a > b ? a : b; }
SLANG_PUBLIC inline float areaBeamAbs(float a) { return a < 0.0f ? -a : a; }

// `radial` is the length of (x / half width, y / half height): the square root is
// the caller's, which C++ and Slang spell differently. Only a disk reads it.
SLANG_PUBLIC inline AreaBeam areaBeamAt(float x, float y, float z, float radial, float width,
                                        float height, float beamTan, bool disk)
{
    AreaBeam beam;
    beam.centerX = 0.0f;
    beam.centerY = 0.0f;
    beam.halfX = 0.0f;
    beam.halfY = 0.0f;
    beam.coverage = 0.0f;
    float hw = 0.5f * width, hh = 0.5f * height;
    if (!(z > 0.0f) || !(hw > 0.0f) || !(hh > 0.0f)) return beam;
    float blur = areaBeamMax(z * beamTan, kAreaBeamMinBlur);
    if (disk)
    {
        // On the unit circle, along the radius through the point. Measured with
        // the longer half axis, so the beam stays inside areaBeamTouchesBox; an
        // oval's edge is tighter across its short side for it.
        float r = blur / areaBeamMax(hw, hh);
        float lo = areaBeamMax(radial - r, -1.0f), hi = areaBeamMin(radial + r, 1.0f);
        if (!(hi > lo)) return beam;
        float middle = 0.5f * (lo + hi), extent = 0.5f * (hi - lo);
        float scale = radial > 1.0e-6f ? middle / radial : 0.0f;
        beam.centerX = x * scale;
        beam.centerY = y * scale;
        beam.halfX = hw * extent;
        beam.halfY = hh * extent;
        // Across the radius a sun wider than the panel shows past both sides.
        beam.coverage = extent / r * areaBeamMin(1.0f, 1.0f / r);
        return beam;
    }
    float loX = areaBeamMax(x - blur, -hw), hiX = areaBeamMin(x + blur, hw);
    float loY = areaBeamMax(y - blur, -hh), hiY = areaBeamMin(y + blur, hh);
    if (!(hiX > loX) || !(hiY > loY)) return beam;
    beam.centerX = 0.5f * (loX + hiX);
    beam.centerY = 0.5f * (loY + hiY);
    beam.halfX = 0.5f * (hiX - loX);
    beam.halfY = 0.5f * (hiY - loY);
    beam.coverage = (beam.halfX / blur) * (beam.halfY / blur);
    return beam;
}

// Pattern Blur (RectLight.patternTan > 0): the source texture is projected over
// the whole beam, widening with it, and keeps its own sharpness. This is the size
// of the texture at `depth` along one side of the panel. `edge` is the half
// extent the soft edge is measured with: that side's own, or for a disk panel the
// longer one (areaBeamAt).
SLANG_PUBLIC inline float areaBeamPatternExtent(float extent, float edge, float depth, float beamTan)
{
    float grow = areaBeamMax(depth, 0.0f) * beamTan / areaBeamMax(edge, 1.0e-6f);
    return extent * (1.0f + grow);
}

// Whether the beam may reach an axis-aligned cubic cell. `offset` is the cell's
// centre from the panel's. Conservative: the box around the beam, as wide as the
// beam is at the cell's far end. The light's reach is tested by the caller.
SLANG_PUBLIC inline bool areaBeamTouchesBox(float3 offset, float halfSize, float3 right, float3 up,
                                            float3 normal, float width, float height, float beamTan)
{
    float x = areaBeamAbs(offset.x * right.x + offset.y * right.y + offset.z * right.z);
    float y = areaBeamAbs(offset.x * up.x + offset.y * up.y + offset.z * up.z);
    float z = offset.x * normal.x + offset.y * normal.y + offset.z * normal.z;
    float growX = halfSize * (areaBeamAbs(right.x) + areaBeamAbs(right.y) + areaBeamAbs(right.z));
    float growY = halfSize * (areaBeamAbs(up.x) + areaBeamAbs(up.y) + areaBeamAbs(up.z));
    float growZ = halfSize * (areaBeamAbs(normal.x) + areaBeamAbs(normal.y) + areaBeamAbs(normal.z));
    float tolerance = 1.0e-3f + 1.0e-5f * (x + y + areaBeamAbs(z));
    float farZ = z + growZ + tolerance;
    if (!(farZ > 0.0f)) return false;
    float blur = farZ * beamTan + kAreaBeamMinBlur + tolerance;
    return x <= 0.5f * width + growX + blur && y <= 0.5f * height + growY + blur;
}

HOST_NAMESPACE_END
