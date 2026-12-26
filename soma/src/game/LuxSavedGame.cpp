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

#include "LuxSavedGame.h"
#include "system/Trace.h"

#include "LuxEntity.h"
#include "LuxProp.h"
#include "graphics/Image.h"

#include "LuxMapHandler.h"
#include "LuxMap.h"
#include "LuxPlayer.h"
#include "LuxInteractConnections.h"

//////////////////////////////////////////////////////////////////////////
// ENTITY
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxSavedGameEntity::~cLuxSavedGameEntity()
{
	for(size_t i=0; i<mvInteractConnections.size(); ++i)
	{
		iLuxInteractConnection_SaveData *pSaveConn = mvInteractConnections[i];
		hplDelete(pSaveConn);
	}
}

//-----------------------------------------------------------------------

void cLuxSavedGameEntity::FromEntity(iLuxEntity *apEntity)
{
	mlID = apEntity->GetID();

	////////////////////////
	//Attached Props (Special for props!)
	if(apEntity->GetEntityType() == eLuxEntityType_Prop)
	{
		iLuxProp *pProp = static_cast<iLuxProp*>(apEntity);

		//////////////////////////
		// Attached props
		tLuxProp_AttachedPropListIt attachIt = pProp->mlstAttachedProps.begin();
		for(; attachIt != pProp->mlstAttachedProps.end(); ++attachIt)
		{
			cLuxProp_AttachedProp attachProp = *(*attachIt);
			attachProp.mpProp = NULL;
			HPL_Info("Game", "Saving attached prop: '%s' '%s' (%s)", attachProp.msName.c_str(), attachProp.msFileName.c_str(), attachProp.m_mtxOffset.ToString().c_str());
			mvAttachedProps.push_back(attachProp);
		}

		//////////////////////////
		// Interact connections
		for(size_t i=0; i< pProp->mvInteractConnections.size(); ++i)
		{
			iLuxInteractConnection *pConn = pProp->mvInteractConnections[i];

			iLuxInteractConnection_SaveData *pSaveConn = pConn->CreateSaveData();
			pSaveConn->FromConnection(pConn);
			mvInteractConnections.push_back(pSaveConn);
		}
	}

	////////////////////////
	//Connections
	mvConnections.resize(apEntity->mvConnections.size());
	for(size_t i=0; i<apEntity->mvConnections.size();++i)
	{
		mvConnections[i].FromConnection(apEntity->mvConnections[i]);
	}

	////////////////////////
	//Callbacks
	for(tLuxCollideCallbackListIt it = apEntity->mlstCollideCallbacks.begin(); it != apEntity->mlstCollideCallbacks.end(); ++it)
	{
		cLuxCollideCallback *pCallback = *it;
		cLuxCollideCallback_SaveData saveCallback;
		saveCallback.FromCallback(pCallback);

		mlstCollideCallbacks.push_back(saveCallback);
	}
}

//-----------------------------------------------------------------------

void cLuxSavedGameEntity::ToEntity(cLuxMap *apMap,iLuxEntity *apEntity)
{
	////////////////////////
	//Attached Props (Special for props!)
	if(apEntity->GetEntityType() == eLuxEntityType_Prop)
	{
		iLuxProp *pProp = static_cast<iLuxProp*>(apEntity);

		//////////////////////////
		// Attached props
		for(size_t i=0; i<mvAttachedProps.size(); ++i)
		{
			cLuxProp_AttachedProp &attachProp = mvAttachedProps[i];

			HPL_Info("Game", "Loading attached prop: '%s' '%s' (%s)", attachProp.msName.c_str(), attachProp.msFileName.c_str(), attachProp.m_mtxOffset.ToString().c_str());

			pProp->AddAndAttachProp(attachProp.msName, attachProp.msFileName, attachProp.m_mtxOffset);
		}

		//////////////////////////
		// Interact connections
		for(size_t i=0; i<mvInteractConnections.size(); ++i)
		{
			iLuxInteractConnection_SaveData *pSaveConn = mvInteractConnections[i];
			iLuxInteractConnection *pConn = pSaveConn->CreateConnection(apMap);

			if(pConn) pProp->mvInteractConnections.push_back(pConn);
		}
	}

	////////////////////////
	//Connections
	// The map has just given the entity its connections and callbacks from the map file.
	STLDeleteAll(apEntity->mvConnections);
	apEntity->DestroyCollideCallbacks();
	apEntity->mvConnections.resize(mvConnections.size());
	for(size_t i=0; i<mvConnections.size();++i)
	{
		apEntity->mvConnections[i] = hplNew( cLuxEntityConnection, () );
		mvConnections[i].ToConnection(apEntity->mvConnections[i], apMap);
	}

	////////////////////////
	//Callbacks
	for(cLuxCollideCallback_SaveData& saveCallback : mlstCollideCallbacks)
	{
		cLuxCollideCallback *pCallback = hplNew(cLuxCollideCallback, ());

		saveCallback.ToCallback(apMap, apEntity, pCallback);
		apEntity->mlstCollideCallbacks.push_back(pCallback);
	}
}

