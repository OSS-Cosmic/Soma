// The rectangle a prop screen's area light is fitted to (LuxScreenRect.h).
#include "LuxScreenRect.h"
#include "utest.h"

namespace {
// 2 x 1 quad in the XY plane facing +Z: position, uv, normal.
const float kQuad[] = {
    -1, -0.5f, 0, 0, 1, 0, 0, 1, 1, -0.5f, 0, 1, 1, 0, 0, 1,
    1,  0.5f,  0, 1, 0, 0, 0, 1, -1, 0.5f, 0, 0, 0, 0, 0, 1,
};
const unsigned int kIdx[] = {0, 1, 2, 0, 2, 3};
const unsigned int kIdxFlipped[] = {0, 2, 1, 0, 3, 2};

bool Fit(const float *v, const unsigned int *idx, cLuxScreenRect &r, bool normals = true) {
    return LuxFitScreenRect(v, 8, v + 3, 8, normals ? v + 5 : nullptr, 8, idx, 6, r);
}
} // namespace

UTEST(ScreenRect, AxesAndSize) {
    cLuxScreenRect r;
    ASSERT_TRUE(Fit(kQuad, kIdx, r));
    EXPECT_NEAR(r.mfWidth, 2.0f, 1e-5f);
    EXPECT_NEAR(r.mfHeight, 1.0f, 1e-5f);
    EXPECT_NEAR(r.mvRight[0], 1.0f, 1e-5f);
    EXPECT_NEAR(r.mvUp[1], 1.0f, 1e-5f);
    EXPECT_NEAR(r.mvNormal[2], 1.0f, 1e-5f);
    EXPECT_NEAR(r.mvCenter[0], 0.0f, 1e-5f);
}

UTEST(ScreenRect, VertexNormalsDecideTheSide) {
    cLuxScreenRect r;
    ASSERT_TRUE(Fit(kQuad, kIdxFlipped, r));
    EXPECT_NEAR(r.mvNormal[2], 1.0f, 1e-5f);
    ASSERT_TRUE(Fit(kQuad, kIdxFlipped, r, false));
    EXPECT_NEAR(r.mvNormal[2], -1.0f, 1e-5f);
}

UTEST(ScreenRect, MirroredUv) {
    float v[32];
    std::copy(kQuad, kQuad + 32, v);
    for (int i = 0; i < 4; ++i) v[i * 8 + 3] = 1.0f - v[i * 8 + 3];
    cLuxScreenRect r;
    ASSERT_TRUE(Fit(v, kIdx, r));
    EXPECT_NEAR(r.mvRight[0], -1.0f, 1e-5f);
    EXPECT_NEAR(r.mvUp[1], 1.0f, 1e-5f);
    EXPECT_NEAR(r.mfWidth, 2.0f, 1e-5f);
}

UTEST(ScreenRect, OffsetAndTiledUv) {
    float v[32];
    std::copy(kQuad, kQuad + 32, v);
    for (int i = 0; i < 4; ++i) {
        v[i * 8] += 5; v[i * 8 + 2] += 3;
        v[i * 8 + 3] *= 4;
    }
    cLuxScreenRect r;
    ASSERT_TRUE(Fit(v, kIdx, r));
    EXPECT_NEAR(r.mvCenter[0], 5.0f, 1e-4f);
    EXPECT_NEAR(r.mvCenter[2], 3.0f, 1e-4f);
    EXPECT_NEAR(r.mfWidth, 2.0f, 1e-4f);
}

UTEST(ScreenRect, RejectsDegenerate) {
    float v[32];
    std::copy(kQuad, kQuad + 32, v);
    for (int i = 0; i < 4; ++i) v[i * 8 + 3] = v[i * 8 + 4] = 0;
    cLuxScreenRect r;
    EXPECT_FALSE(Fit(v, kIdx, r)); // no UVs
    std::copy(kQuad, kQuad + 32, v);
    for (int i = 0; i < 4; ++i) v[i * 8 + 1] = 0;
    EXPECT_FALSE(Fit(v, kIdx, r)); // no area
}

UTEST_MAIN()
