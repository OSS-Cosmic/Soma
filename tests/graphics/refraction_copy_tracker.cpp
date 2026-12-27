#include "graphics/RefractionCopyTracker.h"
#include "utest.h"

#include <algorithm>

using namespace hpl;

UTEST(refraction_copy, one_base_copy_until_the_scene_is_replaced) {
  RefractionCopyTracker t;
  EXPECT_TRUE(t.NeedsBase());
  t.Copied();
  EXPECT_FALSE(t.NeedsBase());
  t.Invalidate(); // water, depth of field
  EXPECT_TRUE(t.NeedsBase());
  t.Copied();
  EXPECT_FALSE(t.NeedsBase());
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
