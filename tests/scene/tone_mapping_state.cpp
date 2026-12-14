#include "scene/ToneMappingState.h"
#include "ToneMapCurve.h"
#include "utest.h"

#include <cmath>

// SOMA per-map tone mapping and ExposureArea fades (ToneMappingState.cpp).
// UTEST_MAIN lives in light_parameters.cpp (one runner per executable).

using namespace hpl;

namespace {
bool Near(float a, float b) { return std::fabs(a - b) <= 1e-4f * std::fmax(1.0f, std::fabs(b)); }

cExposureAreaDesc Box(float x, float halfSize, float exposure, float time) {
  cExposureAreaDesc area;
  area.mvCenter = cVector3f(x, 0.0f, 0.0f);
  area.mvHalfSize = cVector3f(halfSize);
  area.mfExposure = exposure;
  area.mfWhiteCut = 2.0f;
  area.mfTransitionTime = time;
  return area;
}
} // namespace

UTEST(ToneMappingState, MapSettingsReachTheFrame) {
  cToneMappingState state;
  cMapToneMapping map;
  map.mfExposure = 1.5f;
  map.mfKey = 1.0f;
  map.mfWhiteCut = 4.0f;
  map.msColorGradingTexture = "grading.dds";
  state.SetMapSettings(map);
  state.Update(cVector3f(0.0f), 0.016f);
  const cToneMapFrame frame = state.GetFrame();
  ASSERT_TRUE(Near(1.5f, frame.mfExposure));
  ASSERT_TRUE(Near(1.0f, frame.mfKey));
  ASSERT_TRUE(Near(4.0f, frame.mfWhiteCut));
  ASSERT_STREQ("grading.dds", frame.msGrading.c_str());
  ASSERT_TRUE(frame.msTargetGrading.empty());
}

UTEST(ToneMappingState, StartingInsideAnAreaSnapsToIt) {
  cToneMappingState state;
  state.SetMapSettings(cMapToneMapping());
  state.AddExposureArea(Box(0.0f, 1.0f, -1.0f, 2.0f));
  state.Update(cVector3f(0.0f), 0.016f);
  ASSERT_EQ(0, state.GetActiveArea());
  ASSERT_TRUE(Near(-1.0f, state.GetExposure()));
  ASSERT_TRUE(Near(2.0f, state.GetWhiteCut()));
}

UTEST(ToneMappingState, EnteringAndLeavingFadeOverTheAreasTime) {
  cToneMappingState state;
  state.SetMapSettings(cMapToneMapping());
  state.AddExposureArea(Box(10.0f, 1.0f, -2.0f, 2.0f));
  state.Update(cVector3f(0.0f), 0.0f); // snap to the map: exposure 0

  state.Update(cVector3f(10.0f, 0.0f, 0.0f), 0.0f); // enter: fade starts
  state.Update(cVector3f(10.0f, 0.0f, 0.0f), 1.0f); // halfway
  ASSERT_TRUE(Near(-1.0f, state.GetExposure()));
  state.Update(cVector3f(10.0f, 0.0f, 0.0f), 5.0f); // done, clamped
  ASSERT_TRUE(Near(-2.0f, state.GetExposure()));

  state.Update(cVector3f(0.0f), 0.0f);  // leave: back to the map over 2 s
  state.Update(cVector3f(0.0f), 1.0f);
  ASSERT_TRUE(Near(-1.0f, state.GetExposure()));
  ASSERT_EQ(-1, state.GetActiveArea());
}

UTEST(ToneMappingState, SmallestNestedAreaWins) {
  cToneMappingState state;
  state.SetMapSettings(cMapToneMapping());
  state.AddExposureArea(Box(0.0f, 10.0f, 1.0f, 0.0f));
  state.AddExposureArea(Box(0.0f, 1.0f, -1.0f, 0.0f));
  state.Update(cVector3f(0.0f), 0.0f);
  ASSERT_EQ(1, state.GetActiveArea());
  state.Update(cVector3f(5.0f, 0.0f, 0.0f), 0.0f);
  ASSERT_EQ(0, state.GetActiveArea());
  ASSERT_TRUE(Near(1.0f, state.GetExposure())); // zero transition time = instant
}

