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

#ifndef LUX_MAP_H
#define LUX_MAP_H

namespace hpl { class IReflection; }

#include <set>

//----------------------------------------------

#include "LuxBase.h"
#include "sound/SoundEvent.h"

#include "LuxSoundscapeLayers.h"

struct cLuxSoundscapeRoom
{
	int id;
	cLuxSoundscapeLayer layer;
	tString background;
	float volume, fadeIn, transitionSpeed, spotIn, spotOut;
	tStringVec inside, outside;
	tString prefix; //part of the player's footstep sound names
	int prefixPriority;
	int reverb = -1; //preset, -1 if the area leaves the reverb alone
	int reverbPriority = 0;
	float reverbAmount = 1, reverbFade = 1;
};

//----------------------------------------------

class cLuxNode_Pos;
class cLuxNode_PlayerStart;
class cLuxLampLightConnection;

typedef std::multimap<tString,cLuxNode_Pos*> tLuxPosNodeMap;
typedef tLuxPosNodeMap::iterator tLuxPosNodeMapIt;

typedef std::multimap<tString,cLuxNode_PlayerStart*> tLuxPlayerStartMap;
typedef tLuxPlayerStartMap::iterator tLuxPlayerStartMapIt;


typedef std::vector<cLuxLampLightConnection*> tLuxLampLightConnectionList;
typedef tLuxLampLightConnectionList::iterator tLuxLampLightConnectionListIt;

//----------------------------------------------
class cLuxMap;

class cLuxDissolveEntity
{
public:
	cLuxDissolveEntity(cLuxMap *apMap);
	~cLuxDissolveEntity();

	cLuxMap *mpMap;
	cMeshEntity *mpEntity;
	float mfFadeSpeed;
	float mfAlpha;
};

typedef std::vector<cLuxDissolveEntity*> tLuxDissolveEntityList;
typedef tLuxDissolveEntityList::iterator tLuxDissolveEntityListIt;

//----------------------------------------------

class cLuxMap
{
friend class cLuxDissolveEntity;
friend class cLuxSavedMap;
friend class cLuxScriptState;
friend class cLuxSavedGameMap;
public:	
  static void Reflect(hpl::IReflection& context);
	cLuxMap(const tString& asName);
	~cLuxMap();

	const tString& GetName(){ return msName;}
	const tString& GetFileName(){ return msFileName;}

	void SetDisplayNameEntry(const tString& asEntry){ msDisplayNameEntry = asEntry;}
	const tString& GetDisplayNameEntry(){ return msDisplayNameEntry;}

	bool LoadFromFile(const tString & asFile, bool abLoadEntities);
	
	void AfterWorldLoadEntitySetup();
	
	void OnEnter(bool abRunScript, bool abFirstTime);
	void OnLeave(bool abRunScript);
	void AddSoundscape(const cLuxSoundscapeRoom& room) { mvRooms.push_back(room); }
	/** Footstep variant ("small_room") of the soundscape areas the player stands in; empty for none. */
	const tString& GetCurrentSoundPrefix(){ return msSoundPrefix;}
	
	void Update(float afTimeStep);
	/** Runs after the physics step: puts attached props and areas where their parents are now. */
	void PostUpdate(float afTimeStep);

	void RunScript(const tString& asCommand);
	void RunTimer(const tString& asTimerFunc, const tString& asTimerName);
	void RunUpdateCallback(float afTimeStep);
	bool RecompileScript(tString *apOutput);

	/**
	 * SOMA (HPL3) map scripts define "class cScrMap : iScrMap". When present it is
	 * instantiated, given this map through SetupBaseInterface;
	 * script commands then call its methods. Returns false for Amnesia scripts.
	 */
	bool SetupScriptClass();
	/**
	 * Runs the script class' Setup(). Called once the map is current and has been
	 * entered: scripts set world and effect state here, and leaving the previous
	 * map clears the effects.
	 */
	void RunSetup();
	bool HasScriptClass(){ return mbScriptClass;}
	iScript* GetScript(){ return mpScript.Get();}

	// Ray length for player focus picking (retail cLuxMap +0xf4, default 3).
	float GetMaxInteractDistance(){ return mfMaxInteractDistance;}
	void SetMaxInteractDistance(float afX){ mfMaxInteractDistance = afX;}
	tLuxEntityList& GetEntityList(){ return mlstEntities;}
	/** Calls cScrMap::OnAction(int, bool) if the map script has a class. */
	void RunScriptAction(int alAction, bool abPressed);
	/** Calls cScrMap::OnGui(float) if the map script has a class. */
	void RunScriptOnGui(float afTimeStep);
	/** Calls the map script function "void asFunc(const tString&in, float)" (prop OnGui functions). */
	bool RunScriptPropGui(const tString& asFunc, const tString& asEntity, float afTimeStep);
	void RunScriptVariableUpdate(float afFrameTime);
	void RunScriptMethodFloat(const char* asDecl, float afX);
	/** Runs "void Func()" on the map's script class; safe while the map script is running. */
	bool RunScriptMethodVoidNested(const tString& asDecl);

