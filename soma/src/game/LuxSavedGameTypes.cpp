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

#include "LuxSavedGameTypes.h"

#include "LuxMap.h"
#include "LuxPlayer.h"
#include "LuxMapHandler.h"
#include "LuxMusicHandler.h"
#include "LuxEffectHandler.h"
#include "LuxGlobalDataHandler.h"
#include "LuxLoadScreenHandler.h"


//////////////////////////////////////////////////////////////////////////
// LOAD SCREEN HANDLER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler_SaveData::FromLoadScreenHandler(cLuxLoadScreenHandler *apData)
{
	msLoadTextCat = apData->GetLoadTextCat();
	msLoadTextEntry = apData->GetLoadTextEntry();
	msLoadTextImage = apData->GetLoadTextImage ();
	mlTextRandomNum = apData->GetLoadTextEntryRandomNum();
	mlPrevTextNumBitFlags = apData->mlPrevTextNumBitFlags;
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler_SaveData::ToLoadScreenHandler(cLuxMap *apMap, cLuxLoadScreenHandler *apData)
{
	apData->SetupLoadText(msLoadTextCat, msLoadTextEntry, mlTextRandomNum, msLoadTextImage);
	apData->mlPrevTextNumBitFlags = mlPrevTextNumBitFlags;
}

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxLoadScreenHandler_SaveData)

kSerializeVar(msLoadTextCat, eSerializeType_String)
kSerializeVar(msLoadTextEntry, eSerializeType_String)
kSerializeVar(msLoadTextImage, eSerializeType_String)
kSerializeVar(mlTextRandomNum, eSerializeType_Int32)
kSerializeVar(mlPrevTextNumBitFlags, eSerializeType_Int32)

kEndSerialize()

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// GLOBAL DATA HANDLER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxGlobalDataHandler_SaveData::FromGlobalDataHandler(cLuxGlobalDataHandler *apData)
{
	tLuxScriptVarMapIt it = apData->m_mapVars.begin();
	for(; it != apData->m_mapVars.end(); ++it)
	{
		mlstVars.push_back(it->second);
	}
}

//-----------------------------------------------------------------------

void cLuxGlobalDataHandler_SaveData::ToGlobalDataHandler(cLuxMap *apMap, cLuxGlobalDataHandler *apData)
{
	apData->m_mapVars.clear();
	for(cLuxScriptVar& scriptVar : mlstVars)
	{
		apData->m_mapVars.insert(tLuxScriptVarMap::value_type(scriptVar.msName, scriptVar));
	}
}

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxGlobalDataHandler_SaveData)

kSerializeClassContainer(mlstVars, cLuxScriptVar,  eSerializeType_Class)

kEndSerialize()

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// EFFECT HANDLER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

// The menu (death screen) and attack meter volumes only last as long as what set them: saved,
// they would keep a loaded game silent. cLuxEffectHandler::Reset puts them back to 1.
static bool IsGlobalVolumeSaved(size_t alType)
{
	return alType >= eLuxGlobalVolumeType_UnderwaterEffect && alType <= eLuxGlobalVolumeType_Effect;
}

void cLuxEffectHandler_SoundMul_SaveData::FromEntry(cMultipleSettingsHandler::cGSEntry* apEntry)
{
	if(apEntry)
	{
		mbActive = true;
		mfVal = apEntry->GetVal();
		mfDest = apEntry->GetDest();
		mfSpeed = apEntry->GetSpeed();
		mTypes = apEntry->GetTypes();
		mbDestroyAtDest = apEntry->GetDestroyAtDest();
	}
	else
	{
		mbActive = false;
	}
}

void cLuxEffectHandler_SoundMul_SaveData::ToEntry(int alIdx, cMultipleSettingsHandler *apHandler)
{
	if(mbActive)
	{
		cMultipleSettingsHandler::cGSEntry* pEntry = apHandler->GetEntry(alIdx);
		pEntry->SetVal(mfVal);
		pEntry->SetDest(mfDest);
		pEntry->SetSpeed(mfSpeed);
		pEntry->SetTypes(mTypes);
		pEntry->SetDestroyAtDest(mbDestroyAtDest);
	}
	else
	{
		apHandler->DestroyEntry(alIdx);
	}
}

