#include "LuxEntityComponent.h"
#include "system/Trace.h"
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

#include "LuxEntity.h"
#include "LuxEntityScript.h"

#include "LuxMap.h"
#include "LuxPlayer.h"
#include "LuxMapHelper.h"

#include <tinyxml2.h>
#include "resources/XmlHelper.h"
#include "resources/Resources.h"

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

iLuxEntity::iLuxEntity(const tString &asName, int alID, cLuxMap *apMap, eLuxEntityType aEntityType) : iLuxCollideCallbackContainer()
{
	msName = asName;
	mpMap = apMap;
	mpScriptComponent = NULL;
	mEntityType = aEntityType;
	mlID = alID;
	mbActive = true;
	mbFullGameSave = false;

	msCallbackFunc = "";
	msConnectionStateChangeCallback = "";

	mfMaxFocusDistance = 2.0f;

	mbDestroyMe = false;
	mbIsSaved = true;

	mCustomFocusCrossHair = eLuxFocusCrosshair_Default;

	msInteractCallback = "";
	mbInteractCallbackRemove = true;

	msLookAtCallback = "";
	mbLookAtCallbackRemove = true;
	mfLookAtCount =0;
	mbIsLookedAt = false;

	mbInteractionDisabled = false;

	mlParentType = -1;
	mlParentId = -1;
}

//-----------------------------------------------------------------------

