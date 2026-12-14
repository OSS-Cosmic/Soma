#ifndef LUX_GUI_HANDLER_H
#define LUX_GUI_HANDLER_H

// Retail SOMA's cLuxGuiHandler: owns the game HUD cImGui and runs the ImGui
// frame. Each frame it feeds input to the ImGui with input focus, calls
// OnGui(float) on the script user modules (MenuHandler, HintHandler, ...)
// and on the current map script, and draws the mouse pointer.
//
// The script half lives in game.cfg ScriptFiles/GuiHandler (cScrGuiHandler):
// it supplies the default widget data (SetDefaultData).

#include "LuxBase.h"
#include "LuxScriptObject.h"

namespace hpl { class cImGui; }

class cLuxGuiHandler : public iLuxUpdateable
{
public:
	cLuxGuiHandler();
	~cLuxGuiHandler();

	///////////////////////////////
	// iUpdateable / iLuxUpdateable
	void OnStart();
	void Reset();
	void OnDraw(float afFrameTime);

	///////////////////////////////
	// Script API
	void SetGameHudInputFocus(bool abX);
	bool GetGameHudInputFocus() { return mbGameHudInputFocus; }

	cImGui* GetGameHudImGui() { return mpGameHudImGui; }
	cImGui* GetCurrentImGui() { return mpCurrentImGui ? mpCurrentImGui : mpGameHudImGui; }
	cImGui* GetInputFocusImGui() { return mpInputFocusImGui; }
	cImGui* GetPrevInputFocusImGui() { return mpPrevInputFocusImGui; }
	void SetImGuiInputFocus(cImGui* apImGui, bool abShowMouse);

	/** Creates an ImGui on the HUD set that scripts draw through (cLux_CreateScriptImGui). */
	cImGui* CreateScriptImGui(const tString& asName);

private:
	void SendInput(cImGui* apImGui);
	void SetDefaultData(cImGui* apImGui);

	cImGui* mpGameHudImGui;
	cImGui* mpCurrentImGui;
	cImGui* mpInputFocusImGui;
	cImGui* mpPrevInputFocusImGui;
	std::vector<cImGui*> mvScriptImGuis;
	bool mbGameHudInputFocus;
	bool mbShowMouse;

	cLuxScriptObject mScriptObject;
	bool mbPrevDown[16];
};

extern cLuxGuiHandler* gpGuiHandler;

#endif // LUX_GUI_HANDLER_H
