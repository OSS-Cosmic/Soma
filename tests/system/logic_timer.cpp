#include "system/LogicTimer.h"
#include "system/Platform.h"
#include "utest.h"

static double nowMs;
double hpl::cPlatform::GetApplicationTimeX() { return nowMs / 1000.0; }

static int RunBatch(hpl::cLogicTimer &timer, double tickCostMs) {
    const double startMs = nowMs;
    int steps = 0;
    while (timer.WantUpdate(startMs)) {
        nowMs += tickCostMs;
        ++steps;
    }
    timer.EndUpdateLoop();
    return steps;
}

UTEST(LogicTimer, SlowTickDefersNewDebtUntilNextBatch) {
    nowMs = 0;
    hpl::cLogicTimer timer(60, nullptr);
    nowMs = 1;
    EXPECT_EQ(1, RunBatch(timer, 40));
    EXPECT_EQ(2, RunBatch(timer, 0));
    EXPECT_EQ(0, RunBatch(timer, 0));
}

UTEST(LogicTimer, LongStallStillCapsAndResets) {
    nowMs = 0;
    hpl::cLogicTimer timer(60, nullptr);
    nowMs = 500;
    EXPECT_EQ(6, RunBatch(timer, 0));
    EXPECT_EQ(0, RunBatch(timer, 0));
}

UTEST_MAIN();
