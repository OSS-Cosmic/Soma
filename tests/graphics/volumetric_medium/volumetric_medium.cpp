// VolumetricMedium.h: the authored-fog -> physical-medium conversion and the
// froxel integration the Standard renderer's volumetric fog uses
// (soma/slang/Volumetric).
#include "VolumetricMedium.h"

#include "utest.h"

#include <cmath>

using namespace hpl;

UTEST(VolumetricMedium, ExtinctionReachesAuthoredAlphaAtFogEnd) {
  for (float alpha : {0.1f, 0.5f, 0.9f}) {
    const float span = 25.0f;
    const float sigma = volumetricExtinction(alpha, span);
    ASSERT_NEAR(std::exp(-sigma * span), 1.0f - alpha, 1e-5f);
  }
  // Fully opaque fog is clamped, never infinite.
  ASSERT_TRUE(std::isfinite(volumetricExtinction(1.0f, 10.0f)));
  ASSERT_NEAR(std::exp(-volumetricExtinction(1.0f, 10.0f) * 10.0f), 1.0f - kVolumetricMaxAlpha,
              1e-5f);
  ASSERT_EQ(volumetricExtinction(0.5f, 0.0f), 0.0f);
  ASSERT_EQ(volumetricExtinction(0.0f, 10.0f), 0.0f);
}

UTEST(VolumetricMedium, AbsorptionMatchesWaterTintOverSpan) {
  // Underwater.slang waterAbsorption: tint^(1.2 * amount), amount 1 at the end.
  for (float tint : {0.2f, 0.6f, 1.0f}) {
    const float span = 12.0f;
    ASSERT_NEAR(std::exp(-volumetricAbsorption(tint, span) * span), std::pow(tint, 1.2f), 1e-5f);
  }
  ASSERT_TRUE(std::isfinite(volumetricAbsorption(0.0f, 5.0f)));
}

UTEST(VolumetricMedium, AlbedoIsClampedBelowOne) {
  ASSERT_EQ(volumetricAlbedo(-1.0f), 0.0f);
  ASSERT_NEAR(volumetricAlbedo(0.5f), 0.5f, 1e-6f);
  ASSERT_NEAR(volumetricAlbedo(3.0f), kVolumetricMaxAlbedo, 1e-6f);
}

UTEST(VolumetricMedium, HenyeyGreensteinIsNormalised) {
  for (float g : {-0.5f, 0.0f, 0.3f, 0.85f}) {
    // Integral over the sphere: 2 pi * int_{-1}^{1} p(mu) dmu.
    const int n = 200000;
    double sum = 0.0;
    for (int i = 0; i < n; ++i) {
      const float mu = -1.0f + 2.0f * (i + 0.5f) / n;
      sum += volumetricPhaseHG(mu, g);
    }
    const double integral = 2.0 * kVolumetricPi * sum * (2.0 / n);
    ASSERT_NEAR(integral, 1.0, 2e-3);
  }
  // Isotropic: 1 / (4 pi) everywhere.
  ASSERT_NEAR(volumetricPhaseHG(0.3f, 0.0f), 1.0f / (4.0f * kVolumetricPi), 1e-6f);
  // Forward scattering peaks forward.
  ASSERT_GT(volumetricPhaseHG(1.0f, 0.85f), volumetricPhaseHG(-1.0f, 0.85f));
}

UTEST(VolumetricMedium, SliceMappingRoundTrips) {
  const float zNear = 0.05f, zFar = 200.0f;
  ASSERT_NEAR(volumetricSliceDepth(0.0f, zNear, zFar), zNear, 1e-6f);
  ASSERT_NEAR(volumetricSliceDepth(1.0f, zNear, zFar), zFar, 1e-3f);
  for (float t : {0.1f, 0.37f, 0.8f})
    ASSERT_NEAR(volumetricDepthToSlice(volumetricSliceDepth(t, zNear, zFar), zNear, zFar), t, 1e-5f);
  // Nearer than zNear clamps to the first slice.
  ASSERT_NEAR(volumetricDepthToSlice(0.0f, zNear, zFar), 0.0f, 1e-6f);
}

// VolumetricIntegrate.cs.slang on one column of a homogeneous medium with a
// constant in-scatter source: must match L * (1 - e^{-sigma d}) at every
// slice (the plan's analytic sanity check, within 2%).
UTEST(VolumetricMedium, IntegrationMatchesHomogeneousAnalytic) {
  const float zNear = 0.05f, zFar = 120.0f, sigma = 0.08f, radiance = 2.0f;
  const float S = sigma * radiance; // sigma_s * L with albedo 1
  const unsigned slices = 64;
  float inscatter = 0.0f, transmittance = 1.0f, prev = 0.0f;
  for (unsigned z = 0; z < slices; ++z) {
    const float depth = volumetricSliceDepth(float(z + 1) / slices, zNear, zFar);
    const float len = depth - prev;
    prev = depth;
    inscatter += transmittance * volumetricSlabScatter(S, sigma, len);
    transmittance *= std::exp(-sigma * len);
    const float expected = radiance * (1.0f - std::exp(-sigma * depth));
    ASSERT_NEAR(transmittance, std::exp(-sigma * depth), 1e-4f);
    ASSERT_LE(std::fabs(inscatter - expected), 0.02f * expected + 1e-6f);
  }
  // Vacuum: the slab integral degenerates to S * length.
  ASSERT_NEAR(volumetricSlabScatter(1.5f, 0.0f, 4.0f), 6.0f, 1e-6f);
}

UTEST_MAIN();
