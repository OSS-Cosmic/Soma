// cImGuiLayoutState against the retail positioning rules (see gui/ImGuiLayout.h
// for the addresses the expected values were read from).
#include "gui/ImGuiLayout.h"
#include "utest.h"

using namespace hpl;

namespace {
cImGuiLayoutState Root() {
    cImGuiLayoutState ui;
    ui.Reset(cVector2f(800, 600));
    return ui;
}
} // namespace

#define EXPECT_POS(v, X, Y, Z)        \
    do {                              \
        const cVector3f got = (v);    \
        EXPECT_NEAR(X, got.x, 1e-4f); \
        EXPECT_NEAR(Y, got.y, 1e-4f); \
        EXPECT_NEAR(Z, got.z, 1e-4f); \
    } while (0)

UTEST(ImGuiLayout, GroupOffsetsAndKeepsSizeAsGiven) {
    cImGuiLayoutState ui = Root();
    EXPECT_POS(ui.GetFinalPosition(cVector3f(5, 6, 7), cVector2f(1, 1)), 5, 6, 7);
    ui.GroupBegin(cVector3f(100, 50, 1), cVector2f(-1, -1), false);
    EXPECT_NEAR(-1.0f, ui.mGroup.mvSize.x, 0);
    EXPECT_NEAR(-1.0f, ui.mGroup.mvSize.y, 0);
    ui.GroupBegin(cVector3f(10, 20, 1), cVector2f(200, 100), false);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(1, 2, 3), cVector2f(9, 9)), 111, 72, 5);
    EXPECT_FALSE(ui.GroupEnd());
    EXPECT_POS(ui.mGroup.mvPos, 100, 50, 1);
    ui.GroupEnd();
    EXPECT_TRUE(ui.IsRoot());
    EXPECT_NEAR(800.0f, ui.mGroup.mvSize.x, 0);
}

UTEST(ImGuiLayout, XAdvancesBySizeAndSpacingOnly) {
    cImGuiLayoutState ui = Root();
    ui.LayoutBegin(eImGuiLayout_X, cVector3f(10, 20, 2), cVector2f(400, 100), cVector2f(45, 0));
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(32, 32)), 10, 20, 2);
    // The widget's own offset moves it but not the cursor.
    EXPECT_POS(ui.GetFinalPosition(cVector3f(5, 3, 0), cVector2f(32, 32)), 92, 23, 2);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(32, 10)), 164, 20, 2);
    EXPECT_NEAR(35.0f, ui.mLayout.mfTotal, 1e-4f); // max(0, pos.y + size.y)
}

UTEST(ImGuiLayout, YAdvancesByOffsetAndHeight) {
    cImGuiLayoutState ui = Root();
    ui.LayoutBegin(eImGuiLayout_Y, cVector3f(10, 20, 0), cVector2f(100, 500), cVector2f(0, 4));
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(50, 30)), 10, 20, 0);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0, 6, 0), cVector2f(50, 10)), 10, 60, 0);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(50, 10)), 10, 74, 0);
    EXPECT_NEAR(68.0f, ui.mLayout.mfTotal, 1e-4f);
}

UTEST(ImGuiLayout, XYWrapsWhenTheRowIsFull) {
    cImGuiLayoutState ui = Root();
    ui.LayoutBegin(eImGuiLayout_XY, cVector3f(100, 100, 0), cVector2f(100, 300), cVector2f(10, 5));
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(40, 20)), 100, 100, 0);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(40, 30)), 150, 100, 0);
    // 200 + 40 > 100 + 100: new row under the tallest widget plus spacing.
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(40, 20)), 100, 135, 0);
    // A widget wider than the layout stays on an empty row.
    ui.AddVerticalSpace(0);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(500, 20)), 100, 155, 0);
}

UTEST(ImGuiLayout, TabbedSnapsToTheTabWidth) {
    cImGuiLayoutState ui = Root();
    ui.LayoutBegin(eImGuiLayout_X_Tabbed, cVector3f(0), cVector2f(400, 50), cVector2f(100, 0));
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(30, 10)), 0, 0, 0);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(130, 10)), 100, 0, 0);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(10, 10)), 300, 0, 0);
}

UTEST(ImGuiLayout, VerticalSpaceEndsTheRow) {
    cImGuiLayoutState ui = Root();
    ui.LayoutBegin(eImGuiLayout_X, cVector3f(10, 10, 0), cVector2f(400, 400), cVector2f(0, 0));
    ui.GetFinalPosition(cVector3f(0), cVector2f(50, 30));
    ui.AddVerticalSpace(7);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(50, 30)), 10, 47, 0);
    ui.AddHorizontalSpace(20, 0);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(50, 30)), 80, 47, 0);
}

UTEST(ImGuiLayout, GroupInLayoutTakesASlotAndPlacesItsOwnWidgets) {
    cImGuiLayoutState ui = Root();
    ui.LayoutBegin(eImGuiLayout_X, cVector3f(10, 10, 0), cVector2f(700, 100), cVector2f(5, 0));
    ui.GroupBegin(cVector3f(0), cVector2f(100, 50), false);
    EXPECT_FALSE(ui.InLayout());
    // Relative to the group, and the layout cursor does not move.
    EXPECT_POS(ui.GetFinalPosition(cVector3f(3, 4, 0), cVector2f(20, 20)), 13, 14, 0);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(3, 4, 0), cVector2f(20, 20)), 13, 14, 0);
    ui.GroupEnd();
    EXPECT_TRUE(ui.InLayout());
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(20, 20)), 115, 10, 0);
}

UTEST(ImGuiLayout, NestedLayoutHeightFeedsTheParentRow) {
    cImGuiLayoutState ui = Root();
    ui.LayoutBegin(eImGuiLayout_Y, cVector3f(0), cVector2f(300, 500), cVector2f(0, 0));
    ui.LayoutBegin(eImGuiLayout_X, cVector3f(0), cVector2f(300, 40), cVector2f(0, 0));
    ui.GetFinalPosition(cVector3f(0), cVector2f(50, 25));
    ui.LayoutEnd();
    // The inner layout took a zero-height slot; its 25 is the pending row height.
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(50, 10)), 0, 0, 0);
    EXPECT_POS(ui.GetFinalPosition(cVector3f(0), cVector2f(50, 10)), 0, 25, 0);
}

UTEST(ImGuiLayout, MissingLayoutSizeIsMeasuredFromTheAbsoluteStart) {
    cImGuiLayoutState ui = Root();
    ui.GroupBegin(cVector3f(100, 50, 0), cVector2f(300, 200), false);
    ui.LayoutBegin(eImGuiLayout_XY, cVector3f(20, 10, 0), cVector2f(-1, -1), cVector2f(0, 0));
    EXPECT_POS(ui.mLayout.mvStart, 120, 60, 0);
    EXPECT_NEAR(180.0f, ui.mLayout.mvSize.x, 1e-4f); // 300 - 120
    EXPECT_NEAR(140.0f, ui.mLayout.mvSize.y, 1e-4f); // 200 - 60
}

UTEST(ImGuiLayout, ClipGroupsNest) {
    cImGuiLayoutState ui = Root();
    ui.GroupBegin(cVector3f(10, 10, 0), cVector2f(100, 100), true);
    ui.GroupBegin(cVector3f(5, 5, 0), cVector2f(50, 50), false);
    EXPECT_POS(ui.mClipGroup.mvPos, 10, 10, 0);
    EXPECT_FALSE(ui.GroupEnd());
    EXPECT_TRUE(ui.GroupEnd());
    EXPECT_POS(ui.mClipGroup.mvPos, 0, 0, 0);
}

UTEST_MAIN()
