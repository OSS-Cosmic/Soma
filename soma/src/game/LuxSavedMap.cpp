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

#include "LuxSavedMap.h"
#include "system/Trace.h"
#include "graphics/Image.h"

#include "LuxMapHandler.h"
#include "LuxMap.h"
#include "LuxEntity.h"
#include "LuxEntityScript.h"
#include "LuxScriptState.h"

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxSavedMap::cLuxSavedMap()
{
	
}

//-----------------------------------------------------------------------

cLuxSavedMap::~cLuxSavedMap()
{
	cContainerListIterator<iLuxEntity_SaveData*> it = mlstEntities.GetIterator();
	while(it.HasNext())
	{
		iLuxEntity_SaveData *pSaveEntity = it.Next();
		hplDelete( pSaveEntity );
	}
	mlstEntities.Clear();
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxSavedMap::FromMap(cLuxMap *apMap)
{
	/////////////////////////////////
	// Init
	cWorld *pWorld = apMap->GetWorld();


	/////////////////////////////////
	// General properties
	msFileName = apMap->GetFileName();
	msDisplayNameEntry = apMap->GetDisplayNameEntry();


	mlNumberOfQuests = apMap->mlNumberOfQuests;
	mlTotalCompletionAmount = apMap->mlTotalCompletionAmount;
	mlCurrentCompletionAmount = apMap->mlCurrentCompletionAmount;

	msCheckPointName = apMap->msCheckPointName;
	msCheckPointStartPos = apMap->msCheckPointStartPos;
	msCheckPointCallback = apMap->msCheckPointCallback;
	mlCheckPointCount = apMap->mlCheckPointCount;
	msCheckPointMusic = apMap->msCheckPointMusic;
	mlCheckPointMusicPrio = apMap->mlCheckPointMusicPrio;
	mbCheckPointMusicResume = apMap->mbCheckPointMusicResume;
	mfCheckPointMusicVolume = apMap->mfCheckPointMusicVolume;


	/////////////////////////////////
	// Sky box
	mbSkyBoxActive = pWorld->GetSkyBoxActive();
	msSkyboxTexture = pWorld->GetSkyBoxImage() ? pWorld->GetSkyBoxImage()->GetName() : "";
	mSkyBoxColor = pWorld->GetSkyBoxColor();

	/////////////////////////////////
	// Fog
	mbFogActive = pWorld->GetFogActive();
	mbFogCulling = pWorld->GetFogCulling();
	mfFogStart = pWorld->GetFogStart();
	mfFogEnd = pWorld->GetFogEnd();
	mfFogFalloffExp = pWorld->GetFogFalloffExp();
	mFogColor = pWorld->GetFogColor();
	
	/////////////////////////////////
	// Lights
	{
		for (iLight *pLight : pWorld->GetLights())
		{
			if(pLight->IsSaved() && pLight->GetEntityParent() == NULL && pLight->GetParent()==NULL)
			{
				cEngineLight_SaveData saveLight;
				saveLight.FromLight(pLight);

				mlstLights.Add(saveLight);
			}
		}
	}

	/////////////////////////////////
	// Sounds
	{
		for (cSoundEntity *pSound : pWorld->GetSoundEntities())
		{
			if(	pSound->IsSaved() && pSound->GetEntityParent() == NULL && pSound->GetParent()==NULL && pSound->GetData()->GetLoop() )
			{
				cEngineSound_SaveData saveSound;
				saveSound.FromSound(pSound);

				mlstSounds.Add(saveSound);
			}
		}
	}

	/////////////////////////////////
	// Particle systems
	{
		for (cParticleSystem *pPS : pWorld->GetParticleSystems())
		{
			if(	pPS->IsSaved() && pPS->GetEntityParent() == NULL && pPS->GetParent()==NULL && (pPS->IsDying()==false || pPS->IsActive()==false))
			{
				cEnginePS_SaveData savePS;
				savePS.FromPS(pPS);

				mlstPS.Add(savePS);
			}
		}
	}

	/////////////////////////////////
	// Entities
    for (iLuxEntity *pEntity : apMap->GetEntities())
	{
        if(pEntity->IsSaved() && pEntity->GetDestroyMe()==false)
		{
			iLuxEntity_SaveData *pSaveData = pEntity->CreateSaveData();
			if(pSaveData==NULL)
			{
				// Entity types without save data yet (script-only entities in HPL3).
				HPL_Warning("Game", false, "Entity '%s' (type %d) has no save data; not saved", pEntity->GetName().c_str(), (int)pEntity->GetEntityType());
				continue;
			}
			pEntity->SaveToSaveData(pSaveData);
			
			mlstEntities.Add(pSaveData);
		}
	}

	/////////////////////
	//Vars
	{
		tLuxScriptVarMapIt it = apMap->m_mapVars.begin();
		for(; it != apMap->m_mapVars.end(); ++it)
		{
			mlstVars.Add(it->second);
		}
	}

	/////////////////////
	//Timers
	{
		tLuxEventTimerListIt it = apMap->mlstTimers.begin();
		for(; it != apMap->mlstTimers.end(); ++it)
		{
			cLuxEventTimer *pTimer = *it;
			mlstTimers.Add(*pTimer);
		}
	}

	/////////////////////////////////
	// Ropes
	{
		for (cRopeEntity *pRope : apMap->GetWorld()->GetRopeEntities())
		{
			cEngineRope_SaveData saveRope;
            saveRope.FromRope(pRope);

			mlstRopes.Add(saveRope);
		}
	}


	/////////////////////////////////
	// Use Item callbacks
	{
		tLuxUseItemCallbackListIt it = apMap->mlstUseItemCallbacks.begin();
		for(; it != apMap->mlstUseItemCallbacks.end(); ++it)
		{
			cLuxUseItemCallback *pCallback = *it;
			mvUseItemCallbacks.Add(*pCallback);
		}
	}

}

//-----------------------------------------------------------------------

void cLuxSavedMap::ClearLoadedEffects(cWorld *apWorld)
{
	// Ones placed in the editor have an id of zero or more and stay if they were saved.
	std::set<int> setSounds, setPS;
	cContainerListIterator<cEngineSound_SaveData> soundIt = mlstSounds.GetIterator();
	while(soundIt.HasNext()) setSounds.insert(soundIt.Next().mlID);
	cContainerListIterator<cEnginePS_SaveData> psIt = mlstPS.GetIterator();
	while(psIt.HasNext()) setPS.insert(psIt.Next().mlID);

	std::vector<cSoundEntity*> vSounds;
	for(cSoundEntity *pSound : apWorld->GetSoundEntities())
		if(	pSound->IsSaved() && pSound->GetEntityParent()==NULL && pSound->GetParent()==NULL && pSound->GetData()->GetLoop() &&
			(pSound->GetUniqueID() < 0 || setSounds.count(pSound->GetUniqueID())==0)) vSounds.push_back(pSound);
	for(cSoundEntity *pSound : vSounds) apWorld->DestroySoundEntity(pSound);

	for(cParticleSystem *pPS : apWorld->GetParticleSystems())
		if(	pPS->IsSaved() && pPS->GetEntityParent()==NULL && pPS->GetParent()==NULL &&
			(pPS->GetUniqueID() < 0 || setPS.count(pPS->GetUniqueID())==0)) pPS->KillInstantly();
}

//-----------------------------------------------------------------------

void cLuxSavedMap::ToMap(cLuxMap *apMap, const cLuxScriptState *apState)
{	
	/////////////////////////////////
	// Init
	cWorld *pWorld = apMap->GetWorld();
	if(apState) ClearLoadedEffects(pWorld);

	apMap->SetDisplayNameEntry(msDisplayNameEntry);


	apMap->mlNumberOfQuests = mlNumberOfQuests;
	apMap->mlTotalCompletionAmount = mlTotalCompletionAmount;
	apMap->mlCurrentCompletionAmount = mlCurrentCompletionAmount;

	apMap->msCheckPointName = msCheckPointName;
	apMap->msCheckPointStartPos = msCheckPointStartPos;
	apMap->msCheckPointCallback = msCheckPointCallback;
	apMap->mlCheckPointCount = mlCheckPointCount;
	apMap->msCheckPointMusic = msCheckPointMusic;
	apMap->mlCheckPointMusicPrio = mlCheckPointMusicPrio;
	apMap->mbCheckPointMusicResume = mbCheckPointMusicResume;
	apMap->mfCheckPointMusicVolume = mfCheckPointMusicVolume;

	/////////////////////////////////
	// Sky box
	pWorld->SetSkyBoxActive(mbSkyBoxActive);
	if(msSkyboxTexture=="")	
	{
		pWorld->SetSkyBox(static_cast<Image*>(nullptr), true);
	}
	else
	{
		Image *pImage = Interface<cEngine>::Get()->GetResources()->GetTextureManager()->CreateCubeMapImage(msSkyboxTexture, true).Release();
		pWorld->SetSkyBox(pImage, true);
	}

	pWorld->SetSkyBoxColor(mSkyBoxColor);
	// Older saves have it in the colour already. Newer ones restore it with the script state.
	pWorld->SetSkyBoxBrightness(1.0f);

	/////////////////////////////////
	// Fog
	pWorld->SetFogActive(mbFogActive);
	pWorld->SetFogCulling(mbFogCulling);
	pWorld->SetFogStart(mfFogStart);
	pWorld->SetFogEnd(mfFogEnd);
	pWorld->SetFogFalloffExp(mfFogFalloffExp);
	pWorld->SetFogColor(mFogColor);

	/////////////////////////////////
	// Lights
	{
		cContainerListIterator<cEngineLight_SaveData> lightSaveLight = mlstLights.GetIterator();
		while (lightSaveLight.HasNext())
		{
			cEngineLight_SaveData& saveLight = lightSaveLight.Next();

			// Lights without an id all have -1.
			iLight *pLight = saveLight.mlID != -1 ? pWorld->GetLightFromUniqueID(saveLight.mlID) : NULL;
			if(pLight==NULL) pLight = pWorld->GetLight(saveLight.msName);
			if(pLight)
			{
				saveLight.ToLight(pLight);	
			}
			else
			{
				HPL_Warning("Game", false, "Could not find saved light '%s'", saveLight.msName.c_str());
			}
		}
	}

	/////////////////////////////////
	// Sounds
	{
		cContainerListIterator<cEngineSound_SaveData> saveSoundIt = mlstSounds.GetIterator();
		while (saveSoundIt.HasNext())
		{
			cEngineSound_SaveData& saveSound = saveSoundIt.Next();

			cSoundEntity *pSound = apState && saveSound.mlID >= 0 ? pWorld->GetSoundEntityFromUniqueID(saveSound.mlID) : NULL;
			if(pSound==NULL) pSound = pWorld->CreateSoundEntity(saveSound.msName, saveSound.msSoundDataName, saveSound.mbRemoveWhenOver);
			if(pSound)
			{
				saveSound.ToSound(pSound);	
			}
			else
			{
				HPL_Warning("Game", false, "Could not create sound '%s'", saveSound.msSoundDataName.c_str());
			}
		}
	}

	/////////////////////////////////
	// Particle Systems
	{
		cContainerListIterator<cEnginePS_SaveData> savePSIt = mlstPS.GetIterator();
		while (savePSIt.HasNext())
		{
			cEnginePS_SaveData& savePS = savePSIt.Next();

			cParticleSystem *pPS = apState && savePS.mlID >= 0 ? pWorld->GetParticleSystemFromUniqueID(savePS.mlID) : NULL;
			if(pPS==NULL) pPS = pWorld->CreateParticleSystem(savePS.msName, savePS.msType, 1);
			if(pPS)
			{
				savePS.ToPS(pPS);
			}
			else
			{
				HPL_Warning("Game", false, "Could not create particle system '%s'", savePS.msType.c_str());
			}
		}
	}

	/////////////////////////////////
	// Entities
	tLuxEntityList lstEntities, lstCreated;
	{
		Interface<cLuxBase>::Get()->mpCurrentMapLoading = apMap;	

		/////////////////////
		//Create entities
		cContainerListIterator<iLuxEntity_SaveData*> it = mlstEntities.GetIterator();
		while(it.HasNext())
		{
			iLuxEntity_SaveData *pSaveEntity = it.Next();
			iLuxEntity *pGameEntity = apState ? apState->FindEntity(apMap, pSaveEntity->mlID) : NULL;
			if(pGameEntity==NULL)
			{
				pGameEntity = pSaveEntity->CreateEntity(apMap);
				if(pGameEntity) lstCreated.push_back(pGameEntity);
			}
			if (pGameEntity) {
				pGameEntity->LoadFromSaveData(pSaveEntity);
				pGameEntity->SetSaveData(pSaveEntity);

				lstEntities.push_back(pGameEntity);
			}
		}

		Interface<cLuxBase>::Get()->mpCurrentMapLoading = NULL;
	}
	
	/////////////////////////////////
	// Ropes (needs to be after entities)
	{
		cContainerListIterator<cEngineRope_SaveData> saveRopeIt = mlstRopes.GetIterator();
		while (saveRopeIt.HasNext())
		{
			cEngineRope_SaveData& saveRope = saveRopeIt.Next();

			cRopeEntity *pRope = apState ? pWorld->GetRopeEntity(saveRope.msName) : NULL;
			if(pRope==NULL) pRope = saveRope.CreateRope(apMap);
			saveRope.ToRope(pRope, apMap);
		}
	}

	//Setup entities after the load.
	if(apState==NULL)
	{
		apMap->AfterWorldLoadEntitySetup();
	}
	else
	{
		// The others had this when the map was loaded.
		for(iLuxEntity *pEntity : lstCreated)
		{
			pEntity->AfterWorldLoad();
			if(pEntity->GetScriptComponent()) pEntity->GetScriptComponent()->AfterWorldLoad();
		}
	}

	/////////////////////
	//Vars
	{
		apMap->m_mapVars.clear();
		cContainerListIterator<cLuxScriptVar> it = mlstVars.GetIterator();
		while(it.HasNext())
		{
			cLuxScriptVar& scriptVar = it.Next();
			apMap->m_mapVars.insert(tLuxScriptVarMap::value_type(scriptVar.msName, scriptVar));
		}
	}

	/////////////////////
	//Timers
	{
		STLDeleteAll(apMap->mlstTimers);
		cContainerListIterator<cLuxEventTimer> it = mlstTimers.GetIterator();
		while(it.HasNext())
		{
			cLuxEventTimer& savedTimer = it.Next();
			
			cLuxEventTimer *pTimer = hplNew(cLuxEventTimer,());
			*pTimer = savedTimer;

			apMap->mlstTimers.push_back(pTimer);
		}
		
	}

	/////////////////////
	//Entities Setup
	{
		Interface<cLuxBase>::Get()->mpCurrentMapLoading = apMap;

		for(tLuxEntityListIt it = lstEntities.begin(); it != lstEntities.end(); ++it)
		{
			iLuxEntity *pEntity = *it;

			pEntity->SetupSaveData(pEntity->GetSaveData());
			// With script state the entity must not run before that is back.
			if(pEntity->IsActive() && apState==NULL)
				pEntity->UpdateLogic(0.001f); 
		}

		Interface<cLuxBase>::Get()->mpCurrentMapLoading = NULL;
	}

	// Attached props that the map made and the save has its own copy of.
	if(apState) apMap->UpdateToBeDesotroyedEntities(false);

	/////////////////////////////////
	// Use Item callbacks
	//Log("---Checking callbacks!\n");
	{
		STLDeleteAll(apMap->mlstUseItemCallbacks);
		for(size_t i=0; i<mvUseItemCallbacks.Size(); ++i)
		{
			cLuxUseItemCallback *pCallback = hplNew(cLuxUseItemCallback, ());
			*pCallback = mvUseItemCallbacks[i];
			
			//Log("Adding callback: '%s' '%s' '%s' '%s'\n", pCallback->msName.c_str(), pCallback->msEntity.c_str(), pCallback->msItem.c_str(), pCallback->msFunction.c_str());

			apMap->mlstUseItemCallbacks.push_back(pCallback);
		}
	}

}

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SERIALIZABLE
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxSavedMap)
kSerializeVar(msFileName, eSerializeType_String)
kSerializeVar(msDisplayNameEntry, eSerializeType_String)


