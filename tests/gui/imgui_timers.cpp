// cImGuiTimers against the retail timer list rules (see gui/ImGuiTimers.h).
#include "gui/ImGuiTimers.h"
#include "utest.h"

using namespace hpl;

UTEST(ImGuiTimers, OverForOneFrame) {
    cImGuiTimers t;
    t.Add(1, 0.5f);
    t.EndFrame();
    t.BeginFrame(0.25f);
    EXPECT_TRUE(t.Exists(1));
    EXPECT_FALSE(t.Over(1));
    t.EndFrame();
    t.BeginFrame(0.25f);
    EXPECT_TRUE(t.Over(1));
    t.EndFrame();
    EXPECT_FALSE(t.Exists(1));
    EXPECT_FALSE(t.Over(1));
}

UTEST(ImGuiTimers, AddWhileRunningDoesNotRestart) {
    cImGuiTimers t;
    t.Add(1, 1.0f);
    t.EndFrame();
    t.BeginFrame(0.5f);
    t.Add(1, 1.0f);
    t.EndFrame();
    t.BeginFrame(0.5f);
    EXPECT_TRUE(t.Over(1)); // the first one, on time
    t.EndFrame();
    EXPECT_TRUE(t.Exists(1)); // the second one still runs
    t.BeginFrame(0.5f);
    EXPECT_TRUE(t.Over(1));
    t.EndFrame();
    EXPECT_FALSE(t.Exists(1));
}

UTEST(ImGuiTimers, StillOverAfterReAdd) {
    cImGuiTimers t;
    t.Add(1, 0.5f);
    t.BeginFrame(0.5f);
    ASSERT_TRUE(t.Over(1));
    t.Add(1, 0.5f);
    EXPECT_TRUE(t.Over(1));
    t.EndFrame();
    EXPECT_TRUE(t.Exists(1));
    EXPECT_FALSE(t.Over(1));
}

UTEST(ImGuiTimers, StopRemovesAll) {
    cImGuiTimers t;
    t.Add(1, 1.0f);
    t.Add(2, 1.0f);
    t.Add(1, 2.0f);
    t.Stop(1);
    EXPECT_FALSE(t.Exists(1));
    EXPECT_TRUE(t.Exists(2));
}

UTEST(ImGuiTimers, RepeatStartsThenFiresAtTheFullTime) {
    cImGuiTimers t;
    EXPECT_FALSE(t.Repeat(1, 0.5f));
    t.EndFrame();
    t.BeginFrame(0.75f);
    EXPECT_TRUE(t.Repeat(1, 0.5f));
    t.EndFrame();
    t.BeginFrame(0.375f); // no carry-over of the 0.25 it was late
    EXPECT_FALSE(t.Repeat(1, 0.5f));
    t.EndFrame();
    t.BeginFrame(0.125f);
    EXPECT_TRUE(t.Repeat(1, 0.5f));
}

UTEST(ImGuiTimers, UnusedRepeatIsDropped) {
    cImGuiTimers t;
    t.Repeat(1, 5.0f);
    t.EndFrame();
    EXPECT_TRUE(t.Exists(1));
    t.BeginFrame(0.1f);
    t.EndFrame();
    EXPECT_FALSE(t.Exists(1));
}

UTEST_MAIN()
