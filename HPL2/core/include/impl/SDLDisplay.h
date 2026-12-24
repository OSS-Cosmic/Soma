// SDL3 identifies displays by SDL_DisplayID, which is not an index and can
// change across hot-plug. The engine (and the saved config) addresses displays
// by index 0..N-1 in SDL's display order, so every SDL call that takes a
// display goes through this lookup.

#ifndef HPL_SDL_DISPLAY_H
#define HPL_SDL_DISPLAY_H

#include <SDL3/SDL_video.h>

namespace hpl {

	// The SDL display at engine index alDisplay, or the primary display when the
	// index is out of range (e.g. a saved monitor that is no longer attached).
	inline SDL_DisplayID SDLDisplayFromIndex(int alDisplay)
	{
		int lCount = 0;
		SDL_DisplayID *pIds = SDL_GetDisplays(&lCount);
		SDL_DisplayID lDisplayId = 0;
		if(pIds && alDisplay >= 0 && alDisplay < lCount)
			lDisplayId = pIds[alDisplay];
		SDL_free(pIds);
		return lDisplayId != 0 ? lDisplayId : SDL_GetPrimaryDisplay();
	}

	// The engine index of an SDL display, or 0 when it is not in the list.
	inline int SDLDisplayToIndex(SDL_DisplayID aDisplay)
	{
		int lCount = 0;
		SDL_DisplayID *pIds = SDL_GetDisplays(&lCount);
		int lIndex = 0;
		for(int i = 0; pIds && i < lCount; ++i)
		{
			if(pIds[i] == aDisplay) { lIndex = i; break; }
		}
		SDL_free(pIds);
		return lIndex;
	}

	inline int SDLDisplayCount()
	{
		int lCount = 0;
		SDL_free(SDL_GetDisplays(&lCount));
		return lCount;
	}
}

#endif // HPL_SDL_DISPLAY_H
