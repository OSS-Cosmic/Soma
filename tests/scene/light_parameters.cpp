#include "scene/LightParameters.h"
#include "utest.h"

#include <cmath>
#include <limits>

// The contract under test: a light with retail attributes gets its intensity from
// Radius * Brightness and its reach from Radius; area and directional lights
// author Intensity and Radius directly. Reading the attributes is LoadLight's
// job (EngineFileLoading.cpp), which cannot be linked without the engine.

using namespace hpl;

namespace {
bool NearlyEqual(float a, float b) { return std::fabs(a - b) <= 1e-4f * std::fmax(1.0f, std::fabs(b)); }
} // namespace

UTEST(LightElementInfo, LegacyShapesAreNotRayTracedOnly) {
  const cLightElementInfo point = GetLightElementInfo("PointLight");
  ASSERT_TRUE(point.mbValid);
  ASSERT_EQ(eLightElementShape_Point, point.mShape);
  ASSERT_FALSE(point.mbRayTracedOnly);

  const cLightElementInfo box = GetLightElementInfo("BoxLight");
  ASSERT_TRUE(box.mbValid);
  ASSERT_EQ(eLightElementShape_Box, box.mShape);
  ASSERT_FALSE(box.mbRayTracedOnly);
}

UTEST(LightElementInfo, AreaLightIsRayTracedOnly) {
  const cLightElementInfo area = GetLightElementInfo("AreaLight");
  ASSERT_TRUE(area.mbValid);
  ASSERT_EQ(eLightElementShape_Area, area.mShape);
  // No retail class: it authors Intensity and Radius directly.
  ASSERT_TRUE(area.mbRayTracedOnly);
}

UTEST(LightElementInfo, DirectionalLightIsRayTracedOnly) {
  const cLightElementInfo sun = GetLightElementInfo("DirectionalLight");
  ASSERT_TRUE(sun.mbValid);
  ASSERT_EQ(eLightElementShape_Directional, sun.mShape);
  ASSERT_TRUE(sun.mbRayTracedOnly);
}

UTEST(LightElementInfo, UnknownTagIsInvalid) {
  ASSERT_FALSE(GetLightElementInfo("Sound").mbValid);
  ASSERT_FALSE(GetLightElementInfo(nullptr).mbValid);
}

UTEST(RetailLightIntensity, IsRadiusTimesBrightness) {
  ASSERT_TRUE(NearlyEqual(3.0f, RetailLightIntensity(3.0f, 1.0f)));
  ASSERT_TRUE(NearlyEqual(1.5f, RetailLightIntensity(3.0f, 0.5f)));
}

UTEST(RetailLightIntensity, NegativeValuesAreDark) {
  ASSERT_TRUE(NearlyEqual(0.0f, RetailLightIntensity(3.0f, -2.0f)));
  ASSERT_TRUE(NearlyEqual(0.0f, RetailLightIntensity(-3.0f, -2.0f)));
}

UTEST_MAIN()

UTEST(LightElementInfo, CylinderLightIsDual) {
  // A tube light is a point light with a SourceLength: it keeps the point
  // light's retail attributes, so it is not ray-traced only.
  const cLightElementInfo tube = GetLightElementInfo("CylinderLight");
  ASSERT_TRUE(tube.mbValid);
  ASSERT_EQ(eLightElementShape_Cylinder, tube.mShape);
  ASSERT_FALSE(tube.mbRayTracedOnly);
}

UTEST(LightElementInfo, BakedLightIsDual) {
  const cLightElementInfo baked = GetLightElementInfo("BakedLight");
  ASSERT_TRUE(baked.mbValid);
  ASSERT_EQ(eLightElementShape_Baked, baked.mShape);
  ASSERT_FALSE(baked.mbRayTracedOnly);
}

UTEST(LightElementInfo, BoxEmitterLightIsDualAndNotRetailBox) {
  // A box emitter is a point light with a SourceSize box: point-light schema,
  // and a different shape from the retail BoxLight fill volume.
  const cLightElementInfo box = GetLightElementInfo("BoxEmitterLight");
  ASSERT_TRUE(box.mbValid);
  ASSERT_EQ(eLightElementShape_BoxEmitter, box.mShape);
  ASSERT_FALSE(box.mbRayTracedOnly);
  ASSERT_EQ(eLightElementShape_Box, GetLightElementInfo("BoxLight").mShape);
}