//-----------------------------------------------------------------------

void cLuxEffectHandler_SaveData::FromEffectHandler(cLuxEffectHandler *apEffects)
{
	//////////////////////
	// Fade In / Out
	cLuxEffect_Fade *pFade = apEffects->GetFade();

	mbFade_Active = pFade->IsActive();
	mfFade_GoalAlpha = pFade->mfGoalAlpha;
	mfFade_Alpha = pFade->mfAlpha;
	mfFade_FadeSpeed = pFade->mfFadeSpeed;

	//////////////////////
	// ImageTrail
	cLuxEffect_ImageTrail *pImageTrail = apEffects->GetImageTrail();

	mbImageTrail_Active = pImageTrail->mbActive;
	mfImageTrail_Amount = pImageTrail->mfAmount;
	mfImageTrail_AmountGoal = pImageTrail->mfAmountGoal;
	mfImageTrail_FadeSpeed = pImageTrail->mfFadeSpeed;

	//////////////////////
	// Sepia COlor
	cLuxEffect_SepiaColor *pSepiaColor = apEffects->GetSepiaColor();

	mbSepiaColor_Active = pSepiaColor->mbActive;
	mfSepiaColor_Amount = pSepiaColor->mfAmount;
	mfSepiaColor_AmountGoal = pSepiaColor->mfAmountGoal;
	mfSepiaColor_FadeSpeed = pSepiaColor->mfFadeSpeed;

	//////////////////////
	// Radial blur
	cLuxEffect_RadialBlur *pRadialBlur = apEffects->GetRadialBlur();

	mbRadialBlur_Active = pRadialBlur->mbActive;
	mfRadialBlur_Size = pRadialBlur->mfSize;
	mfRadialBlur_BlurStartDist = pRadialBlur->mfBlurStartDist;
	mfRadialBlur_SizeGoal = pRadialBlur->mfSizeGoal;
	mfRadialBlur_FadeSpeed = pRadialBlur->mfFadeSpeed;

	//////////////////////
	// Voice data
	mbVoiceActive = apEffects->GetPlayVoice()->mbActive;
	msVoiceOverCallback = apEffects->GetPlayVoice()->msOverCallback;
    mvVoiceData.clear();
	tLuxVoiceDataListIt voiceIt = apEffects->GetPlayVoice()->mlstVoices.begin();
	for(; voiceIt != apEffects->GetPlayVoice()->mlstVoices.end(); ++voiceIt)
	{
		mvVoiceData.push_back(*voiceIt);
	}
	
	//////////////////////
	// Sound volume and speed mul
	cSoundHandler *pSoundHandler = Interface<cEngine>::Get()->GetSound()->GetSoundHandler();
	mvGlobalSoundVolumeMul.resize(eLuxGlobalVolumeType_Effect+1);
	mvGlobalSoundSpeedMul.resize(eLuxGlobalVolumeType_Effect+1);
	for(size_t i=0; i<mvGlobalSoundVolumeMul.size(); ++i)
	{
		if(IsGlobalVolumeSaved(i)==false) continue;

		mvGlobalSoundVolumeMul[i].FromEntry(pSoundHandler->GetGlobalVolumeSettingsHandler()->GetEntry((int)i, false) );
		mvGlobalSoundSpeedMul[i].FromEntry(pSoundHandler->GetGlobalSpeedSettingsHandler()->GetEntry((int)i, false) );
	}
}