iLuxEntity::~iLuxEntity()
{
	for(auto* component: mvComponents) delete component;
 mvComponents.clear();
 if(mpScriptComponent){ hplDelete(mpScriptComponent); mpScriptComponent = NULL; }

	for(size_t i=0; i<mvPreloadedMeshes.size();++i)
	{
		Interface<cEngine>::Get()->GetResources()->GetMeshManager()->Destroy(mvPreloadedMeshes[i]);
	}

	tLuxCollideCallbackContainerListIt it = mlstCollideCallbackParents.begin();
	for(; it != mlstCollideCallbackParents.end(); ++it)
	{
		iLuxCollideCallbackContainer *pParent = *it;
		pParent->RemoveCollideCallbackInstantly(this);
	}

	STLDeleteAll(mvConnections);

	DestroyCollideCallbacks();
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void iLuxEntity::UpdateLogic(float afTimeStep)
{	
	//////////////////////
	// Normal update
	UpdateScriptedMovement(afTimeStep);
	if(!mbCollideCallbackSetup) SetupCollideCallbacks();
	UpdateCheckCollideCallback(afTimeStep);
	UpdatePlayerLookAt(afTimeStep);


	///////////////////////
	// Update implemented 
	OnUpdate(afTimeStep);

	for(size_t i=0, n=mvComponents.size(); i<n; ++i) mvComponents[i]->Update(afTimeStep);
 if(mpScriptComponent) mpScriptComponent->Update(afTimeStep);
	DeliverMessages();
}

void iLuxEntity::DeliverMessages()
{
	if(mvMessages.empty() && mvScriptCalls.empty()) return;
	// Messages sent by a handler wait for the next update.
	std::vector<cLuxEntityMessage> vMessages;
	std::vector<std::function<void(cLuxEntityScript&)>> vCalls;
	vMessages.swap(mvMessages);
	vCalls.swap(mvScriptCalls);
	for(const cLuxEntityMessage& message : vMessages)
	{
		if(mpScriptComponent==NULL || mbActive==false) return;
		mpScriptComponent->OnRecieveMessage(message);
	}
	for(auto& call : vCalls)
	{
		if(mpScriptComponent==NULL || mbActive==false) return;
		call(*mpScriptComponent);
	}
}

void iLuxEntity::PostUpdateLogic(float afTimeStep)
{
	for(size_t i=0, n=mvComponents.size(); i<n; ++i) mvComponents[i]->PostUpdate(afTimeStep);
 if(mpScriptComponent) mpScriptComponent->PostUpdate(afTimeStep);
}

void iLuxEntity::SetScriptComponent(cLuxEntityScript *apScript)
{
	if(mpScriptComponent && mpScriptComponent != apScript) hplDelete(mpScriptComponent);
	mpScriptComponent = apScript;
}

//-----------------------------------------------------------------------

cSoundEntity* iLuxEntity::PlaySound(const tString& asName, const tString& asFile, bool abRemoveWhenDone, bool abAttach)
{
	if(asFile == "") return NULL;

	cSoundEntity *pSound = mpMap->GetWorld()->CreateSoundEntity(msName + "_" + asName,asFile,abRemoveWhenDone);
	iEntity3D *pAttachEnt = GetAttachEntity();
	if(pSound && pAttachEnt)
	{
		if(abAttach)	pAttachEnt->AddChild(pSound);
		else			pSound->SetPosition(pAttachEnt->GetWorldPosition());
	}

	return pSound;
}

//-----------------------------------------------------------------------

void iLuxEntity::RunCallbackFunc(const tString& asType)
{
	if(msCallbackFunc=="")return;

	mpMap->RunScript(msCallbackFunc + "(\""+msName+"\", \""+asType+"\")" );
}

//-----------------------------------------------------------------------

void iLuxEntity::RunInteractCallbackFunc()
{
	if(msInteractCallback=="")return;
	
	mpMap->RunScript(msInteractCallback + "(\""+msName+"\")");
	
	if(mbInteractCallbackRemove) msInteractCallback = "";
}

//-----------------------------------------------------------------------

void iLuxEntity::SetBlocksLineOfSight(const tString& asValue)
{
	const tString sLow = cString::ToLowerCase(asValue);
	if(sLow == "materialbased")						mBlocksLineOfSight = eLuxBlocksLineOfSight_MaterialBased;
	else if(sLow == "true" || sLow == "always")		mBlocksLineOfSight = eLuxBlocksLineOfSight_Always;
	else if(sLow == "false" || sLow == "off")		mBlocksLineOfSight = eLuxBlocksLineOfSight_Never;
}

//-----------------------------------------------------------------------

void iLuxEntity::SetActive(bool abX)
{
	if(mbActive == abX) return;

	mbActive = abX;
	if(abX == false)
	{
		mvMessages.clear();
		mvScriptCalls.clear();
	}

	OnSetActive(abX);
	if(mpScriptComponent) mpScriptComponent->OnSetActive(abX);
	for(size_t i=0; i<mvComponents.size(); ++i) mvComponents[i]->OnSetActive(abX);
}

//-----------------------------------------------------------------------

void iLuxEntity::AddCollideCallbackParent(iLuxCollideCallbackContainer* apCallback)
{
	mlstCollideCallbackParents.push_back(apCallback);
}

void iLuxEntity::RemoveCollideCallbackParent(iLuxCollideCallbackContainer* apCallback)
{
	STLFindAndRemove(mlstCollideCallbackParents, apCallback);
}

//-----------------------------------------------------------------------

void iLuxEntity::SetPlayerInteractCallback(const tString &asCallbackFunc, bool abRemoveWhenInteracted)
{
	msInteractCallback = asCallbackFunc;
	mbInteractCallbackRemove = abRemoveWhenInteracted;
}

//-----------------------------------------------------------------------

void iLuxEntity::SetPlayerLookAtCallback(const tString &asCallbackFunc, bool abRemoveWhenLookedAt)
{
	msLookAtCallback = asCallbackFunc;
	mbLookAtCallbackRemove = abRemoveWhenLookedAt;
}

void iLuxEntity::SetPlayerLookAtChecks(bool abCenterOfScreen, bool abRayIntersection, float afMaxDistance, float afDelay)
{
	mbLookAtCheckCenter = abCenterOfScreen;
	mbLookAtCheckRay = abRayIntersection;
	mfLookAtMaxDistance = afMaxDistance;
	mfLookAtDelay = afDelay;
}

//-----------------------------------------------------------------------

void iLuxEntity::AddConnection(const tString& asName, iLuxEntity *apEntity, bool abInvertStateSent, int alStatesUsed, const tString &asCallbackFunc)
{
	cLuxEntityConnection *pConnection = hplNew(cLuxEntityConnection, (asName, apEntity,abInvertStateSent, alStatesUsed, asCallbackFunc));

	mvConnections.push_back(pConnection);
}

//-----------------------------------------------------------------------

void iLuxEntity::LoadEntityConnectionVars(cResourceVarsObject *apInstanceVars)
{
	mvConnectedEntityNames.clear();
	if(apInstanceVars==NULL) return;
	cString::GetStringVec(apInstanceVars->GetVarString("ConnectedEntity", ""), mvConnectedEntityNames);
	mbConnectedEntityInvertState = apInstanceVars->GetVarBool("ConnectedEntityInvertState", false);
	mlConnectedEntityStatesUsed = apInstanceVars->GetVarInt("ConnectedEntityStatesUsed", 0);
	SetCollideCallbackVars(apInstanceVars->GetVarString("CC_Entities", ""), apInstanceVars->GetVarString("CC_Funcs", ""));
}

void iLuxEntity::SetCollideCallbackVars(const tString &asEntities, const tString &asFuncs)
{
	mvCCEntities.clear();
	mvCCFuncs.clear();
	cString::GetStringVec(asEntities, mvCCEntities);
	cString::GetStringVec(asFuncs, mvCCFuncs);
}

//-----------------------------------------------------------------------

void iLuxEntity::SetupEntityConnection()
{
	// Retail 0xb4ca00: every entity matching each name gets a "Main" connection.
	std::vector<iLuxEntity*> vEntities;
	for(const tString &sName : mvConnectedEntityNames)
	{
		vEntities.clear();
		mpMap->GetEntityArray(sName, vEntities);
		if(vEntities.empty())
		{
			HPL_Error("Game", false, "Could not find any entity '%s' to connect with '%s'", sName.c_str(), msName.c_str());
			continue;
		}
		for(iLuxEntity *pEntity : vEntities)
			AddConnection("Main", pEntity, mbConnectedEntityInvertState, mlConnectedEntityStatesUsed, "");
	}
	mvConnectedEntityNames.clear();
}

//-----------------------------------------------------------------------

void iLuxEntity::SetupCollideCallbacks()
{
	// Retail runs this from iLuxEntity::Update. Flag is saved so used-up triggers stay removed.
	mbCollideCallbackSetup = true;
	std::vector<iLuxEntity*> vEntities;

	// CC_Entities[i] calls CC_Funcs[i] (the last function covers any extra
	// entities) when it collides with this entity, entering and leaving.
	if(mvCCFuncs.empty()) mvCCEntities.clear();
	for(size_t i=0; i<mvCCEntities.size(); ++i)
	{
		const tString &sChild = mvCCEntities[i];
		const tString &sFunc = mvCCFuncs[i < mvCCFuncs.size() ? i : mvCCFuncs.size()-1];
		if(cString::ToLowerCase(sChild) == "player")
		{
			// The player keeps its own callback list (parent/child arrive swapped).
			Interface<cLuxBase>::Get()->mpPlayer->iLuxCollideCallbackContainer::AddCollideCallback(this, sFunc, false, 0);
			continue;
		}
		vEntities.clear();
		mpMap->GetEntityArray(sChild, vEntities);
		if(vEntities.empty())
			HPL_Error("Game", false, "Could not find any entity '%s' for collide callback '%s' on '%s'", sChild.c_str(), sFunc.c_str(), msName.c_str());
		for(iLuxEntity *pEntity : vEntities)
			AddCollideCallback(pEntity, sFunc, false, 0);
	}
	mvCCEntities.clear();
	mvCCFuncs.clear();
}

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void iLuxEntity::UpdateCheckCollideCallback(float afTimeStep)
{
	CheckCollisionCallback(msName, mpMap);
}


//-----------------------------------------------------------------------

void iLuxEntity::UpdatePlayerLookAt(float afTimeStep)
{
	if(msLookAtCallback == "" && mbForceLookAtCheck==false) return;

	if(mfLookAtCount > 0)
	{
		mfLookAtCount-=afTimeStep;
		return;
	}
	const float fCheckInterval = 0.3f;
	mfLookAtCount = fCheckInterval;

	//////////////////////////////////////
	// Iterate bodies and check frustum and then line of sight
	bool bLookingAt=false;
	cCamera *pCamera = Interface<cLuxBase>::Get()->mpPlayer->GetCamera();
	cFrustum *pFrustum = pCamera->GetFrustum();
	for(int i = 0; i < GetBodyNum(); i++)
	{
		iPhysicsBody *pBody = GetBody(i);
		cBoundingVolume *pBV = pBody->GetBoundingVolume();

		/////////////////////////
		// Frustum check
		if(pFrustum->CollideBoundingVolume(pBV) == eCollision_Outside)
		{
			continue;
		}
		
		/////////////////////////
		// Set up line of sight check
		cVector3f vStart = pCamera->GetPosition();
		cVector3f vEnd = pBV->GetWorldCenter();
		
		cVector3f vDir = vEnd - vStart;
		float fSqrDist = vDir.SqrLength();
		
		if(fSqrDist > 50*50) continue;
		if(mfLookAtMaxDistance > 0 && fSqrDist > mfLookAtMaxDistance*mfLookAtMaxDistance) continue;

		/////////////////////////
		// Check if center of screen is over object
		cVector3f vIntersection;
		cVector3f vCentreLineEnd = vStart + pCamera->GetForward() * 50;
		if(mbLookAtCheckCenter &&
			cMath::CheckAABBLineIntersection(pBV->GetMin(), pBV->GetMax(), vStart, vCentreLineEnd,&vIntersection, NULL)==false)
		{
			continue;
		}
		
		/////////////////////////
		// If close enough then it is visible
		float fSqrRadius = pBV->GetRadius()*pBV->GetRadius()+0.05f;
		if(mbLookAtCheckRay==false || fSqrDist < fSqrRadius)
		{
			bLookingAt = true;
			break;
		}

		/////////////////////////
		// Check line of sight
		vDir.Normalize();
		cVector3f vLineOfSightTestPos[5];
		float fHalfRadius = pBV->GetRadius() * 0.5f;

		vLineOfSightTestPos[0] = vEnd - vDir*pBV->GetRadius();
		vLineOfSightTestPos[1] = vLineOfSightTestPos[0] + pCamera->GetUp() * fHalfRadius;
		vLineOfSightTestPos[2] = vLineOfSightTestPos[0] - pCamera->GetUp() * fHalfRadius;
		vLineOfSightTestPos[3] = vLineOfSightTestPos[0] + pCamera->GetRight() * fHalfRadius;
		vLineOfSightTestPos[4] = vLineOfSightTestPos[0] - pCamera->GetRight() * fHalfRadius;
				
		for(int i=0; i<5; ++i)
		{
			if(Interface<cLuxBase>::Get()->mpMapHelper->CheckLineOfSight(vStart, vLineOfSightTestPos[i], false))
			{
				bLookingAt = true;
				break;
			}
		}
		if(bLookingAt) break;
	}

	//////////////////////////////////////
	// A change starts the delay. Changing back before it is over cancels it.
	if(bLookingAt != mbIsLookedAt)
	{
		mbIsLookedAt = bLookingAt;
		if(mfLookAtDelayCount >= 0)
		{
			mfLookAtDelayCount = -1;
			return;
		}
		mfLookAtDelayCount = cMath::Max(mfLookAtDelay, 0.0f);
	}
	if(mfLookAtDelayCount < 0) return;

	mfLookAtDelayCount -= fCheckInterval;
	if(mfLookAtDelayCount >= 0 || msLookAtCallback == "") return;

	if(bLookingAt)
	{
		tString sTempCallback = msLookAtCallback;
		if(mbLookAtCallbackRemove) msLookAtCallback = "";

		mpMap->RunScript(sTempCallback + "(\""+msName+"\", 1)" );
	}
	else
	{
		mpMap->RunScript(msLookAtCallback + "(\""+msName+"\", -1)" );	
	}
}

//-----------------------------------------------------------------------

void iLuxEntity::ConnectionStateChange(int alState)
{
	//////////////////////////////////
	// Callback
	if(msConnectionStateChangeCallback != "")
	{
		mpMap->RunScript(	msConnectionStateChangeCallback + 
							"(\""+msName+"\", "+ cString::ToString(alState) + ")");
	}

    //////////////////////////////////
	// Iterate connections
	for(size_t i=0; i< mvConnections.size(); ++i)
	{
		cLuxEntityConnection *pConn = mvConnections[i];
		
		//See if this state will send a message.
		if(pConn->GetStateUsed()!=0)
		{
			if(alState != pConn->GetStateUsed()) continue;
		}

		//Get state sent to child, invert if set so.
		int lState = pConn->GetInvertStateSent() ? -alState : alState;

		//Log("Send state '%s'%d to '%s'as %d\n", msName.c_str(), alState, pConn->GetEntity()->GetName().c_str(), lState);

        pConn->GetEntity()->OnConnectionStateChange(this,lState);
		if(pConn->GetEntity()->mpScriptComponent)
			pConn->GetEntity()->mpScriptComponent->OnConnectionStateChange(this,lState);

		if(pConn->GetCallbackFunc()!="")
		{
			//Syntax: ConnectionName,ParentEnt, ChildEnt, state
			tString sCommand = pConn->GetCallbackFunc() + "(\"" + pConn->GetName() + "\"," +
															"\"" + msName +  + "\"," +
															"\"" + pConn->GetEntity()->GetName() + "\"," +
															cString::ToString(lState) + ")";
			mpMap->RunScript(sCommand);		
		}
	}
}

//-----------------------------------------------------------------------

void iLuxEntity::PreloadEntityModel(const tString &asFile)
{
	if(cMesh *pMesh = LoadEntityModelMesh(asFile)) mvPreloadedMeshes.push_back(pMesh);
}

cMesh* iLuxEntity::LoadEntityModelMesh(const tString &asFile)
{
	cResources *pResources = Interface<cEngine>::Get()->GetResources();

	tString sFileName = cString::SetFileExt(asFile,"ent");

	//////////////////////
	// Load XML document
	tinyxml2::XMLElement *pEntityDoc = pResources->LoadXmlDocument(sFileName);
	if(pEntityDoc==NULL){
		HPL_Error("Game", false, "Could not load xml file '%s'", sFileName.c_str());
		return NULL;
	}

	//////////////////////
	// Get Model File name
	tinyxml2::XMLElement *pModelDataElem = pEntityDoc->FirstChildElement("ModelData");
	tinyxml2::XMLElement *pMeshElem = pModelDataElem ? pModelDataElem->FirstChildElement("Mesh") : NULL;
	tString sModelFile = pMeshElem ? hpl::GetAttributeString(pMeshElem, "Filename","") : "";

	//////////////////////
	// Load Mesh
	cMesh *pMesh = sModelFile=="" ? NULL : pResources->GetMeshManager()->CreateMesh(sModelFile);
	if(pMesh==NULL)
		HPL_Error("Game", false, "Could not load mesh '%s' when preloading '%s'!",sModelFile.c_str(), sFileName.c_str());

	pResources->DestroyXmlDocument(pEntityDoc);
	return pMesh;
}

//-----------------------------------------------------------------------

bool iLuxEntity::CollidesWithPlayer()
{
	iPhysicsWorld *pPhysicsWorld = mpMap->GetPhysicsWorld();
	cCollideData collideData;
	collideData.SetMaxSize(1);

	iPhysicsBody *pPlayerBody = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody()->GetCurrentBody();

	for(int i=0; i<GetBodyNum(); ++i)
	{
		iPhysicsBody *pBody = GetBody(i);

		if(cMath::CheckBVIntersection(*pPlayerBody->GetBoundingVolume(), *pBody->GetBoundingVolume())==false)
		{
			continue;
		}
		
		if(pPhysicsWorld->CheckShapeCollision(pBody->GetShape(), pBody->GetLocalMatrix(), pPlayerBody->GetShape(), pPlayerBody->GetLocalMatrix(), collideData,1, false))
		{
			return true;
		}
	}
	return false;
}

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// SAVE DATA STUFF
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxEntityConnection_SaveData)
kSerializeVar(msName,eSerializeType_String)
kSerializeVar(mlEntityId,eSerializeType_Int32)
kSerializeVar(mbInvertStateSent,eSerializeType_Bool)
kSerializeVar(mlStatesUsed,eSerializeType_Int32)
kSerializeVar(msCallbackFunc,eSerializeType_String)
kEndSerialize()