//////////////////////////////////////////////////////////////////////////
// SAVED MAP
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxSavedGameMap::cLuxSavedGameMap()
{

}

cLuxSavedGameMap::~cLuxSavedGameMap()
{
    DestroyAll();
}

//-----------------------------------------------------------------------

void cLuxSavedGameMap::DestroyAll()
{
	///////////////////
	//Full Entities
	{
		for(iLuxEntity_SaveData *pData : mlstFullEntities)
		{
			hplDelete(pData);
		}
		mlstFullEntities.clear();
	}


	///////////////////
	// Connect and Collide Entities
	{
		for(cLuxSavedGameEntity *pData : mlstCollideAndConnectEntities)
		{
			hplDelete(pData);
		}
		mlstCollideAndConnectEntities.clear();
	}

	///////////////////
	//Other
	mlstVars.clear();
	mlstTimers.clear();
	mvUseItemCallbacks.clear();

	mlstPlayerCollideCallbacks.clear();

	mlstEntityFunc_Look.clear();
	mlstEntityFunc_Interact.clear();
	mlstEntityFunc_Callback.clear();
	mlstEntityFunc_StateChange.clear();

	mlstSounds.clear();
	mlstLights.clear();
	mlstPS.clear();

	mlstDisabledEntities.clear();
	mlstStates.clear();
}

//-----------------------------------------------------------------------

