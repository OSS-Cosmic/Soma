#include "LuxGuiHandler.h"

#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxUserModule.h"

#include "gui/ImGui.h"

cLuxGuiHandler* gpGuiHandler = NULL;

namespace {
	// Native input feeding each eImGuiAction. Retail does this in script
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
	const int kMouseLeft = 15; // mbPrevDown slot for the mouse button
}

//-----------------------------------------------------------------------

cLuxGuiHandler::cLuxGuiHandler() : iLuxUpdateable("LuxGuiHandler"),
	mpCurrentImGui(NULL), mpInputFocusImGui(NULL), mpPrevInputFocusImGui(NULL),
	mbGameHudInputFocus(false), mbShowMouse(false)
{
	gpGuiHandler = this;
	for(bool& b : mbPrevDown) b = false;

	mpGameHudImGui = hplNew(cImGui, ("GameHud", gpBase->mpEngine->GetGui(), gpBase->mpGameHudSet, gpBase->mpEngine->GetResources()));
	mpGameHudImGui->SetShowMouseAutomatically(false);

	// The script half (default widget data). SOMA content only.
	tString sFile = gpBase->mpGameCfg->GetString("ScriptFiles", "GuiHandler", "");
	if(sFile != "")
	{
		if(mScriptObject.Load("LuxGuiHandler", sFile, "cScrGuiHandler", "cLuxGuiHandler", this))
			SetDefaultData(mpGameHudImGui);
	}
}

cLuxGuiHandler::~cLuxGuiHandler()
{
	mScriptObject.Unload();
	for(cImGui* pImGui : mvScriptImGuis) hplDelete(pImGui);
	hplDelete(mpGameHudImGui);
	if(gpGuiHandler == this) gpGuiHandler = NULL;
}

//-----------------------------------------------------------------------

void cLuxGuiHandler::OnStart()
{
}

void cLuxGuiHandler::Reset()
{
	SetGameHudInputFocus(false);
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
	if(apImGui != mpInputFocusImGui) mpPrevInputFocusImGui = mpInputFocusImGui;
	mpInputFocusImGui = apImGui;
	mbShowMouse = apImGui != NULL && abShowMouse;
}

cImGui* cLuxGuiHandler::CreateScriptImGui(const tString& asName)
{
	cImGui* pImGui = hplNew(cImGui, (asName, gpBase->mpEngine->GetGui(), gpBase->mpGameHudSet, gpBase->mpEngine->GetResources()));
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

void cLuxGuiHandler::SendInput(cImGui* apImGui)
{
	cInput* pInput = gpBase->mpEngine->GetInput();
	iKeyboard* pKeyboard = pInput->GetKeyboard();
	iMouse* pMouse = pInput->GetMouse();

	// Mouse in HUD virtual coordinates (what cGui does for the focused set).
	cVector2f vWindow = Interface<cWindow>::Get()->GetSizeF();
	cVector2l vAbs = pMouse->GetAbsPosition();
	cVector2l vRel = pMouse->GetRelPosition();
	cVector2f vVirtual = gpBase->mvHudVirtualSize;
	cVector2f vPos(vAbs.x / vWindow.x * vVirtual.x, vAbs.y / vWindow.y * vVirtual.y);
	vPos -= gpBase->mvHudVirtualOffset;
	cVector2f vRelPos(vRel.x / vWindow.x * vVirtual.x, vRel.y / vWindow.y * vVirtual.y);
	apImGui->SendMouseVirtualPosition(vPos, vRelPos);

	for(size_t i = 0; i < sizeof(gvActionKeys) / sizeof(gvActionKeys[0]); ++i)
	{
		const cActionKeys& keys = gvActionKeys[i];
		bool bDown = pKeyboard->KeyIsDown(keys.mKey1) || pKeyboard->KeyIsDown(keys.mKey2);
		apImGui->SendAction(keys.mAction, bDown, bDown && !mbPrevDown[i]);
		mbPrevDown[i] = bDown;
	}

	bool bMouseDown = pMouse->ButtonIsDown(eMouseButton_Left);
	apImGui->SendAction(eImGuiAction_MouseLeft, bMouseDown, bMouseDown && !mbPrevDown[kMouseLeft]);
	mbPrevDown[kMouseLeft] = bMouseDown;

	bool bWheelUp = pMouse->ButtonIsDown(eMouseButton_WheelUp);
	bool bWheelDown = pMouse->ButtonIsDown(eMouseButton_WheelDown);
	apImGui->SendAction(eImGuiAction_ScrollUp, bWheelUp, bWheelUp);
	apImGui->SendAction(eImGuiAction_ScrollDown, bWheelDown, bWheelDown);
}

//-----------------------------------------------------------------------

void cLuxGuiHandler::OnDraw(float afFrameTime)
{
	cImGui* pFocus = mpInputFocusImGui;

	// Input first: Begin() reads it for keyboard focus navigation.
	if(pFocus) SendInput(pFocus);
	mpGameHudImGui->Begin(afFrameTime);
	for(cImGui* pImGui : mvScriptImGuis) pImGui->Begin(afFrameTime);

	mpCurrentImGui = mpGameHudImGui;
	cLuxUserModule::RunOnGuiAll(afFrameTime);
	cLuxMap* pMap = gpBase->mpMapHandler ? gpBase->mpMapHandler->GetCurrentMap() : NULL;
	if(pMap) pMap->RunScriptOnGui(afFrameTime);

	if(pFocus && mbShowMouse)
	{
		pFocus->SetShowMouse(true);
		pFocus->DoMouse(cImGuiGfx());
	}
	mpCurrentImGui = NULL;

	for(cImGui* pImGui : mvScriptImGuis) pImGui->End();
	mpGameHudImGui->End();
}
