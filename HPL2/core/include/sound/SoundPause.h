/*
 * Why a sound is paused. Pauses overlap (a script pauses a voice, the menu
 * opens, the window loses focus), so each source sets and clears its own bit
 * and the sound only plays when none is left.
 */

#ifndef HPL_SOUND_PAUSE_H
#define HPL_SOUND_PAUSE_H

namespace hpl {

	enum eSoundPauseReason
	{
		eSoundPauseReason_Script =		1,	// SetPaused / PauseAll calls
		eSoundPauseReason_Focus =		2,	// The window lost input focus
		eSoundPauseReason_Game =		4,	// The game is paused (menu)
		eSoundPauseReason_Container =	8	// Another updater container is active
	};

	class cSoundPauseState
	{
	public:
		void Set(eSoundPauseReason aReason, bool abX)
		{
			if(abX)	mlReasons |= (unsigned)aReason;
			else	mlReasons &= ~(unsigned)aReason;
		}
		void Clear(){ mlReasons = 0; }

		bool Has(eSoundPauseReason aReason) const { return (mlReasons & (unsigned)aReason) != 0; }
		bool IsPaused() const { return mlReasons != 0; }
		/** Time stands still: fades and the like stop too. A script pause does not do that. */
		bool IsFrozen() const { return Has(eSoundPauseReason_Focus) || Has(eSoundPauseReason_Game); }

		/**
		 * Sound entry types (bits of eSoundEntryType) a game pause covers: everything
		 * playing but HPL3's "Safe" type (bit 31, loading screen sounds), and of the
		 * sounds started during the pause all but Gui (4), which the menu itself uses.
		 */
		static constexpr unsigned kGamePauseTypes = 0x7FFFFFFFu;
		static constexpr unsigned kGamePauseNewTypes = kGamePauseTypes & ~4u;

	private:
		unsigned mlReasons = 0;
	};

};
#endif // HPL_SOUND_PAUSE_H
