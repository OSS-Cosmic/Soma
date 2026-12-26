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

#include "LuxMapHandler.h"
#include "engine/Interface.h"
#include "engine/Settings.h"
#include "system/Trace.h"

#include "Constants.h"   // kDefaultToneMapKey / kDefaultToneMapWhiteCut


#include "physics/CharacterBody.h"
#include "scene/Camera.h"
#include <cmath>
#include <tinyxml2.h>
#include "resources/XmlHelper.h"

#include "LuxArea.h"
#include "LuxMap.h"
#include "LuxAIComponents.h"
#include "LuxPlayer.h"
#include "LuxEffectRenderer.h"
#include "LuxEffectHandler.h"
#include "LuxDebugHandler.h"
#include "LuxGuiHandler.h"
#include "LuxHelpFuncs.h"
#include "LuxSavedGame.h"
#include "LuxSaveHandler.h"
#include "LuxScriptState.h"
#include "LuxConfigHandler.h"
#include "LuxLoadScreenHandler.h"
#include "LuxMainMenu.h"
#include "LuxPostEffects.h"

#include "LuxAchievementHandler.h"

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxMapHandler::cLuxMapHandler() : iLuxUpdateable("LuxMapHandler")
{
	//////////////////////////
	//Create and setup view port
	mpViewport = Interface<cEngine>::Get()->GetScene()->CreateViewport();
	Interface<cEngine>::Get()->GetScene()->SetCurrentListener(mpViewport);

	//////////////////////////
	//Set up post effects
	cGraphics *pGraphics = Interface<cEngine>::Get()->GetGraphics();
	cPostEffectComposite *pPostEffectComp = pGraphics->CreatePostEffectComposite();
	mpViewport->SetPostEffectComposite(pPostEffectComp);

	//Tonemap — sRGB encode (+exposure). Runs after every HDR-domain effect
	//(the multimap orders highest-priority first, so 0 places it below them).
	//Maps linear HDR -> normalized [0,1] sRGB-encoded display, matching the GUI
	//which writes display-encoded values to the same UNORM swapchain. It carries
	//the mandatory output encode, so it must always run — no config toggle.
	//The legacy color lookup, image trail and menu backdrop run after it
	//(negative priorities), in display space.
	cPostEffectParams_ToneMap tonemapParams;
	mpPostEffect_ToneMap = pGraphics->CreatePostEffect(&tonemapParams);
	pPostEffectComp->AddPostEffect(mpPostEffect_ToneMap, 0);
	mpViewport->SetToneMappingEffect(mpPostEffect_ToneMap); // HPL3 cViewport::GetToneMappingEffect

	//Image trail — runs AFTER tonemap (negative priority), on display-encoded
	//[0,1] values like the legacy LDR game. Its accumulator is a persistent
	//fp16 mix of the previous frames: feeding it unbounded linear HDR let
	//bright hotspots accumulate past fp16 range (black NaN squares trailing
	//across the screen); the tonemapped range is bounded so it can't overflow.
	cPostEffectParams_ImageTrail imageTrailParams;
	mpPostEffect_ImageTrail = pGraphics->CreatePostEffect(&imageTrailParams);
	pPostEffectComp->AddPostEffect(mpPostEffect_ImageTrail, -10);
	mpPostEffect_ImageTrail->SetActive(false);

	//Radial
	cPostEffectParams_RadialBlur radialBlurParams;
	radialBlurParams.mfSize = 0.0f;
	mpPostEffect_RadialBlur = pGraphics->CreatePostEffect(&radialBlurParams);
	pPostEffectComp->AddPostEffect(mpPostEffect_RadialBlur, 9);
	mpPostEffect_RadialBlur->SetActive(false);

	//Sepia — the legacy 256x1 LUT maps display colors, not scene radiance.
	//Applying it before exposure/tonemap collapses dark HDR values onto the
	//first few brown LUT entries and then exposes that raised black level.
	cPostEffectParams_ColorConvTex sepiaParams;
	sepiaParams.msTextureFile = "colorconv_sepia.tga";
	sepiaParams.mfFadeAlpha = 0.0f;
	mpPostEffect_Sepia = pGraphics->CreatePostEffect(&sepiaParams);
	pPostEffectComp->AddPostEffect(mpPostEffect_Sepia, -1);
	mpPostEffect_Sepia->SetActive(false);

	//Menu backdrop — live blur/desaturate behind the inventory/journal/escape
	//menu. Negative priority so it runs AFTER tonemap, in display-encoded [0,1]
	//space (matching what the old snapshot captured: the final composited image).
	//Run after the image trail too, so opening a menu cannot feed its blur
	//back into the gameplay history.
	//Game-owned (not a registered cGraphics type), so we hplDelete it ourselves.
	mpPostEffect_MenuBackdrop = hplNew(cLuxPostEffect_MenuBackdrop, (pGraphics, Interface<cEngine>::Get()->GetResources()));
	pPostEffectComp->AddPostEffect(mpPostEffect_MenuBackdrop, -20);
	mpPostEffect_MenuBackdrop->SetActive(false);

	//////////////////////////
	//Saving
	mpSavedGame = hplNew( cLuxSavedGameMapCollection, () );

	
	//////////////////////////
	//Callbacks

	//////////////////////////
	//Threading
	mpSavedGameMutex = cPlatform::CreateMutEx();

	//////////////////////////
	//AI hearing
	mpSoundReactions = std::make_unique<cLuxSoundReactions>();
	mpSoundReactions->Load(Interface<cLuxBase>::Get()->mpGameCfg->GetString("Sound", "AIReactionSoundsFile", "sounds/ai_reaction_sounds.dat"));

	//////////////////////////
	//Variables
	mbPausedSoundsAndMusic = false;
	mpDataCache =NULL;

	Reset();
}

