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

#include "LuxConfigHandler.h"

#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxMainMenu.h"
#include "LuxInputHandler.h"
#include "LuxHelpFuncs.h"
#include "graphics/Graphics.h"

#include <algorithm>

// TODO: there is some cleanup to do here

static const float gvRenderScalePresets[] = {1.0f, 0.90f, 0.75f, 0.66f, 0.50f, 0.33f};

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxConfigHandler::cLuxConfigHandler()
{
	mbGameNeedsRestart = false;
	mbRestartDialogShown = false;
	// Before the engine exists, so that it finds these instead of its defaults.
	Interface<cSettings>::Register(&mSettings);
}

//-----------------------------------------------------------------------

cLuxConfigHandler::~cLuxConfigHandler()
{
	Interface<cSettings>::UnRegister(&mSettings);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////


//-----------------------------------------------------------------------

void cLuxConfigHandler::LoadMainConfig()
{
	////////////////////////////////////////////////////////////////////////////////
	// Purpose of this is loading variables that need to be set on engine creation,
	// or set to restart.

	/////////////////////
	// Main
	mbLoadDebugMenu = Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Main","LoadDebugMenu", false);
	mbFirstStart = Interface<cLuxBase>::Get()->CheckFirstStartFlag()==false;
	//mbFirstStart = Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Main","FirstStart", true);

	msLangFile = Interface<cLuxBase>::Get()->mpMainConfig->GetString("Main", "StartLanguage", Interface<cLuxBase>::Get()->msDefaultGameLanguage);

	msScreenShotExt = Interface<cLuxBase>::Get()->mpMainConfig->GetString("Main","ScreenShotExt", "jpg");

	mbForceCacheLoadingAndSkipSaving = Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Main","ForceCacheLoadingAndSkipSaving", true);
	//mbCreateAndLoadCompressedMaps = Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Main","CreateAndLoadCompressedMaps", false);

	/////////////////////
	// Engine init variables
	mSettings.display.size.x =	Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Screen","Width", 800);
	mSettings.display.size.y =	Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Screen","Height", 600);
    mSettings.display.index =			Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Screen","Display", 0);
	mSettings.display.fullscreen =		Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Screen","FullScreen", false);
	mSettings.display.vsync =			Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Screen","Vsync", false);
	mSettings.display.adaptiveVsync =	Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Screen","AdaptiveVsync", false);

	mbFastPhysicsLoad=	Interface<cLuxBase>::Get()->mpMainConfig->GetBool("MapLoad","FastPhysicsLoad", false);
	mbFastStaticLoad=	Interface<cLuxBase>::Get()->mpMainConfig->GetBool("MapLoad","FastStaticLoad", false);
	mbFastEntityLoad =	Interface<cLuxBase>::Get()->mpMainConfig->GetBool("MapLoad","FastEntityLoad", false);

	/////////////////////
	// Graphics variables

	mSettings.graphics.backend = RendererBackendFromString(Interface<cLuxBase>::Get()->mpMainConfig->GetString("Graphics", "RendererBackend", "standard"));
	mSettings.graphics.upscaler.provider = SuperSamplingProviderFromString(Interface<cLuxBase>::Get()->mpMainConfig->GetString("Graphics", "SuperSamplingProvider", "off"));
	mSettings.graphics.upscaler.quality = SuperSamplingQualityFromString(Interface<cLuxBase>::Get()->mpMainConfig->GetString("Graphics", "SuperSamplingQuality", "quality"));
	mSettings.graphics.renderScale = NormalizeRenderScale(Interface<cLuxBase>::Get()->mpMainConfig->GetFloat("Graphics", "RenderScale", 1.0f));

	// Texture
	mSettings.graphics.textureQuality =	Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Graphics", "TextureQuality", 0);
	mSettings.graphics.textureFilter = (eTextureFilter)Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Graphics", "TextureFilter", eTextureFilter_Bilinear);
	mSettings.graphics.textureAnisotropy = Interface<cLuxBase>::Get()->mpMainConfig->GetFloat("Graphics", "TextureAnisotropy", 1.0f);
	mSettings.display.gamma = Interface<cLuxBase>::Get()->mpMainConfig->GetFloat("Graphics", "Gamma", 1.0f);

	/////////////////////
	// Sound variables
	mSettings.sound.device = Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Sound", "Device", -1);
	mSettings.sound.maxChannels = Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Sound", "MaxChannels", 32);
	mSettings.sound.streamBuffers = Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Sound", "StreamBuffers", 4);
	mSettings.sound.streamBufferSize = Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Sound", "StreamBufferSize", 262144);
	mSettings.sound.hrtf = Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Sound", "HRTFActive", false);
	mSettings.sound.volume = Interface<cLuxBase>::Get()->mpMainConfig->GetFloat("Sound", "Volume", 1.0f);
}

//-----------------------------------------------------------------------

void cLuxConfigHandler::LoadUserConfig(cConfigFile* apConfig)
{
	if(apConfig==NULL) return;

	/////////////////////
	// Screen. FullScreen is "true" / "false" / "borderless", Vsync is
	// "true" / "adaptive" / "false" (MenuHandler display options).
	mSettings.display.size.x = apConfig->GetInt("Screen", "Width", mSettings.display.size.x);
	mSettings.display.size.y = apConfig->GetInt("Screen", "Height", mSettings.display.size.y);

	tString sFullScreen = cString::ToLowerCase(apConfig->GetString("Screen", "FullScreen", mSettings.display.fullscreen ? "true" : "false"));
	mSettings.display.fullscreen = (sFullScreen == "true" || sFullScreen == "borderless");

	tString sVsync = cString::ToLowerCase(apConfig->GetString("Screen", "Vsync", mSettings.display.vsync ? "true" : "false"));
	mSettings.display.vsync = (sVsync == "true" || sVsync == "adaptive");
	mSettings.display.adaptiveVsync = (sVsync == "adaptive");

	/////////////////////
	// Graphics
	mSettings.display.gamma =				apConfig->GetFloat("Graphics", "Brightness", mSettings.display.gamma);
	mSettings.graphics.textureQuality =		apConfig->GetInt("Graphics", "TextureQuality", mSettings.graphics.textureQuality);
	mSettings.graphics.textureFilter = (eTextureFilter)std::clamp(apConfig->GetInt("Graphics", "TextureFilter", (int)mSettings.graphics.textureFilter), 0, (int)eTextureFilter_Trilinear);
	mSettings.graphics.textureAnisotropy =	apConfig->GetFloat("Graphics", "TextureAnisotropy", mSettings.graphics.textureAnisotropy);

	// Standard renderer settings of the script options menu. They live in the
	// user config only; a config without them gets the defaults.
	mSettings.graphics.quality = ReadQuality(apConfig);
	mSettings.graphics.ambientOcclusionStrength = std::clamp(apConfig->GetInt("Graphics", "AmbientOcclusionStrength", 1), 0, 2);

	// A user config without these keys keeps the main config's values.
	mSettings.graphics.renderScale =			NormalizeRenderScale(apConfig->GetFloat("Graphics", "RenderScale", mSettings.graphics.renderScale));
	mSettings.graphics.upscaler.provider = SuperSamplingProviderFromString(
		apConfig->GetString("Graphics", "SuperSamplingProvider", SuperSamplingProviderToString(mSettings.graphics.upscaler.provider)));
	mSettings.graphics.upscaler.quality = SuperSamplingQualityFromString(
		apConfig->GetString("Graphics", "SuperSamplingQuality", SuperSamplingQualityToString(mSettings.graphics.upscaler.quality)));

	/////////////////////
	// Sound
	mSettings.sound.device = apConfig->GetInt("Sound", "Device", mSettings.sound.device);
	mSettings.sound.volume = apConfig->GetFloat("Sound", "Volume", mSettings.sound.volume);
}

//-----------------------------------------------------------------------

cGraphicsQuality cLuxConfigHandler::ReadQuality(cConfigFile* apConfig)
{
	cGraphicsQuality quality;
	quality.tracedShadows =			std::clamp(apConfig->GetInt("Graphics", "TracedShadows", quality.tracedShadows), 0, 3);
	quality.globalIllumination =	std::clamp(apConfig->GetInt("Graphics", "GlobalIllumination", quality.globalIllumination), 1, 3);
	quality.ambientOcclusion =		std::clamp(apConfig->GetInt("Graphics", "AmbientOcclusion", quality.ambientOcclusion), 0, 3);
	quality.waterReflections =		apConfig->GetBool("Graphics", "WaterReflections", quality.waterReflections);
	return quality;
}

void cLuxConfigHandler::WriteQuality(cConfigFile* apConfig, const cGraphicsQuality& aQuality)
{
	apConfig->SetInt("Graphics", "TracedShadows", aQuality.tracedShadows);
	apConfig->SetInt("Graphics", "GlobalIllumination", aQuality.globalIllumination);
	apConfig->SetInt("Graphics", "AmbientOcclusion", aQuality.ambientOcclusion);
	apConfig->SetBool("Graphics", "WaterReflections", aQuality.waterReflections);
}

//-----------------------------------------------------------------------

bool cLuxConfigHandler::ApplyUserConfig()
{
	cConfigFile *pConfig = Interface<cLuxBase>::Get()->mpUserConfig;
	if(pConfig==NULL) return false;

	LoadUserConfig(pConfig);
	const cSettings::cResult result = mSettings.Publish();

	// Put refused values right in the user config too; the options menu shows it.
	if(result.rejected != 0)
	{
		HPL_Warning("Game", false, "Settings refused, keeping the previous values (mask 0x%llx)", (unsigned long long)result.rejected);
		WriteUserSettings(pConfig, result.rejected);
		// The menu saves before it applies, so the file may hold the refused values
		// too. Correct only those: pConfig can have edits that are not saved yet.
		if(Interface<cLuxBase>::Get()->mbSaveConfigAtExit)
		{
			cConfigFile savedConfig(Interface<cLuxBase>::Get()->msMainProfileSavePath + _W("user_settings.cfg"));
			if(savedConfig.Load())
			{
				WriteUserSettings(&savedConfig, result.rejected);
				savedConfig.Save();
			}
		}
	}

	// Texture size is picked when textures load.
	return (result.applied & eSetting_TextureQuality) != 0;
}

//-----------------------------------------------------------------------

void cLuxConfigHandler::WriteUserSettings(cConfigFile* apConfig, tSettingMask alSettings)
{
	if(alSettings & eSetting_DisplaySize)
	{
		apConfig->SetInt("Screen", "Width", mSettings.display.size.x);
		apConfig->SetInt("Screen", "Height", mSettings.display.size.y);
	}
	if(alSettings & eSetting_Fullscreen)
		apConfig->SetString("Screen", "FullScreen", mSettings.display.fullscreen ? "true" : "false");
	if(alSettings & eSetting_Upscaler)
	{
		apConfig->SetString("Graphics", "SuperSamplingProvider", SuperSamplingProviderToString(mSettings.graphics.upscaler.provider));
		apConfig->SetString("Graphics", "SuperSamplingQuality", SuperSamplingQualityToString(mSettings.graphics.upscaler.quality));
	}
}

//-----------------------------------------------------------------------

void cLuxConfigHandler::SaveMainConfig()
{
	/////////////////////
	// Main
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Main","LoadDebugMenu", mbLoadDebugMenu);
	if(mbFirstStart) Interface<cLuxBase>::Get()->RaiseFirstStartFlag();
	//Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Main","FirstStart", false);


	Interface<cLuxBase>::Get()->mpMainConfig->SetString("Main", "StartLanguage", msLangFile);

	Interface<cLuxBase>::Get()->mpMainConfig->SetString("Main","ScreenShotExt", msScreenShotExt);

	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Main","ForceCacheLoadingAndSkipSaving", mbForceCacheLoadingAndSkipSaving);

	/////////////////////
	// Engine init variables
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Screen","Width", mSettings.display.size.x);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Screen","Height", mSettings.display.size.y);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Screen","FullScreen", mSettings.display.fullscreen);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Screen","Vsync", mSettings.display.vsync);

	Interface<cLuxBase>::Get()->mpMainConfig->SetString("Graphics", "RendererBackend", RendererBackendToString(mSettings.graphics.backend));

	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("MapLoad","FastPhysicsLoad", mbFastPhysicsLoad);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("MapLoad","FastStaticLoad", mbFastStaticLoad);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("MapLoad","FastEntityLoad", mbFastEntityLoad);

	/////////////////////
	// Graphics variables
	Interface<cLuxBase>::Get()->mpMainConfig->SetFloat("Graphics","Gamma", mSettings.display.gamma);

	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Graphics","TextureQuality", mSettings.graphics.textureQuality);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Graphics","TextureFilter", mSettings.graphics.textureFilter);
	Interface<cLuxBase>::Get()->mpMainConfig->SetFloat("Graphics","TextureAnisotropy", mSettings.graphics.textureAnisotropy);

	Interface<cLuxBase>::Get()->mpMainConfig->SetString("Graphics", "SuperSamplingProvider", SuperSamplingProviderToString(mSettings.graphics.upscaler.provider));
	Interface<cLuxBase>::Get()->mpMainConfig->SetString("Graphics", "SuperSamplingQuality", SuperSamplingQualityToString(mSettings.graphics.upscaler.quality));
	Interface<cLuxBase>::Get()->mpMainConfig->SetFloat("Graphics", "RenderScale", mSettings.graphics.renderScale);
	
	/////////////////////
	// Sound variables
	cSound *pSound = Interface<cEngine>::Get()->GetSound();
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Sound", "Device", mSettings.sound.device);
	Interface<cLuxBase>::Get()->mpMainConfig->SetFloat("Sound","Volume", pSound->GetLowLevel()->GetVolume());
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Sound", "MaxChannels", mSettings.sound.maxChannels);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Sound", "StreamBuffers", mSettings.sound.streamBuffers);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Sound", "StreamBufferSize", mSettings.sound.streamBufferSize);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Sound", "HRTFActive", mSettings.sound.hrtf);

	/////////////////////
	// Engine properties
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Engine","LimitFPS", Interface<cEngine>::Get()->GetLimitFPS());
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Engine","SleepWhenOutOfFocus",Interface<cEngine>::Get()->GetWaitIfAppOutOfFocus());
}