UTEST(ToneMappingState, AreaContainmentFollowsTheBoxAxes) {
  cExposureAreaDesc area;
  area.mvHalfSize = cVector3f(2.0f, 0.5f, 0.5f);
  // Long axis rotated 90 degrees about Y: local x now points along world -z.
  area.mvAxis[0] = cVector3f(0.0f, 0.0f, -1.0f);
  area.mvAxis[2] = cVector3f(1.0f, 0.0f, 0.0f);
  ASSERT_TRUE(cToneMappingState::AreaContains(area, cVector3f(0.0f, 0.0f, 1.5f)));
  ASSERT_FALSE(cToneMappingState::AreaContains(area, cVector3f(1.5f, 0.0f, 0.0f)));
}

UTEST(ToneMappingState, GradingFadesThenBecomesCurrent) {
  cToneMappingState state;
  cMapToneMapping map;
  map.msColorGradingTexture = "a.dds";
  state.SetMapSettings(map);
  state.Update(cVector3f(0.0f), 0.0f);
  state.FadeGrading("b.dds", 2.0f);
  state.Update(cVector3f(0.0f), 1.0f);
  cToneMapFrame frame = state.GetFrame();
  ASSERT_STREQ("a.dds", frame.msGrading.c_str());
  ASSERT_STREQ("b.dds", frame.msTargetGrading.c_str());
  ASSERT_TRUE(Near(0.5f, frame.mfGradingBlend));
  state.Update(cVector3f(0.0f), 1.5f);
  frame = state.GetFrame();
  ASSERT_STREQ("b.dds", frame.msGrading.c_str());
  ASSERT_TRUE(frame.msTargetGrading.empty());
  ASSERT_TRUE(Near(0.0f, frame.mfGradingBlend));

  state.FadeGrading("", 0.0f); // instant switch to no grading
  ASSERT_TRUE(state.GetFrame().msGrading.empty());
}

// HPL3 tone curve (ToneMapCurve.h), shared with posteffect_tonemap.frag.slang.

UTEST(ToneMapCurve, WhiteCutMapsToDisplayWhite) {
  const float whiteCuts[] = {2.0f, 3.5f, 5.0f, 10.0f};
  for (float whiteCut : whiteCuts) {
    const float key = 0.5f;
    const float norm = toneMapWhiteNorm(whiteCut, key);
    // HPL3: out = U(v) * 2 / U(2 * WhiteCut * Key).
    ASSERT_TRUE(Near(2.0f, toneMapUncharted(2.0f * whiteCut * key) * norm));
  }
}

UTEST(ToneMapCurve, IsMonotonicAndStartsAtBlack) {
  ASSERT_TRUE(Near(0.0f, toneMapUncharted(0.0f)));
  float previous = -1.0f;
  for (int i = 0; i <= 200; ++i) {
    const float value = toneMapUncharted(i * 0.1f);
    ASSERT_GT(value, previous);
    previous = value;
  }
  ASSERT_LT(previous, 0.94f);
}

UTEST(ToneMapCurve, InverseRoundTrips) {
  const float scale = toneMapInputScale(0.0f, 0.5f);
  const float norm = toneMapWhiteNorm(3.5f, 0.5f);
  const float radiances[] = {0.0f, 1e-4f, 0.01f, 0.072f, 0.2f, 0.4f};
  for (float r : radiances) {
    const float display = toneMapCurve(r, scale, norm);
    ASSERT_LT(display, 1.0f);
    ASSERT_TRUE(std::fabs(r - toneMapCurveInverse(display, scale, norm)) <= 1e-4f + 1e-3f * r);
  }
}

UTEST(ToneMapCurve, UnlitWhiteMatchesHpl3) {
  // HPL3: unlit colour 1 is 8 in the buffer, times Key * 1.5/8 -> v = 0.75 at
  // Key 0.5. Here unlit colour 1 is radiance 1/kSceneRadianceUnit.
  const float scale = toneMapInputScale(0.0f, 0.5f);
  ASSERT_TRUE(Near(0.75f, scale / kSceneRadianceUnit));
  // Exposure is in stops.
  ASSERT_TRUE(Near(2.0f * scale, toneMapInputScale(1.0f, 0.5f)));
}

UTEST(ToneMapCurve, BadInputsFallBackToDefaults) {
  ASSERT_TRUE(Near(toneMapInputScale(0.0f, kDefaultToneMapKey), toneMapInputScale(NAN, 0.0f)));
  ASSERT_TRUE(Near(toneMapWhiteNorm(kDefaultToneMapWhiteCut, kDefaultToneMapKey), toneMapWhiteNorm(-1.0f, NAN)));
}