void cLuxEntityConnection_SaveData::FromConnection(cLuxEntityConnection *apConnection)
{
	mlEntityId = apConnection->mpEntity->GetID();
	
	kCopyFromVar(apConnection, msName);
	kCopyFromVar(apConnection, mbInvertStateSent);
	kCopyFromVar(apConnection, mlStatesUsed);
	kCopyFromVar(apConnection, msCallbackFunc);
}

void cLuxEntityConnection_SaveData::ToConnection(cLuxEntityConnection *apConnection, cLuxMap *apMap)
{
	apConnection->mpEntity = apMap->GetEntityByID(mlEntityId);
	if(apConnection->mpEntity ==NULL)
	{
		HPL_Error("Game", false, "Could not find entity  with id %d for connection '%s'", mlEntityId, msName.c_str());
	}

	kCopyToVar(apConnection, msName);
	kCopyToVar(apConnection, mbInvertStateSent);
	kCopyToVar(apConnection, mlStatesUsed);
	kCopyToVar(apConnection, msCallbackFunc);
}

//-----------------------------------------------------------------------

kBeginSerializeBaseVirtual(iLuxEntity_SaveData)
kSerializeVar(msName,eSerializeType_String)
kSerializeVar(mbFullGameSave,eSerializeType_Bool)
kSerializeVar(mbActive,eSerializeType_Bool)
kSerializeVar(mlEntityType,eSerializeType_Int32)
kSerializeVar(mlID,eSerializeType_Int32)

