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
	mfGamma = 1.0f;
	mfRenderScale = 1.0f;
}

//-----------------------------------------------------------------------

cLuxConfigHandler::~cLuxConfigHandler()
{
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
	mvScreenSize.x =	Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Screen","Width", 800);
	mvScreenSize.y =	Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Screen","Height", 600);
    mlDisplay =			Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Screen","Display", 0);
	mbFullscreen =		Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Screen","FullScreen", false);
	mbVSync =			Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Screen","Vsync", false);
	mbAdaptiveVSync =	Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Screen","AdaptiveVsync", false);

	mbFastPhysicsLoad=	Interface<cLuxBase>::Get()->mpMainConfig->GetBool("MapLoad","FastPhysicsLoad", false);
	mbFastStaticLoad=	Interface<cLuxBase>::Get()->mpMainConfig->GetBool("MapLoad","FastStaticLoad", false);
	mbFastEntityLoad =	Interface<cLuxBase>::Get()->mpMainConfig->GetBool("MapLoad","FastEntityLoad", false);

	/////////////////////
	// Graphics variables

	// General
	mbOcclusionTestLights = Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics", "OcclusionTestLights", true);

	// Lighting
	mlIndirectLighting = Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Graphics", "IndirectLighting", 2);
	
	// Misc
	mbWorldReflection = Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics", "WorldReflection", true);
	mbRefraction =		Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics", "Refraction", true);
	mbEdgeSmooth =		Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics", "EdgeSmooth", false);

	mRendererBackend = RendererBackendFromString(Interface<cLuxBase>::Get()->mpMainConfig->GetString("Graphics", "RendererBackend", "standard"));
	mSuperSampling.provider = SuperSamplingProviderFromString(Interface<cLuxBase>::Get()->mpMainConfig->GetString("Graphics", "SuperSamplingProvider", "off"));
	mSuperSampling.quality = SuperSamplingQualityFromString(Interface<cLuxBase>::Get()->mpMainConfig->GetString("Graphics", "SuperSamplingQuality", "quality"));
	mfRenderScale = NormalizeRenderScale(Interface<cLuxBase>::Get()->mpMainConfig->GetFloat("Graphics", "RenderScale", 1.0f));

	// SSAO
	mbSSAOActive =		Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics","SSAOActive", true);
	mlSSAOQuality =		std::clamp(Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Graphics","SSAOQuality", 3), 1, 3);
	mlSSAOStrength =	std::clamp(Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Graphics","SSAOStrength", 1), 0, 2);
	mlSSAOSamples =		Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Graphics","SSAOSamples", 8);
	mlSSAOResolution =	Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Graphics","SSAOResolution", 0);
	
	// Parallax
	mbParallaxEnabled = Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics", "ParallaxEnabled", true);
	mlParallaxQuality = Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Graphics", "ParallaxQuality", 0);
	
	// Texture
	mlTextureQuality =	Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Graphics", "TextureQuality", 0);
	mlTextureFilter =	Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Graphics", "TextureFilter", eTextureFilter_Bilinear);
	mfTextureAnisotropy = Interface<cLuxBase>::Get()->mpMainConfig->GetFloat("Graphics", "TextureAnisotropy", 1.0f);
	mfGamma = Interface<cLuxBase>::Get()->mpMainConfig->GetFloat("Graphics", "Gamma", 1.0f);

	mbForceShaderModel3And4Off = Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics", "ForceShaderModel3And4Off", false);

	/////////////////////
	// Sound variables
	mlSoundDevID = Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Sound", "Device", -1);
	mlMaxSoundChannels = Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Sound", "MaxChannels", 32);
	mlSoundStreamBuffers = Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Sound", "StreamBuffers", 4);
	mlSoundStreamBufferSize = Interface<cLuxBase>::Get()->mpMainConfig->GetInt("Sound", "StreamBufferSize", 262144);
	mbHRTFActive = Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Sound", "HRTFActive", false);
}

//-----------------------------------------------------------------------

void cLuxConfigHandler::LoadUserConfig(cConfigFile* apConfig)
{
	if(apConfig==NULL) return;

	/////////////////////
	// Screen. FullScreen is "true" / "false" / "borderless", Vsync is
	// "true" / "adaptive" / "false" (MenuHandler display options).
	mvScreenSize.x = apConfig->GetInt("Screen", "Width", mvScreenSize.x);
	mvScreenSize.y = apConfig->GetInt("Screen", "Height", mvScreenSize.y);

	tString sFullScreen = cString::ToLowerCase(apConfig->GetString("Screen", "FullScreen", mbFullscreen ? "true" : "false"));
	mbFullscreen = (sFullScreen == "true" || sFullScreen == "borderless");

	tString sVsync = cString::ToLowerCase(apConfig->GetString("Screen", "Vsync", mbVSync ? "true" : "false"));
	mbVSync = (sVsync == "true" || sVsync == "adaptive");
	mbAdaptiveVSync = (sVsync == "adaptive");

	/////////////////////
	// Graphics
	mfGamma =				apConfig->GetFloat("Graphics", "Brightness", mfGamma);
	// The first load runs before the engine is created (InitMainConfig).
	if(Interface<cEngine>::Get()) Interface<cEngine>::Get()->GetGui()->SetDisplayGamma(mfGamma);
	mlTextureQuality =		apConfig->GetInt("Graphics", "TextureQuality", mlTextureQuality);
	mlTextureFilter =		std::clamp(apConfig->GetInt("Graphics", "TextureFilter", mlTextureFilter), 0, (int)eTextureFilter_Trilinear);
	mfTextureAnisotropy =	apConfig->GetFloat("Graphics", "TextureAnisotropy", mfTextureAnisotropy);
	mbSSAOActive =			apConfig->GetBool("Graphics", "SSAOActive", mbSSAOActive);
	mbWorldReflection =		apConfig->GetBool("Graphics", "WorldReflection", mbWorldReflection);
	mbRefraction =			apConfig->GetBool("Graphics", "Refraction", mbRefraction);
	mbParallaxEnabled =		apConfig->GetBool("Graphics", "ParallaxEnabled", mbParallaxEnabled);
	mlParallaxQuality =		apConfig->GetInt("Graphics", "ParallaxQuality", mlParallaxQuality);

	// Standard backend settings exposed by the script options menu. A user
	// config without these keys keeps the main config's values.
	mlIndirectLighting =	std::clamp(apConfig->GetInt("Graphics", "IndirectLighting", mlIndirectLighting), 0, 3);
	mlSSAOQuality =			std::clamp(apConfig->GetInt("Graphics", "SSAOQuality", mlSSAOQuality), 1, 3);
	mlSSAOStrength =		std::clamp(apConfig->GetInt("Graphics", "SSAOStrength", mlSSAOStrength), 0, 2);
	mfRenderScale =			NormalizeRenderScale(apConfig->GetFloat("Graphics", "RenderScale", mfRenderScale));
	mSuperSampling.provider = SuperSamplingProviderFromString(
		apConfig->GetString("Graphics", "SuperSamplingProvider", SuperSamplingProviderToString(mSuperSampling.provider)));
	mSuperSampling.quality = SuperSamplingQualityFromString(
		apConfig->GetString("Graphics", "SuperSamplingQuality", SuperSamplingQualityToString(mSuperSampling.quality)));

	/////////////////////
	// Sound
	mlSoundDevID = apConfig->GetInt("Sound", "Device", mlSoundDevID);
}

//-----------------------------------------------------------------------

bool cLuxConfigHandler::ApplyUserConfig()
{
	cConfigFile *pConfig = Interface<cLuxBase>::Get()->mpUserConfig;
	if(pConfig==NULL) return false;

	const cVector2l vOldSize = mvScreenSize;
	const bool bOldFullscreen = mbFullscreen;
	const bool bOldVSync = mbVSync;
	const int lOldTextureQuality = mlTextureQuality;

	LoadUserConfig(pConfig);

	/////////////////////
	// Window and swapchain. Both are applied at the next frame boundary (see
	// cGraphics::SetVsync), so this is safe from inside script updates.
	cGraphics* pGfx = Interface<cEngine>::Get()->GetGraphics();
	if(vOldSize != mvScreenSize || bOldFullscreen != mbFullscreen)
		pGfx->GetWindow()->SetSize(mvScreenSize, mbFullscreen);
	if(bOldVSync != mbVSync)
		pGfx->SetVsync(mbVSync);

	/////////////////////
	// Graphics
	cMaterialManager* pMatMgr = Interface<cEngine>::Get()->GetResources()->GetMaterialManager();
	pMatMgr->SetTextureFilter((eTextureFilter)mlTextureFilter);
	pMatMgr->SetTextureAnisotropy(mfTextureAnisotropy);
	SetGamma(mfGamma);
	// The Standard renderer reads the indirect lighting preset next frame.
	iRenderer::SetIndirectLightingQuality(mlIndirectLighting);
	SetRenderScale(mfRenderScale);
	if(Interface<cLuxBase>::Get()->mpMapHandler) Interface<cLuxBase>::Get()->mpMapHandler->UpdateViewportRenderProperties();
	// The menu background scene has its own viewport.
	if(Interface<cLuxBase>::Get()->mpMainMenu) Interface<cLuxBase>::Get()->mpMainMenu->RefreshSuperSamplingSettings();

	/////////////////////
	// Sound
	Interface<cEngine>::Get()->GetSound()->GetLowLevel()->SetVolume(pConfig->GetFloat("Sound", "Volume", 1.0f));

	// Texture size is picked when textures load.
	return lOldTextureQuality != mlTextureQuality;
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
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Screen","Width", mvScreenSize.x);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Screen","Height", mvScreenSize.y);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Screen","FullScreen", mbFullscreen);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Screen","Vsync", mbVSync);

	Interface<cLuxBase>::Get()->mpMainConfig->SetString("Graphics", "RendererBackend", RendererBackendToString(mRendererBackend));

	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("MapLoad","FastPhysicsLoad", mbFastPhysicsLoad);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("MapLoad","FastStaticLoad", mbFastStaticLoad);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("MapLoad","FastEntityLoad", mbFastEntityLoad);

	/////////////////////
	// Graphics variables
	cMaterialManager* pMatMgr = Interface<cEngine>::Get()->GetResources()->GetMaterialManager();
	cRenderSettings* pRenderSettings = Interface<cLuxBase>::Get()->mpMapHandler->GetViewport()->GetRenderSettings();

	Interface<cLuxBase>::Get()->mpMainConfig->SetFloat("Graphics","Gamma", mfGamma);

	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Graphics", "OcclusionTestLights", mbOcclusionTestLights);

	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Graphics","TextureQuality", mlTextureQuality);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Graphics","TextureFilter", mlTextureFilter);
	Interface<cLuxBase>::Get()->mpMainConfig->SetFloat("Graphics","TextureAnisotropy", mfTextureAnisotropy);

	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Graphics","SSAOActive",mbSSAOActive);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Graphics","SSAOQuality",mlSSAOQuality);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Graphics","SSAOStrength",mlSSAOStrength);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Graphics","SSAOResolution",mlSSAOResolution);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Graphics","SSAOSamples",mlSSAOSamples);
	
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Graphics", "WorldReflection", mbWorldReflection);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Graphics", "Refraction", mbRefraction);
	Interface<cLuxBase>::Get()->mpMainConfig->SetString("Graphics", "SuperSamplingProvider", SuperSamplingProviderToString(mSuperSampling.provider));
	Interface<cLuxBase>::Get()->mpMainConfig->SetString("Graphics", "SuperSamplingQuality", SuperSamplingQualityToString(mSuperSampling.quality));
	Interface<cLuxBase>::Get()->mpMainConfig->SetFloat("Graphics", "RenderScale", mfRenderScale);
	
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Graphics","IndirectLighting", mlIndirectLighting);

	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Graphics","ParallaxQuality", mlParallaxQuality);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Graphics", "ParallaxEnabled", mbParallaxEnabled);

	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Graphics", "EdgeSmooth", mbEdgeSmooth);

	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Graphics", "ForceShaderModel3And4Off", mbForceShaderModel3And4Off);

	/////////////////////
	// Sound variables
	cSound *pSound = Interface<cEngine>::Get()->GetSound();
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Sound", "Device", mlSoundDevID);
	Interface<cLuxBase>::Get()->mpMainConfig->SetFloat("Sound","Volume", pSound->GetLowLevel()->GetVolume());
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Sound", "MaxChannels", mlMaxSoundChannels);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Sound", "StreamBuffers", mlSoundStreamBuffers);
	Interface<cLuxBase>::Get()->mpMainConfig->SetInt("Sound", "StreamBufferSize", mlSoundStreamBufferSize);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Sound", "HRTFActive", mbHRTFActive);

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

float cLuxConfigHandler::GetRenderScale() const
{
	return mfRenderScale;
}

void cLuxConfigHandler::SetRenderScale(float afScale)
{
	mfRenderScale = NormalizeRenderScale(afScale);
	cGraphics* pGraphics = hpl::Interface<cGraphics>::Get();
	if(pGraphics) pGraphics->devRenderScale = mfRenderScale;
}

//-----------------------------------------------------------------------

void cLuxConfigHandler::SetGamma(float afX)
{
	mfGamma = afX;

	// The menu's calibration image is UI, which the tonemap does not touch.
	if(Interface<cEngine>::Get()) Interface<cEngine>::Get()->GetGui()->SetDisplayGamma(mfGamma);

	// Live-apply to the active map's tonemap effect (if a map is loaded) and to
	// the main-menu background scene's tonemap.
	if(Interface<cLuxBase>::Get()->mpMapHandler) Interface<cLuxBase>::Get()->mpMapHandler->RefreshToneMapGamma();
	if(Interface<cLuxBase>::Get()->mpMainMenu)   Interface<cLuxBase>::Get()->mpMainMenu->RefreshToneMapGamma();
}

//-----------------------------------------------------------------------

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
