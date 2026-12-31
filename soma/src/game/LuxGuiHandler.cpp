#include <cstdlib>
#include "system/Trace.h"
#include "LuxGuiHandler.h"

#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxUserModule.h"

#include "gui/ImGui.h"
#include "gui/Gui.h"
#include "gui/GuiSet.h"
#include "graphics/Graphics.h"
#include "input/Gamepad.h"
#include "LuxEntity.h"
#include "LuxGuiScreen.h"
#include "LuxInputHandler.h"
#include "LuxScreenLightPass.h"
#include "LuxPlayer.h"


cLuxGuiHandler* gpGuiHandler = NULL;

namespace {
	// The keys feeding each eImGuiAction, PollActions adds the controller. Retail does this in script
	// (cScrGuiHandler::UpdateDefaultInput) through eAction_Menu* actions,
	// which this port does not map.
	struct cActionKeys { eImGuiAction mAction; eKey mKey1; eKey mKey2; };
	const cActionKeys gvActionKeys[] = {
		{ eImGuiAction_Confirm,	eKey_Return,	eKey_KP_Enter },
		{ eImGuiAction_Cancel,	eKey_Escape,	eKey_BackSpace },
		{ eImGuiAction_Up,		eKey_Up,		eKey_W },
		{ eImGuiAction_Down,	eKey_Down,		eKey_S },
		{ eImGuiAction_Left,	eKey_Left,		eKey_A },
		{ eImGuiAction_Right,	eKey_Right,		eKey_D },
	};
	const size_t kActionNum = sizeof(gvActionKeys) / sizeof(gvActionKeys[0]);
	const int kMouseLeft = 15; // mbPrevDown slot for the mouse button
	// Where retail puts a prop screen's mouse when it is not on the screen.
	const cVector2f gvMouseOffScreen(-100.0f, -100.0f);

}

//-----------------------------------------------------------------------

cLuxGuiHandler::cLuxGuiHandler() : iLuxUpdateable("LuxGuiHandler"),
	mpCurrentImGui(NULL), mpInputFocusImGui(NULL), mpPrevInputFocusImGui(NULL),
	mbGameHudInputFocus(false), mbShowMouse(false)
{
	gpGuiHandler = this;
	for(bool& b : mbPrevDown) b = false;
	for(bool& b : mbDown) b = false;

	mpGameHudImGui = new cImGui("GameHud", Interface<cEngine>::Get()->GetGui(), Interface<cLuxBase>::Get()->mpGameHudSet, Interface<cEngine>::Get()->GetResources());
	mpGameHudImGui->SetShowMouseAutomatically(false);

	// The script half (default widget data). SOMA content only.
	tString sFile = Interface<cLuxBase>::Get()->mpGameCfg->GetString("ScriptFiles", "GuiHandler", "");
	if(sFile != "")
	{
		if(mScriptObject.Load("LuxGuiHandler", sFile, "cScrGuiHandler", "cLuxGuiHandler", this))
			SetDefaultData(mpGameHudImGui);
	}
}

cLuxGuiHandler::~cLuxGuiHandler()
{
	mScriptObject.Unload();
	DestroyAllPropGuis(true);
	if(mpScreenLightPass)
	{
		cGraphics* pGraphics = Interface<cGraphics>::Get();
		pGraphics->device.queues[RI_QUEUE_GRAPHICS].waitIdle(&pGraphics->device);
		delete mpScreenLightPass;
	}
	for(cImGui* pImGui : mvScriptImGuis) delete pImGui;
	delete mpGameHudImGui;
	if(gpGuiHandler == this) gpGuiHandler = NULL;
}

//-----------------------------------------------------------------------

void cLuxGuiHandler::OnStart()
{
}

void cLuxGuiHandler::Reset()
{
	SetGameHudInputFocus(false);
	DestroyAllPropGuis();
}

void cLuxGuiHandler::OnMapLeave(cLuxMap* apMap)
{
	std::vector<tPropGuiKey> vKeys;
	for(auto& it : mmapPropGuis)
		if(it.first.first == apMap) vKeys.push_back(it.first);
	for(const tPropGuiKey& key : vKeys) DestroyPropGui(key);
	std::erase_if(mvCameraTextures, [&](auto& pTexture) { return pTexture->GetMap() == apMap; });
}

