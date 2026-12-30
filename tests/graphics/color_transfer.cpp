#include "graphics/Color.h"
#include "utest.h"

#include <cmath>

using hpl::linearToSRGB;
using hpl::sRGBToLinear;

UTEST(ColorTransfer, Endpoints) {
  EXPECT_EQ(sRGBToLinear(0.0f), 0.0f);
  EXPECT_EQ(linearToSRGB(0.0f), 0.0f);
  EXPECT_NEAR(sRGBToLinear(1.0f), 1.0f, 1e-6f);
  EXPECT_NEAR(linearToSRGB(1.0f), 1.0f, 1e-6f);
  EXPECT_NEAR(sRGBToLinear(0.5f), 0.214041f, 1e-5f);
}

// The linear toe and the power segment must meet at each threshold.
UTEST(ColorTransfer, ContinuousAtThresholds) {
  EXPECT_NEAR(sRGBToLinear(0.04045f), sRGBToLinear(std::nextafter(0.04045f, 1.0f)), 1e-6f);
  EXPECT_NEAR(linearToSRGB(0.0031308f), linearToSRGB(std::nextafter(0.0031308f, 1.0f)), 1e-5f);
}

UTEST(ColorTransfer, RoundTripIncludingOverbright) {
  for (int i = 0; i <= 400; ++i) {
    const float x = (float)i / 100.0f;
    EXPECT_NEAR(linearToSRGB(sRGBToLinear(x)), x, 1e-4f);
  }
}
