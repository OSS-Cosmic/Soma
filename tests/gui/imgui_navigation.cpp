// cImGuiNavigation against the retail focus movement rules (see
// gui/ImGuiNavigation.h for the addresses they were read from).
#include "gui/ImGuiNavigation.h"
#include "utest.h"

using namespace hpl;

namespace {
void Add(cImGuiNavigation &nav, uint64_t id, float x, float y, float w = 100, float h = 20, eImGuiWrap wrap = eImGuiWrap_XY,
         int group = 1) {
    nav.Add(id, cVector3f(x, y, 0), cVector2f(w, h), cVector2f(0, 0), cVector2f(0, 0), wrap, group);
}
// Three rows, declared out of order: position decides, not declaration.
void AddRows(cImGuiNavigation &nav, eImGuiWrap wrap = eImGuiWrap_XY) {
    Add(nav, 3, 0, 80, 100, 20, wrap);
    Add(nav, 1, 0, 0, 100, 20, wrap);
    Add(nav, 2, 0, 40, 100, 20, wrap);
}
} // namespace

UTEST(ImGuiNavigation, ColumnMovesOneRowAndWraps) {
    cImGuiNavigation nav;
    AddRows(nav);
    EXPECT_EQ(2u, nav.Move(1, 0, 1));
    EXPECT_EQ(3u, nav.Move(2, 0, 1));
    EXPECT_EQ(1u, nav.Move(3, 0, 1));
    nav.ClearLastMove();
    EXPECT_EQ(3u, nav.Move(1, 0, -1));
    EXPECT_EQ(2u, nav.Move(3, 0, -1));
}

UTEST(ImGuiNavigation, SidewaysInAColumnStaysPut) {
    cImGuiNavigation nav;
    AddRows(nav);
    EXPECT_EQ(2u, nav.Move(2, 1, 0));
    EXPECT_EQ(2u, nav.Move(2, -1, 0));
}

UTEST(ImGuiNavigation, WrapModeLimitsTheAxis) {
    for (eImGuiWrap wrap : {eImGuiWrap_None, eImGuiWrap_X}) {
        cImGuiNavigation nav;
        AddRows(nav, wrap);
        EXPECT_EQ(3u, nav.Move(3, 0, 1));
        EXPECT_EQ(2u, nav.Move(1, 0, 1));
    }
    cImGuiNavigation nav;
    AddRows(nav, eImGuiWrap_Y);
    EXPECT_EQ(1u, nav.Move(3, 0, 1));
}

UTEST(ImGuiNavigation, SideBySideButtons) {
    cImGuiNavigation nav;
    Add(nav, 1, 0, 0);
    Add(nav, 2, 150, 0);
    EXPECT_EQ(2u, nav.Move(1, 1, 0));
    EXPECT_EQ(1u, nav.Move(2, 1, 0));
    nav.ClearLastMove();
    EXPECT_EQ(1u, nav.Move(1, 0, 1));
}

UTEST(ImGuiNavigation, ReverseReturnsToThePreviousWidget) {
    cImGuiNavigation nav;
    // Two buttons over a wide one: down from either, then up goes back.
    Add(nav, 1, 0, 0);
    Add(nav, 2, 150, 0);
    Add(nav, 3, 0, 40, 250);
    EXPECT_EQ(3u, nav.Move(2, 0, 1));
    EXPECT_EQ(2u, nav.Move(3, 0, -1));
    EXPECT_EQ(3u, nav.Move(2, 0, 1));
    nav.ClearLastMove();
    EXPECT_EQ(1u, nav.Move(3, 0, -1));
}

UTEST(ImGuiNavigation, ReverseIsForgottenWhenTheWidgetsChange) {
    cImGuiNavigation nav;
    Add(nav, 1, 0, 0);
    Add(nav, 2, 150, 0);
    Add(nav, 3, 0, 40, 250);
    EXPECT_EQ(3u, nav.Move(2, 0, 1));
    Add(nav, 4, 500, 500);
    EXPECT_EQ(1u, nav.Move(3, 0, -1));
}

UTEST(ImGuiNavigation, ExpandedSearchReachesOffsetWidgets) {
    cImGuiNavigation nav;
    Add(nav, 1, 0, 0);
    Add(nav, 2, 120, 40); // 70..270 when doubled
    EXPECT_EQ(2u, nav.Move(1, 0, 1));
    cImGuiNavigation far;
    Add(far, 1, 0, 0);
    Add(far, 2, 160, 40); // 110..310 when doubled
    EXPECT_EQ(1u, far.Move(1, 0, 1));
}

UTEST(ImGuiNavigation, SizeExpansionWidensTheWidget) {
    cImGuiNavigation nav;
    nav.Add(1, cVector3f(0, 0, 0), cVector2f(100, 20), cVector2f(0, 1), cVector2f(0, 0), eImGuiWrap_XY, 1);
    Add(nav, 2, 160, 40);
    EXPECT_EQ(2u, nav.Move(1, 0, 1));
}

UTEST(ImGuiNavigation, OnlySharedGroupsAreReached) {
    cImGuiNavigation nav;
    Add(nav, 1, 0, 0, 100, 20, eImGuiWrap_XY, 1);
    Add(nav, 2, 0, 40, 100, 20, eImGuiWrap_XY, 2);
    Add(nav, 3, 0, 80, 100, 20, eImGuiWrap_XY, 3);
    EXPECT_EQ(3u, nav.Move(1, 0, 1));
}

UTEST(ImGuiNavigation, UnknownFocusGoesToTheFirstWidget) {
    cImGuiNavigation nav;
    EXPECT_EQ(9u, nav.Move(9, 0, 1));
    AddRows(nav);
    EXPECT_EQ(3u, nav.Move(9, 0, 1));
    nav.BeginFrame();
    EXPECT_EQ(3u, nav.Move(3, 0, 1));
}

UTEST_MAIN();