//-----------------------------------------------------------------------

cLuxGuiCameraTexture* cLuxGuiHandler::GetCameraTexture(const tString& asName)
{
	for(auto& pTexture : mvCameraTextures)
		if(pTexture->GetName() == asName) return pTexture.get();
	return NULL;
}

void cLuxGuiHandler::CreateCameraTexture(const tString& asName, const cVector2l& avSize, unsigned int alFrameRate, float afFOV, float afNear, float afFar)
{
	cLuxMap* pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	if(pMap==NULL) return;
	DestroyCameraTexture(asName);
	cLuxGuiCameraTexture::cCameraSettings settings;
	settings.mvSize = avSize;
	settings.mlFrameRate = (int)alFrameRate;
	settings.mfFOV = cMath::ToRad(afFOV);
	settings.mfNear = afNear;
	settings.mfFar = afFar;
	mvCameraTextures.push_back(std::make_unique<cLuxGuiCameraTexture>(asName, pMap, settings));
}

void cLuxGuiHandler::SetCameraTextureSettings(const tString& asName, float afFOV, float afNear, float afFar)
{
	if(auto* pTexture = GetCameraTexture(asName)) pTexture->SetCameraSettings(cMath::ToRad(afFOV), afNear, afFar);
}

void cLuxGuiHandler::SetCameraTextureMatrix(const tString& asName, const cMatrixf& a_mtxCamera)
{
	if(auto* pTexture = GetCameraTexture(asName)) pTexture->SetMatrix(a_mtxCamera);
}

void cLuxGuiHandler::DestroyCameraTexture(const tString& asName)
{
	std::erase_if(mvCameraTextures, [&](auto& pTexture) { return pTexture->GetName() == asName; });
}

void cLuxGuiHandler::AttachCameraTextureToEntity(const tString& asName, iLuxEntity* apEntity)
{
	if(auto* pTexture = GetCameraTexture(asName)) pTexture->SetAttachedTo(apEntity);
}

//-----------------------------------------------------------------------

cLuxGuiHandler::tPropGuiKey cLuxGuiHandler::GetPropGuiKey(iLuxEntity* apEntity)
{
	return tPropGuiKey(apEntity->GetMap(), apEntity->GetID());
}

cLuxGuiHandler::cPropGui* cLuxGuiHandler::GetPropGui(iLuxEntity* apEntity)
{
	if(apEntity==NULL) return NULL;
	tPropGuiMap::iterator it = mmapPropGuis.find(GetPropGuiKey(apEntity));
	return it != mmapPropGuis.end() ? &it->second : NULL;
}

void cLuxGuiHandler::CreatePropGui(iLuxEntity* apEntity, const tString& asSubMesh, const cColor& aColorMul,
								   const cColor& aClearColor, const cColor& aOfflineColor, const cVector2f& avScreenSize)
{
	if(apEntity==NULL || GetPropGui(apEntity)) return;
	cGui* pGui = Interface<cEngine>::Get()->GetGui();
	tString sName = "PropGui_" + cString::ToString(apEntity->GetID());
	cPropGui gui;
	gui.mpSet = pGui->CreateSet(sName, NULL);
	// Inactive: the HUD/scene passes skip it; RunPropGuis renders it into the screen.
	gui.mpSet->SetActive(false);
	// Retail cLuxGuiHandler::CreateGuiSet (0x80b980).
	if(avScreenSize.x > 0 && avScreenSize.y > 0) gui.mpSet->SetVirtualSize(avScreenSize, -1024, 1024);
	// Retail scripts pass ImGui_GetName() to entity functions inside OnGui
	// (Terminal_SetGuiActive, Entity_SetEffectsActive...): it is the prop's name.
	gui.mpImGui = new cImGui(apEntity->GetName(), pGui, gui.mpSet, Interface<cEngine>::Get()->GetResources());
	gui.mpImGui->SetShowMouseAutomatically(false);

	gui.mpScreen = new cLuxGuiScreen(asSubMesh, aColorMul, aClearColor, aOfflineColor, avScreenSize);
	bool bScreenOk = gui.mpScreen->Setup(apEntity);
	if(bScreenOk==false)
	{
		delete gui.mpScreen;
		gui.mpScreen = NULL;
	}
	// Defaults come from the GuiHandler script; applied on the first frame
	// (RunPropGuis), not here, because this runs inside the prop's script.
	gui.mbDefaultsSet = false;
	// Retail: the GUI starts out as active as its prop.
	gui.mbActive = apEntity->IsActive();
	gui.msSubMesh = asSubMesh;
	gui.mColorMul = aColorMul;
	gui.mClearColor = aClearColor;
	gui.mOfflineColor = aOfflineColor;
	gui.mvScreenSize = avScreenSize;
	mmapPropGuis[GetPropGuiKey(apEntity)] = gui;
}