//-----------------------------------------------------------------------

tString cLuxConfigHandler::SuperSamplingProviderToString(hpl::TemporalUpscalerProvider aProvider)
{
	switch(aProvider)
	{
	case hpl::TemporalUpscalerProvider::Fsr: return "fsr";
	case hpl::TemporalUpscalerProvider::XeSS: return "xess";
	case hpl::TemporalUpscalerProvider::MetalFX: return "metalfx";
	case hpl::TemporalUpscalerProvider::Off:
	default: return "off";
	}
}

hpl::TemporalUpscalerProvider cLuxConfigHandler::SuperSamplingProviderFromString(const tString& asValue)
{
	tString sValue = cString::ToLowerCase(asValue);
	if(sValue=="fsr") return hpl::TemporalUpscalerProvider::Fsr;
	if(sValue=="xess") return hpl::TemporalUpscalerProvider::XeSS;
	if(sValue=="metalfx") return hpl::TemporalUpscalerProvider::MetalFX;
	return hpl::TemporalUpscalerProvider::Off;
}

tString cLuxConfigHandler::SuperSamplingQualityToString(hpl::TemporalUpscalerQuality aQuality)
{
	switch(aQuality)
	{
	case hpl::TemporalUpscalerQuality::NativeAA: return "native_aa";
	case hpl::TemporalUpscalerQuality::Balanced: return "balanced";
	case hpl::TemporalUpscalerQuality::Performance: return "performance";
	case hpl::TemporalUpscalerQuality::UltraPerformance: return "ultra_performance";
	case hpl::TemporalUpscalerQuality::Quality:
	default: return "quality";
	}
}

