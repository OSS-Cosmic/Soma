// Overall quality levels and the shadow passes each traced-shadow level runs.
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
