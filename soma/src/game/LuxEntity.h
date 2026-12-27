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

#ifndef LUX_ENTITY_H
#define LUX_ENTITY_H

namespace hpl { class IReflection; }

//----------------------------------------------

#include "LuxBase.h"
#include "LuxEntityMessage.h"
#include <functional>

//----------------------------------------------

class iLuxEntity;
class iLuxEntityComponent;

//----------------------------------------------

class cLuxEntityConnection;

class cLuxEntityConnection_SaveData : public iSerializable
{
	kSerializableClassInit(cLuxEntityConnection_SaveData)
public:
	void FromConnection(cLuxEntityConnection *apConnection);
	void ToConnection(cLuxEntityConnection *apConnection, cLuxMap *apMap);

	tString msName;
	int mlEntityId;
	bool mbInvertStateSent;
	int mlStatesUsed;
	tString msCallbackFunc;
};

//----------------------------------------------

class iLuxEntity_SaveData : public iSerializable
{
	kSerializableClassInit(iLuxEntity_SaveData)
public:
	virtual ~iLuxEntity_SaveData(){}

	tString msName;
	bool mbActive;
	bool mbFullGameSave;
	int mlEntityType;
	int mlID;

	float mfMaxFocusDistance;

	bool mbInteractionDisabled;

	int mlParentType;
	int mlParentId;
	tString msParentName;

	tString msCallbackFunc;
	tString msConnectionStateChangeCallback;
	bool mbCollideCallbackSetup = false;

	tString msInteractCallback;
	bool mbInteractCallbackRemove;

	tString msLookAtCallback;
	bool mbLookAtCallbackRemove;
	bool mbIsLookedAt;
	bool mbLookAtCheckCenter = true;
	bool mbLookAtCheckRay = true;
	float mfLookAtMaxDistance = -2; // -2: save from before these were stored
	float mfLookAtDelay = 0;
	float mfLookAtDelayCount = -1;

	std::vector<cLuxEntityConnection_SaveData> mvConnections;
	std::vector<cLuxCollideCallback_SaveData> mlstCollideCallbacks;

	virtual iLuxEntity* CreateEntity(cLuxMap *apMap)=0;
};

//----------------------------------------------

class cLuxEntityConnection
{
friend class cLuxEntityConnection_SaveData;
public:
	cLuxEntityConnection(){}
	cLuxEntityConnection(const tString& asName, iLuxEntity *apEntity, bool abInvertStateSent, int alStatesUsed, const tString& asCallbackFunc) 
		: msName(asName), mpEntity(apEntity), mbInvertStateSent(abInvertStateSent), mlStatesUsed(alStatesUsed), msCallbackFunc(asCallbackFunc) {}

	const tString& GetName(){ return msName; }

	iLuxEntity* GetEntity(){ return mpEntity; }

	bool GetInvertStateSent(){ return mbInvertStateSent;}
	int GetStateUsed(){ return mlStatesUsed;}

	const tString& GetCallbackFunc(){ return msCallbackFunc; }

private:
	tString msName;
	iLuxEntity *mpEntity;
	bool mbInvertStateSent;
	int mlStatesUsed;
	tString msCallbackFunc;
};

//----------------------------------------------

class cLuxMap;
class cLuxEntityScript;

class cLuxStateArchive;

class iLuxEntity : public iLuxCollideCallbackContainer
{
friend class cLuxMap;
friend class cLuxSavedGameEntity;
friend class cLuxSavedGameMap;
public:	
  static void Reflect(hpl::IReflection& context);
	iLuxEntity(const tString &asName, int alID, cLuxMap *apMap,eLuxEntityType aEntityType);
	virtual ~iLuxEntity();

	//////////////////
	// General
	void UpdateLogic(float afTimeStep);

	virtual void OnRenderSolid(DebugDraw* apDebugDraw){}

	virtual bool CanInteract(iPhysicsBody *apBody)=0;
	virtual bool OnInteract(iPhysicsBody *apBody, const cVector3f &avPos)=0;
	
	virtual void AfterWorldLoad(){}
	virtual void OnMapEnter(){}

	virtual void InFocusDraw(cGuiSet *apGuiSet,float afFrameTime){}

	//////////////////
	// Action
	cSoundEntity* PlaySound(const tString& asName, const tString& asFile, bool abRemoveWhenDone, bool abAttach);

	void RunCallbackFunc(const tString& asType);
	void RunInteractCallbackFunc();

	virtual void GiveDamage(float afAmount, int alStrength)=0;

	//////////////////
	// Properties
	eLuxEntityType GetEntityType()const{ return mEntityType;}
	
	const tString& GetName()const{ return msName;}
	int GetID(){ return mlID;}

	void SetActive(bool abX);
	bool IsActive(){ return mbActive;}

	cLuxMap *GetMap(){ return mpMap;}

	void SetFullGameSave(bool abX){ mbFullGameSave=abX;}
	bool GetFullGameSave(){ return mbFullGameSave;}

