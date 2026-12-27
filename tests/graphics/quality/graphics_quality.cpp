// Overall quality levels and the shadow passes each traced-shadow level runs.
#include "graphics/VisibilityWatch.h"
#include "graphics/GraphicsQuality.h"
#include "utest.h"

using namespace hpl;

UTEST(GraphicsQuality, EveryPresetIsRecognised) {
  for (int i = 0; i < eGraphicsPreset_LastEnum; ++i)
    EXPECT_EQ(GraphicsPresetFromQuality(GraphicsQualityFromPreset(i)), i);
}

UTEST(GraphicsQuality, DefaultIsHigh) {
  EXPECT_EQ(GraphicsPresetFromQuality(cGraphicsQuality()), int(eGraphicsPreset_High));
  EXPECT_TRUE(GraphicsQualityFromPreset(-1) == cGraphicsQuality());
  EXPECT_TRUE(GraphicsQualityFromPreset(eGraphicsPreset_LastEnum) == cGraphicsQuality());
}

UTEST(GraphicsQuality, AnyChangedSettingIsCustom) {
  cGraphicsQuality q;
  q.waterReflections = false;
  EXPECT_EQ(GraphicsPresetFromQuality(q), int(eGraphicsPreset_Custom));
  q = cGraphicsQuality();
  q.ambientOcclusion = 0;
  EXPECT_EQ(GraphicsPresetFromQuality(q), int(eGraphicsPreset_Custom));
}

UTEST(GraphicsQuality, EveryPresetHasBounceLight) {
  for (int i = 0; i < eGraphicsPreset_LastEnum; ++i)
    EXPECT_GE(GraphicsQualityFromPreset(i).globalIllumination, 1);
}

UTEST(GraphicsQuality, PresetsNeverGetCheaperUpwards) {
  for (int i = 1; i < eGraphicsPreset_LastEnum; ++i) {
    const cGraphicsQuality a = GraphicsQualityFromPreset(i - 1), b = GraphicsQualityFromPreset(i);
    EXPECT_LE(a.tracedShadows, b.tracedShadows);
    EXPECT_LE(a.globalIllumination, b.globalIllumination);
    EXPECT_LE(a.ambientOcclusion, b.ambientOcclusion);
    EXPECT_LE(int(a.waterReflections), int(b.waterReflections));
  }
}

UTEST(GraphicsQuality, CapNeverRaisesASetting) {
  for (int i = 0; i < eGraphicsPreset_LastEnum; ++i) {
    for (int j = 0; j < eGraphicsPreset_LastEnum; ++j) {
      const cGraphicsQuality user = GraphicsQualityFromPreset(i), cap = GraphicsQualityFromPreset(j);
      EXPECT_TRUE(user.CappedBy(cap) == GraphicsQualityFromPreset(i < j ? i : j));
    }
  }
}

UTEST(VisibilityWatch, OnlyARecentExplicitAnswerHides) {
  cVisibilityWatchResults results;
  EXPECT_FALSE(results.IsKnownHidden(7, 100, 5)); // nothing read back yet
  results.Begin(100);
  results.Add(7, false);
  results.Add(8, false);
  results.Add(7, false);
  results.Add(8, true);
  EXPECT_TRUE(results.IsKnownHidden(7, 103, 5));
  EXPECT_FALSE(results.IsKnownHidden(8, 103, 5));
  EXPECT_FALSE(results.IsKnownHidden(9, 103, 5)); // not watched then
  EXPECT_FALSE(results.IsKnownHidden(7, 106, 5)); // too old
  results.Clear(); // camera cut
  EXPECT_FALSE(results.IsKnownHidden(7, 101, 5));
}

UTEST(VisibilityWatch, HiddenFramesMustBeConsecutive) {
  cVisibilityWatchResults results;
  const auto frame = [&](uint64_t number, bool drawn) {
    results.Begin(number);
    results.Add(7, false);
    results.Add(7, drawn); // two draws: one visible is enough
  };
  const auto hidden = [&] { return results.IsKnownHidden(7, results.Frame() + 2, 5, 3); };
  frame(100, false);
  frame(101, false);
  EXPECT_FALSE(hidden());
  frame(103, false); // one unread frame between
  EXPECT_TRUE(hidden());
  frame(104, true);
  EXPECT_FALSE(hidden());
  frame(105, false);
  frame(106, false);
  frame(107, false);
  EXPECT_TRUE(hidden());
  results.Begin(108); // not in the list this frame
  EXPECT_FALSE(hidden());
  frame(109, false);
  frame(110, false);
  EXPECT_FALSE(hidden());
  frame(111, false);
  EXPECT_TRUE(hidden());
  frame(130, false); // a long pause
  EXPECT_FALSE(hidden());
}

UTEST(GraphicsQuality, AutoDetect) {
  EXPECT_EQ(GraphicsPresetForAdapter("Apple M3", true), int(eGraphicsPreset_Low));
  EXPECT_EQ(GraphicsPresetForAdapter("Apple M3 Pro", true), int(eGraphicsPreset_Medium));
  EXPECT_EQ(GraphicsPresetForAdapter("Apple M2 Ultra", true), int(eGraphicsPreset_Medium));
  EXPECT_EQ(GraphicsPresetForAdapter("AMD Radeon 780M", true), int(eGraphicsPreset_Low));
  EXPECT_EQ(GraphicsPresetForAdapter("NVIDIA GeForce RTX 3060", false), int(eGraphicsPreset_High));
}

UTEST(GraphicsQuality, TracedShadowLevels) {
  EXPECT_FALSE(TracedShadowPassesFor(0).rays);
  EXPECT_TRUE(TracedShadowPassesFor(1).rays);
  EXPECT_FALSE(TracedShadowPassesFor(1).sharedRay);
  EXPECT_TRUE(TracedShadowPassesFor(2).sharedRay);
  EXPECT_TRUE(TracedShadowPassesFor(2).reuseSettled);
  EXPECT_FALSE(TracedShadowPassesFor(3).reuseSettled);
}

UTEST_MAIN()