void cLuxEffectHandler_SaveData::ToEffectHandler(cLuxMap *apMap, cLuxEffectHandler *apEffects)
{
	//////////////////////
	// Fade In / Out
	cLuxEffect_Fade *pFade = apEffects->GetFade();

	pFade->mbActive = mbFade_Active;
	pFade->mfGoalAlpha = mfFade_GoalAlpha;
	pFade->mfAlpha = mfFade_Alpha;
	pFade->mfFadeSpeed = mfFade_FadeSpeed;

	//////////////////////
	// ImageTrail
	cLuxEffect_ImageTrail *pImageTrail = apEffects->GetImageTrail();

	Interface<cLuxBase>::Get()->mpMapHandler->GetPostEffect_ImageTrail()->SetActive(mbImageTrail_Active);
	pImageTrail->mbActive = mbImageTrail_Active;
	pImageTrail->mfAmount = mfImageTrail_Amount;
	pImageTrail->mfAmountGoal = mfImageTrail_AmountGoal;
	pImageTrail->mfFadeSpeed = mfImageTrail_FadeSpeed;

	//////////////////////
	// Sepia COlor
	cLuxEffect_SepiaColor *pSepiaColor = apEffects->GetSepiaColor();

	Interface<cLuxBase>::Get()->mpMapHandler->GetPostEffect_Sepia()->SetActive(mbSepiaColor_Active);
	pSepiaColor->mbActive = mbSepiaColor_Active;
	pSepiaColor->mfAmount = mfSepiaColor_Amount;
	pSepiaColor->mfAmountGoal = mfSepiaColor_AmountGoal;
	pSepiaColor->mfFadeSpeed = mfSepiaColor_FadeSpeed;

	//////////////////////
	// Radial blur
	cLuxEffect_RadialBlur *pRadialBlur = apEffects->GetRadialBlur();

	Interface<cLuxBase>::Get()->mpMapHandler->GetPostEffect_RadialBlur()->SetActive(mbRadialBlur_Active);
	pRadialBlur->mbActive = mbRadialBlur_Active;
	pRadialBlur->mfSize = mfRadialBlur_Size;
	pRadialBlur->mfBlurStartDist = mfRadialBlur_BlurStartDist;
	pRadialBlur->mfSizeGoal = mfRadialBlur_SizeGoal;
	pRadialBlur->mfFadeSpeed = mfRadialBlur_FadeSpeed;

	//////////////////////
	// Voice data
	apEffects->GetPlayVoice()->mbActive = mbVoiceActive;
	apEffects->GetPlayVoice()->msOverCallback = msVoiceOverCallback;
	apEffects->GetPlayVoice()->mlstVoices.clear();
	for(size_t i=0; i<mvVoiceData.size(); ++i)
	{
		apEffects->GetPlayVoice()->mlstVoices.push_back(mvVoiceData[i]);
	}
	
	//////////////////////
	// Sound volume and speed mul
	cSoundHandler *pSoundHandler = Interface<cEngine>::Get()->GetSound()->GetSoundHandler();

	for(size_t i=0; i<mvGlobalSoundVolumeMul.size(); ++i)
	{
		if(IsGlobalVolumeSaved(i)==false) continue;

		mvGlobalSoundVolumeMul[i].ToEntry((int)i, pSoundHandler->GetGlobalVolumeSettingsHandler() );
	}
	
	for(size_t i=0; i<mvGlobalSoundSpeedMul.size(); ++i)
	{
		if(IsGlobalVolumeSaved(i)==false) continue;

		mvGlobalSoundSpeedMul[i].ToEntry((int)i, pSoundHandler->GetGlobalSpeedSettingsHandler() );
	}
}

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxEffectHandler_SoundMul_SaveData)
kSerializeVar(mbActive, eSerializeType_Bool)
kSerializeVar(mfVal, eSerializeType_Float32)
kSerializeVar(mfDest, eSerializeType_Float32)
kSerializeVar(mfSpeed, eSerializeType_Float32)
kSerializeVar(mTypes, eSerializeType_Int32)
kSerializeVar(mbDestroyAtDest, eSerializeType_Bool)
kEndSerialize()


kBeginSerializeBase(cLuxEffectHandler_SaveData)
kSerializeVar(mbFade_Active, eSerializeType_Bool)
kSerializeVar(mfFade_GoalAlpha, eSerializeType_Float32)
kSerializeVar(mfFade_Alpha, eSerializeType_Float32)
kSerializeVar(mfFade_FadeSpeed, eSerializeType_Float32)

