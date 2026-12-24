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

	cMouseSDL::cMouseSDL(cLowLevelInputSDL *apLowLevelInputSDL) : iMouse("SDL Portable Mouse")
	{
		mvMButtonArray.resize(eMouseButton_LastEnum);
		mvMButtonArray.assign(mvMButtonArray.size(),false);

		mpLowLevelInputSDL = apLowLevelInputSDL;

		mvMouseRelPos = cVector2l(0,0);
		mvMouseAbsPos = cVector2l(0,0);

		mbWheelUpMoved = false;
		mbWheelDownMoved = false;

		mbFirstTime = true;
		mvRelRemainder = cVector2f(0,0);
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


				SDL_MouseButtonFlags buttonState = pEvent->motion.state;

				//Set button here as well just to be sure
				/*if(buttonState & SDL_BUTTON_MASK(1)) mvMButtonArray[eMouseButton_Left] = true;
				if(buttonState & SDL_BUTTON_MASK(2)) mvMButtonArray[eMouseButton_Middle] = true;
				if(buttonState & SDL_BUTTON_MASK(3)) mvMButtonArray[eMouseButton_Right] = true;*/
			}
            else if(pEvent->type == SDL_EVENT_MOUSE_WHEEL)
            {
                // No break here: it would drop the rest of the frame's events (e.g. a
                // button release after trackpad momentum scrolling). Horizontal-only
                // scrolls (y == 0) are not vertical wheel movement.
                if (pEvent->wheel.y > 0) {
                    mvMButtonArray[eMouseButton_WheelUp] = true;
                    mbWheelUpMoved = true;
                } else if (pEvent->wheel.y < 0) {
                    mvMButtonArray[eMouseButton_WheelDown] = true;
                    mbWheelDownMoved = true;
                }
            }
			else
			{
				bool bButtonIsDown = pEvent->type==SDL_EVENT_MOUSE_BUTTON_DOWN;

				//if(pEvent->button.button == SDL_BUTTON_WHEELUP)Log(" Wheel %d!\n",bButtonIsDown);

				switch(pEvent->button.button)
				{
					case SDL_BUTTON_LEFT: mvMButtonArray[eMouseButton_Left] = bButtonIsDown;break;
					case SDL_BUTTON_MIDDLE: mvMButtonArray[eMouseButton_Middle] = bButtonIsDown;break;
					case SDL_BUTTON_RIGHT: mvMButtonArray[eMouseButton_Right] = bButtonIsDown;break;
					case SDL_BUTTON_X1: mvMButtonArray[eMouseButton_Button6] = bButtonIsDown;break;
					case SDL_BUTTON_X2: mvMButtonArray[eMouseButton_Button7] = bButtonIsDown;break;
				}
			}
		}

		if(mbWheelDownMoved)	mvMButtonArray[eMouseButton_WheelDown] = true;
		else					mvMButtonArray[eMouseButton_WheelDown] = false;
		if(mbWheelUpMoved)		mvMButtonArray[eMouseButton_WheelUp] = true;
		else					mvMButtonArray[eMouseButton_WheelUp] = false;
		
		// SDL3 reports fractional motion (high-precision mice, trackpads). The
		// engine works in whole units, so carry the remainder to the next frame
		// rather than dropping slow movement.
		float fX,fY;
		SDL_GetRelativeMouseState(&fX, &fY);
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
		return mvMButtonArray[mButton];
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
