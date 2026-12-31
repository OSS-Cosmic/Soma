// The Beam Spread of an area light (soma/slang/AreaLightBeam.h): the same code the
// shaders run.
#include "../../soma/slang/AreaLightBeam.h"
#include "utest.h"

#include <cmath>
#include <initializer_list>

namespace {
using hpl::AreaBeam;
using hpl::float3;

struct Panel {
  float width, height, spread;
  bool disk;
  AreaBeam At(float x, float y, float z) const {
    const float radial = std::hypot(2 * x / width, 2 * y / height);
    return hpl::areaBeamAt(x, y, z, radial, width, height, std::tan(spread), disk);
  }
};

// The Omicron skylight, and panels that are narrow, square and widely spread.
const Panel kPanels[] = {{9, 9, 0.1396f, true},  {9, 9, 0.1396f, false},
                         {8, 1, 0.05f, true},    {8, 1, 0.05f, false},
                         {0.5f, 2, 0.7f, true},  {0.5f, 2, 0.7f, false}};
} // namespace

UTEST(AreaLightBeam, DoesNotFadeWithDistance) {
  for (bool disk : {false, true}) {
    const Panel panel{9, 9, 0.1396f, disk};
    for (float z : {0.01f, 2.0f, 20.0f}) {
      EXPECT_NEAR(1.0f, panel.At(0, 0, z).coverage, 1e-4f);
      EXPECT_NEAR(1.0f, panel.At(1, -1, z).coverage, 1e-4f);
    }
  }
}

UTEST(AreaLightBeam, PointsStraightUpTheBeamInside) {
  for (bool disk : {false, true}) {
    const AreaBeam beam = Panel{9, 9, 0.1396f, disk}.At(1, -1, 10);
    EXPECT_NEAR(1.0f, beam.centerX, 1e-4f);
    EXPECT_NEAR(-1.0f, beam.centerY, 1e-4f);
  }
}

UTEST(AreaLightBeam, DarkOutsideAndBehind) {
  for (const Panel &panel : kPanels) {
    EXPECT_EQ(0.0f, panel.At(0, 0, 0).coverage);
    EXPECT_EQ(0.0f, panel.At(0, 0, -5).coverage);
    const float blur = 5 * std::tan(panel.spread);
    EXPECT_EQ(0.0f, panel.At(panel.width / 2 + blur + 0.01f, 0, 5).coverage);
    EXPECT_EQ(0.0f, panel.At(0, -panel.height / 2 - blur - 0.01f, 5).coverage);
  }
}

UTEST(AreaLightBeam, EdgeFallsSmoothly) {
  for (const Panel &panel : kPanels)
    for (float z : {0.5f, 5.0f, 23.0f, 200.0f}) {
      const float blur = z * std::tan(panel.spread);
      const float end = panel.width / 2 + blur;
      float last = panel.At(0, 0, z).coverage;
      const int steps = 2000;
      // The steepest the edge may be: the whole light over the blur's width. An
      // oval's edge is tighter across its short side.
      const float edge = panel.disk ? blur * std::fmin(1.0f, panel.width / panel.height) : blur;
      const float limit = 1.01f * (end / steps) / std::fmin(edge, panel.width / 2) + 1e-4f;
      for (int i = 1; i <= steps; ++i) {
        const float c = panel.At(end * i / steps, 0, z).coverage;
        ASSERT_TRUE(std::isfinite(c) && c >= 0.0f && c <= 1.0001f);
        ASSERT_LE(c, last + 1e-4f);
        ASSERT_LE(last - c, limit);
        last = c;
      }
      ASSERT_NEAR(0.0f, last, 1e-3f);
    }
}