UTEST(CylinderLight, CappedEndsFadeTowardAxis) {
  // Beside the tube (direction perpendicular to the axis): full light.
  ASSERT_TRUE(NearlyEqual(1.0f, CappedTubeFactor(0.0f)));
  // On the axis past either end: the end disc does not emit.
  ASSERT_TRUE(NearlyEqual(0.0f, CappedTubeFactor(1.0f)));
  ASSERT_TRUE(NearlyEqual(0.0f, CappedTubeFactor(-1.0f)));
  // 45 degrees off the axis: sin(45) of the side's projected area.
  ASSERT_TRUE(NearlyEqual(std::sqrt(0.5f), CappedTubeFactor(std::sqrt(0.5f))));
  // Smooth and monotonic between, no hard edge.
  ASSERT_GT(CappedTubeFactor(0.5f), CappedTubeFactor(0.9f));
  ASSERT_GT(CappedTubeFactor(0.9f), 0.0f);
  // Rounding past |cos| = 1 clamps to dark, never NaN.
  ASSERT_TRUE(NearlyEqual(0.0f, CappedTubeFactor(1.0001f)));
}

UTEST(LightGoboType, ParseIsCaseInsensitive) {
  ASSERT_EQ(eLightGoboType_Specular, ParseLightGoboType("Specular"));
  ASSERT_EQ(eLightGoboType_Specular, ParseLightGoboType("SPECULAR"));
  ASSERT_EQ(eLightGoboType_DiffuseSpecular, ParseLightGoboType("diffuseSpecular"));
  ASSERT_EQ(eLightGoboType_Diffuse, ParseLightGoboType("Diffuse"));
  // Unknown, empty and missing values are the default diffuse gobo.
  ASSERT_EQ(eLightGoboType_Diffuse, ParseLightGoboType("Spec"));
  ASSERT_EQ(eLightGoboType_Diffuse, ParseLightGoboType(""));
  ASSERT_EQ(eLightGoboType_Diffuse, ParseLightGoboType(nullptr));
}

// Capsule-map coordinates for a cylinder light's 2D emission profile. Same
// reference values as tests/graphics/test_fixture_profiles.py, which pins the
// baker's mirror of this function.
UTEST(TubeProfileUV, MatchesTheBakerReference) {
  const float kLength = 1.2f;
  const struct { float x, y, z, u, v; } cases[] = {
      {0.0f, 1.0f, 0.0f, 0.5f, 0.5f},     {0.3f, 0.0f, 1.0f, 0.6875f, 0.75f},
      {-0.6f, -1.0f, 0.0f, 0.125f, 1.0f}, {0.6f, 0.0f, -1.0f, 0.875f, 0.25f},
      {1.6f, 1.0f, 0.0f, 0.9375f, 0.5f},
  };
  for (const auto &c : cases) {
    float u = -1.0f, v = -1.0f;
    TubeProfileUV(c.x, c.y, c.z, kLength, &u, &v);
    EXPECT_NEAR(u, c.u, 1e-5f);
    EXPECT_NEAR(v, c.v, 1e-5f);
  }
}

UTEST(TubeProfileUV, AxisPolesAndEndJoinsAreContinuous) {
  float u = -1.0f, v = -1.0f;
  TubeProfileUV(-5.0f, 0.0f, 0.0f, 1.2f, &u, &v);
  EXPECT_NEAR(u, 0.0f, 1e-6f);
  TubeProfileUV(5.0f, 0.0f, 0.0f, 1.2f, &u, &v);
  EXPECT_NEAR(u, 1.0f, 1e-6f);
  float uIn = 0.0f, uOut = 0.0f;
  TubeProfileUV(0.6f - 1e-4f, 1.0f, 0.0f, 1.2f, &uIn, &v);
  TubeProfileUV(0.6f + 1e-4f, 1.0f, 0.0f, 1.2f, &uOut, &v);
  EXPECT_NEAR(uIn, uOut, 1e-3f);
}
