#include "math/Math.h"
#include "scene/ParticleLifeCurve.h"
#include "utest.h"

#include <cmath>

// Particle curves follow HPL3: a start -> middle -> end ramp over normalized
// age, each ramp eased, with easing names read from .ps files.

using namespace hpl;

UTEST(ParticleColor, LinearizesBeforeBrightnessAndPreservesCoverage) {
  const cColor result = ParticleLinearColor(cColor(0.5f, 0.25f, 2.0f, 0.25f), 2.0f);
  EXPECT_NEAR(0.5f, result.r, 1e-6f);
  EXPECT_NEAR(0.125f, result.g, 1e-6f);
  EXPECT_NEAR(8.0f, result.b, 1e-6f);
  EXPECT_NEAR(0.25f, result.a, 1e-6f);
}

UTEST(ParticleColor, SystemBrightnessScalesLinearly) {
  const cColor authored(0.5f, 0.5f, 0.5f, 0.5f);
  const float one = ParticleLinearColor(authored, 1.0f).r;
  EXPECT_NEAR(one * 5.0f, ParticleLinearColor(authored, 5.0f).r, 1e-6f);
  EXPECT_NEAR(one * 0.1f, ParticleLinearColor(authored, 0.1f).r, 1e-6f);
}

UTEST(ParticleConnectedLight, AdditiveKeepsOwnColourAndOpacity) {
  const cColor own = ParticleLinearColor(cColor(1.0f, 0.5f, 1.0f, 0.08f), 0.1f);
  const cColor dim = ParticleApplyConnectedLight(own, cColor(0.5f, 0.25f, 0.5f, 1.0f), true);
  EXPECT_NEAR(0.05f, dim.r, 1e-6f);
  EXPECT_NEAR(0.00625f, dim.g, 1e-6f);
  EXPECT_NEAR(0.05f, dim.b, 1e-6f);
  EXPECT_NEAR(0.08f, dim.a, 1e-6f);
}

UTEST(ParticleConnectedLight, DimLightFadesCoverageOfOtherBlendModes) {
  const cColor c = ParticleApplyConnectedLight(cColor(1.0f, 1.0f, 1.0f, 0.4f), cColor(0.5f, 0.25f, 0.0f, 1.0f), false);
  EXPECT_NEAR(1.0f, c.r, 1e-6f);
  EXPECT_NEAR(0.5f, c.g, 1e-6f);
  EXPECT_NEAR(0.0f, c.b, 1e-6f);
  EXPECT_NEAR(0.2f, c.a, 1e-6f);
}

UTEST(ParticleConnectedLight, StrongLightScalesColourAndDarkLightHides) {
  const cColor strong = ParticleApplyConnectedLight(cColor(0.5f, 0.5f, 0.5f, 0.4f), cColor(2.0f, 1.0f, 0.5f, 1.0f), false);
  EXPECT_NEAR(1.0f, strong.r, 1e-6f);
  EXPECT_NEAR(0.25f, strong.b, 1e-6f);
  EXPECT_NEAR(0.4f, strong.a, 1e-6f);
  const cColor dark = ParticleApplyConnectedLight(cColor(1.0f, 1.0f, 1.0f, 1.0f), cColor(0.0f, 0.0f, 0.0f, 1.0f), false);
  EXPECT_NEAR(0.0f, dark.r, 1e-6f);
  EXPECT_NEAR(0.0f, dark.a, 1e-6f);
}

UTEST(ParticleSize, WorldScaleIsPerAxisAndIgnoresRotation) {
  const cMatrixf rotation = cMath::MatrixRotate(cVector3f(0.4f, 1.1f, -0.7f), eEulerRotationOrder_XYZ);
  const cVector2f identity = ParticleWorldSizeScale(cMatrixf::Identity);
  EXPECT_NEAR(1.0f, identity.x, 1e-6f);
  EXPECT_NEAR(1.0f, identity.y, 1e-6f);
  const cVector2f scale =
      ParticleWorldSizeScale(cMath::MatrixMul(rotation, cMath::MatrixScale(cVector3f(1.0f, 0.5f, 3.0f))));
  EXPECT_NEAR(2.0f, scale.x, 1e-5f);
  EXPECT_NEAR(0.5f, scale.y, 1e-5f);
}

UTEST(ParticleEasing, NamesParseCaseInsensitively) {
  EXPECT_EQ((int)eEasing_Linear, (int)cMath::ToEasing("Linear"));
  EXPECT_EQ((int)eEasing_SineIn, (int)cMath::ToEasing("SineIn"));
  EXPECT_EQ((int)eEasing_QuadInOut, (int)cMath::ToEasing("quadinout"));
  EXPECT_EQ((int)eEasing_BounceInOut, (int)cMath::ToEasing("BOUNCEINOUT"));
  EXPECT_EQ((int)eEasing_Linear, (int)cMath::ToEasing("NotAnEasing"));
  EXPECT_EQ((int)eEasing_Linear, (int)cMath::ToEasing(nullptr));
}