// Pattern Blur: the texture exactly spans the lit beam at every depth, so no lit
// point samples outside it and none of it falls outside the light.
UTEST(AreaLightBeam, PatternSpansTheBeam) {
  for (const Panel &panel : kPanels)
    for (float z : {0.01f, 1.8f, 10.0f, 60.0f}) {
      const float tangent = std::tan(panel.spread);
      const float hw = panel.width / 2, hh = panel.height / 2, longer = std::fmax(hw, hh);
      const float x = 0.5f * hpl::areaBeamPatternExtent(panel.width, panel.disk ? longer : hw, z, tangent);
      const float y = 0.5f * hpl::areaBeamPatternExtent(panel.height, panel.disk ? longer : hh, z, tangent);
      EXPECT_GT(panel.At(0.999f * x, 0, z).coverage, 0.0f);
      EXPECT_GT(panel.At(0, 0.999f * y, z).coverage, 0.0f);
      EXPECT_EQ(0.0f, panel.At(1.001f * x, 0, z).coverage);
      EXPECT_EQ(0.0f, panel.At(0, 1.001f * y, z).coverage);
    }
  EXPECT_NEAR(3.0f, hpl::areaBeamPatternExtent(3.0f, 1.5f, 0.0f, 0.3f), 1e-6f);
}

// Shadow rays aim at the visible part: it must lie on the panel.
UTEST(AreaLightBeam, VisiblePartStaysOnThePanel) {
  for (const Panel &panel : kPanels)
    for (float z : {0.1f, 5.0f, 50.0f})
      for (int i = -20; i <= 20; ++i)
        for (int j = -20; j <= 20; ++j) {
          const AreaBeam b = panel.At(i * 0.5f, j * 0.5f, z);
          if (!(b.coverage > 0.0f)) continue;
          for (int k = 0; k < 16; ++k) {
            float ox = std::cos(k * 0.3927f), oy = std::sin(k * 0.3927f);
            if (!panel.disk) { ox = ox < 0 ? -1.f : 1.f; oy = oy < 0 ? -1.f : 1.f; }
            const float u = 2 * (b.centerX + ox * b.halfX) / panel.width;
            const float v = 2 * (b.centerY + oy * b.halfY) / panel.height;
            if (panel.disk) ASSERT_LE(std::hypot(u, v), 1.001f);
            else { ASSERT_LE(std::fabs(u), 1.001f); ASSERT_LE(std::fabs(v), 1.001f); }
          }
        }
}

// Every lit point's grid cells must keep the light, however the panel is turned.
UTEST(AreaLightBeam, CullingKeepsEveryLitCell) {
  unsigned lit = 0, dropped = 0;
  for (const Panel &panel : kPanels)
    for (float yaw : {0.0f, 0.6f, 2.4f})
      for (float pitch : {-1.5708f, -0.4f, 0.9f}) {
        const float3 n(std::cos(yaw) * std::cos(pitch), std::sin(pitch),
                       std::sin(yaw) * std::cos(pitch));
        const float3 r(-std::sin(yaw), 0, std::cos(yaw));
        const float3 u(n.y * r.z - n.z * r.y, n.z * r.x - n.x * r.z, n.x * r.y - n.y * r.x);
        for (int i = -12; i <= 12; ++i)
          for (int j = -12; j <= 12; ++j)
            for (float z : {-3.0f, 0.05f, 3.0f, 23.0f, 59.0f}) {
              const float x = i * 1.1f, y = j * 1.1f;
              const float3 p(r.x * x + u.x * y + n.x * z, r.y * x + u.y * y + n.y * z,
                             r.z * x + u.z * y + n.z * z);
              const bool isLit = panel.At(x, y, z).coverage > 0.0f;
              for (float size : {2.0f, 8.0f}) {
                const float3 cell((std::floor(p.x / size) + 0.5f) * size,
                                  (std::floor(p.y / size) + 0.5f) * size,
                                  (std::floor(p.z / size) + 0.5f) * size);
                const bool kept = hpl::areaBeamTouchesBox(cell, size / 2, r, u, n, panel.width,
                                                          panel.height, std::tan(panel.spread));
                if (isLit) { ASSERT_TRUE(kept); ++lit; }
                else if (!kept) ++dropped;
              }
            }
      }
  EXPECT_GT(lit, 1000u);
  EXPECT_GT(dropped, 1000u); // it does cull
}
