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

#ifndef LUX_INPUT_HANDLER_H
#define LUX_INPUT_HANDLER_H

namespace hpl { class IReflection; }

//----------------------------------------------

#include "LuxActiveInputDevice.h"
#include "LuxBase.h"
#include "LuxTypes.h"

//----------------------------------------------

class cLuxAction
{	
public:
	cLuxAction() : msName(""){}
	cLuxAction(const tString& asName, 
			   int alId, 
			   bool abConfigurable, 
			   eLuxActionCategory aCat) : msName(asName), mlId(alId), mbConfigurable(abConfigurable), mCat(aCat){}

	tString msName;
	int mlId;
	bool mbConfigurable;
	eLuxActionCategory mCat;
};

typedef std::vector<cLuxAction*> tLuxActionVec;
typedef tLuxActionVec::iterator tLuxActionVecIt;

//----------------------------------------------

class cLuxInput
{
public:
	cLuxInput() : msInputType(""){}
	cLuxInput(const tString& asInputType, int alValue, int alActionId) : 
				msInputType(asInputType), mlValue(alValue), mlActionId(alActionId){}

	
    tString msInputType;
	int mlValue;
	int mlActionId;
};

typedef std::vector<cLuxInput*> tLuxInputVec;
typedef tLuxInputVec::iterator	tLuxInputVecIt;

//----------------------------------------------

class cLuxPlayer;

//----------------------------------------------


class cLuxInputHandler : public iLuxUpdateable
{
public:	
  static void Reflect(hpl::IReflection& context);
	cLuxInputHandler();
	~cLuxInputHandler();

	void LoadUserConfig();
	void SaveUserConfig();
	/** Binds the player's keys anew from the user key config, for the options menu. */
	void LoadKeyConfig();
	bool GetGamepadWasLastDeviceUsed() { return mActiveDevice.IsGamepad(); }
	/** The "Left" preset: the sticks are swapped. */
	bool IsGamepadLeftHanded() { return mbGamepadLeftHanded; }
	/** Whether the last look input came from a gamepad stick. */
	bool WasAnalogueInputFromPad() { return mbAnalogueFromPad; }
	
	void OnStart();
	void Update(float afTimeStep);
	void Reset();
    void SetRumble(int device, float strength, float seconds);
    void AppLostInputFocus() override;
    void AppGotInputFocus() override { mbRumbleFocused = true; }
    void OnMapLeave(cLuxMap*) override { StopRumble(); }

	tWString GetInputName(const tString& asActionName);

	// The input that went down this frame, as a key-config string
	// ("Keyboard.W", "MouseButton.LeftMouse", "GamepadButton.A"); empty when
	// nothing was pressed. Scripts poll it for "press any button" prompts.
	const tString& GetLatestKeyPressed() { return msLatestKeyPressed; }

	void ChangeState(eLuxInputState aState);
	eLuxInputState GetState(){ return mState; }

	bool GetInvertMouse(){ return mbInvertMouse;}
	void SetInvertMouse(bool abX) { mbInvertMouse = abX; }

	bool GetSmoothMouse() { return mbSmoothMouse; }
	void SetSmoothMouse(bool abX) { mbSmoothMouse = abX; }

	float GetMouseSensitivity() { return mfMouseSensitivity; }
	void SetMouseSensitivity(float afX);

#ifdef USE_GAMEPAD
	bool GetInvertGamepadLook() { return mbGamepadLookInvert; }
	void SetInvertGamepadLook(bool abX) { mbGamepadLookInvert = abX; }

	float GetGamepadLookSensitivity() { return mfGamepadLookSensitivity; }
	void SetGamepadLookSensitivity(float afX);

	iGamepad* GetGamepad() { return mpPad; }
#endif

	cLuxAction*   GetActionByName(const tString& asName);
	cLuxAction*	  GetActionById(int alId);
	tLuxActionVec GetActionsByCategory(eLuxActionCategory aCat);

	tLuxInputVec GetDefaultInputsByActionId(int alId);

	void ResetSmoothMousePos();
	cVector2f GetSmoothMousePos(const cVector2f& avRelPosMouse);

#ifdef USE_GAMEPAD
	bool IsGamepadPresent();
	/** Connected, and what the player is using now. */
	bool IsGamepadActive() { return IsGamepadPresent() && mActiveDevice.IsGamepad(); }

	void AppDeviceWasPlugged();
	void AppDeviceWasRemoved();
#endif

private:
	void SaveKeyConfig();
	void UpdateLatestKeyPressed(float afTimeStep);
	void UpdateGlobalInput();
	bool UpdateGamepadUIInput();
	
	void UpdateGameInput();
	void UpdateGamePlayerInput();
	void UpdateScriptPlayerInput();
	void UpdateGameMessageInput();
	void UpdateGameEffectInput();
	
	void UpdatePreMenuInput();
	void UpdateMainMenuInput();
	void UpdateDebugInput();
	void UpdateCreditsInput();
	void UpdateDemoEndInput();
	void UpdateLoadScreenInput();

	bool CurrentStateSendsInputToGui();

	void CreateActions();

	void CreateSubAction(cAction *apAction,const tStringVec& avType, int alValue);

	tStringVec GetInputValueStrings(const tString& asX);

	bool CreateSubActionFromInputString(cAction* apAction, const tString& asInputString);

	bool ShowMouseOnMouseInput();

#ifdef USE_GAMEPAD
	void SetUpGamepad();
#endif

	cGraphics *mpGraphics;
	void StopRumble();
    bool mbRumbleFocused = true;
    cInput *mpInput;

	cLuxPlayer *mpPlayer;

	eLuxInputState mState;

	bool mbSmoothMouse;
	bool mbInvertMouse;

	double mfMouseActiveAt;

	float mfMouseSensitivity;

	int mlMaxSmoothMousePos;
	float mfPrevSmoothMousePosMul;
	tVector2fList mlstSmoothMousePos;

	cVector2l mvLastAbsMousePos;

	tString msLatestKeyPressed;
	cLuxActiveInputDevice mActiveDevice;
	bool mbAnalogueFromPad = false;
	bool mbGamepadLeftHanded = false;	// sticks swapped ("Left" preset)
	bool mvKeyWasDown[eKey_LastEnum] = {};
	bool mvMouseButtonWasDown[eMouseButton_LastEnum] = {};
#ifdef USE_GAMEPAD
	bool mvGamepadButtonWasDown[eGamepadButton_LastEnum] = {};
#endif

#ifdef USE_GAMEPAD
	float mfGamepadWalkSensitivity;
	float mfGamepadLookSensitivity;
	bool mbGamepadLookInvert;
	iGamepad* mpPad;
	bool mbGamepadUIInput;
#endif
};

//----------------------------------------------


#endif // LUX_INPUT_HANDLER_H
