#include "graphics/RefractionCopyTracker.h"
#include "utest.h"

#include <algorithm>
#include <cmath>

using namespace hpl;

namespace {
constexpr RefractionBlend kNone = RefractionBlend::None;
constexpr RefractionBlend kCompose = RefractionBlend::Compose;
constexpr RefractionBlend kReplace = RefractionBlend::Replace;
TranslucentFootprint Box(int x0, int y0, int x1, int y1) {
  TranslucentFootprint f;
  f.rect = {x0, y0, x1, y1};
  f.nearestDepth = 1.0f;
  f.valid = true;
  return f;
}
} // namespace

UTEST(refraction_copy, first_refractive_draw_copies_until_the_scene_is_replaced) {
  RefractionCopyTracker t;
  EXPECT_FALSE(t.NeedsCopy(Box(0, 0, 9, 9), kNone));
  EXPECT_TRUE(t.NeedsCopy(Box(0, 0, 9, 9), kCompose));
  t.Copied();
  EXPECT_FALSE(t.NeedsCopy(Box(0, 0, 9, 9), kCompose));
  t.Invalidate(); // water, depth of field
  EXPECT_TRUE(t.NeedsCopy(Box(0, 0, 9, 9), kCompose));
  EXPECT_TRUE(t.EverCopied());
}

UTEST(refraction_copy, only_overlapping_draws_need_a_fresh_copy) {
  RefractionCopyTracker t;
  t.Copied();
  t.Drew(Box(0, 0, 10, 10), kNone);
  t.Drew(Box(50, 50, 60, 60), kCompose);
  // Plain translucents: composing tolerates them, replacing would erase them.
  EXPECT_FALSE(t.NeedsCopy(Box(5, 5, 15, 15), kCompose));
  EXPECT_TRUE(t.NeedsCopy(Box(5, 5, 15, 15), kReplace));
  // Refractive ones: never bend twice. Touching edges do not overlap.
  EXPECT_TRUE(t.NeedsCopy(Box(55, 55, 70, 70), kCompose));
  EXPECT_FALSE(t.NeedsCopy(Box(60, 50, 70, 60), kReplace));
  t.Copied();
  EXPECT_FALSE(t.NeedsCopy(Box(0, 0, 99, 99), kReplace));
}

UTEST(refraction_copy, unknown_extents_are_conservative) {
  RefractionCopyTracker t;
  t.Copied();
  EXPECT_FALSE(t.NeedsCopy({}, kReplace)); // nothing drawn since
  t.Drew({}, kNone);
  EXPECT_FALSE(t.NeedsCopy(Box(0, 0, 1, 1), kCompose));
  EXPECT_TRUE(t.NeedsCopy(Box(0, 0, 1, 1), kReplace));
  t.Drew(Box(80, 80, 90, 90), kCompose);
  EXPECT_TRUE(t.NeedsCopy({}, kCompose));
}

UTEST(refraction_copy, projection_rows_are_top_down) {
  // Row-major perspective looking down -z: x' = x, y' = y, w = -z.
  const float proj[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, -1, 0};
  const float mn[3] = {0.0f, 0.5f, -2.0f}, mx[3] = {1.0f, 1.0f, -2.0f};
  const TranslucentFootprint f = ProjectTranslucentBounds(proj, mn, mx, 200, 100);
  ASSERT_TRUE(f.valid);
  EXPECT_EQ(f.rect.x0, 98);
  EXPECT_EQ(f.rect.x1, 152);
  EXPECT_EQ(f.rect.y0, 23);
  EXPECT_EQ(f.rect.y1, 40);
  const float behind[3] = {1.0f, 1.0f, 1.0f};
  EXPECT_FALSE(ProjectTranslucentBounds(proj, mn, behind, 200, 100).valid);
}

namespace {
// One channel of composeRefraction (soma/slang/BlendModes.slang), blended
// ONE / SRC1_COLOR. Modes: 0 Add, 1 Mul, 2 MulX2, 3 Alpha, 4 PremulAlpha.
float Refract(int mode, float src, float a, float base, float refr, float dst) {
  const float t = mode == 0 ? 1.0f : mode == 1 ? src : mode == 2 ? 2.0f * src : 1.0f - a;
  const float add = (mode == 1 || mode == 2 ? 0.0f : src) + t * std::max(refr - base, 0.0f);
  const float transmit = t * (refr < base ? refr / std::max(base, 1.0e-20f) : 1.0f);
  return add + dst * transmit;
}
// The authored blend against a background of `refr`.
float Authored(int mode, float src, float a, float refr) {
  return mode == 0 ? src + refr : mode == 1 ? src * refr : mode == 2 ? 2.0f * src * refr
                                                                    : src + refr * (1.0f - a);
}
} // namespace

UTEST(refraction_copy, compose_is_exact_with_a_fresh_copy_and_never_negative) {
  const float levels[] = {0.0f, 1.0e-4f, 0.2f, 1.0f, 40.0f};
  for (int mode = 0; mode < 5; ++mode)
    for (float src : {0.0f, 0.3f, 1.0f})
      for (float a : {0.0f, 0.5f, 1.0f})
        for (float base : levels)
          for (float refr : levels) {
            const float want = Authored(mode, src, a, refr);
            EXPECT_NEAR(Refract(mode, src, a, base, refr, base), want, 1.0e-5f * (1.0f + want));
            for (float dst : levels) // drawn over since the copy
              EXPECT_GE(Refract(mode, src, a, base, refr, dst), 0.0f);
            // No bend: the authored blend over whatever is there now.
            for (float dst : levels)
              EXPECT_NEAR(Refract(mode, src, a, base, base, dst), Authored(mode, src, a, dst),
                          1.0e-5f * (1.0f + dst));
          }
}

// Overlapping quads of one emitter share a copy (composeRefractionReplace).
UTEST(refraction_copy, replacing_layers_do_not_stack) {
  const float base = 0.3f;
  for (float refr : {0.05f, 0.3f, 1.2f}) {
    float replaced = base, composed = base;
    for (int layer = 0; layer < 8; ++layer) {
      const float weight = 1.0f;
      replaced = Authored(3, 0.0f, 0.0f, refr) * weight + replaced * (1.0f - weight);
      composed = Refract(3, 0.0f, 0.0f, base, refr, composed);
    }
    EXPECT_NEAR(replaced, refr, 1.0e-6f);
    if (refr != base) // why a second refractive layer needs a fresh copy
      EXPECT_GT(std::abs(composed - refr), 0.04f);
  }
}
