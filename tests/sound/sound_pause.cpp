#include "sound/SoundPause.h"
#include "utest.h"

#include <initializer_list>

UTEST_MAIN()

using namespace hpl;

UTEST(SoundPause, ClosingTheMenuKeepsAScriptPause) {
    cSoundPauseState pause;
    pause.Set(eSoundPauseReason_Script, true);
    pause.Set(eSoundPauseReason_Game, true);
    EXPECT_TRUE(pause.IsFrozen());
    pause.Set(eSoundPauseReason_Game, false);
    EXPECT_TRUE(pause.IsPaused());
    EXPECT_FALSE(pause.IsFrozen());
    pause.Set(eSoundPauseReason_Script, false);
    EXPECT_FALSE(pause.IsPaused());
}

UTEST(SoundPause, RegainingFocusKeepsTheGamePause) {
    cSoundPauseState pause;
    pause.Set(eSoundPauseReason_Game, true);
    pause.Set(eSoundPauseReason_Focus, true);
    pause.Set(eSoundPauseReason_Focus, false);
    EXPECT_TRUE(pause.IsPaused());
    EXPECT_TRUE(pause.IsFrozen());
}

UTEST(SoundPause, ReasonsDoNotNest) {
    cSoundPauseState pause;
    pause.Set(eSoundPauseReason_Game, true);
    pause.Set(eSoundPauseReason_Game, true);
    pause.Set(eSoundPauseReason_Game, false);
    EXPECT_FALSE(pause.IsPaused());
}

UTEST(SoundPause, StopClearsEveryReason) {
    cSoundPauseState pause;
    pause.Set(eSoundPauseReason_Script, true);
    pause.Set(eSoundPauseReason_Game, true);
    pause.Clear();
    EXPECT_FALSE(pause.IsPaused());
}

// Values of eSoundEntryType, and the script enum's Safe.
UTEST(SoundPause, GamePauseTypes) {
    const unsigned kWorld = 1, kWorldClean = 2, kGui = 4, kGuiWorld = 8, kSafe = 0x80000000u;
    for (unsigned type : {kWorld, kWorldClean, kGui, kGuiWorld})
        EXPECT_TRUE((cSoundPauseState::kGamePauseTypes & type) != 0);
    EXPECT_FALSE((cSoundPauseState::kGamePauseTypes & kSafe) != 0);

    for (unsigned type : {kWorld, kWorldClean, kGuiWorld})
        EXPECT_TRUE((cSoundPauseState::kGamePauseNewTypes & type) != 0);
    for (unsigned type : {kGui, kSafe})
        EXPECT_FALSE((cSoundPauseState::kGamePauseNewTypes & type) != 0);
}
