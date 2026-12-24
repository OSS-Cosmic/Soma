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

#include "impl/LowLevelInputSDL.h"

#include "impl/MouseSDL.h"
#include "impl/KeyboardSDL.h"
#include "impl/GamepadSDL2.h"

#include "system/LowLevelSystem.h"
#include "graphics/Window.h"

#include "engine/Engine.h"
#include "engine/Interface.h"

#include <SDL3/SDL.h>


namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cLowLevelInputSDL::cLowLevelInputSDL(cWindow *apWindow)
        : mpWindow(apWindow), mbQuitMessagePosted(false)
	{
		LockInput(true);
		RelativeMouse(false);
        SDL_InitSubSystem(SDL_INIT_GAMEPAD);
        SDL_InitSubSystem(SDL_INIT_HAPTIC);
	}

	//-----------------------------------------------------------------------

	cLowLevelInputSDL::~cLowLevelInputSDL()
	{
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHOD
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	void cLowLevelInputSDL::LockInput(bool abX)
	{
		mpWindow->SetGrab(abX);
	}

	void cLowLevelInputSDL::RelativeMouse(bool abX)
	{
		mpWindow->SetRelativeMouse(abX);
	}
	
	//-----------------------------------------------------------------------

	void cLowLevelInputSDL::ConnectToEventBus()
	{
		// Source device events from cEngine's OS-event bus instead of polling
		// SDL ourselves (cEngine now owns the single per-frame pump).
		mSdlEventHandler = Event<const SDL_Event&>::Handler(
			[this](const SDL_Event& aEvent) { OnSdlEvent(aEvent); });
		if (cEngine* pEngine = Interface<cEngine>::Get())
			mSdlEventHandler.Connect(pEngine->OnSDLEvent());
	}

	//-----------------------------------------------------------------------

	void cLowLevelInputSDL::OnSdlEvent(const SDL_Event& aEvent)
	{
		// Gamepad hotplug: flag a rescan. The event still falls through to
		// mlstEvents below so the gamepad device processes it too.
		if (aEvent.type == SDL_EVENT_GAMEPAD_ADDED)
			cEngine::SetDeviceWasPlugged();
		else if (aEvent.type == SDL_EVENT_GAMEPAD_REMOVED)
			cEngine::SetDeviceWasRemoved();

#if defined (__APPLE__)
		// Cmd+Q quits; swallow it rather than forwarding as a keypress.
		if (aEvent.type == SDL_EVENT_KEY_DOWN &&
			aEvent.key.key == SDLK_Q && (aEvent.key.mod & SDL_KMOD_GUI))
		{
			mbQuitMessagePosted = true;
			return;
		}
#endif

		if (aEvent.type == SDL_EVENT_QUIT)
			mbQuitMessagePosted = true;
		else
			mlstEvents.push_back(aEvent);
	}

	//-----------------------------------------------------------------------

	void cLowLevelInputSDL::BeginInputUpdate()
	{
		// The pump now lives in cEngine; the bus handler (OnSdlEvent) has
		// already filled mlstEvents for this frame. Nothing to do here.
	}

	//-----------------------------------------------------------------------

	void cLowLevelInputSDL::EndInputUpdate()
	{
		// Consume-once: the device loop in cInput::Update has read this frame's
		// events, so clear them. cEngine pumps once per rendered frame, so no
		// events arrive between logic ticks; a 0-tick frame keeps them until the
		// next tick consumes them.
		mlstEvents.clear();
	}

	//-----------------------------------------------------------------------

	int cLowLevelInputSDL::GetPluggedGamepadNum()
	{
#if USE_XINPUT
		return cGamepadXInput::GetNumConnected();
#else
		int lCount = 0;
		SDL_free(SDL_GetGamepads(&lCount));
		return lCount;
#endif
	}

	//-----------------------------------------------------------------------
	
	iMouse* cLowLevelInputSDL::CreateMouse()
	{
		return hplNew( cMouseSDL,(this));
	}
	
	//-----------------------------------------------------------------------
	
	iKeyboard* cLowLevelInputSDL::CreateKeyboard()
	{
		return hplNew( cKeyboardSDL,(this) );
	}

	//-----------------------------------------------------------------------

	iGamepad* cLowLevelInputSDL::CreateGamepad(int alIndex)
	{
		return hplNew( cGamepadSDL2, (this, alIndex) );
	}
	
	//-----------------------------------------------------------------------

    bool cLowLevelInputSDL::isQuitMessagePosted()
    {
        return mbQuitMessagePosted;
    }
    
    void cLowLevelInputSDL::resetQuitMessagePosted()
    {
        mbQuitMessagePosted = false;
    }

	//-----------------------------------------------------------------------
    
}