kSerializeVar(mbImageTrail_Active, eSerializeType_Bool)
kSerializeVar(mfImageTrail_Amount, eSerializeType_Float32)
kSerializeVar(mfImageTrail_AmountGoal, eSerializeType_Float32)
kSerializeVar(mfImageTrail_FadeSpeed, eSerializeType_Float32)

kSerializeVar(mbSepiaColor_Active, eSerializeType_Bool)
kSerializeVar(mfSepiaColor_Amount, eSerializeType_Float32)
kSerializeVar(mfSepiaColor_AmountGoal, eSerializeType_Float32)
kSerializeVar(mfSepiaColor_FadeSpeed, eSerializeType_Float32)

kSerializeVar(mbRadialBlur_Active, eSerializeType_Bool)
kSerializeVar(mfRadialBlur_Size, eSerializeType_Float32)
kSerializeVar(mfRadialBlur_BlurStartDist, eSerializeType_Float32)
kSerializeVar(mfRadialBlur_SizeGoal, eSerializeType_Float32)
kSerializeVar(mfRadialBlur_FadeSpeed, eSerializeType_Float32)

kSerializeVar(msVoiceOverCallback, eSerializeType_String)
kSerializeVar(mbVoiceActive, eSerializeType_Bool)
kSerializeClassContainer(mvVoiceData, cLuxVoiceData, eSerializeType_Class)

kSerializeClassContainer(mvGlobalSoundVolumeMul, cLuxEffectHandler_SoundMul_SaveData, eSerializeType_Class)
kSerializeClassContainer(mvGlobalSoundSpeedMul, cLuxEffectHandler_SoundMul_SaveData, eSerializeType_Class)

kEndSerialize()
//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// MUSIC HANDLER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMusicHandler_SaveData::FromMusicHandler(cLuxMusicHandler *apMusic)
{
	///////////////////
	// Current Music
	cMusicEntry *pMusicEntry = apMusic->mpMusicHandler->GetCurrentSong();
	if(pMusicEntry)
	{
		msCurrentMusic = pMusicEntry->msFileName;
		mfCurrentMusicMaxVolume = pMusicEntry->mfMaxVolume;
		mfCurrentMusicVolume = pMusicEntry->mfVolume;
		mfCurrentMusicVolumeAdd = pMusicEntry->mfVolumeAdd;
		mfCurrentMusicTime = (float)pMusicEntry->mpStream->GetElapsedTime();
		mbCurrentMusicLoop = pMusicEntry->mbLoop;
	}
	else
	{
		msCurrentMusic = "";
	}

	///////////////////
	// Vars
	mlCurrentMaxPrio = apMusic->mlCurrentMaxPrio;

	///////////////////
	// Music
	mvMusic.resize(apMusic->mvGameMusic.size());
	for(size_t i=0; i<mvMusic.size(); ++i)
	{
		mvMusic[i].msFile = apMusic->mvGameMusic[i].msFile;
		mvMusic[i].mbLoop = apMusic->mvGameMusic[i].mbLoop;
		mvMusic[i].mbResume = apMusic->mvGameMusic[i].mbResume;
		mvMusic[i].mfVolume = apMusic->mvGameMusic[i].mfVolume;
		mvMusic[i].mbSpecialEffect = apMusic->mvGameMusic[i].mbSpecialEffect;
	}

	///////////////////
	// Volume
	cMusicHandler *pHandler = apMusic->mpMusicHandler;
	mfVolumeMul = pHandler->GetVolumeMul();
	mfVolumeMulGoal = pHandler->GetVolumeMulGoal();
	mfVolumeMulSpeed = pHandler->GetVolumeMulSpeed();

	///////////////////
	// Dynamic tracks
	std::vector<cLuxMusicDynamicTrack> vTracks = apMusic->mvDynamicTracks;
	mbTrackPlaying = apMusic->mPlayingTrack.msFile != "";
	if(mbTrackPlaying) vTracks.insert(vTracks.begin(), apMusic->mPlayingTrack);
	mvTracks.resize(vTracks.size());
	for(size_t i=0; i<vTracks.size(); ++i)
	{
		mvTracks[i].mlEntityID = vTracks[i].mlEntityID;
		mvTracks[i].mlTrackPrio = vTracks[i].mlTrackPrio;
		mvTracks[i].mlMusicPrio = vTracks[i].mlMusicPrio;
		mvTracks[i].msFile = vTracks[i].msFile;
		mvTracks[i].mfVolume = vTracks[i].mfVolume;
		mvTracks[i].mfFadeInTime = vTracks[i].mfFadeInTime;
		mvTracks[i].mfFadeOutTime = vTracks[i].mfFadeOutTime;
	}
}