void cLuxGuiHandler::SetPropGuiFunction(iLuxEntity* apEntity, const tString& asFunction)
{
	if(cPropGui* pGui = GetPropGui(apEntity)) pGui->msFunction = asFunction;
}

// Retail cLuxProp::SetGuiActive: fades the screen in or out; the GUI stays
// active until a fade out finishes.
void cLuxGuiHandler::SetPropGuiActive(iLuxEntity* apEntity, bool abX, float afFadeTime)
{
	cPropGui* pGui = GetPropGui(apEntity);
	if(pGui==NULL) return;
	if(abX)
	{
		pGui->mbActive = true;
		if(pGui->mpScreen) pGui->mpScreen->FadeIn(afFadeTime);
	}
	else
	{
		if(pGui->mpScreen) pGui->mpScreen->FadeOut(afFadeTime);
		if(pGui->mpScreen==NULL || afFadeTime <= 0) pGui->mbActive = false;
	}
	pGui->mbForceUpdate = true;
}

// The fade is left alone, so a screen a script has faded out stays dark.
void cLuxGuiHandler::OnPropSetActive(iLuxEntity* apEntity, bool abX)
{
	cPropGui* pGui = GetPropGui(apEntity);
	if(pGui==NULL) return;
	pGui->mbActive = abX;
	if(pGui->mpScreen) pGui->mpScreen->SetVisible(abX);
	pGui->mbForceUpdate = true;
}

void cLuxGuiHandler::SetPropGuiVariableFPS(iLuxEntity* apEntity, float afFPS)
{
	if(cPropGui* pGui = GetPropGui(apEntity)) pGui->mfVariableFPS = afFPS;
}

void cLuxGuiHandler::SetPropGuiUpdateWhenOutOfView(iLuxEntity* apEntity, bool abX)
{
	if(cPropGui* pGui = GetPropGui(apEntity)) pGui->mbUpdateWhenOutOfView = abX;
}

void cLuxGuiHandler::SetPropGuiUseInput(iLuxEntity* apEntity, bool abX)
{
	if(cPropGui* pGui = GetPropGui(apEntity)) pGui->mbUseInput = abX;
}

void cLuxGuiHandler::ForcePropGuiUpdate(iLuxEntity* apEntity)
{
	if(cPropGui* pGui = GetPropGui(apEntity)) pGui->mbForceUpdate = true;
}

bool cLuxGuiHandler::IsPropGuiActive(iLuxEntity* apEntity)
{
	cPropGui* pGui = GetPropGui(apEntity);
	return pGui && pGui->mbActive;
}

cImGui* cLuxGuiHandler::GetPropImGui(iLuxEntity* apEntity)
{
	cPropGui* pGui = GetPropGui(apEntity);
	return pGui ? pGui->mpImGui : NULL;
}

bool cLuxGuiHandler::HasPropGui(iLuxEntity* apEntity)
{
	return GetPropGui(apEntity) != NULL;
}

bool cLuxGuiHandler::SetPropGuiFocused(iLuxEntity* apEntity, bool abX, bool abShowMouse)
{
	cPropGui* pGui = GetPropGui(apEntity);
	if(pGui==NULL) return false;
	if(abX)
	{
		// The cursor starts where the crosshair was, or where it was left on this
		// screen. In relative mouse mode the absolute position has drifted with
		// all the looking around since.
		if(mpInputFocusImGui != pGui->mpImGui)
		{
			const cVector2f vMouse = pGui->mvWindowMousePos * Interface<cWindow>::Get()->GetSizeF();
			Interface<cEngine>::Get()->GetInput()->GetMouse()->SetAbsPosition(cVector2l((int)vMouse.x, (int)vMouse.y));
			pGui->mvLastMousePos = gvMouseOffScreen;
		}
		SetImGuiInputFocus(pGui->mpImGui, abShowMouse);
	}
	else if(mpInputFocusImGui == pGui->mpImGui) SetImGuiInputFocus(NULL, false);
	return true;
}