kSerializeVar(mfMaxFocusDistance, eSerializeType_Float32)

kSerializeVar(mbInteractionDisabled, eSerializeType_Bool)
kSerializeVar(mlParentType, eSerializeType_Int32)
kSerializeVar(mlParentId, eSerializeType_Int32)
kSerializeVar(msParentName, eSerializeType_String)

kSerializeVar(msCallbackFunc, eSerializeType_String)
kSerializeVar(msConnectionStateChangeCallback, eSerializeType_String)
kSerializeVar(mbCollideCallbackSetup, eSerializeType_Bool)

kSerializeVar(msInteractCallback,eSerializeType_String)
kSerializeVar(mbInteractCallbackRemove,eSerializeType_Bool)

kSerializeVar(msLookAtCallback,eSerializeType_String)
kSerializeVar(mbLookAtCallbackRemove,eSerializeType_Bool)
kSerializeVar(mbLookAtCheckCenter,eSerializeType_Bool)
kSerializeVar(mbLookAtCheckRay,eSerializeType_Bool)
kSerializeVar(mfLookAtMaxDistance,eSerializeType_Float32)
kSerializeVar(mfLookAtDelay,eSerializeType_Float32)
kSerializeVar(mfLookAtDelayCount,eSerializeType_Float32)
kSerializeVar(mbIsLookedAt,eSerializeType_Bool)

