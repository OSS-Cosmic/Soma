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

#ifndef LUX_SAVED_GAME_H
#define LUX_SAVED_GAME_H

//----------------------------------------------

#include "LuxBase.h"
#include "LuxSavedEngineTypes.h"
#include "LuxSavedGameTypes.h"
#include "LuxEntity.h"
#include "LuxScriptState.h"

//----------------------------------------------


//----------------------------------------------

class iLuxEntity_SaveData;
class iLuxInteractConnection_SaveData;
class cLuxMap;

//----------------------------------------------

class cLuxSavedGameEntity : public iSerializable
{
	kSerializableClassInit(cLuxSavedGameEntity)
public:
	virtual ~cLuxSavedGameEntity();

	void FromEntity(iLuxEntity *apEntity);
	void ToEntity(cLuxMap *apMap, iLuxEntity *apEntity);

	int mlID;

	//Prop specfics:
	std::vector<cLuxProp_AttachedProp> mvAttachedProps;
	std::vector<iLuxInteractConnection_SaveData*> mvInteractConnections;

	//General
	std::vector<cLuxEntityConnection_SaveData> mvConnections;
	std::vector<cLuxCollideCallback_SaveData> mlstCollideCallbacks;
};

//----------------------------------------------

class cLuxSavedGameEntityFunc : public iSerializable
{
	kSerializableClassInit(cLuxSavedGameEntityFunc)
public:
	cLuxSavedGameEntityFunc() {}
	cLuxSavedGameEntityFunc(int alID, const tString& asFunc, bool abAutoRemove) : mlID(alID), msFunc(asFunc), mbAutoRemove(abAutoRemove){}

	int mlID;
    tString msFunc;	
	bool mbAutoRemove;
};

//----------------------------------------------


class cLuxSavedGameMap : public iSerializable
{
	kSerializableClassInit(cLuxSavedGameMap)
public:	
	cLuxSavedGameMap();
	~cLuxSavedGameMap();

	void DestroyAll();

	void FromMap(cLuxMap *apMap);
	void ToMap(cLuxMap *apMap);
	
	tString msName;
	tString msDisplayNameEntry;

	int mlNumberOfQuests;
	int mlTotalCompletionAmount;
	int mlCurrentCompletionAmount;

	bool mbSkyBoxActive;
	tString msSkyboxTexture;
	cColor mSkyBoxColor;

	bool mbFogActive;
	bool mbFogCulling;
	float mfFogStart;
	float mfFogEnd;
	float mfFogFalloffExp;
	cColor mFogColor;

	std::vector<iLuxEntity_SaveData*> mlstFullEntities;
	
	std::vector<cLuxSavedGameEntity*> mlstCollideAndConnectEntities;

	std::vector<cEngineLight_SaveData> mlstLights;
	std::vector<cEngineSound_SaveData> mlstSounds;
	std::vector<cEnginePS_SaveData> mlstPS;

	std::vector<cLuxEventTimer> mlstTimers;

	std::vector<cLuxScriptVar> mlstVars;
	std::vector<cLuxUseItemCallback> mvUseItemCallbacks;

	std::vector<cLuxCollideCallback_SaveData> mlstPlayerCollideCallbacks;
	
	std::vector<cLuxSavedGameEntityFunc> mlstEntityFunc_Look;
	std::vector<cLuxSavedGameEntityFunc> mlstEntityFunc_Interact;
	std::vector<cLuxSavedGameEntityFunc> mlstEntityFunc_Callback;
	std::vector<cLuxSavedGameEntityFunc> mlstEntityFunc_StateChange;

    std::vector<int> mlstDisabledEntities;

	/** Script state of the map and its full game save entities. */
	tLuxSavedStateList mlstStates;
private:
	bool EntitySaveDataExists(cWorld *apWorld, int alID);
};

//----------------------------------------------

class cLuxSavedGameMapCollection : public iSerializable
{
	kSerializableClassInit(cLuxSavedGameMapCollection)
public:	
	cLuxSavedGameMapCollection();
	~cLuxSavedGameMapCollection();

	void Reset();

	void SaveMap(cLuxMap *apMap);
	void LoadMap(cLuxMap *apMap);

	bool MapExists(const tString& asName);
	
	cLuxSavedGameMap* GetSavedMap(const tString& asName, bool abCreateNew);
	
public:
	std::vector<cLuxSavedGameMap*> mlstMaps;
};

//----------------------------------------------


#endif // LUX_SAVED_GAME_H