void cLuxSavedGameMap::FromMap(cLuxMap *apMap)
{
	/////////////////////////////////
	// Init
	cWorld *pWorld = apMap->GetWorld();

	cLuxScriptState::Save(apMap, false, mlstStates);

	/////////////////////
	//Settings
	msName = apMap->GetName();
	msDisplayNameEntry = apMap->GetDisplayNameEntry();

	mlNumberOfQuests = apMap->mlNumberOfQuests;
	mlTotalCompletionAmount = apMap->mlTotalCompletionAmount;
	mlCurrentCompletionAmount = apMap->mlCurrentCompletionAmount;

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

	/////////////////////
	//Vars
	{
		tLuxScriptVarMapIt it = apMap->m_mapVars.begin();
		for(; it != apMap->m_mapVars.end(); ++it)
		{
			mlstVars.push_back(it->second);
		}
	}
	
	/////////////////////////////////
	// Use Item callbacks
	{
		tLuxUseItemCallbackListIt it = apMap->mlstUseItemCallbacks.begin();
		for(; it != apMap->mlstUseItemCallbacks.end(); ++it)
		{
			cLuxUseItemCallback *pCallback = *it;
			mvUseItemCallbacks.push_back(*pCallback);
		}
	}

	/////////////////////
	//Timers
	{
		tLuxEventTimerListIt it = apMap->mlstTimers.begin();
		for(; it != apMap->mlstTimers.end(); ++it)
		{
			cLuxEventTimer *pTimer = *it;
			mlstTimers.push_back(*pTimer);
		}
	}

	/////////////////////////////////
	// Player callbacks
	{
		tLuxCollideCallbackList *pCallbackList = Interface<cLuxBase>::Get()->mpPlayer->GetCollideCallbackList();
		for(tLuxCollideCallbackListIt it = pCallbackList->begin(); it != pCallbackList->end(); ++it)
		{
			cLuxCollideCallback *pCallback = *it;
			cLuxCollideCallback_SaveData saveCallback;
			saveCallback.FromCallback(pCallback);

			mlstPlayerCollideCallbacks.push_back(saveCallback);
		}
	}

	/////////////////////////////////
	// Lights
	{
		for (iLight *pLight : pWorld->GetLights())
		{
			if(pLight->IsSaved() && pLight->GetEntityParent() == NULL && pLight->GetParent()==NULL)
			{
				cEngineLight_SaveData saveLight;
				saveLight.FromLight(pLight);

				mlstLights.push_back(saveLight);
			}
		}
	}

	/////////////////////////////////
	// Sounds
	{
		for (cSoundEntity *pSound : pWorld->GetSoundEntities())
		{
			if(	pSound->IsSaved() && pSound->GetEntityParent() == NULL && pSound->GetParent()==NULL)
			{
				cEngineSound_SaveData saveSound;
				saveSound.FromSound(pSound);

				mlstSounds.push_back(saveSound);
			}
		}
	}

	/////////////////////////////////
	// Particle systems
	{
		for (cParticleSystem *pPS : pWorld->GetParticleSystems())
		{
			if(	pPS->IsSaved() && pPS->GetEntityParent() == NULL && pPS->GetParent()==NULL && (pPS->IsDying()==false || pPS->IsActive()==false))// && pPS->GetUniqueID()<0)
			{
				cEnginePS_SaveData savePS;
				savePS.FromPS(pPS);

				mlstPS.push_back(savePS);
			}
		}
	}


	/////////////////////////////////
	// Connect and Collide Entities
	{
		for (iLuxEntity *pEntity : apMap->GetEntities())
		{
			eLuxEntityType entityType = pEntity->GetEntityType();
			bool bAddedToColliderAndConnectEntities=false;

			///////////////////////////////////
			//Full entity save
			{
				if(pEntity->GetFullGameSave())
				{
					iLuxEntity_SaveData *pSavedEntity = pEntity->CreateSaveData();
					pEntity->SaveToSaveData(pSavedEntity);
					mlstFullEntities.push_back(pSavedEntity);
					
					continue; //No need to save further stuff!
				}
			}
			
			///////////////////////////////////
			//Save collide callbacks or connections
			if(pEntity->HasCollideCallbacks() || pEntity->GetConnectionNum()>0)
			{
				cLuxSavedGameEntity *pSavedEnt = hplNew(cLuxSavedGameEntity, () );
				pSavedEnt->FromEntity(pEntity);
				mlstCollideAndConnectEntities.push_back(pSavedEnt);
				
				bAddedToColliderAndConnectEntities = true;
			}

			///////////////////////////////////
			//Full functions
			{
				// Look 
				if(pEntity->msLookAtCallback != "") 
					mlstEntityFunc_Look.push_back(cLuxSavedGameEntityFunc(pEntity->GetID(), pEntity->msLookAtCallback, pEntity->mbLookAtCallbackRemove));
				
				// Interact
				if(pEntity->msInteractCallback != "") 
					mlstEntityFunc_Interact.push_back(cLuxSavedGameEntityFunc(pEntity->GetID(), pEntity->msInteractCallback, pEntity->mbInteractCallbackRemove));

				// Callback
				if(pEntity->msCallbackFunc != "") 
					mlstEntityFunc_Callback.push_back(cLuxSavedGameEntityFunc(pEntity->GetID(), pEntity->msCallbackFunc, false));

				// State Change
				if(pEntity->msConnectionStateChangeCallback != "") 
					mlstEntityFunc_StateChange.push_back(cLuxSavedGameEntityFunc(pEntity->GetID(), pEntity->msConnectionStateChangeCallback, false));
			}

			///////////////////////////////////
			//Active
			if(pEntity->IsActive()==false)	mlstDisabledEntities.push_back(pEntity->GetID());
			
			
			///////////////////////////////////
			//Prop
			if(entityType == eLuxEntityType_Prop)
			{
				iLuxProp *pProp = static_cast<iLuxProp*>(pEntity);
				//////////////
				// If has attached prop (and is not yet added) add to collide and connect!
				if(	bAddedToColliderAndConnectEntities==false && 
					(pProp->HasAttachedProp() || pProp->GetInteractionConnectionNum()>0) )
				{
					cLuxSavedGameEntity *pSavedEnt = hplNew(cLuxSavedGameEntity, () );
					pSavedEnt->FromEntity(pEntity);
					mlstCollideAndConnectEntities.push_back(pSavedEnt);
				}
			}
		}
	}
}

