/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "system/Platform.h"

#include "system/String.h"

#include "system/LowLevelSystem.h"

#include <SDL3/SDL.h>

#include "impl/SDLDisplay.h"
#include "impl/TimerSDL.h"
#include "impl/ThreadSDL.h"
#include "impl/MutexSDL.h"

#include <set>
#include <algorithm>

namespace hpl {
	//////////////////////////////////////////////////////////////////////////
	// APPLICATION
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	unsigned long cPlatform::GetApplicationTime()
	{
		return (unsigned long)SDL_GetTicks();
	}

	//-----------------------------------------------------------------------

	double cPlatform::GetApplicationTimeX()
	{
		static const Uint64 lStart = SDL_GetPerformanceCounter();
		static const double fInvFreq = 1.0 / (double)SDL_GetPerformanceFrequency();
		return (double)(SDL_GetPerformanceCounter() - lStart) * fInvFreq;
	}

	//-----------------------------------------------------------------------

	void cPlatform::Sleep ( const unsigned int alMillisecs )
	{
		SDL_Delay ( alMillisecs );
	}

	void cPlatform::CopyTextToClipboard(const tWString &asText)
	{
        tString tstr = cString::S16BitToUTF8(asText);
        SDL_SetClipboardText(tstr.c_str());
	}

	//-----------------------------------------------------------------------

	tWString cPlatform::LoadTextFromClipboard()
	{
        tWString tstr;
        if (SDL_HasClipboardText()) {
            // Gets utf8 encoded text
            char * clip = SDL_GetClipboardText();
            if (clip) {
                tstr = cString::UTF8ToWChar(clip);
                SDL_free(clip);
            }
        }
		return tstr;
	}

	void cPlatform::GetDisplayResolution(int alDisplay, int& alWidth, int& alHeight)
	{
		const SDL_DisplayMode *pDesktop = SDL_GetDesktopDisplayMode(SDLDisplayFromIndex(alDisplay));
		alWidth = pDesktop ? pDesktop->w : 0;
		alHeight = pDesktop ? pDesktop->h : 0;
	}

	//-----------------------------------------------------------------------
	void cPlatform::GetAvailableVideoModes(tVideoModeVec& avDestVidModes, int alMinBpp, int alMinRefreshRate)
	{
        int ndisplays = 0;
        SDL_DisplayID *pDisplays = SDL_GetDisplays(&ndisplays);

        std::set<cVideoMode, VideoComp> uniqVideoModes;

        for (int d=0; pDisplays && d<ndisplays; ++d)
        {
            const SDL_DisplayMode *pDesktop = SDL_GetDesktopDisplayMode(pDisplays[d]);
            if (pDesktop == NULL)
                continue;

            // Sizes are in points, like the window and swapchain. SDL3 can list
            // the same point size at more than one pixel density; the set below
            // keeps one entry per size/bpp/refresh.
            int nmodes = 0;
            SDL_DisplayMode **ppModes = SDL_GetFullscreenDisplayModes(pDisplays[d], &nmodes);
            for (int m = 0; ppModes && m < nmodes; ++m)
            {
                const SDL_DisplayMode *pMode = ppModes[m];

                if (SDL_BITSPERPIXEL(pDesktop->format) != (int)SDL_BITSPERPIXEL(pMode->format))
                {
                    continue;
                }
                cVideoMode vidMode(
                                   d,
                                   cVector2l(pMode->w, pMode->h),
                                   SDL_BITSPERPIXEL(pMode->format),
                                   (int)(pMode->refresh_rate + 0.5f)
                                   );
                uniqVideoModes.insert(vidMode);
            }
            SDL_free(ppModes);
            // Add fullscreen desktop mode
            uniqVideoModes.insert(cVideoMode(d, cVector2l(0,0), SDL_BITSPERPIXEL(pDesktop->format), (int)(pDesktop->refresh_rate + 0.5f)));
        }
        SDL_free(pDisplays);

        avDestVidModes.assign(uniqVideoModes.begin(), uniqVideoModes.end());
	}

    tWString cPlatform::GetDisplayName(int alDisplay)
    {
        const char *pName = SDL_GetDisplayName(SDLDisplayFromIndex(alDisplay));
        return cString::To16Char(pName ? pName : "");
    }

#ifndef HPL_MINIMAL
	//-----------------------------------------------------------------------

	iTimer * cPlatform::CreateTimer()
	{
		return hplNew(cTimerSDL, () );
	}


	//////////////////////////////////////////////////////////////////////////
	// THREADING
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	iThread* cPlatform::CreateThread(iThreadClass* apThreadClass)
	{
		iThread* pThread = hplNew(cThreadSDL, ());
		pThread->SetThreadClass(apThreadClass);

		return pThread;
	}

	//-----------------------------------------------------------------------

	iMutex* cPlatform::CreateMutEx()
	{
		return hplNew(cMutexSDL, ());
	}
#endif
}