	void SetIsSaved(bool abX){ mbIsSaved = abX;}
	bool IsSaved(){ return mbIsSaved;}
	bool GetDestroyMe(){ return mbDestroyMe;}

	/** Retail iLuxEntity::BlocksLineOfSight: "true"/"always", "false"/"off" or "MaterialBased". */
	eLuxBlocksLineOfSight GetBlocksLineOfSight() const { return mBlocksLineOfSight; }
	void SetBlocksLineOfSight(const tString& asValue);

	void SetInteractionDisabled(bool abX){ mbInteractionDisabled = abX; }
	bool GetInteractionDisabled(){ return mbInteractionDisabled; }

	/** HPL3 entity parent (eParentType in script/base/Base_Types.hps, -1 = none), set by e.g. Area_Sticky. */
	void SetupParent(int alType, int alId, const tString& asName){ mlParentType = alType; mlParentId = alId; msParentName = asName; }
	int GetParentType() const { return mlParentType; }
	int GetParentId() const { return mlParentId; }
	const tString& GetParentName() const { return msParentName; }

	float GetMaxFocusDistance(){ return mfMaxFocusDistance;}
	void SetMaxFocusDistance(float afX){ mfMaxFocusDistance = afX;}
	bool HasPlayerInteractCallback() const { return msInteractCallback != ""; }
	/** Sends alState to the connected entities (HPL3 ChangeConnectionState). */
	void SendConnectionStateChange(int alState){ ConnectionStateChange(alState); }
	virtual eLuxFocusCrosshair GetFocusCrosshair(iPhysicsBody *apBody, const cVector3f &avPos)=0;

	void SetCustomFocusCrossHair(eLuxFocusCrosshair aX){ mCustomFocusCrossHair = aX;}

	virtual tWString GetFocusText(){ return _W("");}

	virtual iEntity3D* GetAttachEntity()=0;

	virtual cMeshEntity* GetMeshEntity(){ return NULL; }

	//////////////////
	// HPL3 script object (SOMA entity types); NULL for plain entities. Owned.
	void SetScriptComponent(cLuxEntityScript *apScript);
	cLuxEntityScript* GetScriptComponent() const { return mpScriptComponent; }
	void PostUpdateLogic(float afTimeStep);
	/** Sends a message to the entity's own script. Queued: delivered at the end of
	 * the next UpdateLogic, dropped if the entity is turned off before that. */
	void BroadcastMessage(const cLuxEntityMessage& aMessage){ mvMessages.push_back(aMessage); }
	/** Runs aCall with the entity's script after its messages, for script queries
	 * that answer through a callback method. Same rules as BroadcastMessage. */
	void QueueScriptCall(std::function<void(cLuxEntityScript&)> aCall){ mvScriptCalls.push_back(std::move(aCall)); }
 void AddComponent(iLuxEntityComponent* component);
 const std::vector<iLuxEntityComponent*>& GetComponents() const { return mvComponents; }
 // Returns the entity's existing component of type T, or creates and adds one.
 template<class T> T* GetOrCreateComponent() {
  for (auto* c : mvComponents)
   if (auto* found = dynamic_cast<T*>(c)) return found;
  auto* c = new T(this);
  AddComponent(c);
  return c;
 }
private:
 std::vector<iLuxEntityComponent*> mvComponents;
	void DeliverMessages();
	std::vector<cLuxEntityMessage> mvMessages;
	std::vector<std::function<void(cLuxEntityScript&)>> mvScriptCalls;
public:

	void SetCallbackFunc(const tString& asFunc){ msCallbackFunc = asFunc;}
	void SetConnectionStateChangeCallback(const tString& asFunc){ msConnectionStateChangeCallback = asFunc;}

	void SetPlayerInteractCallback(const tString &asCallbackFunc, bool abRemoveWhenInteracted);
	void SetPlayerLookAtCallback(const tString &asCallbackFunc, bool abRemoveWhenLookedAt);
	// What counts as looking at the entity: the centre of the screen must be on
	// it, nothing may be in the way, how near (0 or less: no limit), how long.
	void SetPlayerLookAtChecks(bool abCenterOfScreen, bool abRayIntersection, float afMaxDistance, float afDelay);
	bool IsLookedAtByPlayer(){ return mbIsLookedAt; }
	/** Keeps IsLookedAtByPlayer up to date without a callback. */
	void SetForceLookAtCheck(bool abX){ mbForceLookAtCheck = abX; }

	void AddCollideCallbackParent(iLuxCollideCallbackContainer* apCallback);
	void RemoveCollideCallbackParent(iLuxCollideCallbackContainer* apCallback);
	