	void OnRenderSolid(DebugDraw* apDebugDraw);
	
	cWorld* GetWorld(){ return mpWorld; }
	iPhysicsWorld* GetPhysicsWorld(){ return mpPhysicsWorld; }

	void PlacePlayerAtStartPos(const tString& asPosName);

	void CreateEntity(const tString& asName, const tString& asFile, const cMatrixf& a_mtxTransform, const cVector3f& avScale);

	/**
	 * This also destroys timer and light connections
	 */
	void DestroyAllEntities();

	void AddEntity(iLuxEntity *apEntity);

	/**
	 * Do not call this when IsDeletingAllWorldEntities is true!
	 */
	void DestroyEntity(iLuxEntity *apEntity);
	iLuxEntity *GetEntityByName(const tString& asName, eLuxEntityType aType=eLuxEntityType_LastEnum, int alSubType=-1);
	iLuxEntity *GetEntityByID(int alID, eLuxEntityType aType=eLuxEntityType_LastEnum, int alSubType=-1);
	/** Appends every entity whose name matches asPattern ('*' any run, '?' one character). */
	void GetEntityArray(const tString& asPattern, std::vector<iLuxEntity*>& avOutEntities);
	static bool NameMatches(const char *apPattern, const char *apName);
	iLuxEntity *GetLatestEntity(){ return mpLatestAddedEntity;}
	bool GetIsUnderwater() const { return mbIsUnderwater; }
    void SetIsUnderwater(bool active) { mbIsUnderwater = active; }

	/** Collide flags for bodies: "+name" is a group, "-name" collides with everything but that group. */
	unsigned int GetCollideFlag(const tString& asGroupName);
	/** Static bodies loaded with the map get their group when all entities exist. */
	void AddStaticCollideGroup(const tString& asGroupName, const std::vector<iPhysicsBody*>& avBodies);
	void SetPlayerTerrainCollision(bool abX);
	bool GetPlayerTerrainCollision() const { return mbPlayerTerrainCollision; }
    void ResetLatestEntity(){ mpLatestAddedEntity=NULL;}
	bool EntityExists(iLuxEntity *apEntity);
	bool EntityWasDestroyed() const { return mbEntityWasDestroyed; }
	/** Logic updates this map has run, and the seconds since such a stamp. */
	int GetTimeStamp() const { return mlTimeStamp; }
	float GetElapsedTime(int alTimeStamp) const;
	const tLuxEntityList &GetEntities() const;
	/** Lets every sound listener near avPosition react to a sound. */
	void BroadcastSoundHeardEvent(const tString& asName, const cVector3f& avPosition, float afRadius, int alPrio, bool abPhysicsObject);

    void DestroyAllRopes();

	iPhysicsBody* GetBodyFromEntityBodyIdPair(const cLuxIdPair &aIdPair);

	bool CheckCollision(iLuxCollideCallbackContainer *apCollider1, iLuxCollideCallbackContainer* apCollider2);

	void AddPlayerStart(cLuxNode_PlayerStart *apNode);
	cLuxNode_PlayerStart *GetPlayerStart(const tString & asName);
	cLuxNode_PlayerStart *GetFirstPlayerStart();
	int GetPlayerStartNodeNum(){ return (int)mvPlayerStartNodes.size();}
	cLuxNode_PlayerStart *GetPlayerStartNode(int alIdx){ return mvPlayerStartNodes[alIdx];}

	void AddPosNode(cLuxNode_Pos *apNode);
	cLuxNode_Pos *GetPosNode(const tString & asName);

	void SetCheckPoint(const tString& asName, const tString& asStartPos, const tString& asCallback);
	void LoadCheckPoint();
    
	void AddUseItemCallback(	const tString& asName, const tString& asItem, const tString& asEntity,
								const tString& asFunction, bool abAutoCallback);
	void RemoveUseItemCallback( const tString& asName);

	/**
	 * if asName is not "" it can be used as a safty check so it really is the correct callback that is destroyed!
	 */
	void RemoveUseItemCallback( cLuxUseItemCallback * apCallback, const tString& asName="");
	cLuxUseItemCallback* GetUseItemCallback(const tString& asItem, const tString& asEntity);

	void AddTimer(const tString& asName, float afTime, const tString& asFunction);
	void RemoveTimer(const tString& asName);
	void SetTimerPaused(const tString& asName, bool abPaused);
	void RestartCurrentTimer(float afNewTime=-1);
	cLuxEventTimer* GetTimer(const tString& asName);
	const tLuxEventTimerList& GetTimers() const { return mlstTimers;}
	// The timer whose callback is running goes first, then the others; logs an error if there is none.
	cLuxEventTimer* GetTimerForUserVar(const tString& asName);
	