hpl::TemporalUpscalerQuality cLuxConfigHandler::SuperSamplingQualityFromString(const tString& asValue)
{
	tString sValue = cString::ToLowerCase(asValue);
	if(sValue=="native_aa") return hpl::TemporalUpscalerQuality::NativeAA;
	if(sValue=="quality") return hpl::TemporalUpscalerQuality::Quality;
	if(sValue=="balanced") return hpl::TemporalUpscalerQuality::Balanced;
	if(sValue=="performance") return hpl::TemporalUpscalerQuality::Performance;
	if(sValue=="ultra_performance") return hpl::TemporalUpscalerQuality::UltraPerformance;
	return hpl::TemporalUpscalerQuality::Quality;
}

//-----------------------------------------------------------------------

tString cLuxConfigHandler::RendererBackendToString(hpl::eRendererBackend aBackend)
{
	switch(aBackend)
	{
	case hpl::eRendererBackend_Standard: return "standard";
	case hpl::eRendererBackend_RayTraced:
	default: return "raytraced";
	}
}

hpl::eRendererBackend cLuxConfigHandler::RendererBackendFromString(const tString& asValue)
{
	tString sValue = cString::ToLowerCase(asValue);
	if(sValue=="raytraced") return hpl::eRendererBackend_RayTraced;
	return hpl::eRendererBackend_Standard;
}