	//////////////////
	// Connection
	int GetConnectionNum(){ return (int)mvConnections.size();}
	cLuxEntityConnection *GetConnection(int lIdx){ return mvConnections[lIdx];}
	void AddConnection(const tString& asName, iLuxEntity *apEntity, bool abInvertStateSent, int alStatesUsed, const tString &asCallbackFunc);
	/** HPL3 instance vars ConnectedEntity (comma list, '*' wildcards), ConnectedEntityInvertState
	 * and ConnectedEntityStatesUsed. Read by the entity loaders. */
	void LoadEntityConnectionVars(cResourceVarsObject *apInstanceVars);
	/** HPL3 instance vars CC_Entities / CC_Funcs (collide callbacks set in the editor). */
	void SetCollideCallbackVars(const tString &asEntities, const tString &asFuncs);
	/** Connects to the entities named by ConnectedEntity (retail iLuxEntity::SetupEntityConnection).
	 * Call once every map entity exists. */
	void SetupEntityConnection();
	/** Registers the CC_Entities / CC_Funcs callbacks (retail iLuxEntity::SetupCollideCallbacks).
	 * Run lazily on the first update, once the map is current: map changes clear the
	 * player's callbacks after the new map has loaded. */
	void SetupCollideCallbacks();

	////////////////
	// Debug
	virtual float DrawDebug(cGuiSet *apSet,iFontData *apFont,float afStartY){ return afStartY;}

		
	//////////////////////
	//Save data stuff
	void SetSaveData(iLuxEntity_SaveData *apData){ mpSaveData = apData;}
	iLuxEntity_SaveData *GetSaveData(){ return mpSaveData;}

	virtual iLuxEntity_SaveData* CreateSaveData()=0;
	virtual void SaveToSaveData(iLuxEntity_SaveData* apSaveData);
	virtual void LoadFromSaveData(iLuxEntity_SaveData* apSaveData);
	virtual void SetupSaveData(iLuxEntity_SaveData *apSaveData);
	/** What the save data classes do not hold: attachments, agent state ... (LuxScriptState.cpp). */
	virtual void SerializeState(cLuxStateArchive &ar) {}

protected:
	void UpdateCheckCollideCallback(float afTimeStep);
	void UpdatePlayerLookAt(float afTimeStep);
	bool mbForceLookAtCheck = false;
	void ConnectionStateChange(int alState);

	/////////////////
	//Virtual methods
	virtual void OnConnectionStateChange(iLuxEntity *apEntity, int alState)=0;
	virtual void OnUpdate(float afTimeStep)=0;
	/** Scripted movement, run before collide callbacks so they see the new position. */
	virtual void UpdateScriptedMovement(float afTimeStep){}
	virtual void BeforeEntityDestruction(){}
	virtual void OnSetActive(bool abX){}

	/////////////////
	//Helper methods
	void PreloadEntityModel(const tString &asFile);
public:
	/** Loads the mesh named by an .ent file (held by the mesh manager until destroyed). NULL on failure. */
	static cMesh* LoadEntityModelMesh(const tString &asFile);
protected:
	bool CollidesWithPlayer();

	tString msName;
	bool mbFullGameSave;
	bool mbActive;
	bool mbIsSaved;
	int mlID;

	bool mbInteractionDisabled;
	eLuxBlocksLineOfSight mBlocksLineOfSight = eLuxBlocksLineOfSight_MaterialBased;

	int mlParentType;
	int mlParentId;
	tString msParentName;

	tLuxCollideCallbackContainerList mlstCollideCallbackParents;

	tString msCallbackFunc;
	tString msConnectionStateChangeCallback;

	tStringVec mvConnectedEntityNames;
	// HPL3 map collide callbacks: CC_Entities (children, '*' wildcards) paired with CC_Funcs.
	tStringVec mvCCEntities;
	tStringVec mvCCFuncs;
	bool mbCollideCallbackSetup = false;
	bool mbConnectedEntityInvertState = false;
	int mlConnectedEntityStatesUsed = 0;

	tString msInteractCallback;
	bool mbInteractCallbackRemove;

	tString msLookAtCallback;
	bool mbLookAtCallbackRemove;
	float mfLookAtCount;
	bool mbIsLookedAt;
	bool mbLookAtCheckCenter = true;
	bool mbLookAtCheckRay = true;
	float mfLookAtMaxDistance = -1;
	float mfLookAtDelay = 0;
	float mfLookAtDelayCount = -1; // time left before the callback, below 0 when not counting

	float mfMaxFocusDistance;

	eLuxFocusCrosshair mCustomFocusCrossHair;

	cLuxMap *mpMap;

	bool mbDestroyMe;
	
	iLuxEntity_SaveData *mpSaveData;

public:
	/** The movement that takes an attachment parent from a_mtxPrev to a_mtxNew, in world space. */
	static cMatrixf GetAttachmentMovement(const cMatrixf &a_mtxNew, const cMatrixf &a_mtxPrev);
protected:

	cLuxEntityScript *mpScriptComponent;

	std::vector<cMesh*> mvPreloadedMeshes;
	std::vector<cLuxEntityConnection*> mvConnections;

private:
	eLuxEntityType mEntityType;

	void DestroyMe(){ mbDestroyMe = true;}
};

//----------------------------------------------


#endif // LUX_ENTITY_H