	void AddDissolveEntity(cMeshEntity *apMeshEntity, float afTime);
	/** HPL3 cLux_PreloadEntity: keeps the .ent's mesh loaded while this map exists. */
	void PreloadEntity(const tString &asFile);

	// alType: eLuxLampLightConnectionType (LuxProp.h)
	cLuxLampLightConnection* AddLampLightConnection(iLuxProp *apProp, iLight *apLight, float afAmount, bool abUseOnColor, bool abUseSpec, int alType = 0);
	cLuxLampLightConnection* GetLampLightConnection(iLight *apLight);

	cLuxScriptVar* GetVar(const tString &asName);

	bool IsDeletingAllWorldEntities(){ return mbDeletingAllWorldEntities;}

	//////////////////////////
	// Properties	
	void SetNumberOfQuests(int alX){mlNumberOfQuests = alX;}
	int GetNumberOfQuests(){ return mlNumberOfQuests;}

	
	
private:
	void UpdateSoundscapes(float dt);
	void UpdateSoundPrefix();
	void UpdateReverb();
	bool GetRoomContains(const cLuxSoundscapeRoom& aRoom, const cVector3f& avPos);
	void StopSoundscapes();
	struct Background {
		iSoundEvent* event = nullptr;
		float volume = 0, target = 0, rate = 0;
	};
	struct SoundscapeLevel {
		Background background;
		tString name; // of the background sound, with its volume and fade time
		float volume = 0, fadeTime = 0;
		tStringVec inside, outside;
		float spotIn = 0, spotOut = 0;
	};
	void UpdateInsideRooms();
	void SetSoundscapeLevel(SoundscapeLevel &level, const cLuxSoundscapeRoom *room, float parentVolume, const cVector3f &listener);
	std::vector<cLuxSoundscapeRoom> mvRooms;
	std::vector<int> mvInsideRooms;
	std::array<SoundscapeLevel, glLuxSoundscapeLevels> mvSoundscapeLevels;
	tLuxSoundscapePick mSoundscapePick = {-1, -1, -1, -1};
	std::vector<Background> mvOldBackgrounds; // fading out
	std::set<tString> mMissingSounds;
	tString msSoundPrefix;

	int GetFreeEntityID();

	void UpdateToBeDesotroyedEntities(bool abUseCallbacks);
	void UpdateTimers(float afTimeStep);
	void UpdateDissolveEntities(float afTimeStep);
	void UpdateLampLightConnections(float afTimeStep);
	void UpdateCheckCommentaryIconActive(float afTimeStep);

	tString msName;
	tString msFileName;

	tString msDisplayNameEntry;

	bool mbUpdatingTimers;
	std::set<cLuxEventTimer*> msetPausedTimers;
	std::map<cLuxEventTimer*, float> mmapTimerIntervals;
	cLuxEventTimer* mpCurrentTimer = NULL;

	bool mbDeletingAllWorldEntities;
	
	cEngine *mpEngine;
	cWorld *mpWorld;
	iPhysicsWorld *mpPhysicsWorld;

	SharedResourceHandle<iScript> mpScript;
	bool mbScriptClass = false;
	float mfMaxInteractDistance = 3.0f;


	int mlNumberOfQuests;
	int mlTotalCompletionAmount;
	int mlCurrentCompletionAmount;

	bool mbCommentaryIconsActive;

	tString msCheckPointName;
	tString msCheckPointStartPos;
	tString msCheckPointCallback;
	int mlCheckPointCount;
	tString msCheckPointMusic;
	int mlCheckPointMusicPrio;
	bool mbCheckPointMusicResume;
	float mfCheckPointMusicVolume;

	tLuxEventTimerList mlstTimers;

	tLuxScriptVarMap m_mapVars;
	
	tLuxEntityNameMap m_mapEntitiesByName;
	tLuxEntityIDMap m_mapEntitiesByID;
	tLuxEntityList mlstEntities;
	tLuxEntityList mlstToBeDestroyedEntities;
	bool mbEntityWasDestroyed = false;
	int mlTimeStamp = 0; // Updates run so far, saved with the map
	bool mbIsUnderwater = false;
	bool mbPlayerTerrainCollision = true;
	std::map<tString, unsigned int> m_mapCollideGroups;
	std::vector<std::pair<tString, std::vector<iPhysicsBody*>>> mvStaticCollideGroups;
	void ApplyStaticCollideGroups();
	iLuxEntity *mpLatestAddedEntity;

	tLuxPlayerStartMap m_mapPlayerStartNodes;
	std::vector<cLuxNode_PlayerStart*> mvPlayerStartNodes;

	tLuxPosNodeMap m_mapPosNodes;

	tLuxUseItemCallbackList mlstUseItemCallbacks;

	tLuxDissolveEntityList mlstDissolveEntities;

	tLuxLampLightConnectionList mlstLampLightConnections;

	std::vector<cMesh*> mvPreloadedMeshes;
	tStringSet msetPreloadedEntities;
};

//----------------------------------------------


#endif // LUX_MAP_H
