#include "scene/SpotClipRange.h"
#include "utest.h"
#include <cmath>

namespace {
// Length of the near plane cFrustum normalizes: the projection's depth row.
float NearPlaneLength(float near, float reach) {
    const auto r = hpl::GetSpotClipRange(near, reach);
    const float z = -r.mfFar / (r.mfFar - r.mfNear);
    const float c = -(r.mfFar * r.mfNear) / (r.mfFar - r.mfNear);
    return std::sqrt(z * z + c * c);
}
}

UTEST(SpotClipRange, KeepsAuthoredPlanes) {
    const auto r = hpl::GetSpotClipRange(1.4f, 8.0f);
    EXPECT_EQ(1.4f, r.mfNear);
    EXPECT_EQ(8.0f, r.mfFar);
}

// Values from 01_01_upsilon_awake: brightness 0 lights, and a NearClipPlane of 0.
UTEST(SpotClipRange, DegenerateLightsGetAValidDepthRow) {
    const float cases[][2] = {{0.1f, 0}, {1.4f, 0}, {4.9f, 0}, {0, 3.5f}, {0, 0}, {2, 2}, {5, 2}};
    for (const auto &c : cases) {
        const auto r = hpl::GetSpotClipRange(c[0], c[1]);
        EXPECT_GT(r.mfNear, 0.0f);
        EXPECT_LT(r.mfNear, r.mfFar);
        const float length = NearPlaneLength(c[0], c[1]);
        EXPECT_TRUE(std::isfinite(length) && length > 0.0f);
    }
}