bool cLuxGuiHandler::IsPropGuiFocused(iLuxEntity* apEntity)
{
	cPropGui* pGui = GetPropGui(apEntity);
	return pGui && mpInputFocusImGui == pGui->mpImGui;
}

void cLuxGuiHandler::DestroyPropGui(const tPropGuiKey& aKey)
{
	tPropGuiMap::iterator it = mmapPropGuis.find(aKey);
	if(it == mmapPropGuis.end()) return;
	if(mpInputFocusImGui == it->second.mpImGui) SetImGuiInputFocus(NULL, false);
	if(mpPrevInputFocusImGui == it->second.mpImGui) mpPrevInputFocusImGui = NULL;
	if(it->second.mpScreen)
	{
		it->second.mpScreen->Restore(aKey.first ? aKey.first->GetEntityByID(aKey.second) : NULL);
		delete it->second.mpScreen;
	}
	delete it->second.mpImGui;
	Interface<cEngine>::Get()->GetGui()->DestroySet(it->second.mpSet);
	mmapPropGuis.erase(it);
}

void cLuxGuiHandler::DestroyAllPropGuis(bool abExit)
{
	// Exit: the frame deferral is not flushed before the resource managers are
	// destroyed, so release the screens directly once the GPU is idle.
	if(abExit && (mmapPropGuis.empty()==false || mvCameraTextures.empty()==false))
	{
		cGraphics* pGraphics = Interface<cGraphics>::Get();
		pGraphics->device.queues[RI_QUEUE_GRAPHICS].waitIdle(&pGraphics->device);
		for(auto& it : mmapPropGuis)
			if(it.second.mpScreen) it.second.mpScreen->SetReleaseImmediately();
		for(auto& pTexture : mvCameraTextures) pTexture->SetReleaseImmediately();
	}
	mvCameraTextures.clear();
	while(mmapPropGuis.empty()==false)
	{
		const tPropGuiKey key = mmapPropGuis.begin()->first;
		DestroyPropGui(key);
	}
}