//-----------------------------------------------------------------------

void cLuxMusicHandler_SaveData::ToMusicHandler(cLuxMap *apMap, cLuxMusicHandler *apMusic)
{
	///////////////////
	// Current Music
	if(msCurrentMusic != "")
	{
		bool bRet = apMusic->mpMusicHandler->Play(msCurrentMusic,mfCurrentMusicMaxVolume,0.1f, mbCurrentMusicLoop, false);
		if(bRet)
		{	
			cMusicEntry *pMusicEntry = apMusic->mpMusicHandler->GetCurrentSong();
			if(pMusicEntry)
			{
				pMusicEntry->mfMaxVolume = mfCurrentMusicMaxVolume;
				pMusicEntry->mfVolume = mfCurrentMusicVolume; 
				pMusicEntry->mfVolumeAdd = mfCurrentMusicVolumeAdd;
				pMusicEntry->mpStream->SetElapsedTime(mfCurrentMusicTime);
				pMusicEntry->mbLoop = mbCurrentMusicLoop;
			}
		}
	}

	///////////////////
	// Vars
	apMusic->mlCurrentMaxPrio = mlCurrentMaxPrio;

	
	///////////////////
	// Music
	for(size_t i=0; i<mvMusic.size(); ++i)
	{
		apMusic->mvGameMusic[i].msFile = mvMusic[i].msFile;
		apMusic->mvGameMusic[i].mbLoop = mvMusic[i].mbLoop;
		apMusic->mvGameMusic[i].mbResume = mvMusic[i].mbResume;
		apMusic->mvGameMusic[i].mfVolume = mvMusic[i].mfVolume;
		apMusic->mvGameMusic[i].mbSpecialEffect = mvMusic[i].mbSpecialEffect;
	}

	///////////////////
	// Volume
	apMusic->mpMusicHandler->SetVolumeMul(mfVolumeMul);
	apMusic->mpMusicHandler->FadeVolumeMul(mfVolumeMulGoal, mfVolumeMulSpeed);

	///////////////////
	// Dynamic tracks
	apMusic->mvDynamicTracks.clear();
	apMusic->mPlayingTrack = cLuxMusicDynamicTrack();
	for(size_t i=0; i<mvTracks.size(); ++i)
	{
		cLuxMusicDynamicTrack track;
		track.mlEntityID = mvTracks[i].mlEntityID;
		track.mlTrackPrio = mvTracks[i].mlTrackPrio;
		track.mlMusicPrio = mvTracks[i].mlMusicPrio;
		track.msFile = mvTracks[i].msFile;
		track.mfVolume = mvTracks[i].mfVolume;
		track.mfFadeInTime = mvTracks[i].mfFadeInTime;
		track.mfFadeOutTime = mvTracks[i].mfFadeOutTime;
		if(i==0 && mbTrackPlaying)	apMusic->mPlayingTrack = track;
		else						apMusic->mvDynamicTracks.push_back(track);
	}
}

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxMusicHandler_Music_SaveData)
kSerializeVar(msFile, eSerializeType_String)
kSerializeVar(mfVolume, eSerializeType_Float32)
kSerializeVar(mbLoop, eSerializeType_Bool)
kSerializeVar(mbResume, eSerializeType_Bool)
kSerializeVar(mbSpecialEffect, eSerializeType_Bool)
kEndSerialize()

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxMusicHandler_Track_SaveData)
kSerializeVar(mlEntityID, eSerializeType_Int32)
kSerializeVar(mlTrackPrio, eSerializeType_Int32)
kSerializeVar(mlMusicPrio, eSerializeType_Int32)
kSerializeVar(msFile, eSerializeType_String)
kSerializeVar(mfVolume, eSerializeType_Float32)
kSerializeVar(mfFadeInTime, eSerializeType_Float32)
kSerializeVar(mfFadeOutTime, eSerializeType_Float32)
kEndSerialize()

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxMusicHandler_SaveData)
kSerializeVar(msCurrentMusic, eSerializeType_String)
kSerializeVar(mfCurrentMusicVolume, eSerializeType_Float32)
kSerializeVar(mfCurrentMusicVolumeAdd, eSerializeType_Float32)
kSerializeVar(mfCurrentMusicMaxVolume, eSerializeType_Float32)
kSerializeVar(mfCurrentMusicTime, eSerializeType_Float32)
kSerializeVar(mbCurrentMusicLoop, eSerializeType_Bool)