UTEST(ParticleEasing, KnownValues) {
  EXPECT_NEAR(0.25f, cMath::Easing(eEasing_QuadIn, 0.5f), 1e-6f);
  EXPECT_NEAR(0.75f, cMath::Easing(eEasing_QuadOut, 0.5f), 1e-6f);
  EXPECT_NEAR(0.125f, cMath::Easing(eEasing_QuadInOut, 0.25f), 1e-6f);
  EXPECT_NEAR(0.875f, cMath::Easing(eEasing_CubicOut, 0.5f), 1e-6f);
  EXPECT_NEAR(1.0f - std::cos(kPif * 0.25f), cMath::Easing(eEasing_SineIn, 0.5f), 1e-6f);
  // Out of range input clamps.
  EXPECT_NEAR(1.0f, cMath::Easing(eEasing_QuadIn, 2.0f), 1e-6f);
  EXPECT_NEAR(0.0f, cMath::Easing(eEasing_QuadIn, -1.0f), 1e-6f);
  // Start/end remap.
  EXPECT_NEAR(3.0f, cMath::Easing(eEasing_Linear, 0.5f, 2.0f, 4.0f), 1e-6f);
}

UTEST(ParticleEasing, EveryCurveHitsEndpoints) {
  for (int i = 0; i < eEasing_LastEnum; ++i) {
    EXPECT_NEAR(0.0f, cMath::Easing((eEasing)i, 0.0f), 1e-4f);
    EXPECT_NEAR(1.0f, cMath::Easing((eEasing)i, 1.0f), 1e-4f);
  }
}

UTEST(ParticleLifeCurve, LinearRampsAndHold) {
  // Start 1, middle 3 from age 0.25 for 0.25, end 0.
  auto f = [](float t) {
    return EvalParticleLifeCurve(t, 1.0f, 3.0f, 0.0f, 0.25f, 0.25f, eEasing_Linear, eEasing_Linear);
  };
  EXPECT_NEAR(1.0f, f(0.0f), 1e-6f);
  EXPECT_NEAR(2.0f, f(0.125f), 1e-6f);
  EXPECT_NEAR(3.0f, f(0.25f), 1e-6f);
  EXPECT_NEAR(3.0f, f(0.4f), 1e-6f);
  EXPECT_NEAR(1.5f, f(0.75f), 1e-6f);
  EXPECT_NEAR(0.0f, f(1.0f), 1e-6f);
}

UTEST(ParticleLifeCurve, EasingAppliesPerRamp) {
  auto f = [](float t) {
    return EvalParticleLifeCurve(t, 0.0f, 1.0f, 0.0f, 0.5f, 0.0f, eEasing_QuadIn, eEasing_QuadOut);
  };
  EXPECT_NEAR(0.25f, f(0.25f), 1e-6f);        // QuadIn(0.5)
  EXPECT_NEAR(1.0f - 0.75f, f(0.75f), 1e-6f); // 1 - QuadOut(0.5)
}

UTEST(ParticleLifeCurve, ZeroMiddleTimeStartsAtMiddle) {
  // Most retail emitters leave MiddleRel*Time at 0: the curve is middle -> end.
  const float v = EvalParticleLifeCurve(0.0f, 5.0f, 2.0f, 0.0f, 0.0f, 0.0f, eEasing_Linear, eEasing_Linear);
  EXPECT_NEAR(2.0f, v, 1e-6f);
}

UTEST(ParticleLifeCurve, MiddleToEndOfOneHoldsMiddle) {
  // Time + length covering the whole life must not divide by zero.
  const float v = EvalParticleLifeCurve(0.999f, 0.0f, 2.0f, 7.0f, 0.5f, 0.5f, eEasing_Linear, eEasing_Linear);
  EXPECT_NEAR(2.0f, v, 1e-6f);
}

UTEST(ParticleLifeCurve, WorksOnVectors) {
  const cVector2f v = EvalParticleLifeCurve(0.5f, cVector2f(0, 0), cVector2f(2, 4), cVector2f(0, 0), 1.0f, 0.0f,
                                            eEasing_Linear, eEasing_Linear);
  EXPECT_NEAR(1.0f, v.x, 1e-6f);
  EXPECT_NEAR(2.0f, v.y, 1e-6f);
}

UTEST(ParticleSphere, RadiusStaysInShell) {
  cMath::Randomize(1234);
  for (int i = 0; i < 2000; ++i) {
    const cVector3f p = cMath::RandomSphereRangeInsidePoint(cVector2f(0, 0), cVector2f(kPif, k2Pif), 0.5f, 2.0f);
    const float r = p.Length();
    EXPECT_GE(r, 0.5f - 1e-4f);
    EXPECT_LE(r, 2.0f + 1e-4f);
  }
}

UTEST(ParticleSphere, RadiusIsUniformByVolume) {
  // Inside a solid ball, half the volume lies beyond r = 0.5^(1/3) ~ 0.794.
  cMath::Randomize(99);
  int outer = 0;
  const int n = 20000;
  for (int i = 0; i < n; ++i) {
    const cVector3f p = cMath::RandomSphereRangeInsidePoint(cVector2f(0, 0), cVector2f(kPif, k2Pif), 0.0f, 1.0f);
    if (p.Length() > std::cbrt(0.5f)) ++outer;
  }
  EXPECT_NEAR(0.5f, (float)outer / n, 0.02f);
}

UTEST(ParticleSphere, ZeroAnglesPointUp) {
  const cVector3f p = cMath::RandomSphereRangeInsidePoint(cVector2f(0, 0), cVector2f(0, 0), 3.0f, 3.0f);
  EXPECT_NEAR(0.0f, p.x, 1e-5f);
  EXPECT_NEAR(3.0f, p.y, 1e-5f);
  EXPECT_NEAR(0.0f, p.z, 1e-5f);
}

UTEST_MAIN();