void cLuxGuiHandler::RunPropGuis(float afFrameTime)
{
	cLuxMap* pMap = Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : NULL;
	if(pMap==NULL) return;

	// Copy the ids: an OnGui function may create or destroy screens.
	std::vector<int> vIds;
	for(auto& it : mmapPropGuis)
		if(it.first.first == pMap) vIds.push_back(it.first.second);

	for(int lId : vIds)
	{
		const tPropGuiKey key(pMap, lId);
		iLuxEntity* pEntity = pMap->GetEntityByID(lId);
		if(pEntity==NULL) { DestroyPropGui(key); continue; }
		tPropGuiMap::iterator it = mmapPropGuis.find(key);
		if(it == mmapPropGuis.end()) continue;
		cPropGui& gui = it->second;
		cLuxGuiScreen* pScreen = gui.mpScreen;

		gui.mfTimeAccum += afFrameTime;
		const bool bFading = pScreen && pScreen->UpdateFade(afFrameTime);
		// Every frame: the prop may move or hide without its GUI being redrawn.
		if(pScreen)
		{
			if(mpScreenLightPass==NULL) mpScreenLightPass = new cLuxScreenLightPass();
			pScreen->UpdateLight(pEntity, *mpScreenLightPass);
		}
		// A finished fade out turns the GUI off and leaves the offline colour.
		if(pScreen && gui.mbActive && pScreen->IsVisible()==false)
		{
			gui.mbActive = false;
			gui.mbForceUpdate = true;
		}

		///////////////////////////
		// Cadence (retail cLuxProp::UpdateGui / NeedsUpdate).
		cImGui* pImGui = gui.mpImGui;
		const bool bFocused = mpInputFocusImGui == pImGui;
		const bool bInView = pScreen==NULL || gui.mbUpdateWhenOutOfView || pScreen->WasRenderedLastFrame(pEntity);
		const float fFPS = cMath::Clamp(gui.mfVariableFPS, 1.0f, 29.999f);
		// An inactive screen is static: only redrawn when forced or fading.
		bool bUpdate = gui.mbForceUpdate || bFading ||
					   (gui.mbActive && (bFocused || (bInView && gui.mfTimeAccum >= 1.0f / fFPS)));
		if(bUpdate==false) continue;

		// Time a screen spent hidden or unseen does not count, as retail: a GUI
		// stands still until it is drawn again.
		const float fTimeStep = std::min(gui.mfTimeAccum, 1.0f / fFPS + afFrameTime);
		gui.mfTimeAccum = 0;
		gui.mbForceUpdate = false;

		///////////////////////////
		// OnGui: its draws go into the set's render list for this frame.
		if(gui.mbActive && gui.msFunction.empty()==false)
		{
			if(gui.mbDefaultsSet==false)
			{
				gui.mbDefaultsSet = true;
				SetDefaultData(pImGui);
			}
			const tString sFunction = gui.msFunction;
			cGuiSet* pSet = gui.mpSet;
			if(bFocused && gui.mbUseInput) SendPropGuiInput(pEntity, gui);
			// A camera picture on a screen behind a wall is not worth rendering
			// the world a second time for.
			cGui* pEngineGui = Interface<cEngine>::Get()->GetGui();
			const unsigned int lCameraDraws = pEngineGui->GetSpecialTextureDraws();
			pEngineGui->SetCountSpecialTextureUses(pScreen==NULL || pScreen->MayBeSeen(pEntity));
			pImGui->Begin(fTimeStep);
			mpCurrentImGui = pImGui;
			pMap->RunScriptPropGui(sFunction, pEntity->GetName(), fTimeStep);
			// The cursor of a focused screen is drawn on the screen itself.
			if(bFocused && ShouldDrawMouse() && mpInputFocusImGui == pImGui)
			{
				pImGui->SetShowMouse(true);
				pImGui->DoMouse(cImGuiGfx());
			}
			mpCurrentImGui = NULL;
			pImGui->End();
			pImGui->DrawAll();
			pEngineGui->SetCountSpecialTextureUses(true);

			// The OnGui may have destroyed this screen (or others).
			it = mmapPropGuis.find(key);
			if(it == mmapPropGuis.end() || it->second.mpSet != pSet) continue;
			if(it->second.mpScreen)
				it->second.mpScreen->SetWatchVisibility(pEntity, pEngineGui->GetSpecialTextureDraws() != lCameraDraws);
		}

		///////////////////////////
		// Draw the set into the screen texture (an inactive GUI shows only the
		// clear and offline colours).
		if(it->second.mpScreen) it->second.mpScreen->Render(it->second.mpSet);
	}
}

//-----------------------------------------------------------------------

void cLuxGuiHandler::SetGameHudInputFocus(bool abX)
{
	mbGameHudInputFocus = abX;
	if(abX) SetImGuiInputFocus(mpGameHudImGui, true);
	else if(mpInputFocusImGui == mpGameHudImGui) SetImGuiInputFocus(NULL, false);
}

void cLuxGuiHandler::SetImGuiInputFocus(cImGui* apImGui, bool abShowMouse)
{
	if(apImGui != mpInputFocusImGui)
	{
		mpPrevInputFocusImGui = mpInputFocusImGui;
		// What is held already, such as the trigger that opened a terminal, is no press in it.
		PollActions();
		for(size_t i = 0; i < kActionNum; ++i) mbPrevDown[i] = mbDown[i];
	}
	mpInputFocusImGui = apImGui;
	mbShowMouse = apImGui != NULL && abShowMouse;
}

cImGui* cLuxGuiHandler::CreateScriptImGui(const tString& asName)
{
	cImGui* pImGui = new cImGui(asName, Interface<cEngine>::Get()->GetGui(), Interface<cLuxBase>::Get()->mpGameHudSet, Interface<cEngine>::Get()->GetResources());
	pImGui->SetShowMouseAutomatically(false);
	SetDefaultData(pImGui);
	mvScriptImGuis.push_back(pImGui);
	return pImGui;
}

void cLuxGuiHandler::SetDefaultData(cImGui* apImGui)
{
	if(mScriptObject.IsLoaded()) mScriptObject.CallObject("void SetDefaultData(cImGui@)", apImGui);
}

//-----------------------------------------------------------------------