kSerializeVar(mlCurrentMaxPrio, eSerializeType_Int32)

kSerializeClassContainer(mvMusic,  cLuxMusicHandler_Music_SaveData, eSerializeType_Class)

kSerializeVar(mfVolumeMul, eSerializeType_Float32)
kSerializeVar(mfVolumeMulGoal, eSerializeType_Float32)
kSerializeVar(mfVolumeMulSpeed, eSerializeType_Float32)

kSerializeVar(mbTrackPlaying, eSerializeType_Bool)
kSerializeClassContainer(mvTracks,  cLuxMusicHandler_Track_SaveData, eSerializeType_Class)
kEndSerialize()

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PLAYER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

// Native part of the player only. The script player (cScrPlayer) and its
// states start from Reset() after a load.
void cLuxPlayer_SaveData::FromPlayer(cLuxPlayer *apPlayer)
{
	mbActive = apPlayer->mbActive;
	mfHealth = apPlayer->mfHealth;

	kCopyFromVar(apPlayer, mfLookSpeedMul);

	kCopyFromVar(apPlayer, mfAspectMul);
	kCopyFromVar(apPlayer, mfFOVMul);
	kCopyFromVar(apPlayer, mfAspectMulGoal);
	kCopyFromVar(apPlayer, mfFOVMulGoal);
	kCopyFromVar(apPlayer, mfAspectMulSpeed);
	kCopyFromVar(apPlayer, mfFOVMulSpeed);

	//////////////////////
	///Body
	mCharBody.FromBody(apPlayer->mpCharBody);

	//////////////////////
	///Camera
	cCamera *pCam = apPlayer->GetCamera();
	mvCameraAngles = cVector3f(pCam->GetPitch(),pCam->GetYaw(), pCam->GetRoll());

	mfPitchMaxLimit = pCam->GetPitchMaxLimit();
	mfPitchMinLimit = pCam->GetPitchMinLimit();
	mfYawMaxLimit = pCam->GetYawMaxLimit();
	mfYawMinLimit = pCam->GetYawMinLimit();

	//////////////////////
	///Collide callbacks
	for(tLuxCollideCallbackListIt it = apPlayer->mlstCollideCallbacks.begin(); it != apPlayer->mlstCollideCallbacks.end(); ++it)
	{
		cLuxCollideCallback *pCallback = *it;
		cLuxCollideCallback_SaveData saveCallback;
		saveCallback.FromCallback(pCallback);

		mlstCollideCallbacks.push_back(saveCallback);
	}
}

//-----------------------------------------------------------------------

