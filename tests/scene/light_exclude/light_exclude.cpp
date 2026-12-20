#include "scene/LightExcludeBox.h"
#include "system/String.h"

#include "Constants.h"
#include "SceneTypes.slang"

#include "utest.h"

#include <cmath>

using namespace hpl;

namespace {
bool Near(float a, float b) { return std::fabs(a - b) <= 1e-5f; }
} // namespace

UTEST(MatchWildcard, LiteralsAndWildcards) {
  ASSERT_TRUE(cString::MatchWildcard("bedlight_cylinder_1", "bedlight_cylinder_1"));
  ASSERT_FALSE(cString::MatchWildcard("bedlight_cylinder_1", "bedlight_cylinder"));
  ASSERT_TRUE(cString::MatchWildcard("bedlight_cylinder_1", "bedlight_*"));
  ASSERT_TRUE(cString::MatchWildcard("bedlight_4", "*_4"));
  ASSERT_TRUE(cString::MatchWildcard("lamp", "*"));
  ASSERT_TRUE(cString::MatchWildcard("", "*"));
  ASSERT_TRUE(cString::MatchWildcard("light_7", "light_?"));
  ASSERT_FALSE(cString::MatchWildcard("light_17", "light_?"));
  ASSERT_TRUE(cString::MatchWildcard("a_b_c", "a*b*c"));
  ASSERT_FALSE(cString::MatchWildcard("a_b_d", "a*b*c"));
  ASSERT_TRUE(cString::MatchWildcard("abc", "**c"));
}

UTEST(ExcludeArea, PatternListSplitsOnSpacesAndCommas) {
  cLightExcludeBox box("LightExclude_1");
  box.SetLights("bedlight_cylinder_1, lamp_* ,desk");
  ASSERT_EQ(3u, (unsigned)box.GetLightPatterns().size());
  ASSERT_TRUE(box.MatchesLight("bedlight_cylinder_1"));
  ASSERT_TRUE(box.MatchesLight("lamp_desk_area_1"));
  ASSERT_TRUE(box.MatchesLight("desk"));
  ASSERT_FALSE(box.MatchesLight("bedlight_4"));
}

UTEST(ExcludeArea, AxisAlignedBoxFromTransform) {
  cLightExcludeBox box("b");
  cMatrixf mtx(1, 0, 0, 1,
               0, 1, 0, 2,
               0, 0, 1, 3,
               0, 0, 0, 1);
  box.SetBox(mtx, cVector3f(2, 4, 6));
  ASSERT_TRUE(Near(box.GetMin().x, 0) && Near(box.GetMin().y, 0) && Near(box.GetMin().z, 0));
  ASSERT_TRUE(Near(box.GetMax().x, 2) && Near(box.GetMax().y, 4) && Near(box.GetMax().z, 6));
}

UTEST(ExcludeArea, RotatedBoxGetsEnclosingBounds) {
  cLightExcludeBox box("b");
  // 90 degrees about Y swaps the X and Z extents.
  cMatrixf mtx(0, 0, 1, 0,
               0, 1, 0, 0,
               -1, 0, 0, 0,
               0, 0, 0, 1);
  box.SetBox(mtx, cVector3f(2, 4, 6));
  ASSERT_TRUE(Near(box.GetMax().x, 3) && Near(box.GetMax().y, 2) && Near(box.GetMax().z, 1));
  ASSERT_TRUE(Near(box.GetMin().x, -3) && Near(box.GetMin().z, -1));
}

UTEST(AppendLightExcludeBoxes, PacksOffsetAndCountPerLight) {
  std::list<cLightExcludeBox> boxes;
  boxes.emplace_back("shade");
  boxes.back().SetLights("bedlight_*");
  boxes.back().SetBounds(cVector3f(-1), cVector3f(1));
  boxes.back().SetExcludeShadow(false);
  boxes.back().SetExcludeBounce(true);
  boxes.emplace_back("both");
  boxes.back().SetLights("bedlight_cylinder_1");
  boxes.back().SetBounds(cVector3f(2), cVector3f(3));
  boxes.back().SetExcludeShadow(true);
  boxes.back().SetExcludeBounce(true);
  boxes.emplace_back("flagless");
  boxes.back().SetLights("*");
  boxes.back().SetExcludeShadow(false);
  boxes.back().SetExcludeBounce(false);
  boxes.emplace_back("inactive");
  boxes.back().SetLights("*");
  boxes.back().SetActive(false);

  std::vector<LightExcludeBox> pool;
  ASSERT_EQ(0u, AppendLightExcludeBoxes(boxes, "PointLight_3", pool));
  ASSERT_EQ(0u, (unsigned)pool.size());

  const uint32_t a = AppendLightExcludeBoxes(boxes, "bedlight_cylinder_1", pool);
  ASSERT_EQ(2u, a & 0xFFu);
  ASSERT_EQ(0u, a >> 8);
  ASSERT_EQ(kLightExcludeBounce, pool[0].flags);
  ASSERT_EQ(kLightExcludeShadow | kLightExcludeBounce, pool[1].flags);
  ASSERT_TRUE(Near(pool[1].boxMin[0], 2) && Near(pool[1].boxMax[2], 3));

  const uint32_t b = AppendLightExcludeBoxes(boxes, "bedlight_4", pool);
  ASSERT_EQ(1u, b & 0xFFu);
  ASSERT_EQ(2u, b >> 8);
  ASSERT_EQ(3u, (unsigned)pool.size());
}

UTEST_MAIN();