void cLuxGuiHandler::PollActions()
{
	iKeyboard* pKeyboard = Interface<cEngine>::Get()->GetInput()->GetKeyboard();
	iGamepad* pPad = NULL;
#ifdef USE_GAMEPAD
	cLuxInputHandler* pInputHandler = Interface<cLuxBase>::Get()->mpInputHandler;
	if(pInputHandler) pPad = pInputHandler->GetGamepad();
#endif
	if(pPad) mMenuStick.Update(pPad->GetAxisValue(eGamepadAxis_LeftX), pPad->GetAxisValue(eGamepadAxis_LeftY));
	else mMenuStick = cLuxMenuStick();

	for(size_t i = 0; i < kActionNum; ++i)
	{
		const cActionKeys& keys = gvActionKeys[i];
		mbDown[i] = pKeyboard->KeyIsDown(keys.mKey1) || pKeyboard->KeyIsDown(keys.mKey2);
		if(pPad == NULL) continue;
		// Retail's bindings (LuxGamepadMapping.h); moving with the stick is an addition.
		bool bPad = false;
		switch(keys.mAction)
		{
		case eImGuiAction_Confirm:	bPad = pPad->ButtonIsDown(eGamepadButton_A) || pPad->GetAxisValue(eGamepadAxis_RightTrigger) >= 0.5f; break;
		case eImGuiAction_Cancel:	bPad = pPad->ButtonIsDown(eGamepadButton_B); break;
		case eImGuiAction_Up:		bPad = pPad->ButtonIsDown(eGamepadButton_DpadUp) || mMenuStick.GetY() < 0; break;
		case eImGuiAction_Down:		bPad = pPad->ButtonIsDown(eGamepadButton_DpadDown) || mMenuStick.GetY() > 0; break;
		case eImGuiAction_Left:		bPad = pPad->ButtonIsDown(eGamepadButton_DpadLeft) || mMenuStick.GetX() < 0; break;
		case eImGuiAction_Right:	bPad = pPad->ButtonIsDown(eGamepadButton_DpadRight) || mMenuStick.GetX() > 0; break;
		default: break;
		}
		mbDown[i] = mbDown[i] || bPad;
	}
}

bool cLuxGuiHandler::ShouldDrawMouse()
{
	if(mbShowMouse == false) return false;
#ifdef USE_GAMEPAD
	cLuxInputHandler* pInputHandler = Interface<cLuxBase>::Get()->mpInputHandler;
	if(pInputHandler && pInputHandler->IsGamepadActive()) return false;
#endif
	return true;
}

//-----------------------------------------------------------------------

void cLuxGuiHandler::SendInput(cImGui* apImGui, const cVector2f* apVirtualPos, const cVector2f& avVirtualRel)
{
	cInput* pInput = Interface<cEngine>::Get()->GetInput();
	iMouse* pMouse = pInput->GetMouse();

	if(apVirtualPos)
	{
		apImGui->SendMouseVirtualPosition(*apVirtualPos, avVirtualRel);
	}
	else
	{
		// Mouse in HUD virtual coordinates (what cGui does for the focused set).
		cVector2f vWindow = Interface<cWindow>::Get()->GetSizeF();
		cVector2l vAbs = pMouse->GetAbsPosition();
		cVector2l vRel = pMouse->GetRelPosition();
		cVector2f vVirtual = Interface<cLuxBase>::Get()->mvHudVirtualSize;
		cVector2f vPos(vAbs.x / vWindow.x * vVirtual.x, vAbs.y / vWindow.y * vVirtual.y);
		vPos -= Interface<cLuxBase>::Get()->mvHudVirtualOffset;
		cVector2f vRelPos(vRel.x / vWindow.x * vVirtual.x, vRel.y / vWindow.y * vVirtual.y);
		apImGui->SendMouseVirtualPosition(vPos, vRelPos);
	}

	PollActions();
	for(size_t i = 0; i < kActionNum; ++i)
	{
		apImGui->SendAction(gvActionKeys[i].mAction, mbDown[i], mbDown[i] && !mbPrevDown[i]);
		mbPrevDown[i] = mbDown[i];
	}

	bool bMouseDown = pMouse->ButtonIsDown(eMouseButton_Left);
	apImGui->SendAction(eImGuiAction_MouseLeft, bMouseDown, bMouseDown && !mbPrevDown[kMouseLeft]);
	mbPrevDown[kMouseLeft] = bMouseDown;

	bool bWheelUp = pMouse->ButtonIsDown(eMouseButton_WheelUp);
	bool bWheelDown = pMouse->ButtonIsDown(eMouseButton_WheelDown);
	apImGui->SendAction(eImGuiAction_ScrollUp, bWheelUp, bWheelUp);
	apImGui->SendAction(eImGuiAction_ScrollDown, bWheelDown, bWheelDown);
}

