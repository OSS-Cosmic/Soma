/*
 * Which keys or buttons of a device are down, one update at a time. Header only,
 * so it is tested without the engine (tests/gui/button_states.cpp).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hpl {

	/**
	 * All events since the last update arrive together, but actions only see the
	 * state after it: a key pressed and released in between would go unnoticed.
	 * So a button changes at most once per update, and further changes wait for
	 * the next ones.
	 */
	class cButtonStates
	{
	public:
		explicit cButtonStates(size_t alNum) : mvButtons(alNum) {}

		/** Call before passing on the events of an update. */
		void BeginUpdate()
		{
			for(cButton& button : mvButtons)
			{
				button.mbChanged = button.mlWaiting > 0;
				if(button.mbChanged == false) continue;
				button.mbDown = !button.mbDown;
				--button.mlWaiting;
			}
		}

		void Set(size_t alButton, bool abDown)
		{
			cButton& button = mvButtons[alButton];
			const bool bLast = (button.mlWaiting % 2 == 0) == button.mbDown;
			if(abDown == bLast) return; // key repeat
			if(button.mbChanged) ++button.mlWaiting;
			else
			{
				button.mbDown = abDown;
				button.mbChanged = true;
			}
		}

		bool IsDown(size_t alButton) const { return mvButtons[alButton].mbDown; }

	private:
		struct cButton
		{
			bool mbDown = false;
			bool mbChanged = false; // in this update
			uint32_t mlWaiting = 0; // changes left for later updates
		};
		std::vector<cButton> mvButtons;
	};

}
