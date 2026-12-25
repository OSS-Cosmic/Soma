#include "graphics/RefractionCopyTracker.h"
#include "utest.h"

using namespace hpl;

namespace {
TranslucentFootprint Box(int x0, int y0, int x1, int y1, float depth = 1.0f) {
  TranslucentFootprint f;
  f.rect = {x0, y0, x1, y1};
  f.nearestDepth = depth;
  f.valid = true;
  return f;
}
// Row-major perspective looking down -z: x' = x, y' = y, w = -z.
const float kProj[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, -1, 0};
} // namespace

UTEST(refraction_copy, first_read_always_copies) {
  RefractionCopyTracker t;
  EXPECT_TRUE(t.NeedsCopy(Box(0, 0, 1, 1)));
  TranslucentPixelRect r;
  EXPECT_FALSE(t.StaleRegion(r)); // whole target
}

UTEST(refraction_copy, only_overlapping_writes_need_a_copy) {
  RefractionCopyTracker t;
  t.Copied();
  EXPECT_FALSE(t.NeedsCopy(Box(0, 0, 100, 100)));
  t.Wrote(Box(0, 0, 10, 10));
  t.Wrote(Box(90, 90, 100, 100));
  EXPECT_TRUE(t.NeedsCopy(Box(5, 5, 20, 20)));
  // Between the two writes: inside their union, touched by neither.
  EXPECT_FALSE(t.NeedsCopy(Box(40, 40, 60, 60)));
  EXPECT_FALSE(t.NeedsCopy(Box(10, 0, 20, 10))); // half-open edges only touch
  TranslucentPixelRect r;
  EXPECT_TRUE(t.StaleRegion(r));
  EXPECT_EQ(r.x0, 0);
  EXPECT_EQ(r.x1, 100);
}

UTEST(refraction_copy, skipped_writes_stay_stale_until_copied) {
  RefractionCopyTracker t;
  t.Copied();
  t.Wrote(Box(0, 0, 10, 10));
  EXPECT_FALSE(t.NeedsCopy(Box(50, 50, 60, 60)));
  t.Wrote(Box(50, 50, 60, 60));
  EXPECT_TRUE(t.NeedsCopy(Box(0, 0, 10, 10)));
  t.Copied();
  EXPECT_FALSE(t.NeedsCopy(Box(0, 0, 10, 10)));
}

UTEST(refraction_copy, unknown_extents_are_conservative) {
  RefractionCopyTracker t;
  t.Copied();
  EXPECT_FALSE(t.NeedsCopy({})); // nothing drawn: copy and target agree
  t.Wrote(Box(0, 0, 1, 1));
  EXPECT_TRUE(t.NeedsCopy({}));
  t.Copied();
  t.Wrote({});
  EXPECT_TRUE(t.NeedsCopy(Box(50, 50, 60, 60)));
}

UTEST(refraction_copy, projection_rows_are_top_down) {
  const float mn[3] = {0.0f, 0.5f, -2.0f}, mx[3] = {1.0f, 1.0f, -2.0f};
  const TranslucentFootprint f = ProjectTranslucentBounds(kProj, mn, mx, 200, 100);
  ASSERT_TRUE(f.valid);
  EXPECT_EQ(f.rect.x0, 98);
  EXPECT_EQ(f.rect.x1, 152);
  EXPECT_EQ(f.rect.y0, 23);
  EXPECT_EQ(f.rect.y1, 40);
  EXPECT_EQ(f.nearestDepth, 2.0f);
  const float behind[3] = {1.0f, 1.0f, 1.0f};
  EXPECT_FALSE(ProjectTranslucentBounds(kProj, mn, behind, 200, 100).valid);
}

UTEST(refraction_copy, read_footprint_covers_the_shader_offset) {
  // scale 0.1 at depth 2: 5% of each axis.
  TranslucentFootprint f = RefractionReadFootprint(Box(100, 50, 110, 60, 2.0f), 0.1f, 200, 100);
  EXPECT_EQ(f.rect.x0, 90);
  EXPECT_EQ(f.rect.x1, 120);
  EXPECT_EQ(f.rect.y0, 45);
  EXPECT_EQ(f.rect.y1, 65);
  // The shader clamps 1/depth to 10; a negative scale reaches as far.
  f = RefractionReadFootprint(Box(100, 50, 110, 60, 0.001f), -0.01f, 200, 100);
  EXPECT_EQ(f.rect.x0, 80);
  EXPECT_FALSE(RefractionReadFootprint({}, 0.1f, 200, 100).valid);
}
