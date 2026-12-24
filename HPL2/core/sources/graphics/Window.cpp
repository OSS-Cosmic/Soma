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

#include "graphics/Window.h"

#include "system/LowLevelSystem.h"
#include "system/Platform.h"
#include "engine/Engine.h"
#include "engine/Interface.h"
#include "engine/Settings.h"

#include "impl/SDLDisplay.h"

#include <assert.h>
#include <string.h>

#include <SDL3/SDL.h>
#if defined(__APPLE__)
#include <SDL3/SDL_metal.h>
#endif

namespace hpl {

	//-----------------------------------------------------------------------

	cWindow::cWindow()
	{
		mpWindow = NULL;
		mlDisplay = 0;
		mbGrab = false;
		mbRelativeMouse = false;
	}

	cWindow::~cWindow()
	{
#if defined(__APPLE__)
		if (mpMetalView)
			SDL_Metal_DestroyView(mpMetalView);
#endif
		if (mpWindow)
			SDL_DestroyWindow(mpWindow);
	}

	//-----------------------------------------------------------------------

	bool cWindow::Init(const cVector2l& avSize, int alDisplay, bool abFullscreen, const tString& asCaption,
					   bool abResizable, const cVector2l& avMinSize)
	{
		mlDisplay = alDisplay;

		// Local scratch for the requested / fallback window size only — the
		// window does not cache its size (query it live via GetSize).
		cVector2l vRequestedSize = avSize;

#if defined(__APPLE__)
		// The RI Metal backend presents through a CAMetalLayer. No
		// SDL_WINDOW_HIGH_PIXEL_DENSITY: the swapchain is sized in window points,
		// so keep the layer's drawable at that size too.
		SDL_WindowFlags mlFlags = SDL_WINDOW_METAL;
#else
		SDL_WindowFlags mlFlags = SDL_WINDOW_VULKAN;
#endif
		// Created hidden: SDL3's CreateWindow takes no position, and the
		// fullscreen mode must be chosen before the window is first shown.
		mlFlags |= SDL_WINDOW_HIDDEN;
		if (abResizable)
			mlFlags |= SDL_WINDOW_RESIZABLE;

		// A 0x0 size means fullscreen at the desktop resolution.
		const bool bDesktopFullscreen = (avSize.x == 0 && avSize.y == 0);
		if (bDesktopFullscreen)
			vRequestedSize = cVector2l(800, 600);

		HPL_Info("Graphics", " Setting video mode: %d x %d", avSize.x, avSize.y);
		mpWindow = SDL_CreateWindow(asCaption.c_str(), vRequestedSize.x, vRequestedSize.y, mlFlags);

		if (mpWindow == NULL)
		{
			HPL_Error("Graphics", false, "Could not set display mode setting a lower one! %s", SDL_GetError());
			vRequestedSize = cVector2l(640, 480);
			mpWindow = SDL_CreateWindow(asCaption.c_str(), vRequestedSize.x, vRequestedSize.y, mlFlags);

			if (mpWindow == NULL)
			{
				HPL_Fatal("Graphics", "Unable to initialize display! %s", SDL_GetError());
				return false;
			}
			else
				cPlatform::CreateMessageBox(_W("Warning!"), _W("Could not set displaymode and 640x480 is used instead!\n"));
		}

		if (abResizable && avMinSize.x > 0 && avMinSize.y > 0)
			SDL_SetWindowMinimumSize(mpWindow, avMinSize.x, avMinSize.y);

		const SDL_DisplayID displayId = SDLDisplayFromIndex(mlDisplay);
		SDL_SetWindowPosition(mpWindow, SDL_WINDOWPOS_CENTERED_DISPLAY(displayId),
							  SDL_WINDOWPOS_CENTERED_DISPLAY(displayId));
		if (bDesktopFullscreen || abFullscreen)
		{
			// NULL mode = borderless fullscreen at the desktop resolution.
			if (bDesktopFullscreen)
				SDL_SetWindowFullscreenMode(mpWindow, NULL);
			else
				ApplyExclusiveMode(avSize);
			SDL_SetWindowFullscreen(mpWindow, true);
		}
		SDL_ShowWindow(mpWindow);

#if defined(__APPLE__)
		mpMetalView = SDL_Metal_CreateView(mpWindow);
		if (!mpMetalView)
			HPL_Fatal("Graphics", "Unable to create a Metal view for the window! %s", SDL_GetError());
#endif

		if (mbGrab)
			SetGrab(true);
		if (mbRelativeMouse)
			SetRelativeMouse(true);

		// SDL3 delivers SDL_EVENT_TEXT_INPUT only while text input is started
		// (SDL2 had it on by default on desktop). The keyboard turns those
		// events into the typed characters for text fields and the console.
		SDL_StartTextInput(mpWindow);

		// Turn off cursor as default
		SDL_HideCursor();

		return true;
	}

