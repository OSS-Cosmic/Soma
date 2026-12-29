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

#include "impl/MouseSDL.h"

#include <SDL3/SDL.h>

#include "engine/Interface.h"
#include "graphics/Window.h"
#include "impl/LowLevelInputSDL.h"
#include "math/Math.h"

#include "system/LowLevelSystem.h"
#include "system/Platform.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cMouseSDL::cMouseSDL(cLowLevelInputSDL *apLowLevelInputSDL) : iMouse("SDL Portable Mouse"), mButtons(eMouseButton_LastEnum)
	{
		mpLowLevelInputSDL = apLowLevelInputSDL;

		mvMouseRelPos = cVector2l(0,0);
		mvMouseAbsPos = cVector2l(0,0);

		mbWheelUpMoved = false;
		mbWheelDownMoved = false;

		mbFirstTime = true;
		mvRelRemainder = cVector2f(0,0);
		mvMovement = cVector2f(0,0);
		mlIgnoreMovement = 0;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------

	void cMouseSDL::Update()
	{
		///////////////////////////////////////
		//On first update make sure to clear all previous events.
		if(mbFirstTime)
		{
			//Clear all relative movement
			for(int i=0; i<10; ++i)
			{
				SDL_PumpEvents();
				float fX,fY;
				SDL_GetRelativeMouseState(&fX, &fY);
			}
			mbFirstTime = false;
		}
		
		//mvMouseRelPos = cVector2f(0,0);
		mbWheelUpMoved = false;
		mbWheelDownMoved = false;
		mButtons.BeginUpdate();

		for (auto &event : mpLowLevelInputSDL->mlstEvents)
		{
			SDL_Event *pEvent = &event;

			if(	pEvent->type != SDL_EVENT_MOUSE_MOTION && 
				pEvent->type != SDL_EVENT_MOUSE_BUTTON_DOWN &&
                pEvent->type != SDL_EVENT_MOUSE_WHEEL &&
				pEvent->type != SDL_EVENT_MOUSE_BUTTON_UP)
			{
				continue;
			}

			if(pEvent->type == SDL_EVENT_MOUSE_MOTION)
			{
				mvMouseAbsPos = cVector2l((int)pEvent->motion.x,(int)pEvent->motion.y);
			}
            else if(pEvent->type == SDL_EVENT_MOUSE_WHEEL)
            {
                // No break here: it would drop the rest of the frame's events (e.g. a
                // button release after trackpad momentum scrolling). Horizontal-only
                // scrolls (y == 0) are not vertical wheel movement.
                if (pEvent->wheel.y > 0) {
                    mbWheelUpMoved = true;
                } else if (pEvent->wheel.y < 0) {
                    mbWheelDownMoved = true;
                }
            }
			else
			{
				bool bButtonIsDown = pEvent->type==SDL_EVENT_MOUSE_BUTTON_DOWN;

				//if(pEvent->button.button == SDL_BUTTON_WHEELUP)Log(" Wheel %d!\n",bButtonIsDown);

				switch(pEvent->button.button)
				{
					case SDL_BUTTON_LEFT: mButtons.Set(eMouseButton_Left, bButtonIsDown);break;
					case SDL_BUTTON_MIDDLE: mButtons.Set(eMouseButton_Middle, bButtonIsDown);break;
					case SDL_BUTTON_RIGHT: mButtons.Set(eMouseButton_Right, bButtonIsDown);break;
					case SDL_BUTTON_X1: mButtons.Set(eMouseButton_Button6, bButtonIsDown);break;
					case SDL_BUTTON_X2: mButtons.Set(eMouseButton_Button7, bButtonIsDown);break;
				}
			}
		}

		// SDL3 reports fractional motion (high-precision mice, trackpads). The
		// engine works in whole units, so carry the remainder to the next frame
		// rather than dropping slow movement.
		float fX,fY;
		SDL_GetRelativeMouseState(&fX, &fY);
		mvMovement = mlIgnoreMovement > 0 ? cVector2f(0,0) : cVector2f(fX,fY);
		if(mlIgnoreMovement > 0) --mlIgnoreMovement;
		mvRelRemainder.x += fX;
		mvRelRemainder.y += fY;
		const int lX = (int)mvRelRemainder.x;
		const int lY = (int)mvRelRemainder.y;
		mvRelRemainder.x -= (float)lX;
		mvRelRemainder.y -= (float)lY;
		mvMouseRelPos = cVector2l(lX,lY);

		
	}
	
	//-----------------------------------------------------------------------
	
	bool cMouseSDL::ButtonIsDown(eMouseButton mButton)
	{
		if(mButton == eMouseButton_WheelUp) return mbWheelUpMoved;
		if(mButton == eMouseButton_WheelDown) return mbWheelDownMoved;
		return mButtons.IsDown(mButton);
	}

	//-----------------------------------------------------------------------

	cVector2l cMouseSDL::GetAbsPosition()
	{
		return mvMouseAbsPos;
	}

	//-----------------------------------------------------------------------

	void cMouseSDL::SetAbsPosition(const cVector2l& avPos)
	{
		Interface<cWindow>::Get()->WarpMouse(avPos);
		// Outside relative mode the warp is reported as motion, some updates later.
		mlIgnoreMovement = 6;
		// In relative mode the warp sends no motion event, so store it here.
		mvMouseAbsPos = avPos;
		mvMouseRelPos = cVector2l(0,0);
		mvRelRemainder = cVector2f(0,0);
	}
	
	//-----------------------------------------------------------------------

	cVector2l cMouseSDL::GetRelPosition()
	{
		cVector2l vPos = mvMouseRelPos;
		mvMouseRelPos = cVector2l(0,0);
		
		return vPos;
	}

	//-----------------------------------------------------------------------
	
	/////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	/////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	//-----------------------------------------------------------------------

}