kSerializeVar(mlNumberOfQuests, eSerializeType_Int32)
kSerializeVar(mlTotalCompletionAmount, eSerializeType_Int32)
kSerializeVar(mlCurrentCompletionAmount, eSerializeType_Int32)

kSerializeVar(mbSkyBoxActive, eSerializeType_Bool)
kSerializeVar(msSkyboxTexture, eSerializeType_String)
kSerializeVar(mSkyBoxColor, eSerializeType_Color)

kSerializeVar(mbFogActive, eSerializeType_Bool)
kSerializeVar(mbFogCulling, eSerializeType_Bool)
kSerializeVar(mfFogStart, eSerializeType_Float32)
kSerializeVar(mfFogEnd, eSerializeType_Float32)
kSerializeVar(mfFogFalloffExp, eSerializeType_Float32)
kSerializeVar(mFogColor, eSerializeType_Color)

kSerializeVar(msCheckPointName, eSerializeType_String)
kSerializeVar(msCheckPointStartPos, eSerializeType_String)
kSerializeVar(msCheckPointCallback, eSerializeType_String)
kSerializeVar(mlCheckPointCount, eSerializeType_Int32)
kSerializeVar(msCheckPointMusic, eSerializeType_String)
kSerializeVar(mlCheckPointMusicPrio, eSerializeType_Int32)
kSerializeVar(mbCheckPointMusicResume, eSerializeType_Bool)
kSerializeVar(mfCheckPointMusicVolume, eSerializeType_Float32)

kSerializeClassContainer(mlstLights, cEngineLight_SaveData, eSerializeType_Class)
kSerializeClassContainer(mlstRopes, cEngineRope_SaveData, eSerializeType_Class)
kSerializeClassContainer(mlstSounds, cEngineSound_SaveData, eSerializeType_Class)
kSerializeClassContainer(mlstPS, cEnginePS_SaveData, eSerializeType_Class)

kSerializeClassContainer(mlstEntities,iLuxEntity_SaveData, eSerializeType_ClassPointer)

kSerializeClassContainer(mlstTimers, cLuxEventTimer,  eSerializeType_Class)
kSerializeClassContainer(mlstVars, cLuxScriptVar,  eSerializeType_Class)

kSerializeClassContainer(mvUseItemCallbacks,cLuxUseItemCallback, eSerializeType_Class)
kEndSerialize()


//-----------------------------------------------------------------------