kSerializeClassContainer(mvConnections, cLuxEntityConnection_SaveData, eSerializeType_Class)
kSerializeClassContainer(mlstCollideCallbacks, cLuxCollideCallback_SaveData, eSerializeType_Class)

kEndSerialize()

//-----------------------------------------------------------------------

void iLuxEntity::SaveToSaveData(iLuxEntity_SaveData* apSaveData)
{
	apSaveData->mlEntityType = mEntityType;

	kCopyToVar(apSaveData, msName);
	kCopyToVar(apSaveData, mbFullGameSave);
	kCopyToVar(apSaveData, mbActive);
	kCopyToVar(apSaveData, mlID);
	kCopyToVar(apSaveData, mbInteractionDisabled);
	kCopyToVar(apSaveData, mlParentType);
	kCopyToVar(apSaveData, mlParentId);
	kCopyToVar(apSaveData, msParentName);

	kCopyToVar(apSaveData, mfMaxFocusDistance);

	kCopyToVar(apSaveData, msCallbackFunc);
	kCopyToVar(apSaveData, msConnectionStateChangeCallback);
	kCopyToVar(apSaveData, mbCollideCallbackSetup);

	kCopyToVar(apSaveData, msInteractCallback);
	kCopyToVar(apSaveData, mbInteractCallbackRemove);

	kCopyToVar(apSaveData, msLookAtCallback);
	kCopyToVar(apSaveData, mbLookAtCallbackRemove);
	kCopyToVar(apSaveData, mbIsLookedAt);
	kCopyToVar(apSaveData, mbLookAtCheckCenter);
	kCopyToVar(apSaveData, mbLookAtCheckRay);
	kCopyToVar(apSaveData, mfLookAtMaxDistance);
	kCopyToVar(apSaveData, mfLookAtDelay);
	kCopyToVar(apSaveData, mfLookAtDelayCount);

	apSaveData->mvConnections.resize(mvConnections.size());
    for(size_t i=0; i<mvConnections.size();++i)
	{
		apSaveData->mvConnections[i].FromConnection(mvConnections[i]);
	}

	for(tLuxCollideCallbackListIt it = mlstCollideCallbacks.begin(); it != mlstCollideCallbacks.end(); ++it)
	{
		cLuxCollideCallback *pCallback = *it;
		cLuxCollideCallback_SaveData saveCallback;
		saveCallback.FromCallback(pCallback);

		apSaveData->mlstCollideCallbacks.push_back(saveCallback);
	}
}