//-----------------------------------------------------------------------

int cLuxConfigHandler::GetRenderScalePresetNum()
{
	return (int)(sizeof(gvRenderScalePresets) / sizeof(gvRenderScalePresets[0]));
}

float cLuxConfigHandler::GetRenderScalePreset(int alIdx)
{
	if(alIdx < 0 || alIdx >= GetRenderScalePresetNum()) return 1.0f;
	return gvRenderScalePresets[alIdx];
}

int cLuxConfigHandler::GetRenderScalePresetIndex(float afScale)
{
	float fNormalizedScale = NormalizeRenderScale(afScale);
	for(int i=0; i<GetRenderScalePresetNum(); ++i)
	{
		if(gvRenderScalePresets[i] == fNormalizedScale) return i;
	}

	return 0;
}

float cLuxConfigHandler::NormalizeRenderScale(float afScale)
{
	if(afScale != afScale || afScale > 1.0f || afScale < 0.33f) return 1.0f;

	float fBestScale = gvRenderScalePresets[0];
	float fBestDifference = cMath::Abs(afScale - fBestScale);
	for(int i=1; i<GetRenderScalePresetNum(); ++i)
	{
		float fDifference = cMath::Abs(afScale - gvRenderScalePresets[i]);
		if(fDifference < fBestDifference ||
			(fDifference == fBestDifference && gvRenderScalePresets[i] > fBestScale))
		{
			fBestScale = gvRenderScalePresets[i];
			fBestDifference = fDifference;
		}
	}

	return fBestScale;
}

bool cLuxConfigHandler::ShowRestartWarning(cGuiSet* apSet, void* apObject, tGuiCallbackFunc apCallback)
{
	///////////////////////////////////////////////////////////////////////////////////
	// This will show a popup if really needed, once per "restarting" setting changed.
	// Also, will return true if the popup was actually shown.
	if(mbGameNeedsRestart && mbRestartDialogShown==false)
	{
		mbRestartDialogShown = true;
		cGuiPopUpMessageBox* pPopUp = apSet->CreatePopUpMessageBox(kTranslate("OptionsMenu", "ReqRestartLabel"),
									 kTranslate("OptionsMenu", "ReqRestartMessage"), 
									 kTranslate("MainMenu","OK"), _W(""),
									 apObject, apCallback);
		pPopUp->GetGuiSet()->SetDrawFocus(true);
		return true;
	}

	return false;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------