// Retail cLuxGuiHandler::UpdateInput (0x80b600): a focused screen gets the
// mouse where the camera ray through the cursor (10 m) hits the screen
// geometry, in the screen GUI's virtual space.
void cLuxGuiHandler::SendPropGuiInput(iLuxEntity* apEntity, cPropGui& aGui)
{
	cCamera* pCamera = Interface<cLuxBase>::Get()->mpPlayer ? Interface<cLuxBase>::Get()->mpPlayer->GetCamera() : NULL;
	if(aGui.mpScreen==NULL || pCamera==NULL) { SendInput(aGui.mpImGui); return; }

	cVector2f vWindow = Interface<cWindow>::Get()->GetSizeF();
	cVector2l vAbs = Interface<cEngine>::Get()->GetInput()->GetMouse()->GetAbsPosition();
	cVector3f vOrigin, vDir;
	pCamera->UnProject(&vOrigin, &vDir, cVector2f((float)vAbs.x, (float)vAbs.y), vWindow);

	// Stays off the screen if the ray misses: no cursor, no stray hovers.
	cVector2f vPos = gvMouseOffScreen;
	if(aGui.mpScreen->GetLocalGuiPosition(apEntity, vOrigin, vOrigin + vDir * 10.0f, vPos))
		aGui.mvWindowMousePos = cVector2f((float)vAbs.x, (float)vAbs.y) / vWindow;
	// Entering or leaving the screen is a jump, not a movement.
	cVector2f vRel(0);
	if(vPos != gvMouseOffScreen && aGui.mvLastMousePos != gvMouseOffScreen) vRel = vPos - aGui.mvLastMousePos;
	aGui.mvLastMousePos = vPos;
	SendInput(aGui.mpImGui, &vPos, vRel);
}

//-----------------------------------------------------------------------

void cLuxGuiHandler::Update(float afTimeStep)
{
	cImGui* pFocus = mpInputFocusImGui;

	// Input first: Begin() reads it for keyboard focus navigation.
	bool bFocusIsProp = false;
	for(tPropGuiMap::iterator it = mmapPropGuis.begin(); it != mmapPropGuis.end(); ++it)
		if(it->second.mpImGui == pFocus) bFocusIsProp = true;
	if(pFocus && !bFocusIsProp) SendInput(pFocus);
	mpGameHudImGui->Begin(afTimeStep);
	for(cImGui* pImGui : mvScriptImGuis) pImGui->Begin(afTimeStep);

	mpCurrentImGui = mpGameHudImGui;
	cLuxUserModule::RunOnGuiAll(afTimeStep);
	Interface<cLuxBase>::Get()->mpPlayer->OnGui(afTimeStep);
	cLuxMap* pMap = Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : NULL;
	if(pMap) pMap->RunScriptOnGui(afTimeStep);

	if(pFocus && ShouldDrawMouse() && !bFocusIsProp)
	{
		pFocus->SetShowMouse(true);
		pFocus->DoMouse(cImGuiGfx());
	}
	mpCurrentImGui = NULL;

	for(cImGui* pImGui : mvScriptImGuis) pImGui->End();
	mpGameHudImGui->End();
}

//-----------------------------------------------------------------------

void cLuxGuiHandler::OnDraw(float afFrameTime)
{
	// HPL3 map VariableUpdate runs once per rendered frame, before the GUI.
	if(Interface<cLuxBase>::Get()->mpMapHandler && Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap())
		Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()->RunScriptVariableUpdate(afFrameTime);

	// The set's render list is per frame: replay what the last OnGui drew.
	mpGameHudImGui->DrawAll();
	for(cImGui* pImGui : mvScriptImGuis) pImGui->DrawAll();

	RunPropGuis(afFrameTime);
	for(auto& pTexture : mvCameraTextures) pTexture->Update();
}