//-----------------------------------------------------------------------

void iLuxEntity::LoadFromSaveData(iLuxEntity_SaveData* apSaveData)
{
	kCopyFromVar(apSaveData, msName);
	kCopyFromVar(apSaveData, mbFullGameSave);
	SetActive(apSaveData->mbActive);
	kCopyFromVar(apSaveData, mlID);
	kCopyFromVar(apSaveData, mbInteractionDisabled);
	kCopyFromVar(apSaveData, mlParentType);
	kCopyFromVar(apSaveData, mlParentId);
	kCopyFromVar(apSaveData, msParentName);

	kCopyFromVar(apSaveData, mfMaxFocusDistance);

	kCopyFromVar(apSaveData, msCallbackFunc);
	kCopyFromVar(apSaveData, msConnectionStateChangeCallback);
	kCopyFromVar(apSaveData, mbCollideCallbackSetup);

	kCopyFromVar(apSaveData, msInteractCallback);
	kCopyFromVar(apSaveData, mbInteractCallbackRemove);

	kCopyFromVar(apSaveData, msLookAtCallback);
	kCopyFromVar(apSaveData, mbLookAtCallbackRemove);
	kCopyFromVar(apSaveData, mbIsLookedAt);
	if(apSaveData->mfLookAtMaxDistance != -2)
	{
		kCopyFromVar(apSaveData, mbLookAtCheckCenter);
		kCopyFromVar(apSaveData, mbLookAtCheckRay);
		kCopyFromVar(apSaveData, mfLookAtMaxDistance);
		kCopyFromVar(apSaveData, mfLookAtDelay);
		kCopyFromVar(apSaveData, mfLookAtDelayCount);
	}
}

