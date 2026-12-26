// ForEachImGuiUVQuad against the retail cImGui::DrawGfx splitting (see gui/ImGuiUV.h).
#include "gui/ImGuiUV.h"
#include "utest.h"

#include <limits>
#include <vector>

using namespace hpl;

static std::vector<cImGuiUVQuad> Split(float u0, float v0, float u1, float v1, bool h = false, bool v = false) {
    std::vector<cImGuiUVQuad> out;
    ForEachImGuiUVQuad(u0, v0, u1, v1, h, v, [&](const cImGuiUVQuad& q) { out.push_back(q); });
    return out;
}

#define EXPECT_QUAD(q, x0, y0, x1, y1, u0, v0, u1, v1) \
    EXPECT_NEAR((q).mfX0, x0, 1e-5f); EXPECT_NEAR((q).mfY0, y0, 1e-5f); \
    EXPECT_NEAR((q).mfX1, x1, 1e-5f); EXPECT_NEAR((q).mfY1, y1, 1e-5f); \
    EXPECT_NEAR((q).mfU0, u0, 1e-5f); EXPECT_NEAR((q).mfV0, v0, 1e-5f); \
    EXPECT_NEAR((q).mfU1, u1, 1e-5f); EXPECT_NEAR((q).mfV1, v1, 1e-5f)

UTEST(ImGuiUV, WholePictureIsOneQuad) {
    auto q = Split(0, 0, 1, 1);
    ASSERT_EQ(q.size(), 1u);
    EXPECT_QUAD(q[0], 0, 0, 1, 1, 0, 0, 1, 1);
}

UTEST(ImGuiUV, SliceFillsTheRectangle) { // a strip of the 01_02 tuning logo
    auto q = Split(0, 0.25f, 1, 0.375f);
    ASSERT_EQ(q.size(), 1u);
    EXPECT_QUAD(q[0], 0, 0, 1, 1, 0, 0.25f, 1, 0.375f);
}

UTEST(ImGuiUV, RepeatsFourTimes) { // the station scanlines
    auto q = Split(0, 0, 1, 4);
    ASSERT_EQ(q.size(), 4u);
    for (int i = 0; i < 4; ++i) { EXPECT_QUAD(q[i], 0, i * 0.25f, 1, (i + 1) * 0.25f, 0, 0, 1, 1); }
}

UTEST(ImGuiUV, PartRepeats) {
    auto q = Split(0.5f, 0, 2.5f, 1);
    ASSERT_EQ(q.size(), 3u);
    EXPECT_QUAD(q[0], 0, 0, 0.25f, 1, 0.5f, 0, 1, 1);
    EXPECT_QUAD(q[1], 0.25f, 0, 0.75f, 1, 0, 0, 1, 1);
    EXPECT_QUAD(q[2], 0.75f, 0, 1, 1, 0, 0, 0.5f, 1);
}

UTEST(ImGuiUV, NegativeAndBackwards) {
    auto q = Split(-0.5f, 0, 0.5f, 1);
    ASSERT_EQ(q.size(), 2u);
    EXPECT_QUAD(q[0], 0, 0, 0.5f, 1, 0.5f, 0, 1, 1);
    EXPECT_QUAD(q[1], 0.5f, 0, 1, 1, 0, 0, 0.5f, 1);
    q = Split(1, 0, 0, 1);
    ASSERT_EQ(q.size(), 1u);
    EXPECT_QUAD(q[0], 0, 0, 1, 1, 1, 0, 0, 1);
}

UTEST(ImGuiUV, FlipSwapsEachQuad) {
    auto q = Split(0, 0.25f, 1, 0.5f, true, true);
    ASSERT_EQ(q.size(), 1u);
    EXPECT_QUAD(q[0], 0, 0, 1, 1, 1, 0.5f, 0, 0.25f);
}

UTEST(ImGuiUV, EmptyOrBrokenRange) {
    EXPECT_EQ(Split(0, 0, 0, 1).size(), 0u);
    EXPECT_EQ(Split(0, 0.5f, 1, 0.5f).size(), 0u);
    EXPECT_EQ(Split(0, 0, std::numeric_limits<float>::quiet_NaN(), 1).size(), 0u);
    EXPECT_LE(Split(0, 0, 1e30f, 1).size(), 1024u);
}

UTEST_MAIN()
