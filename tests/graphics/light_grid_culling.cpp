#include "../../soma/slang/LightGridCulling.h"
#include "utest.h"

#include <cmath>
#include <initializer_list>

namespace {
using hpl::float3;
using hpl::float4;

float3 Add(float3 a, float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
float3 Scale(float3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(float3 a, float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Projection {
  float3 apex, right, up, forward;
  float halfWidth, halfHeight;
  float4 rowX, rowY, rowW;

  // Construct points from independent geometric FOV/aspect bounds, rather
  // than using the culling planes as the oracle for acceptance.
  float3 Point(float u, float v, float depth) const {
    return Add(apex, Add(Scale(forward, depth),
        Add(Scale(right, u * halfWidth * depth), Scale(up, v * halfHeight * depth))));
  }
  bool Intersects(float3 center, float halfSize) const {
    return hpl::lightGridProjectionIntersectsBox(rowX, rowY, rowW, center, halfSize);
  }
};

Projection MakeProjection(float fov, float aspect, float yaw, float pitch,
                          float3 apex) {
  Projection p{};
  p.apex = apex;
  p.right = {std::cos(yaw), 0, -std::sin(yaw)};
  p.up = {std::sin(yaw) * std::sin(pitch), std::cos(pitch),
          std::cos(yaw) * std::sin(pitch)};
  p.forward = {std::sin(yaw) * std::cos(pitch), -std::sin(pitch),
               std::cos(yaw) * std::cos(pitch)};
  p.halfHeight = std::tan(fov * 0.5f);
  p.halfWidth = aspect * p.halfHeight;
  auto row = [apex](float3 n) { return float4(n.x, n.y, n.z, -Dot(n, apex)); };
  p.rowX = row(Add(Scale(p.right, 0.5f / p.halfWidth), Scale(p.forward, 0.5f)));
  p.rowY = row(Add(Scale(p.up, -0.5f / p.halfHeight), Scale(p.forward, 0.5f)));
  p.rowW = row(p.forward);
  return p;
}

void CheckOldArchives(int *utest_result) {
  constexpr float unit = 62.5f / 32.0f;
  constexpr float fov = 0.872665f;
  const auto p = MakeProjection(fov, 2.0f, 0, 0, float3(0));
  const float3 point(8, 0, 10);
  const float oldConeDistance = std::cos(fov * 0.5f) * 8 - std::sin(fov * 0.5f) * 10;
  ASSERT_TRUE_MSG(point.x < 10 * p.halfWidth &&
                      std::sqrt(Dot(point, point)) < 17.068f,
                  "Old Archives witness lies inside gobo and reach");
  ASSERT_TRUE_MSG(oldConeDistance > unit * std::sqrt(3.0f) * 0.5f,
                  "old circular cull incorrectly rejects witness cell");
  ASSERT_TRUE_MSG(p.Intersects(point, unit * 0.5f),
                  "rectangular cull retains witness cell");
}

void CheckBoundaries(int *utest_result) {
  for (float scale : {0.0001f, 1.0f, 10000.0f}) {
    const float4 plane(scale, 0, 0, -1001 * scale);
    ASSERT_TRUE_MSG(hpl::lightGridPlaneIntersectsBox(
                        plane, float3(1000, 0, 0), 1),
                    "translated touching box retained at every plane scale");
    ASSERT_FALSE_MSG(hpl::lightGridPlaneIntersectsBox(
                         plane, float3(998, 0, 0), 1),
                     "fully outside box rejected at every plane scale");
  }
  const auto p = MakeProjection(0.872665f, 2, 0, 0, float3(0));
  ASSERT_FALSE_MSG(p.Intersects(float3(0, 0, -4), 0.5f), "box behind apex rejected");
  ASSERT_TRUE_MSG(p.Intersects(float3(0), 0.1f), "box crossing apex retained");
  ASSERT_FALSE_MSG(p.Intersects(p.Point(4, 0, 10), 0.1f), "box outside horizontal side rejected");
  ASSERT_FALSE_MSG(p.Intersects(p.Point(0, -4, 10), 0.1f), "box outside vertical side rejected");
  ASSERT_TRUE_MSG(p.Intersects(p.Point(0, 0, 0.001f), 0), "no unintended near clip");
  ASSERT_TRUE_MSG(p.Intersects(p.Point(0, 0, 500), 0), "no unintended far clip");
}

void CheckCameraSweeps(int *utest_result) {
  constexpr float unit = 62.5f / 32.0f;
  const float edges[] = {-1, -0.999f, -0.5f, 0, 0.5f, 0.999f, 1};
  unsigned checked = 0;
  for (float aspect : {0.5f, 1.0f, 2.0f, 4.0f})
  for (float fov : {0.872665f, 1.65806f})
  for (float yaw : {0.0f, 0.7f, 1.13446f})
  for (float3 apex : {float3(8.5f, 1.25f, 10.5f), float3(1000, -500, 900)}) {
    const auto p = MakeProjection(fov, aspect, yaw, yaw * 0.6f, apex);
    for (float depth : {0.05f, 1.0f, 5.0f, 10.0f, 16.0f})
    for (float u : edges)
    for (float v : edges) {
      const float3 point = p.Point(u, v, depth);
      const float3 relative = Add(point, Scale(apex, -1));
      if (Dot(relative, relative) >= 17.068f * 17.068f) continue;
      // Move the camera-centered grid through one whole cell on each axis.
      // Stagger Y and Z so edges/corners see different rounding combinations.
      for (int step = 0; step <= 32; ++step) {
        const float3 camera = Add(apex, float3(unit * step / 32,
            unit * ((step * 7) % 33) / 32, unit * ((step * 13) % 33) / 32));
        const float3 cell(std::nearbyint((point.x - camera.x) / unit),
                          std::nearbyint((point.y - camera.y) / unit),
                          std::nearbyint((point.z - camera.z) / unit));
        const float3 center = Add(camera, Scale(cell, unit));
        ASSERT_TRUE_MSG(std::fabs(cell.x) < 16 && std::fabs(cell.y) < 16 &&
                            std::fabs(cell.z) < 16,
                        "sweep stays inside grid coverage");
        ASSERT_TRUE_MSG(p.Intersects(center, unit * 0.5f),
                        "illuminated point's cell retained across camera movement");
        ++checked;
      }
    }
  }
  ASSERT_GT_MSG(checked, 100000u,
                "camera sweep covers projection interiors, edges and corners");
}
} // namespace

UTEST(LightGridCulling, OldArchives) { CheckOldArchives(utest_result); }
UTEST(LightGridCulling, Boundaries) { CheckBoundaries(utest_result); }
// SpotLight.sample keeps the handheld beam as wide before its near clip plane as
// at it, outside the projection: every cell of that part must keep the light.
UTEST(LightGridCulling, HandheldNearBeam) {
  constexpr float nearClip = 0.2f;
  constexpr float unit = 62.5f / 32.0f;
  int outside = 0;
  for (float fov : {1.134464f, 1.570796f})
  for (float yaw : {0.0f, 0.7f, 2.5f}) {
    const auto p = MakeProjection(fov, 1.0f, yaw, yaw * 0.6f, float3(3, 1, -7));
    for (float u : {-1.0f, 0.0f, 1.0f})
    for (float v : {-1.0f, 0.0f, 1.0f})
    for (float depth : {0.01f, 0.1f, 0.2f}) {
      // The beam's edge at the plane, moved back to `depth`.
      const float3 point = Add(p.Point(u, v, nearClip), Scale(p.forward, depth - nearClip));
      ASSERT_TRUE_MSG(hpl::spotNearTouchesBox(1u, nearClip, p.apex, point, 0.0f),
                      "a point of the near beam keeps the light");
      outside += !p.Intersects(point, 0.0f);
    }
    ASSERT_FALSE(hpl::spotNearTouchesBox(0u, nearClip, p.apex, p.apex, unit * 0.5f));
    ASSERT_FALSE(hpl::spotNearTouchesBox(1u, nearClip, p.apex, Add(p.apex, float3(3, 0, 0)), unit * 0.5f));
  }
  ASSERT_GT_MSG(outside, 0, "the projection alone would drop part of it");
}
UTEST(LightGridCulling, CameraSweeps) { CheckCameraSweeps(utest_result); }

// Cylinder (tube) lights bin by the distance from their emitter segment to a cell.
// The grid builder drops a light for a whole 4x4x4 block before the exact cell
// tests, so the block test must accept every light a cell of the block accepts.
// `touches` repeats Grid.slang sphereIntersectsGridCell.
UTEST(LightGridCulling, BlockKeepsEveryCellLight) {
  uint32_t state = 12345u;
  auto rnd = [&state] {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>(state >> 8) / 16777216.0f;
  };
  // Cell sizes of the world light grid and of the cascades' two levels.
  for (const float unit : {62.5f / 32.0f, 2.0f, 8.0f}) {
    auto touches = [unit](float3 c, float r, int x, int y, int z, float3 origin) {
      auto gap = [unit](float v, int cell, float o) {
        const float lo = cell * unit - unit / 2.0f + o, hi = cell * unit + unit / 2.0f + o;
        return std::fmin(std::fmax(v, lo), hi) - v;
      };
      const float dx = gap(c.x, x, origin.x), dy = gap(c.y, y, origin.y), dz = gap(c.z, z, origin.z);
      return dx * dx + dy * dy + dz * dz < r * r;
    };
    int accepted = 0, rejected = 0, missed = 0;
    for (int i = 0; i < 20000; ++i) {
      const float3 origin(std::floor(rnd() * 2000 - 1000) * unit, std::floor(rnd() * 200 - 100) * unit,
                          std::floor(rnd() * 2000 - 1000) * unit);
      const int bx = int(rnd() * 8) * 4 - 16, by = int(rnd() * 8) * 4 - 16, bz = int(rnd() * 8) * 4 - 16;
      const float3 center((bx + 1.5f) * unit + origin.x, (by + 1.5f) * unit + origin.y,
                          (bz + 1.5f) * unit + origin.z);
      const float3 light = Add(center, float3((rnd() - 0.5f) * 20 * unit, (rnd() - 0.5f) * 20 * unit, (rnd() - 0.5f) * 20 * unit));
      const float radius = rnd() * rnd() * 10 * unit;
      bool any = false;
      for (int c = 0; c < 64 && !any; ++c)
        any = touches(light, radius, bx + (c & 3), by + ((c >> 2) & 3), bz + (c >> 4), origin);
      const bool block = hpl::lightGridSphereTouchesBlock(light, radius, center, 2.0f * unit);
      missed += any && !block;
      accepted += block;
      rejected += !block;
    }
    ASSERT_EQ_MSG(missed, 0, "a light reaching a cell was dropped for its block");
    ASSERT_TRUE_MSG(accepted > 1000 && rejected > 1000, "both outcomes are exercised");
  }
}

UTEST(LightGridCulling, SegmentBoxDistance) {
  const float3 center(0, 0, 0);
  const float half = 1.0f;
  const float tol = 1.0e-3f;

  // Passes straight through the cell.
  ASSERT_NEAR(0.0f, hpl::lightGridSegmentBoxDistSq(float3(-5, 0, 0), float3(5, 0, 0), center, half), tol);

  // Parallel to a face, 2 units above it: the gap is exact along the whole run.
  ASSERT_NEAR(4.0f, hpl::lightGridSegmentBoxDistSq(float3(-5, 3, 0), float3(5, 3, 0), center, half), tol);

  // Degenerate segment == point-to-box distance (corner gap of (1,2,0)).
  ASSERT_NEAR(5.0f, hpl::lightGridSegmentBoxDistSq(float3(2, 3, 0), float3(2, 3, 0), center, half), tol);

  // Segment ends short of the cell: the end cap is the nearest point.
  ASSERT_NEAR(9.0f, hpl::lightGridSegmentBoxDistSq(float3(4, 0, 0), float3(10, 0, 0), center, half), tol);

  // Diagonal tube whose interior grazes the cell: closest point mid-segment.
  // Line x + y = 4 at z = 0, nearest to the corner (1,1): distance sqrt(2).
  ASSERT_NEAR(2.0f, hpl::lightGridSegmentBoxDistSq(float3(4, 0, 0), float3(0, 4, 0), center, half), tol);

  // Reversed endpoints give the same answer.
  ASSERT_NEAR(2.0f, hpl::lightGridSegmentBoxDistSq(float3(0, 4, 0), float3(4, 0, 0), center, half), tol);
}
