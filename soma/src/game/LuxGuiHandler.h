#ifndef LUX_GUI_HANDLER_H
#define LUX_GUI_HANDLER_H

namespace hpl { class IReflection; }

// Retail SOMA's cLuxGuiHandler: owns the game HUD cImGui and runs the ImGui
// frame. Each frame it feeds input to the ImGui with input focus, calls
// OnGui(float) on the script user modules (MenuHandler, HintHandler, ...)
// and on the current map script, and draws the mouse pointer.
//
// The script half lives in game.cfg ScriptFiles/GuiHandler (cScrGuiHandler):
// it supplies the default widget data (SetDefaultData).

#include <map>
#include <memory>
#include <utility>

#include "LuxActiveInputDevice.h"
#include "LuxBase.h"
#include "LuxGuiCameraTexture.h"
#include "LuxScriptObject.h"

namespace hpl { class cImGui; class cGuiSet; }
class iLuxEntity;
class cLuxGuiScreen;
class cLuxScreenLightPass;

class cLuxStateArchive;

class cLuxGuiHandler : public iLuxUpdateable
{
public:
  static void Reflect(hpl::IReflection& context);
	cLuxGuiHandler();
	~cLuxGuiHandler();

	///////////////////////////////
	// iUpdateable / iLuxUpdateable
	void OnStart();
	void Reset();
	/** Retail cLuxGuiHandler::Update: the script OnGui runs at the logic rate (scripts assume 60 Hz). */
	void Update(float afTimeStep);
	/** Replays the recorded ImGui draws every rendered frame, then the prop screens. */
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

	///////////////////////////////
	// Prop screens (cLuxProp::CreateAndSetupGui ...). Each prop gets its own
	// ImGui on a set the HUD never draws; its OnGui function (a map script
	// function "void f(const tString&in asEntity, float afTimeStep)") runs
	// while the GUI is active and its draws are rendered into the screen
	// submesh's texture (cLuxGuiScreen). Cadence as retail cLuxProp::UpdateGui
	// (0xa66410): a focused screen every frame, others at their variable FPS.
	void CreatePropGui(iLuxEntity* apEntity, const tString& asSubMesh, const cColor& aColorMul,
					   const cColor& aClearColor, const cColor& aOfflineColor, const cVector2f& avScreenSize);
	void SetPropGuiFunction(iLuxEntity* apEntity, const tString& asFunction);
	void SetPropGuiActive(iLuxEntity* apEntity, bool abX, float afFadeTime);
	/** The prop was activated or deactivated: its screen follows (retail cLuxProp::OnSetActive). */
	void OnPropSetActive(iLuxEntity* apEntity, bool abX);
	void SetPropGuiVariableFPS(iLuxEntity* apEntity, float afFPS);
	void SetPropGuiUpdateWhenOutOfView(iLuxEntity* apEntity, bool abX);
	void SetPropGuiUseInput(iLuxEntity* apEntity, bool abX);
	void ForcePropGuiUpdate(iLuxEntity* apEntity);
	bool IsPropGuiActive(iLuxEntity* apEntity);
	bool HasPropGui(iLuxEntity* apEntity);
	bool SetPropGuiFocused(iLuxEntity* apEntity, bool abX, bool abShowMouse);
	bool IsPropGuiFocused(iLuxEntity* apEntity);

	///////////////////////////////
	// Camera textures (Gui_CreateCameraTexture): pictures of the current map for
	// the GUIs. They belong to the map they were created in.
	void CreateCameraTexture(const tString& asName, const cVector2l& avSize, unsigned int alFrameRate, float afFOV, float afNear, float afFar);
	void SetCameraTextureSettings(const tString& asName, float afFOV, float afNear, float afFar);
	void SetCameraTextureMatrix(const tString& asName, const cMatrixf& a_mtxCamera);
	void DestroyCameraTexture(const tString& asName);
	void AttachCameraTextureToEntity(const tString& asName, iLuxEntity* apEntity);

	/** Destroys the map's screens and camera textures. The next map's already exist by now: it is loaded first. */
	void OnMapLeave(cLuxMap* apMap);
	/** Screens and camera textures of all maps. Must run before maps are deleted without being left. abExit: the GPU deferral is no longer flushed. */
	void DestroyAllPropGuis(bool abExit = false);
	/** The prop screens and which of them has the input (LuxScriptState.cpp). */
	void SerializeState(cLuxStateArchive &ar);

	/** The prop screen's cImGui (Terminal_*ImGuiState*), NULL if the prop has no GUI. */
	cImGui* GetPropImGui(iLuxEntity* apEntity);

private:
	struct cPropGui
	{
		cGuiSet* mpSet = NULL;
		cImGui* mpImGui = NULL;
		cLuxGuiScreen* mpScreen = NULL; // NULL if the prop has no such submesh
		tString msFunction;
		bool mbActive = false;
		bool mbDefaultsSet = false;
		float mfVariableFPS = 30.0f;	// clamped to [1, 29.999] like retail
		float mfTimeAccum = 0;			// time since the OnGui last ran
		bool mbForceUpdate = true;		// run the OnGui / redraw on the next frame
		bool mbUpdateWhenOutOfView = false;
		bool mbUseInput = true;
		cVector2f mvLastMousePos = cVector2f(0);
		// Where the mouse last was on this screen, as a fraction of the window.
		// Focusing the screen again puts it back there; the first time it is centred.
		cVector2f mvWindowMousePos = cVector2f(0.5f);
		// How the screen was made, for save files.
		tString msSubMesh;
		cColor mColorMul, mClearColor, mOfflineColor;
		cVector2f mvScreenSize = cVector2f(0);
	};
	// Entity ids are only unique within a map, and two maps are alive during a map change.
	typedef std::pair<cLuxMap*, int> tPropGuiKey;
	typedef std::map<tPropGuiKey, cPropGui> tPropGuiMap;
	static tPropGuiKey GetPropGuiKey(iLuxEntity* apEntity);
	cPropGui* GetPropGui(iLuxEntity* apEntity);
	void RunPropGuis(float afFrameTime);
	cLuxScreenLightPass* mpScreenLightPass = NULL; // made with the first prop screen
	void DestroyPropGui(const tPropGuiKey& aKey);
	cLuxGuiCameraTexture* GetCameraTexture(const tString& asName);

	/** apVirtualPos: the mouse in the ImGui's virtual space (a screen's local position); NULL maps the HUD. */
	void SendInput(cImGui* apImGui, const cVector2f* apVirtualPos = NULL, const cVector2f& avVirtualRel = 0);
	void SendPropGuiInput(iLuxEntity* apEntity, cPropGui& aGui);
	void SetDefaultData(cImGui* apImGui);

	cImGui* mpGameHudImGui;
	cImGui* mpCurrentImGui;
	cImGui* mpInputFocusImGui;
	cImGui* mpPrevInputFocusImGui;
	std::vector<cImGui*> mvScriptImGuis;
	tPropGuiMap mmapPropGuis;
	std::vector<std::unique_ptr<cLuxGuiCameraTexture>> mvCameraTextures;
	bool mbGameHudInputFocus;
	bool mbShowMouse;

	cLuxScriptObject mScriptObject;
	/** Fills mbDown with what holds each menu action down now. */
	void PollActions();
	/** Whether to draw the cursor of the focused screen: not for a player on a controller. */
	bool ShouldDrawMouse();

	bool mbDown[16];
	bool mbPrevDown[16];
	cLuxMenuStick mMenuStick;
};

extern cLuxGuiHandler* gpGuiHandler;

#endif // LUX_GUI_HANDLER_H