//-----------------------------------------------------------------------

template <class T>
static void ListToSet(std::vector<T> &aList, std::set<T> &aSet)
{
	for(T &val : aList)
	{
		aSet.insert(val);
	}
}

template <class T>
static bool ExistsInSet(T aVar, std::set<T> &aSet)
{
	typename std::set<T>::iterator it = aSet.find(aVar);
    if(it == aSet.end()) return false;
	return true;
}

//-----------------------------------------------------------------------

void cLuxSavedGameMap::ToMap(cLuxMap *apMap)
{
	/////////////////////////////////
	// Init
	cWorld *pWorld = apMap->GetWorld();
	cLuxScriptState scriptState(mlstStates);
	if(scriptState.IsEmpty()==false) scriptState.DestroyMissingEntities(apMap);

	apMap->SetDisplayNameEntry(msDisplayNameEntry);

	/////////////////////
	//Vars
	apMap->mlNumberOfQuests = mlNumberOfQuests;
	apMap->mlTotalCompletionAmount = mlTotalCompletionAmount;
	apMap->mlCurrentCompletionAmount = mlCurrentCompletionAmount;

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
	

	/////////////////////
	//Script Vars
	{
		apMap->m_mapVars.clear();
		for(cLuxScriptVar& scriptVar : mlstVars)
		{
			apMap->m_mapVars.insert(tLuxScriptVarMap::value_type(scriptVar.msName, scriptVar));
		}
	}

	/////////////////////////////////
	// Use Item callbacks
	{
		STLDeleteAll(apMap->mlstUseItemCallbacks);
		for(size_t i=0; i<mvUseItemCallbacks.size(); ++i)
		{
			cLuxUseItemCallback *pCallback = hplNew(cLuxUseItemCallback, ());
			*pCallback = mvUseItemCallbacks[i];
			apMap->mlstUseItemCallbacks.push_back(pCallback);
		}
	}

	/////////////////////
	//Timers
	{
		STLDeleteAll(apMap->mlstTimers);
		for(cLuxEventTimer& savedTimer : mlstTimers)
		{
			cLuxEventTimer *pTimer = hplNew(cLuxEventTimer,());
			*pTimer = savedTimer;

			apMap->mlstTimers.push_back(pTimer);
		}

	}
	
	/////////////////////////////////
	// Saved connections and collision callbacks
	{
		for(cLuxSavedGameEntity *pSavedEnt : mlstCollideAndConnectEntities)
		{
			iLuxEntity *pEntity = apMap->GetEntityByID(pSavedEnt->mlID);
			if(pEntity==NULL)
			{
				HPL_Error("Game", false, "Saved entity with ID %d does not exist!", pSavedEnt->mlID);
				continue;
			}

			pSavedEnt->ToEntity(apMap, pEntity);
		}
	}

	/////////////////////////////////
	// Player collide callbacks
	{
		tLuxCollideCallbackList *pPlayerCallbackList = Interface<cLuxBase>::Get()->mpPlayer->GetCollideCallbackList();
		
		for(cLuxCollideCallback_SaveData& saveCallback : mlstPlayerCollideCallbacks)
		{
			cLuxCollideCallback *pCallback = hplNew(cLuxCollideCallback, ());

			saveCallback.ToCallback(apMap,Interface<cLuxBase>::Get()->mpPlayer , pCallback);
			pPlayerCallbackList->push_back(pCallback);
		}
	}


	/////////////////////////////////
	// Functions
	{

		///////////////////
		//Clear settings on not full game saved stuff
		for (iLuxEntity *pEntity : apMap->GetEntities())
		{
			if(pEntity->GetFullGameSave()) continue;

			pEntity->SetPlayerLookAtCallback("", false);
			pEntity->SetPlayerInteractCallback("", false);
			pEntity->SetCallbackFunc("");
			pEntity->SetConnectionStateChangeCallback("");
		}

		///////////////////
		//Look
		for(cLuxSavedGameEntityFunc& saveFunc : mlstEntityFunc_Look)
		{
			iLuxEntity *pEntity = apMap->GetEntityByID(saveFunc.mlID);
			if(pEntity)
				pEntity->SetPlayerLookAtCallback(saveFunc.msFunc, saveFunc.mbAutoRemove);
		}

		///////////////////
		//Interact
		for(cLuxSavedGameEntityFunc& saveFunc : mlstEntityFunc_Interact)
		{
			iLuxEntity *pEntity = apMap->GetEntityByID(saveFunc.mlID);
			if(pEntity)
				pEntity->SetPlayerInteractCallback(saveFunc.msFunc, saveFunc.mbAutoRemove);
		}

		///////////////////
		//Callback
		for(cLuxSavedGameEntityFunc& saveFunc : mlstEntityFunc_Callback)
		{
			iLuxEntity *pEntity = apMap->GetEntityByID(saveFunc.mlID);
			if(pEntity)
				pEntity->SetCallbackFunc(saveFunc.msFunc);
		}

		///////////////////
		//State change
		for(cLuxSavedGameEntityFunc& saveFunc : mlstEntityFunc_StateChange)
		{
			iLuxEntity *pEntity = apMap->GetEntityByID(saveFunc.mlID);
			if(pEntity)
				pEntity->SetConnectionStateChangeCallback(saveFunc.msFunc);
		}
	}

	/////////////////////////////////
	// Lights
	{
		for(cEngineLight_SaveData& saveLight : mlstLights)
		{
			// Lights without an id all have -1.
			iLight *pLight = saveLight.mlID != -1 ? pWorld->GetLightFromUniqueID(saveLight.mlID) : NULL;
			// A save from the other renderer backend may know the light only by name.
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
		for(cEngineSound_SaveData& saveSound : mlstSounds)
		{
			cSoundEntity *pSound;

			if(saveSound.mlID >=0)
				pSound = pWorld->GetSoundEntityFromUniqueID(saveSound.mlID);
			else
				pSound = pWorld->CreateSoundEntity(saveSound.msName, saveSound.msSoundDataName, saveSound.mbRemoveWhenOver);
			
			if(pSound)
			{
				saveSound.ToSound(pSound);	
			}
			else
			{
				HPL_Warning("Game", false, "Could not create or find sound '%s' of file '%s'",saveSound.msName.c_str(), saveSound.msSoundDataName.c_str());
			}
		}
	}

	/////////////////////////////////
	// Particle Systems
	{
		std::set<int> setSavedPS;

		///////////////////////////////
		//Iterate saved PS and either create or update
		for(cEnginePS_SaveData& savePS : mlstPS)
		{
			///////////////////////
			// PS add in editor
			if(savePS.mlID >=0)
			{
				cParticleSystem *pPS = pWorld->GetParticleSystemFromUniqueID(savePS.mlID);
				if(pPS)
				{
					savePS.ToPS(pPS);	
				}
				setSavedPS.insert(savePS.mlID);
			}
			///////////////////////
			// PS created by script
			else
			{
				cParticleSystem *pPS = pWorld->CreateParticleSystem(savePS.msName, savePS.msType, 1);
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

		///////////////////////////////
		//Iterate all particle systems and destroy those that where not saved (they must have been destroyed)
		for (cParticleSystem *pPS : pWorld->GetParticleSystems())
		{
			if(	pPS->IsSaved() && pPS->GetEntityParent() == NULL && pPS->GetParent()==NULL && pPS->GetUniqueID()>=0)
			{
				if(ExistsInSet(pPS->GetUniqueID(),setSavedPS)==false)
				{
					pPS->KillInstantly();
				}
			}
		}
	}

	
	/////////////////////////////////
	// Full Game Entities
	tLuxEntityList lstSetupEntities;
	{
		Interface<cLuxBase>::Get()->mpCurrentMapLoading = apMap;

		/////////////////////////////////////
		//Create (if needed) and Load data for entities
		for(iLuxEntity_SaveData *pSavedEntity : mlstFullEntities)
		{
			iLuxEntity *pEntity = apMap->GetEntityByID(pSavedEntity->mlID);

			if(pEntity==NULL)
			{
				pEntity = pSavedEntity->CreateEntity(apMap);
				// The saved file is gone (a Redux entity folded back into the retail
				// lamp): keep the map's same-named entity of the same kind.
				if(pEntity==NULL)
				{
					pEntity = apMap->GetEntityByName(pSavedEntity->msName);
					if(pEntity && static_cast<int>(pEntity->GetEntityType()) != pSavedEntity->mlEntityType) pEntity = NULL;
					if(pEntity) HPL_Warning("Game", false, "Saved entity '%s' could not be recreated from its file. Using the map's entity.", pSavedEntity->msName.c_str());
				}
			}
			else if(pEntity->GetID() != pSavedEntity->mlID && static_cast<int>(pEntity->GetEntityType()) != pSavedEntity->mlEntityType)
			{
				HPL_Warning("Game", false, "Saved entity '%s' is a different kind of entity on this renderer backend. Keeping its map state.", pSavedEntity->msName.c_str());
				continue;
			}

			if(pEntity)
			{
				pEntity->LoadFromSaveData(pSavedEntity);
				pEntity->SetSaveData(pSavedEntity);
				lstSetupEntities.push_back(pEntity);
			}
		}

		/////////////////////////////////////
		//Any full game entities that do NOT exist in save data must be removed
		for (iLuxEntity *pEntity : apMap->GetEntities())
		{
			if(pEntity->GetFullGameSave() && EntitySaveDataExists(pWorld, pEntity->GetID())==false)
			{
				apMap->DestroyEntity(pEntity);
			}
		}
		apMap->UpdateToBeDesotroyedEntities(false);

		Interface<cLuxBase>::Get()->mpCurrentMapLoading = NULL;
	}

	/////////////////////////////////
	// Entities setting
	{
		std::set<int> setDisabledEntities;
		ListToSet(mlstDisabledEntities, setDisabledEntities);
		
		
		for (iLuxEntity *pEntity : apMap->GetEntities())
		{
			int lID = pEntity->GetID();
			eLuxEntityType entityType = pEntity->GetEntityType();

			if(pEntity->GetFullGameSave())
			{
				continue;
			}
			
			///////////////////////////
			// Active
			if(ExistsInSet(lID, setDisabledEntities))
				pEntity->SetActive(false);
			else
				pEntity->SetActive(true);
		}
	}

	/////////////////////
	//Entities Setup
	{
		Interface<cLuxBase>::Get()->mpCurrentMapLoading = apMap;

		for(tLuxEntityListIt it = lstSetupEntities.begin(); it != lstSetupEntities.end(); ++it)
		{
			iLuxEntity *pEntity = *it;

			pEntity->SetupSaveData(pEntity->GetSaveData());
			// With script state the entity must not run before that is back.
			if(pEntity->IsActive() && scriptState.IsEmpty())
				pEntity->UpdateLogic(0.001f);
		}

		Interface<cLuxBase>::Get()->mpCurrentMapLoading = NULL;
	}

	if(scriptState.IsEmpty()==false)
	{
		apMap->UpdateToBeDesotroyedEntities(false);
		scriptState.LoadAll(apMap, false);
	}

}

//-----------------------------------------------------------------------

bool cLuxSavedGameMap::EntitySaveDataExists(cWorld *apWorld, int alID)
{
	for(iLuxEntity_SaveData *pSavedEntity : mlstFullEntities)
	{
		if(pSavedEntity->mlID == alID) return true;
	}
	return false;
}


//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SAVED MAP COLLECTION
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxSavedGameMapCollection::cLuxSavedGameMapCollection()
{
		
}

cLuxSavedGameMapCollection::~cLuxSavedGameMapCollection()
{
	for(cLuxSavedGameMap *pData : mlstMaps)
	{
		hplDelete( pData );
	}
	mlstMaps.clear();
}

//-----------------------------------------------------------------------

void cLuxSavedGameMapCollection::Reset()
{
	for(cLuxSavedGameMap *pData : mlstMaps)
	{
		hplDelete( pData );
	}
	mlstMaps.clear();
}

//-----------------------------------------------------------------------

void cLuxSavedGameMapCollection::SaveMap(cLuxMap *apMap)
{
	cLuxSavedGameMap *pSavedMap = GetSavedMap(apMap->GetName(), true);

	pSavedMap->DestroyAll();
	pSavedMap->FromMap(apMap);
	//cSerializeClass::SaveToFile(pSavedMap, cString::To16Char(apMap->GetName())+_W(".testsave"), "SavedMap");
}

//-----------------------------------------------------------------------

void cLuxSavedGameMapCollection::LoadMap(cLuxMap *apMap)
{
	cLuxSavedGameMap *pSavedMap = GetSavedMap(apMap->GetName(), false);
	if(pSavedMap==NULL) return;

	pSavedMap->ToMap(apMap);
}

//-----------------------------------------------------------------------

bool cLuxSavedGameMapCollection::MapExists(const tString& asName)
{
	for(cLuxSavedGameMap *pSaveMap : mlstMaps)
	{
		if(pSaveMap->msName == asName) return true;
	}
	return false;
}

//-----------------------------------------------------------------------

cLuxSavedGameMap* cLuxSavedGameMapCollection::GetSavedMap(const tString& asName, bool abCreateNew)
{
	//See if map exists and if so return.
	for(cLuxSavedGameMap *pSaveMap : mlstMaps)
	{
		if(pSaveMap->msName == asName) return pSaveMap;
	}

	if(abCreateNew==false) return NULL;

	//If not exist, create and return.
	cLuxSavedGameMap *pSaveMap = hplNew(cLuxSavedGameMap, () );
	mlstMaps.push_back(pSaveMap);
	return pSaveMap;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SERIALIZABLE
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxSavedGameEntity)

kSerializeVar(mlID, eSerializeType_Int32)

kSerializeClassContainer(mvAttachedProps, cLuxProp_AttachedProp, eSerializeType_Class)
kSerializeClassContainer(mvInteractConnections, iLuxInteractConnection_SaveData, eSerializeType_ClassPointer)
kSerializeClassContainer(mvConnections, cLuxEntityConnection_SaveData, eSerializeType_Class)
kSerializeClassContainer(mlstCollideCallbacks, cLuxCollideCallback_SaveData, eSerializeType_Class)

kEndSerialize()


//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxSavedGameEntityFunc)

kSerializeVar(mlID, eSerializeType_Int32)
kSerializeVar(msFunc, eSerializeType_String)
kSerializeVar(mbAutoRemove, eSerializeType_Bool)

kEndSerialize()

//-----------------------------------------------------------------------



kBeginSerializeBase(cLuxSavedGameMap)

kSerializeVar(msName, eSerializeType_String)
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

kSerializeClassContainer(mlstFullEntities, iLuxEntity_SaveData, eSerializeType_ClassPointer)

kSerializeClassContainer(mlstCollideAndConnectEntities, cLuxSavedGameEntity, eSerializeType_ClassPointer)

kSerializeClassContainer(mlstTimers, cLuxEventTimer, eSerializeType_Class)

kSerializeClassContainer(mlstVars, cLuxScriptVar, eSerializeType_Class)
kSerializeClassContainer(mvUseItemCallbacks, cLuxUseItemCallback, eSerializeType_Class)

kSerializeClassContainer(mlstPlayerCollideCallbacks, cLuxCollideCallback_SaveData, eSerializeType_Class)

kSerializeClassContainer(mlstLights, cEngineLight_SaveData, eSerializeType_Class)
kSerializeClassContainer(mlstSounds, cEngineSound_SaveData, eSerializeType_Class)
kSerializeClassContainer(mlstPS, cEnginePS_SaveData, eSerializeType_Class)

kSerializeClassContainer(mlstEntityFunc_Look, cLuxSavedGameEntityFunc, eSerializeType_Class)
kSerializeClassContainer(mlstEntityFunc_Interact, cLuxSavedGameEntityFunc, eSerializeType_Class)
kSerializeClassContainer(mlstEntityFunc_Callback, cLuxSavedGameEntityFunc, eSerializeType_Class)
kSerializeClassContainer(mlstEntityFunc_StateChange, cLuxSavedGameEntityFunc, eSerializeType_Class)

kSerializeVarContainer(mlstDisabledEntities, eSerializeType_Int32)

kSerializeClassContainer(mlstStates, cLuxSavedState, eSerializeType_Class)

kEndSerialize()

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxSavedGameMapCollection)

kSerializeClassContainer(mlstMaps,cLuxSavedGameMap, eSerializeType_ClassPointer)

kEndSerialize()


//-----------------------------------------------------------------------