//-----------------------------------------------------------------------

cLuxMapHandler::~cLuxMapHandler()
{
	hplDelete(mpSavedGame);
	hplDelete(mpSavedGameMutex);
	hplDelete(mpPostEffect_MenuBackdrop);
	if(gpGuiHandler) gpGuiHandler->DestroyAllPropGuis(true); // before their maps
	STLDeleteAll(mlstMaps);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMapHandler::OnStart()
{
	//////////////////////
	//Set up viewport 	
	mpViewport->SetCamera(Interface<cLuxBase>::Get()->mpPlayer->GetCamera());

	mpViewport->AddGuiSet(Interface<cLuxBase>::Get()->mpGameDebugSet);
	mpViewport->AddGuiSet(Interface<cLuxBase>::Get()->mpGameHudSet);

	// RI path: enqueue all game debug overlays into the global DebugDraw
	// batcher right before the renderer Draw — the renderer never
	// runs iRendererCallback messages.
	mPreWorldDrawHandler = EventHandler<const WorldDrawCtx&>([this](const WorldDrawCtx&){ OnPreWorldDraw(); });
	mPreWorldDrawHandler.Connect(mpViewport->OnPreWorldDraw());

	// cLuxEffectRenderer composites the hover outline / pickup flash / enemy
	// glow over the final lit image via its own OnPostWorldDraw handler.
	Interface<cLuxBase>::Get()->mpEffectRenderer->AttachViewport(mpViewport);

	mpViewport->GetRenderSettings()->mbAllowUpscaling = true;
}

//-----------------------------------------------------------------------

void cLuxMapHandler::OnPreWorldDraw()
{
	DebugDraw* pDebugDraw = Interface<cEngine>::Get()->GetGraphics()->GetDebugDraw();
	if(pDebugDraw==NULL) return;

	Interface<cLuxBase>::Get()->mpDebugHandler->RenderSolid(pDebugDraw);
	RenderSolid(pDebugDraw);
	// NOTE: cLuxEffectRenderer (flash/glow/outline) is a real translucent
	// effects pass, not debug shapes — ported separately.
}

//-----------------------------------------------------------------------

void cLuxMapHandler::PostUpdate(float afTimeStep)
{
	if(mpCurrentMap && mMapChangeData.mbActive==false && Interface<cLuxBase>::Get()->GetGamePaused()==false)
		mpCurrentMap->PostUpdate(afTimeStep);
}

//-----------------------------------------------------------------------

void cLuxMapHandler::Update(float afTimeStep)
{
	//TODO: Bad placement! Moooove!
	Interface<cLuxBase>::Get()->mpEffectRenderer->ClearRenderLists();

	// New game requested by script: resets everything (including this map) and
	// loads the start map, so nothing else runs this frame.
	if(Interface<cLuxBase>::Get()->IsStartNewGamePending())
	{
		Interface<cLuxBase>::Get()->ProcessPendingStartNewGame();
		return;
	}

	CheckMapChange(afTimeStep);

	if(mpCurrentMap && mMapChangeData.mbActive==false && Interface<cLuxBase>::Get()->GetGamePaused()==false)
		mpCurrentMap->Update(afTimeStep);

	// SOMA per-map tone mapping: exposure / white cut (faded through exposure
	// areas), key and colour grading. Maps without PostEffects keep the
	// defaults. During a map change the last values are kept.
	if(mpPostEffect_ToneMap)
	{
		cPostEffect_ToneMap *pToneMap = static_cast<cPostEffect_ToneMap*>(mpPostEffect_ToneMap);
		if(mpCurrentMap && mMapChangeData.mbActive==false)
		{
			cToneMappingState& toneMapping = mpCurrentMap->GetWorld()->GetToneMapping();
			toneMapping.Update(Interface<cLuxBase>::Get()->mpPlayer->GetCamera()->GetPosition(), afTimeStep);
			const cToneMapFrame frame = toneMapping.GetFrame();
			pToneMap->SetToneMapping(frame.mfExposure, frame.mfKey, frame.mfWhiteCut);
			pToneMap->SetColorGrading(frame.msGrading, frame.msTargetGrading, frame.mfGradingBlend);
		}
		else if(mpCurrentMap==NULL)
		{
			pToneMap->SetToneMapping(0.0f, kDefaultToneMapKey, kDefaultToneMapWhiteCut);
			pToneMap->SetColorGrading("");
		}
	}
}

//-----------------------------------------------------------------------

void cLuxMapHandler::Reset()
{
	// Stop all sounds (deleting maps will stop world entries, but will let GUI ones live)
	cSound *pSound = Interface<cEngine>::Get()->GetSound();
	pSound->GetSoundHandler()->StopAll(eSoundEntryType_All);

	if(gpGuiHandler) gpGuiHandler->DestroyAllPropGuis(); // before their maps
	STLDeleteAll(mlstMaps);
	mpCurrentMap = NULL;

	ResumeSoundsAndMusic(); //Make sure that all sounds and music are resumed!
	Interface<cLuxBase>::Get()->SetGamePaused(false);

	msMapFolder = "";

	mbUpdateActive = true;

	mMapChangeData.mbActive = false;
	msPreloadMap = "";

	mpSavedGame->Reset();

	Interface<cLuxBase>::Get()->mpHelpFuncs->CleanupData();

	DestroyDataCache();
}

//-----------------------------------------------------------------------

void cLuxMapHandler::OnQuit()
{
    //Save
    if(mpCurrentMap) Interface<cLuxBase>::Get()->mpSaveHandler->AutoSave();

    //Start up the SOMA main menu map again (resets the game)
    Interface<cLuxBase>::Get()->RequestReturnToMainMenu();
}


//-----------------------------------------------------------------------

void cLuxMapHandler::OnAction(int alAction, bool abPressed)
{
	if(mpCurrentMap) mpCurrentMap->RunScriptAction(alAction, abPressed);
}

//-----------------------------------------------------------------------

void cLuxMapHandler::LoadUserConfig()
{
	mbShowCommentary = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Game","ShowCommentary", false);
}

void cLuxMapHandler::SaveUserConfig()
{
	Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Game","ShowCommentary", mbShowCommentary);
}

//-----------------------------------------------------------------------

void cLuxMapHandler::CreateDataCache()
{
	if(mpDataCache) DestroyDataCache();
	
	mpDataCache = hplNew(cLuxModelCache, () );
	mpDataCache->Create();
}

void cLuxMapHandler::DestroyDataCache()
{
	if(mpDataCache==NULL) return;
	hplDelete(mpDataCache);
	mpDataCache = NULL;
}

//-----------------------------------------------------------------------

void cLuxMapHandler::SetUpdateActive(bool abX)
{
	mbUpdateActive = abX;
	
	UpdateWorldActive();
}

void cLuxMapHandler::UpdateWorldActive()
{
	if(mpCurrentMap==NULL) return;
	mpCurrentMap->GetWorld()->SetActive(mbInGameContainer && mbUpdateActive && Interface<cLuxBase>::Get()->GetGamePaused()==false);
}

//-----------------------------------------------------------------------

void cLuxMapHandler::RenderSolid(DebugDraw* apDebugDraw)
{
	//mpViewport->GetRenderSettings()->mbLog = false;
	if(mpCurrentMap) mpCurrentMap->OnRenderSolid(apDebugDraw);
}

//-----------------------------------------------------------------------

void cLuxMapHandler::OnEnterContainer(const tString& asOldContainer)
{
	mpViewport->SetActive(true);
	mpViewport->SetVisible(true);

	// Back in gameplay: restore the HUD and resume world simulation. The live
	// menu backdrop is disabled by the closing menu state itself.
	if(Interface<cLuxBase>::Get()->mpGameHudSet)   Interface<cLuxBase>::Get()->mpGameHudSet->SetActive(true);
	if(Interface<cLuxBase>::Get()->mpGameDebugSet) Interface<cLuxBase>::Get()->mpGameDebugSet->SetActive(true);

	mbInGameContainer = true;
	UpdateWorldActive();

	ResumeSoundsAndMusic();
}

void cLuxMapHandler::OnLeaveContainer(const tString& asNewContainer)
{
	mpViewport->SetActive(false); // input/listener semantics; no-op for rendering

	// Pause the world simulation whenever we leave gameplay (as the original did).
	mbInGameContainer = false;
	UpdateWorldActive();

	// Keep the gameplay viewport VISIBLE (re-rendering the paused world) only
	// behind the in-game overlay menus — inventory / journal / escape menu — which
	// now show a live blurred/desaturated backdrop via the menu-backdrop post-effect
	// instead of a frozen snapshot. Suppress the gameplay HUD there so it doesn't
	// draw over the menu. For any other destination (load screen, credits, demo end)
	// or when no map is loaded (the initial "Default" the engine sets before the
	// pre-menu), hide the viewport exactly as before so the destination's own
	// viewport is the sole swapchain-compositing one.
	const bool bOverlayMenu = mpCurrentMap!=NULL &&
		(asNewContainer=="Inventory" || asNewContainer=="Journal" || asNewContainer=="MainMenu");

	if(bOverlayMenu)
	{
		if(Interface<cLuxBase>::Get()->mpGameHudSet)   Interface<cLuxBase>::Get()->mpGameHudSet->SetActive(false);
		if(Interface<cLuxBase>::Get()->mpGameDebugSet) Interface<cLuxBase>::Get()->mpGameDebugSet->SetActive(false);
	}
	else
	{
		mpViewport->SetVisible(false);
	}
}

//-----------------------------------------------------------------------

void cLuxMapHandler::EnableBackdrop(eLuxMenuBackdrop aType)
{
	if(mpPostEffect_MenuBackdrop==NULL) return;

	mpPostEffect_MenuBackdrop->SetMode(aType==eLuxMenuBackdrop_Blur
		? cLuxPostEffect_MenuBackdrop::Mode::Blur
		: cLuxPostEffect_MenuBackdrop::Mode::DesaturateDarken);
	mpPostEffect_MenuBackdrop->SetStrength(0.0f);
	mpPostEffect_MenuBackdrop->SetActive(true);
}

void cLuxMapHandler::DisableBackdrop()
{
	if(mpPostEffect_MenuBackdrop==NULL) return;
	mpPostEffect_MenuBackdrop->SetActive(false);
}

void cLuxMapHandler::SetBackdropStrength(float afX)
{
	if(mpPostEffect_MenuBackdrop==NULL) return;
	mpPostEffect_MenuBackdrop->SetStrength(afX);
}


//-----------------------------------------------------------------------

void cLuxMapHandler::ChangeMap(const tString& asMapName, const tString& asStartPos, const tString& asStartSound, const tString& asEndSound, const tString& asTransferArea)
{
	mMapChangeData.mbActive = true;
	mMapChangeData.msTransferArea = asTransferArea;
	mMapChangeData.msMapFile = cString::SetFileExt(asMapName, "hpm");
	mMapChangeData.msStartPos = asStartPos;
    mMapChangeData.msSound = asEndSound;

    Interface<cLuxBase>::Get()->mpHelpFuncs->PlayGuiSoundData(asStartSound, eSoundEntryType_Gui);

	Interface<cLuxBase>::Get()->mpEffectHandler->GetFade()->FadeOut(1.5f);

	Interface<cLuxBase>::Get()->mpPlayer->SetActive(false);
}

//-----------------------------------------------------------------------

cLuxMap* cLuxMapHandler::LoadMap(const tString& asFileName, bool abLoadEntities)
{
	cLuxMap *pMap = hplNew( cLuxMap, ( FileToMapName(asFileName)) );
	
	// Save files hold the name with the folder.
	const bool bHasFolder = msMapFolder != "" && asFileName.compare(0, msMapFolder.size(), msMapFolder) == 0;
	pMap->LoadFromFile(bHasFolder ? asFileName : msMapFolder+asFileName, abLoadEntities);

	mlstMaps.push_back(pMap);

	return pMap;
}
//-----------------------------------------------------------------------

void cLuxMapHandler::DestroyMap(cLuxMap* apMap, bool abLoadingSaveGame)
{
	////////////////////////////////
	//If the map do me destroyed is current, make sure it is not current
	if(mpCurrentMap == apMap) SetCurrentMap(NULL, abLoadingSaveGame, false,"");

    STLFindAndDelete(mlstMaps,apMap);
}

//-----------------------------------------------------------------------

void cLuxMapHandler::SetCurrentMap(cLuxMap* apMap, bool abRunScript, bool abFirstTime, const tString& asPlayerPos)
{
	if(mpCurrentMap == apMap) return;

	msPreloadMap = ""; // the scripts of the new map may set it again

	//////////////////////////////////
	//Unload stuff from previous map
    if(mpCurrentMap)
	{
		mpCurrentMap->OnLeave(abRunScript);
		
		//Leave callback for modules
		Interface<cLuxBase>::Get()->RunModuleMessage(eLuxUpdateableMessage_DestroyWorldEntities, mpCurrentMap);
		Interface<cLuxBase>::Get()->RunModuleMessage(eLuxUpdateableMessage_OnMapLeave, mpCurrentMap);
	}

	mpCurrentMap = apMap;

	//////////////////////////////////
	//Setup stuff for previous map
	if(mpCurrentMap)
	{
		//Enter callback for modules
		Interface<cLuxBase>::Get()->RunModuleMessage(eLuxUpdateableMessage_CreateWorldEntities, mpCurrentMap);
		Interface<cLuxBase>::Get()->RunModuleMessage(eLuxUpdateableMessage_OnMapEnter, mpCurrentMap);

		//Set the player position
		if(mbMapChangeIsTransfer)	PlaceTransferredPlayer();
		else						mpCurrentMap->PlacePlayerAtStartPos(asPlayerPos);

		//Create an automatic checkpoint
		mpCurrentMap->SetCheckPoint("_auto", asPlayerPos, "");
		
		//Set this as world in viewport
		mpViewport->SetWorld(mpCurrentMap->GetWorld());
		UpdateWorldActive();

		//Setup needs the map to be current and the old map's effects cleared
		mpCurrentMap->RunSetup();

		//Map enter callback
		mpCurrentMap->OnEnter(abRunScript, abFirstTime);
	}
	else
	{
		//If no map, set NULL as world
		mpViewport->SetWorld(NULL);
	}
}

//-----------------------------------------------------------------------

void cLuxMapHandler::PauseSoundsAndMusic()
{
	if(mbPausedSoundsAndMusic) return;

	cSound *pSound = Interface<cEngine>::Get()->GetSound();
	pSound->GetSoundHandler()->PauseAll(eSoundEntryType_All, eSoundPauseReason_Focus);
	pSound->GetMusicHandler()->Pause(eSoundPauseReason_Focus);
	mbPausedSoundsAndMusic = true;
}

void cLuxMapHandler::ResumeSoundsAndMusic()
{
	if(mbPausedSoundsAndMusic)
	{
		cSound *pSound = Interface<cEngine>::Get()->GetSound();
		pSound->GetSoundHandler()->ResumeAll(eSoundEntryType_All, eSoundPauseReason_Focus);
		pSound->GetMusicHandler()->Resume(eSoundPauseReason_Focus);
		mbPausedSoundsAndMusic = false;
	}
}

//-----------------------------------------------------------------------

void cLuxMapHandler::ClearSaveMapCollection()
{
	mpSavedGameMutex->Lock();
		mpSavedGame->Reset();
	mpSavedGameMutex->Unlock();
}

//-----------------------------------------------------------------------

void cLuxMapHandler::SetSavedMapCollection(cLuxSavedGameMapCollection *apMaps)
{
	mpSavedGameMutex->Lock();
	{
		hplDelete(mpSavedGame);

		mpSavedGame = apMaps;
	}
	mpSavedGameMutex->Unlock();
}

//-----------------------------------------------------------------------

void cLuxMapHandler::AppLostInputFocus()
{
	PauseSoundsAndMusic();
}

//-----------------------------------------------------------------------

void cLuxMapHandler::AppGotInputFocus()
{
	ResumeSoundsAndMusic();
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMapHandler::LoadMainConfig()
{
	mpPostEffect_ImageTrail->SetDisabled(Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics", "PostEffectImageTrail", true)==false);
	mpPostEffect_Sepia->SetDisabled(Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics", "PostEffectSepia", true)==false);
	mpPostEffect_RadialBlur->SetDisabled(Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics", "PostEffectRadialBlur", true)==false);
	// SOMA bloom is part of the tone map (posteffect_tonemapping UseBloom).
	if(mpPostEffect_ToneMap)
		static_cast<cPostEffect_ToneMap*>(mpPostEffect_ToneMap)->SetBloomActive(
			Interface<cLuxBase>::Get()->mpMainConfig->GetBool("Graphics", "PostEffectBloom", true));
}

void cLuxMapHandler::SaveMainConfig()
{
	/* Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Graphics", "PostEffectImageTrail", mpPostEffect_ImageTrail->IsDisabled()==false);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Graphics", "PostEffectSepia", mpPostEffect_Sepia->IsDisabled()==false);
	Interface<cLuxBase>::Get()->mpMainConfig->SetBool("Graphics", "PostEffectRadialBlur", mpPostEffect_RadialBlur->IsDisabled()==false); */
}

//-----------------------------------------------------------------------

tString cLuxMapHandler::FileToMapName(const tString& asFile)
{
	return cString::ToLowerCase(cString::GetFileName(cString::SetFileExt(asFile, "")));
}

//-----------------------------------------------------------------------

void cLuxMapHandler::SetShowCommentary(bool abX)
{
	mbShowCommentary = abX;

	if(mbShowCommentary==false)
	{
		Interface<cLuxBase>::Get()->mpEffectHandler->GetPlayCommentary()->Stop();
	}
}

//-----------------------------------------------------------------------

// Retail cLuxMapHandler::MapTransferData, 0x100166a60 (OS X).
bool cLuxMapHandler::TransferData(cLuxMap *apFrom, cLuxMap *apTo)
{
	const tString& sArea = mMapChangeData.msTransferArea;
	if(sArea == "" || apFrom == NULL || apTo == NULL) return false;

	iLuxArea *pFromArea = static_cast<iLuxArea*>(apFrom->GetEntityByName(sArea, eLuxEntityType_Area));
	iLuxArea *pToArea = static_cast<iLuxArea*>(apTo->GetEntityByName(sArea, eLuxEntityType_Area));
	cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
	iCharacterBody *pBody = pPlayer->GetCharacterBody();
	if(pFromArea == NULL || pToArea == NULL || pBody == NULL)
	{
		HPL_Error("Game", false, "Transfer area '%s' does not exist in both '%s' and '%s'!", sArea.c_str(), apFrom->GetName().c_str(), apTo->GetName().c_str());
		return false;
	}

	const cMatrixf mtxOldToNew = cMath::MatrixMul(pToArea->GetOnLoadTransform(), cMath::MatrixInverse(pFromArea->GetOnLoadTransform()));
	const cVector3f vAxis = cMath::MatrixMul3x3(mtxOldToNew, cVector3f(0,0,1));
	const float fYawAdd = std::atan2(vAxis.x, vAxis.z);

	cCamera *pCamera = pPlayer->GetCamera();
	mPlayerTransfer.mvPosition = cMath::MatrixMul(mtxOldToNew, pBody->GetPosition());
	mPlayerTransfer.mvVelocity = cMath::MatrixMul3x3(mtxOldToNew, pBody->GetForceVelocity());
	mPlayerTransfer.mfBodyYaw = pBody->GetYaw() + fYawAdd;
	mPlayerTransfer.mfBodyPitch = pBody->GetPitch();
	mPlayerTransfer.mfCameraYaw = pCamera->GetYaw() + fYawAdd;
	mPlayerTransfer.mfCameraPitch = pCamera->GetPitch();
	mPlayerTransfer.mfForwardSpeed = pBody->GetMoveSpeed(eCharDir_Forward);
	mPlayerTransfer.mfRightSpeed = pBody->GetMoveSpeed(eCharDir_Right);
	mPlayerTransfer.mlSize = pBody->GetActiveSize();

	cLuxScriptState::TransferProps(apFrom, pFromArea, apTo, pToArea, mtxOldToNew);
	return true;
}

void cLuxMapHandler::PlaceTransferredPlayer()
{
	cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
	iCharacterBody *pBody = pPlayer->GetCharacterBody();
	if(pBody == NULL) return;

	pBody->SetActiveSize(mPlayerTransfer.mlSize);
	pBody->SetPosition(mPlayerTransfer.mvPosition);
	pBody->SetYaw(mPlayerTransfer.mfBodyYaw);
	pBody->SetPitch(mPlayerTransfer.mfBodyPitch);
	pBody->SetForceVelocity(mPlayerTransfer.mvVelocity);
	pBody->SetMoveSpeed(eCharDir_Forward, mPlayerTransfer.mfForwardSpeed);
	pBody->SetMoveSpeed(eCharDir_Right, mPlayerTransfer.mfRightSpeed);
	pBody->Update(0);
	pPlayer->GetCamera()->SetYaw(mPlayerTransfer.mfCameraYaw);
	pPlayer->GetCamera()->SetPitch(mPlayerTransfer.mfCameraPitch);
}

//-----------------------------------------------------------------------

void cLuxMapHandler::CheckMapChange(float afTimeStep)
{
	if(mMapChangeData.mbActive==false) return;
	if(Interface<cLuxBase>::Get()->mpEffectHandler->GetFade()->IsFading()) return;

	///////////////////////////////////////
	// Setup variables
    float fTimeTaken =0;

	///////////////////////////////////////
	// Fade out and disable player
	mMapChangeData.mbActive = false;
	Interface<cLuxBase>::Get()->mpEffectHandler->GetFade()->FadeIn(2.0f);
	Interface<cLuxBase>::Get()->mpPlayer->SetActive(true);

	///////////////////////////////////////
	// Write pending savegame queries
	cLuxSaveHandlerThreadClass* pThreadClass = Interface<cLuxBase>::Get()->mpSaveHandler->GetThreadClass();
	if(pThreadClass->IsRunning())
		pThreadClass->ProcessPendingSaves();

	//////////////////////////////////
	//Clean up
	// Must do this before OnEnter!
	Interface<cLuxBase>::Get()->mpHelpFuncs->CleanupData();

	///////////////////////
	// Load map
	tString sNewMapName = FileToMapName(mMapChangeData.msMapFile);
	if(mpCurrentMap->GetName() != sNewMapName)
	{
		mpSavedGameMutex->Lock();

		//////////////////////
		// Run onleave before saving!
		mpCurrentMap->RunScript("OnLeave()");//since script is not run in SetCurrenMap

		///////////////////////////////////////
		// Draw loading screen
		unsigned long lLoadStartTime = cPlatform::GetApplicationTime();
		Interface<cLuxBase>::Get()->mpLoadScreenHandler->DrawGameScreen();

		//////////////////////
		// Save old map
		mpSavedGame->SaveMap(mpCurrentMap);

		//////////////////////
		// Fadeout sounds and disable stop (meaning they will fade even when sound entities are destroyed)
		Interface<cEngine>::Get()->GetSound()->GetSoundHandler()->FadeOutAll(eSoundEntryType_World, 0.5f, true);
		
		//////////////////////
		// Load new map
		cLuxMap *pLastMap = mpCurrentMap;
		cLuxMap *pMap = LoadMap(mMapChangeData.msMapFile,true);
		if(pMap == NULL)
		{
			HPL_Error("Game", false, "Could not load map '%s'!", mMapChangeData.msMapFile.c_str());
			return;
		}
		
		if(pLastMap)
		{
			if (pLastMap->GetName() == "08_cellar_maze" && pMap->GetName() == "09_back_hall")
			{
				Interface<cLuxBase>::Get()->mpAchievementHandler->UnlockAchievement(eLuxAchievement_EscapeArtist);
			}

			if (pLastMap->GetName() == "14_elevator" && pMap->GetName() == "15_prison_south")
			{
				Interface<cLuxBase>::Get()->mpAchievementHandler->UnlockAchievement(eLuxAchievement_Descendant);
			}


		}

		//////////////////////
		// Set new and destroy old
		bool bFirstTime = mpSavedGame->MapExists(sNewMapName)==false;	
		mbMapChangeIsTransfer = TransferData(pLastMap, pMap);
		
		SetCurrentMap(pMap, false, bFirstTime, mMapChangeData.msStartPos);
		DestroyMap(pLastMap, false);

		//////////////////////
		// Load new map data
		mpSavedGame->LoadMap(mpCurrentMap);

		//////////////////////
		// Run enter script! (otherwise a save in oneter will not be correct!)
		if(bFirstTime) mpCurrentMap->RunScript("OnStart()");
		mpCurrentMap->RunScript("OnEnter()");

		// Retail places the player only now. Doing it before as well lets the enter scripts see the right position.
		if(mbMapChangeIsTransfer) PlaceTransferredPlayer();
		mbMapChangeIsTransfer = false;

		mpSavedGameMutex->Unlock();

		//////////////////////////////////
		//Check if any more load time needed
		fTimeTaken = (float)(cPlatform::GetApplicationTime() - lLoadStartTime)/1000.0f;
		
		ProgLog(eLuxProgressLogLevel_High, "Entering map "+ mpCurrentMap->GetName());
	}
	///////////////////////
	// Map already loaded.
	else
	{
		mpCurrentMap->PlacePlayerAtStartPos(mMapChangeData.msStartPos);
	}

	//////////////////////////////////
	// Check if text should be left on a bit longer
	if(fTimeTaken>0)
	{
		Interface<cLuxBase>::Get()->mpLoadScreenHandler->GameScreenLoadDone(mMapChangeData.msSound, fTimeTaken);
	}
	else
	{
		//Play finished sound
		Interface<cLuxBase>::Get()->mpHelpFuncs->PlayGuiSoundData(mMapChangeData.msSound, eSoundEntryType_Gui);

	}
}

//-----------------------------------------------------------------------