//-----------------------------------------------------------------------

void iLuxEntity::SetupSaveData(iLuxEntity_SaveData *apSaveData)
{
	STLDeleteAll(mvConnections);
	mvConnections.resize(apSaveData->mvConnections.size());
	for(size_t i=0; i<apSaveData->mvConnections.size();++i)
	{
		mvConnections[i] = hplNew( cLuxEntityConnection, () );
		apSaveData->mvConnections[i].ToConnection(mvConnections[i], mpMap);
	}

	DestroyCollideCallbacks();
	for(cLuxCollideCallback_SaveData& saveCallback : apSaveData->mlstCollideCallbacks)
	{
		cLuxCollideCallback *pCallback = hplNew(cLuxCollideCallback, ());
		
		saveCallback.ToCallback(mpMap, this, pCallback);
		mlstCollideCallbacks.push_back(pCallback);
	}
}

//-----------------------------------------------------------------------

void iLuxEntity::AddComponent(iLuxEntityComponent* component) {
 if(component && component->GetEntity()==this) {
 for(auto* existing: mvComponents) if(existing==component) return;
 mvComponents.push_back(component);
 }
}

//-----------------------------------------------------------------------

// In doubles, like retail: scripts add these up over thousands of steps, and a rounding
// error in the rotation is multiplied by the distance from the origin.
cMatrixf iLuxEntity::GetAttachmentMovement(const cMatrixf &a_mtxNew, const cMatrixf &a_mtxPrev)
{
	const auto &n = a_mtxNew.m;
	const auto &p = a_mtxPrev.m;

	// Rows of the inverse are the cross products of the columns over the determinant.
	double vInv[3][3];
	for(int r=0; r<3; ++r)
	{
		const int c1 = (r+1)%3, c2 = (r+2)%3;
		for(int c=0; c<3; ++c)
		{
			const int r1 = (c+1)%3, r2 = (c+2)%3;
			vInv[r][c] = double(p[r1][c1])*p[r2][c2] - double(p[r2][c1])*p[r1][c2];
		}
	}
	const double fDet = p[0][0]*vInv[0][0] + p[1][0]*vInv[0][1] + p[2][0]*vInv[0][2];
	if(fDet == 0) return cMatrixf::Identity;

	cMatrixf mtxOut = cMatrixf::Identity;
	for(int r=0; r<3; ++r)
	{
		double fTrans = n[r][3];
		for(int c=0; c<3; ++c)
		{
			const double fRot = (n[r][0]*vInv[0][c] + n[r][1]*vInv[1][c] + n[r][2]*vInv[2][c]) / fDet;
			fTrans -= fRot * p[c][3];
			mtxOut.m[r][c] = float(fRot);
		}
		mtxOut.m[r][3] = float(fTrans);
	}
	return mtxOut;
}
