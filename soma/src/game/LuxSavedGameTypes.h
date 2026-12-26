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

#ifndef LUX_SAVED_GAME_TYPES_H
#define LUX_SAVED_GAME_TYPES_H

//----------------------------------------------

#include "LuxBase.h"
#include "LuxSavedMap.h"
#include "LuxSavedEngineTypes.h"

//----------------------------------------------

class cLuxPlayer;
class cLuxMap;
class cLuxMusicHandler;
class cLuxGlobalDataHandler;
class cLuxSavedGameMapCollection;
class cLuxLoadScreenHandler;

//----------------------------------------------

class cLuxLoadScreenHandler_SaveData : public iSerializable
{
	kSerializableClassInit(cLuxLoadScreenHandler_SaveData)
public:
	void FromLoadScreenHandler(cLuxLoadScreenHandler *apData);
	void ToLoadScreenHandler(cLuxMap *apMap, cLuxLoadScreenHandler *apData);
	
	tString msLoadTextCat;
	tString msLoadTextEntry;
	tString msLoadTextImage;
	int mlTextRandomNum;
	int mlPrevTextNumBitFlags;
};

//----------------------------------------------

class cLuxGlobalDataHandler_SaveData : public iSerializable
{
	kSerializableClassInit(cLuxGlobalDataHandler_SaveData)
public:
	void FromGlobalDataHandler(cLuxGlobalDataHandler *apData);
	void ToGlobalDataHandler(cLuxMap *apMap, cLuxGlobalDataHandler *apData);

	std::vector<cLuxScriptVar> mlstVars;
};


//----------------------------------------------

class cLuxEffectHandler_SoundMul_SaveData : public iSerializable
{
	kSerializableClassInit(cLuxEffectHandler_SoundMul_SaveData)
public:
	void FromEntry(cMultipleSettingsHandler::cGSEntry* apEntry);
	void ToEntry(int alIdx, cMultipleSettingsHandler *apHandler);
	
	bool mbActive;
	float mfVal;
	float mfDest;
	float mfSpeed;
	tFlag mTypes;
	bool mbDestroyAtDest;		
};


class cLuxEffectHandler_SaveData : public iSerializable
{
	kSerializableClassInit(cLuxEffectHandler_SaveData)
public:
	void FromEffectHandler(cLuxEffectHandler *apEffects);
	void ToEffectHandler(cLuxMap *apMap, cLuxEffectHandler *apEffects);
	
	bool mbFade_Active;
	float mfFade_GoalAlpha;
	float mfFade_Alpha;
	float mfFade_FadeSpeed;

	bool mbImageTrail_Active;
	float mfImageTrail_Amount;
	float mfImageTrail_AmountGoal;
	float mfImageTrail_FadeSpeed;

	bool mbSepiaColor_Active;
	float mfSepiaColor_Amount;
	float mfSepiaColor_AmountGoal;
	float mfSepiaColor_FadeSpeed;

	bool mbRadialBlur_Active;
	float mfRadialBlur_Size;
	float mfRadialBlur_BlurStartDist;
	float mfRadialBlur_SizeGoal;
	float mfRadialBlur_FadeSpeed;

	tString msVoiceOverCallback;
	std::vector<cLuxVoiceData> mvVoiceData;
	bool mbVoiceActive;

	std::vector<cLuxEffectHandler_SoundMul_SaveData> mvGlobalSoundVolumeMul;
	std::vector<cLuxEffectHandler_SoundMul_SaveData> mvGlobalSoundSpeedMul;
};



//----------------------------------------------

class cLuxMusicHandler_Music_SaveData : public iSerializable
{
	kSerializableClassInit(cLuxMusicHandler_Music_SaveData)
public:
	tString msFile;
	float mfVolume;
	bool mbLoop;
	bool mbResume;
	bool mbSpecialEffect;
};

class cLuxMusicHandler_Track_SaveData : public iSerializable
{
	kSerializableClassInit(cLuxMusicHandler_Track_SaveData)
public:
	int mlEntityID;
	int mlTrackPrio;
	int mlMusicPrio;
	tString msFile;
	float mfVolume;
	float mfFadeInTime;
	float mfFadeOutTime;
};

class cLuxMusicHandler_SaveData : public iSerializable
{
	kSerializableClassInit(cLuxMusicHandler_SaveData)
public:
	void FromMusicHandler(cLuxMusicHandler *apMusic);
	void ToMusicHandler(cLuxMap *apMap, cLuxMusicHandler *apMusic);

	tString msCurrentMusic;
	float mfCurrentMusicVolume;
	float mfCurrentMusicVolumeAdd;
	float mfCurrentMusicMaxVolume;
	float mfCurrentMusicTime;
	bool mbCurrentMusicLoop;
	
	int mlCurrentMaxPrio;

	std::vector<cLuxMusicHandler_Music_SaveData> mvMusic;

	// The script's music volume. The defaults are what older saves get.
	float mfVolumeMul = 1;
	float mfVolumeMulGoal = 1;
	float mfVolumeMulSpeed = 1;

	// Dynamic tracks; the one that plays is first if there is one.
	bool mbTrackPlaying = false;
	std::vector<cLuxMusicHandler_Track_SaveData> mvTracks;
};


//----------------------------------------------

class cLuxPlayer_SaveData : public iSerializable
{
	kSerializableClassInit(cLuxPlayer_SaveData)
public:
	void FromPlayer(cLuxPlayer *apPlayer);
	void ToPlayer(cLuxMap *apMap, cLuxPlayer *apPlayer);

	bool mbActive;
	float mfHealth;

	float mfLookSpeedMul;

	float mfAspectMul;
	float mfFOVMul;
	float mfAspectMulGoal;
	float mfFOVMulGoal;
	float mfAspectMulSpeed;
	float mfFOVMulSpeed;

	cVector3f mvCameraAngles;
	cEngineCharacterBody_SaveData mCharBody;

	float mfPitchMaxLimit;
	float mfPitchMinLimit;
	float mfYawMaxLimit;
	float mfYawMinLimit;

	std::vector<cLuxCollideCallback_SaveData> mlstCollideCallbacks;
};

//----------------------------------------------

#include "LuxScriptState.h"

class cLuxSaveGame_SaveData: public iSerializable
{
	kSerializableClassInit(cLuxSaveGame_SaveData)
public:
	cLuxSaveGame_SaveData();
	
	//////////////////////
	//HARDMODE
	bool mbHardmode;

    tString msMapFolder;
	tString msPreloadMap;
	cLuxSavedMap mMap;

    cLuxPlayer_SaveData mPlayer;
	cLuxMusicHandler_SaveData mMusicHandler;
	cLuxEffectHandler_SaveData mEffectHandler;
	cLuxGlobalDataHandler_SaveData mGlobalDataHandler;
	cLuxLoadScreenHandler_SaveData mLoadScreenHandler;

	cLuxSavedGameMapCollection *mpSavedMaps;

	/** Script state (LuxScriptState.h). Empty in saves made before it existed. */
	tLuxSavedStateList mlstStates;
};


//----------------------------------------------


#endif // #ifndef LUX_SAVED_GAME_TYPES_H