	//-----------------------------------------------------------------------

	struct RIWindowHandle cWindow::GetHandle()
	{
		struct RIWindowHandle handle = {};
		handle.type = RI_WINDOW_UNKNOWN;
#if defined(__APPLE__)
		if (mpMetalView) {
			handle.type = RI_WINDOW_METAL;
			handle.metal.caMetalLayer = SDL_Metal_GetLayer(mpMetalView);
			return handle;
		}
#endif
		// SDL3 publishes the native handles as window properties, keyed by the
		// video driver that is actually running.
		const SDL_PropertiesID props = SDL_GetWindowProperties(mpWindow);
		const char *sDriver = SDL_GetCurrentVideoDriver();
		if (props == 0 || sDriver == NULL) {
			HPL_Assert(false);
			return handle;
		}
		if (strcmp(sDriver, "windows") == 0) {
			handle.type = RI_WINDOW_WIN32;
			handle.windows.hwnd = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
		}
		else if (strcmp(sDriver, "x11") == 0) {
			handle.type = RI_WINDOW_X11;
			handle.x11.dpy = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
			handle.x11.window = (uint64_t)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
		}
		else if (strcmp(sDriver, "wayland") == 0) {
			handle.type = RI_WINDOW_WAYLAND;
			handle.wayland.display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, NULL);
			handle.wayland.surface = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, NULL);
		}
		else {
			HPL_Assert(false);
		}
		return handle;
	}

	//-----------------------------------------------------------------------

	void cWindow::SetCaption(const tString& asName)
	{
		if (mpWindow)
			SDL_SetWindowTitle(mpWindow, asName.c_str());
	}

	//-----------------------------------------------------------------------

	bool cWindow::SetSize(const cVector2l& avSize, bool abFullscreen)
	{
		if (mpWindow == NULL)
			return false;

		bool bOk = false;

		if (abFullscreen)
		{
			// Point exclusive fullscreen at the requested resolution, then engage it.
			ApplyExclusiveMode(avSize);
			bOk = SDL_SetWindowFullscreen(mpWindow, true);
		}
		else
		{
			const SDL_DisplayID displayId = SDLDisplayFromIndex(mlDisplay);
			bOk = SDL_SetWindowFullscreen(mpWindow, false);
			bOk = SDL_SetWindowSize(mpWindow, avSize.x, avSize.y) && bOk;
			SDL_SetWindowPosition(mpWindow, SDL_WINDOWPOS_CENTERED_DISPLAY(displayId),
								   SDL_WINDOWPOS_CENTERED_DISPLAY(displayId));
		}
		// No cached size — the OS window is the single source of truth for the
		// window/screen size. BeginActiveSet reconciles the swapchain to it.
		if (!bOk)
			HPL_Warning("Graphics", false, "Could not set window to %dx%d fullscreen %d: %s", avSize.x, avSize.y, abFullscreen, SDL_GetError());
		return bOk;
	}

	void cWindow::ApplyExclusiveMode(const cVector2l& avSize)
	{
		// The display's closest real mode to the requested size (point sizes,
		// any refresh rate, no high-density variants). Without a match fall back
		// to desktop fullscreen rather than failing.
		SDL_DisplayMode mode;
		if (SDL_GetClosestFullscreenDisplayMode(SDLDisplayFromIndex(mlDisplay), avSize.x, avSize.y,
												0.0f, false, &mode))
			SDL_SetWindowFullscreenMode(mpWindow, &mode);
		else
			SDL_SetWindowFullscreenMode(mpWindow, NULL);
	}

	cVector2l cWindow::GetSize()
	{
		if (mpWindow == NULL)
			return cVector2l(0, 0);
		int w = 0, h = 0;
		SDL_GetWindowSize(mpWindow, &w, &h);
		return cVector2l(w, h);
	}

	cVector2f cWindow::GetSizeF()
	{
		const cVector2l vSize = GetSize();
		return cVector2f((float)vSize.x, (float)vSize.y);
	}

	bool cWindow::IsMinimized()
	{
		if (mpWindow == NULL)
			return false;
		return (SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_MINIMIZED) != 0;
	}

	bool cWindow::IsFullscreen()
	{
		if (mpWindow == NULL)
			return false;
		return (SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_FULLSCREEN) != 0;
	}

	//-----------------------------------------------------------------------

	void cWindow::ConnectToEventBus()
	{
		m_sdlEventHandler = Event<const SDL_Event&>::Handler(
			[this](const SDL_Event& aEvent) { OnSDLEvent(aEvent); });
		if (cEngine* pEngine = Interface<cEngine>::Get())
			m_sdlEventHandler.Connect(pEngine->OnSDLEvent());

		if (cSettings* pSettings = Interface<cSettings>::Get())
		{
			m_settingsHandler = Event<cSettingsChange&>::Handler([this](cSettingsChange& aChange) {
				const tSettingMask lMask = eSetting_DisplaySize | eSetting_Fullscreen;
				const cSettings::cDisplay& display = Interface<cSettings>::Get()->display;
				if (aChange.Has(lMask) && !SetSize(display.size, display.fullscreen))
					aChange.Reject(lMask);
			});
			m_settingsHandler.Connect(pSettings->OnChanged());
		}
	}

	//-----------------------------------------------------------------------

	void cWindow::OnSDLEvent(const SDL_Event& aEvent)
	{
		if (mpWindow == NULL)
			return;
		if (aEvent.type != SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED &&
			aEvent.type != SDL_EVENT_WINDOW_RESIZED)
			return;
		// Only react to this window's own events (multi-window ready).
		if (aEvent.window.windowID != SDL_GetWindowID(mpWindow))
			return;

		// Read the size live (the OS is the source of truth) and coalesce SDL's
		// duplicate SIZE_CHANGED/RESIZED pairs so consumers relayout once.
		const cVector2l vSize = GetSize();
		if (vSize.x <= 0 || vSize.y <= 0 || vSize == m_lastNotifiedSize)
			return;
		m_lastNotifiedSize = vSize;
		m_onScreenSizeChanged.Signal(vSize);
	}

	//-----------------------------------------------------------------------

	void cWindow::Raise()
	{
		if (mpWindow)
			SDL_RaiseWindow(mpWindow);
	}

	bool cWindow::HasInputFocus()
	{
		return (SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_INPUT_FOCUS) != 0;
	}

	bool cWindow::HasMouseFocus()
	{
		return (SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_MOUSE_FOCUS) != 0;
	}

	bool cWindow::IsVisible()
	{
		return (SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_HIDDEN) == 0;
	}

	//-----------------------------------------------------------------------

	void cWindow::SetGrab(bool abX)
	{
		mbGrab = abX;
		if (mpWindow) {
			SDL_SetWindowMouseGrab(mpWindow, abX);
		}
	}

	void cWindow::SetRelativeMouse(bool abX)
	{
		// SDL3's relative mode is per window. Remember it so a window created
		// later (Init) can apply it.
		mbRelativeMouse = abX;
		if (mpWindow)
			SDL_SetWindowRelativeMouseMode(mpWindow, abX);
	}

	void cWindow::WarpMouse(const cVector2l& avPos)
	{
		if (mpWindow)
			SDL_WarpMouseInWindow(mpWindow, (float)avPos.x, (float)avPos.y);
	}

	//-----------------------------------------------------------------------

} // namespace hpl
