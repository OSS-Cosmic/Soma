// cButtonStates: no press is lost, however many events one update brings.
#include "input/ButtonStates.h"
#include "utest.h"

using namespace hpl;

namespace {
// Presses an action sees: up in one update, down in the next.
struct cCounter {
    cButtonStates mStates{4};
    bool mbWas = false;
    int mlPresses = 0;
    void End() {
        const bool bDown = mStates.IsDown(1);
        if (bDown && !mbWas) ++mlPresses;
        mbWas = bDown;
    }
    void Idle(int alNum) { while (alNum-- > 0) { mStates.BeginUpdate(); End(); } }
};
}

UTEST(ButtonStates, TapInsideOneUpdateIsOnePress) {
    cCounter c;
    c.mStates.BeginUpdate();
    c.mStates.Set(1, true);
    c.mStates.Set(1, false);
    c.End();
    EXPECT_TRUE(c.mStates.IsDown(1));
    EXPECT_FALSE(c.mStates.IsDown(2));
    c.Idle(1);
    EXPECT_FALSE(c.mStates.IsDown(1));
    c.Idle(5);
    EXPECT_EQ(c.mlPresses, 1);
}

UTEST(ButtonStates, HeldKeyWithRepeatsIsOnePress) {
    cCounter c;
    for (int i = 0; i < 10; ++i) {
        c.mStates.BeginUpdate();
        c.mStates.Set(1, true);
        c.mStates.Set(1, true);
        c.End();
        EXPECT_TRUE(c.mStates.IsDown(1));
    }
    EXPECT_EQ(c.mlPresses, 1);
}

UTEST(ButtonStates, ReleaseIsSeenAtOnce) {
    cCounter c;
    c.mStates.BeginUpdate();
    c.mStates.Set(1, true);
    c.End();
    c.mStates.BeginUpdate();
    c.mStates.Set(1, false);
    c.End();
    EXPECT_FALSE(c.mStates.IsDown(1));
}

UTEST(ButtonStates, ReleaseAndPressInsideOneUpdate) {
    cCounter c;
    c.mStates.BeginUpdate();
    c.mStates.Set(1, true);
    c.End();
    c.mStates.BeginUpdate();
    c.mStates.Set(1, false);
    c.mStates.Set(1, true);
    c.End();
    EXPECT_FALSE(c.mStates.IsDown(1));
    c.Idle(3);
    EXPECT_TRUE(c.mStates.IsDown(1));
    EXPECT_EQ(c.mlPresses, 2);
}

UTEST(ButtonStates, DoubleTapInsideOneUpdate) {
    cCounter c;
    c.mStates.BeginUpdate();
    for (int i = 0; i < 2; ++i) {
        c.mStates.Set(1, true);
        c.mStates.Set(1, false);
    }
    c.End();
    c.Idle(5);
    EXPECT_EQ(c.mlPresses, 2);
    EXPECT_FALSE(c.mStates.IsDown(1));
}

UTEST_MAIN()