void cLuxPlayer_SaveData::ToPlayer(cLuxMap *apMap,cLuxPlayer *apPlayer)
{
	apPlayer->mbActive = mbActive;
	apPlayer->mfHealth = mfHealth;

	kCopyToVar(apPlayer, mfLookSpeedMul);

	kCopyToVar(apPlayer, mfAspectMul);
	kCopyToVar(apPlayer, mfFOVMul);
	kCopyToVar(apPlayer, mfAspectMulGoal);
	kCopyToVar(apPlayer, mfFOVMulGoal);
	kCopyToVar(apPlayer, mfAspectMulSpeed);
	kCopyToVar(apPlayer, mfFOVMulSpeed);

	//////////////////////
	///Body
	mCharBody.ToBody(apPlayer->mpCharBody);

	//////////////////////
	///Camera
	cCamera *pCam = apPlayer->GetCamera();
	pCam->SetPitchLimits(mfPitchMinLimit, mfPitchMaxLimit);
	pCam->SetYawLimits(mfYawMinLimit, mfYawMaxLimit);

	pCam->SetPitch(mvCameraAngles.x);
	pCam->SetYaw(mvCameraAngles.y);
	pCam->SetRoll(mvCameraAngles.z);

	//////////////////////
	///Collide callbacks. The map script has already added its own.
	apPlayer->DestroyCollideCallbacks();
	for(cLuxCollideCallback_SaveData& saveCallback : mlstCollideCallbacks)
	{
		cLuxCollideCallback *pCallback = new cLuxCollideCallback();

		saveCallback.ToCallback(apMap, apPlayer, pCallback);
		apPlayer->mlstCollideCallbacks.push_back(pCallback);
	}
}

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxPlayer_SaveData)

kSerializeVar(mbActive, eSerializeType_Bool)
kSerializeVar(mfHealth, eSerializeType_Float32)

kSerializeVar(mfLookSpeedMul, eSerializeType_Float32)

kSerializeVar(mfAspectMul, eSerializeType_Float32)
kSerializeVar(mfFOVMul, eSerializeType_Float32)
kSerializeVar(mfAspectMulGoal, eSerializeType_Float32)
kSerializeVar(mfFOVMulGoal, eSerializeType_Float32)
kSerializeVar(mfAspectMulSpeed, eSerializeType_Float32)
kSerializeVar(mfFOVMulSpeed, eSerializeType_Float32)

kSerializeVar(mCharBody, eSerializeType_Class)

kSerializeVar(mvCameraAngles, eSerializeType_Vector3f)

kSerializeVar(mfPitchMaxLimit, eSerializeType_Float32)
kSerializeVar(mfPitchMinLimit, eSerializeType_Float32)
kSerializeVar(mfYawMaxLimit, eSerializeType_Float32)
kSerializeVar(mfYawMinLimit, eSerializeType_Float32)

kSerializeClassContainer(mlstCollideCallbacks, cLuxCollideCallback_SaveData, eSerializeType_Class)

kEndSerialize()

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// SAVED GAME
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------
cLuxSaveGame_SaveData::cLuxSaveGame_SaveData()
{
	mpSavedMaps = NULL;
	mbHardmode = false;
}

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxSaveGame_SaveData)

////////////////////////
// HARDMODE

kSerializeVar(mbHardmode, eSerializeType_Bool)

////////////////////////

kSerializeVar(msMapFolder, eSerializeType_String)
kSerializeVar(msPreloadMap, eSerializeType_String)
kSerializeVar(mMap, eSerializeType_Class)
kSerializeVar(mPlayer, eSerializeType_Class)
kSerializeVar(mMusicHandler, eSerializeType_Class)
kSerializeVar(mEffectHandler, eSerializeType_Class)
kSerializeVar(mGlobalDataHandler, eSerializeType_Class)
kSerializeVar(mLoadScreenHandler, eSerializeType_Class)

kSerializeVar(mpSavedMaps, eSerializeType_ClassPointer)

kSerializeClassContainer(mlstStates, cLuxSavedState, eSerializeType_Class)


kEndSerialize()

//-----------------------------------------------------------------------



