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

#ifndef LUX_CONFIG_HANDLER_H
#define LUX_CONFIG_HANDLER_H

//----------------------------------------------

#include "LuxBase.h"
#include "engine/Interface.h"
#include "engine/Settings.h"

//----------------------------------------------

class cLuxConfigHandler
{
public:	
	cLuxConfigHandler();
	~cLuxConfigHandler();

	void LoadMainConfig();
	void SaveMainConfig();

	/**
	 * Player-facing settings from the SOMA user config (retail
	 * cLuxConfigHandler::LoadUserConfig 0xacfc60): Screen, Graphics and Sound
	 * written by the MenuHandler option menus. Keys absent from apConfig keep
	 * their current (main config) value.
	 */
	void LoadUserConfig(cConfigFile* apConfig);
	/**
	 * Re-reads the user config and publishes it to the running engine. Values
	 * the engine refuses are put back in the config. Retail
	 * cGlobalScriptFuncs::ApplyUserConfig. Returns true if a restart is needed.
	 */
	bool ApplyUserConfig();

	static tString SuperSamplingProviderToString(hpl::TemporalUpscalerProvider aProvider);
	static hpl::TemporalUpscalerProvider SuperSamplingProviderFromString(const tString& asValue);
	static tString SuperSamplingQualityToString(hpl::TemporalUpscalerQuality aQuality);
	static hpl::TemporalUpscalerQuality SuperSamplingQualityFromString(const tString& asValue);
	static tString RendererBackendToString(hpl::eRendererBackend aBackend);
	static hpl::eRendererBackend RendererBackendFromString(const tString& asValue);
	static int GetRenderScalePresetNum();
	static float GetRenderScalePreset(int alIdx);
	static int GetRenderScalePresetIndex(float afScale); // index of the preset that NormalizeRenderScale(afScale) equals; never negative
	static float NormalizeRenderScale(float afScale);
	static cGraphicsQuality ReadQuality(cConfigFile* apConfig);
	static void WriteQuality(cConfigFile* apConfig, const cGraphicsQuality& aQuality);

	bool ShowRestartWarning(cGuiSet* apSet, void* apObject, tGuiCallbackFunc apCallback);

	void SetGameNeedsRestart() { mbGameNeedsRestart=true; mbRestartDialogShown=false; }

	// Variables
	bool mbLoadDebugMenu;
	bool mbFirstStart;
	tString msScreenShotExt;

	bool mbCreateAndLoadCompressedMaps;
	bool mbForceCacheLoadingAndSkipSaving;

	tString msLangFile;
	
	bool mbFastPhysicsLoad;
	bool mbFastStaticLoad;
	bool mbFastEntityLoad;

private:
	// Only settings the engine can refuse, see ApplyUserConfig.
	void WriteUserSettings(cConfigFile* apConfig, tSettingMask alSettings);

	// The user's settings, registered as Interface<cSettings>. This class only
	// loads, saves and applies them.
	cSettings mSettings;
	bool mbGameNeedsRestart;
	bool mbRestartDialogShown;
};

//----------------------------------------------


#endif // LUX_DEBUG_HANDLER_H
