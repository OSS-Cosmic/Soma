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

#include "LuxArea.h"

#include "Hpl3ScriptHelpers.h"
#include "LuxEntityScript.h"
#include "LuxMap.h"
#include "LuxProp.h"
#include "system/Trace.h"

//////////////////////////////////////////////////////////////////////////
// LOADER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void iLuxAreaLoader::Load(const tString &asName, int alID, bool abActive, const cVector3f &avSize, const cMatrixf &a_mtxTransform,cWorld *apWorld)
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpCurrentMapLoading;
	if(pMap==NULL) return;

	iLuxArea *pArea = CreateArea(asName, alID,pMap);

	//////////////////////////////
	// Create and set body
	iPhysicsWorld *pPhysicsWorld = apWorld->GetPhysicsWorld();
	iCollideShape* pShape = pPhysicsWorld->CreateBoxShape(avSize, NULL);
	iPhysicsBody* pBody = pPhysicsWorld->CreateBody(asName,pShape);

	pBody->SetCollide(false);
	pBody->SetCollideCharacter(false);
	pBody->SetMatrix(a_mtxTransform);
	pBody->SetUserData(pArea);
	
	pArea->mpBody = pBody;

	//////////////////////////////
	// Load base properties
	pArea->mvSize = avSize;
	pArea->m_mtxTransform = a_mtxTransform;

	//////////////////
	//Load variables
	LoadVariables(pArea, apWorld);
	pArea->msParentAttachEntity = GetVarString("ParentAttachEntity", "");
	pArea->msParentAttachBody = GetVarString("ParentAttachBody", "");
	pArea->msParentAttachSocket = GetVarString("ParentAttachSocket", "");
	pArea->SetBlocksLineOfSight(GetVarString("BlocksLineOfSight", "false"));
	pArea->mbParentAttachUseRotation = GetVarBool("ParentAttachUseRotation", true);
	pArea->mbParentAttachSnap = GetVarBool("ParentAttachSnap", false);
	pArea->mbParentAttachLocked = GetVarBool("ParentAttachLocked", false);
	pArea->SetCollideCallbackVars(GetVarString("CC_Entities", ""), GetVarString("CC_Funcs", ""));
	hpl3script::SetEntityUserVar(asName, GetVarString("UserVar", ""));

	//////////////////////////////
	// Load type specific properties
	SetupArea(pArea, apWorld);

	pMap->AddEntity(pArea);

	pArea->SetActive(abActive);

	pArea->SetupAfterLoad(apWorld);
}

//-----------------------------------------------------------------------


//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

iLuxArea::iLuxArea(const tString &asName, int alID, cLuxMap *apMap, eLuxAreaType aAreaType)  : iLuxEntity(asName,alID,apMap, eLuxEntityType_Area)
{
	mAreaType = aAreaType;
	mBlocksLineOfSight = eLuxBlocksLineOfSight_Never;

	mpBody = NULL;

	mbMovingLinear = false;
	mvMoveLinearGoal = 0;
	mfMoveLinearAcc = 0;
	mfMoveLinearMaxSpeed = 0;
	mfMoveLinearSpeed = 0;
	mfMoveLinearSlowdownDist = 0;

	mbParentAttachUseRotation = true;
	mbParentAttachSnap = false;
	mlParentAttachId = -1;
	mbParentAttachLocked = false;
	m_mtxParentAttachOffset = cMatrixf::Identity;
	m_mtxParentAttachPrevParent = cMatrixf::Identity;
	m_mtxParentAttachPrevBody = cMatrixf::Identity;
}

//-----------------------------------------------------------------------

iLuxArea::~iLuxArea()
{
	if(mpBody)
	{
		mpMap->GetPhysicsWorld()->DestroyBody(mpBody);
	}
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void iLuxArea::OnRenderSolid(DebugDraw* apDebugDraw)
{
    /*if(mpBody==NULL) return;

	cBoundingVolume* pBV = mpBody->GetBoundingVolume();

	apDebugDraw->DebugDrawBoxMinMax(pBV->GetMin(), pBV->GetMax(),cColor(1,1,1,1));*/
}

//-----------------------------------------------------------------------

bool iLuxArea::CanInteract(iPhysicsBody *apBody)
{
	return false;
}

//-----------------------------------------------------------------------

bool iLuxArea::OnInteract(iPhysicsBody *apBody, const cVector3f &avPos)
{
	return false;
}

//-----------------------------------------------------------------------

eLuxFocusCrosshair iLuxArea::GetFocusCrosshair(iPhysicsBody *apBody, const cVector3f &avPos)
{
	return eLuxFocusCrosshair_LastEnum;
}

//-----------------------------------------------------------------------

iEntity3D* iLuxArea::GetAttachEntity()
{
	return mpBody;
}

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

void iLuxArea::OnSetActive(bool abX)
{	
	///////////////
	//Bodies
	if(mpBody)
		mpBody->SetActive(abX);
}

//-----------------------------------------------------------------------

void iLuxArea::OnUpdate(float afTimeStep)
{
	
}

//-----------------------------------------------------------------------

void iLuxArea::MoveLinearTo(const cVector3f& avGoal, float afAcc, float afMaxSpeed, float afSlowdownDist,
							bool abResetSpeed, const tString& asCallback)
{
	mbMovingLinear = true;
	mvMoveLinearGoal = avGoal;
	mfMoveLinearAcc = afAcc;
	mfMoveLinearMaxSpeed = afMaxSpeed;
	mfMoveLinearSlowdownDist = afSlowdownDist;
	msMoveLinearCallback = asCallback;
	if(abResetSpeed) mfMoveLinearSpeed = 0;
}

//-----------------------------------------------------------------------

bool iLuxArea::GetParentAttachMatrix(cMatrixf &a_mtxOut)
{
	if(msParentAttachPlayer.empty()==false)
	{
		if(iLuxProp::GetPlayerAttachMatrix(msParentAttachPlayer, a_mtxOut)==false) return false;
	}
	else
	{
		if(iLuxProp::GetParentAttachMatrixOf(mpMap->GetEntityByID(mlParentAttachId), msParentAttachBody, a_mtxOut)==false) return false;
	}
	if(mbParentAttachUseRotation==false) a_mtxOut = cMath::MatrixTranslate(a_mtxOut.GetTranslation());
	return true;
}

void iLuxArea::AfterWorldLoad()
{
	if(msParentAttachEntity.empty()) return;

	iLuxEntity *pParent = mpMap->GetEntityByName(msParentAttachEntity);
	if(msParentAttachSocket != "" &&
	   hpl3script::AttachEntityToSocket(this, pParent, msParentAttachSocket, mbParentAttachUseRotation, mbParentAttachSnap, mbParentAttachLocked)) return;
	cMatrixf mtxParent;
	if(iLuxProp::GetParentAttachMatrixOf(pParent, msParentAttachBody, mtxParent)==false)
	{
		HPL_Warning("Game", false, "Area '%s': parent attach entity '%s' (body '%s') not found or has no body",
				msName.c_str(), msParentAttachEntity.c_str(), msParentAttachBody.c_str());
		return;
	}
	AttachToParentBody(pParent, msParentAttachBody, mbParentAttachUseRotation, mbParentAttachSnap, mbParentAttachLocked);
}

void iLuxArea::AttachToParentBody(iLuxEntity *apParent, const tString &asParentBody, bool abUseRotation, bool abSnapToParent, bool abLocked)
{
	cMatrixf mtxCheck;
	if(iLuxProp::GetParentAttachMatrixOf(apParent, asParentBody, mtxCheck)==false || mpBody==NULL || apParent==this) return;

	mlParentAttachId = apParent->GetID();
	msParentAttachPlayer = "";
	msParentAttachBody = asParentBody;
	mbParentAttachUseRotation = abUseRotation;
	cMatrixf mtxParent;
	if(GetParentAttachMatrix(mtxParent)) SetupParentAttach(mtxParent, abSnapToParent, abLocked);
}

bool iLuxArea::AttachToPlayer(const tString &asParentName, bool abUseRotation, bool abSnapToParent, bool abLocked)
{
	cMatrixf mtxParent;
	if(mpBody==NULL || iLuxProp::GetPlayerAttachMatrix(asParentName, mtxParent)==false) return false;

	mlParentAttachId = -1;
	msParentAttachPlayer = asParentName;
	msParentAttachBody = "";
	mbParentAttachUseRotation = abUseRotation;
	if(abUseRotation==false) mtxParent = cMath::MatrixTranslate(mtxParent.GetTranslation());
	SetupParentAttach(mtxParent, abSnapToParent, abLocked);
	return true;
}

void iLuxArea::SetupParentAttach(const cMatrixf &a_mtxParent, bool abSnapToParent, bool abLocked)
{
	mbParentAttachLocked = abLocked;
	m_mtxParentAttachPrevParent = a_mtxParent;
	m_mtxParentAttachPrevBody = mpBody->GetLocalMatrix();
	m_mtxParentAttachOffset = abSnapToParent ? cMatrixf::Identity :
		cMath::MatrixMul(cMath::MatrixInverse(m_mtxParentAttachPrevParent), m_mtxParentAttachPrevBody);
}

void iLuxArea::DetachFromParent()
{
	mlParentAttachId = -1;
	msParentAttachPlayer = "";
}

void iLuxArea::UpdateParentAttach()
{
	if((mlParentAttachId < 0 && msParentAttachPlayer.empty()) || mpBody==NULL) return;

	cMatrixf mtxParent;
	if(GetParentAttachMatrix(mtxParent)==false)
	{
		DetachFromParent();
		return;
	}

	// Something else moved the area since the last step: continue from there.
	if(mbParentAttachLocked==false && !(mpBody->GetLocalMatrix() == m_mtxParentAttachPrevBody))
		m_mtxParentAttachOffset = cMath::MatrixMul(cMath::MatrixInverse(m_mtxParentAttachPrevParent), mpBody->GetLocalMatrix());

	const bool bParentMoved = !(mtxParent == m_mtxParentAttachPrevParent);
	const cMatrixf mtxAdd = bParentMoved ? GetAttachmentMovement(mtxParent, m_mtxParentAttachPrevParent) : cMatrixf::Identity;
	m_mtxParentAttachPrevParent = mtxParent;
	const cMatrixf mtx = cMath::MatrixMul(m_mtxParentAttachPrevParent, m_mtxParentAttachOffset);
	if(!(mtx == mpBody->GetLocalMatrix())) mpBody->SetMatrix(mtx);
	m_mtxParentAttachPrevBody = mpBody->GetLocalMatrix();

	if(bParentMoved && mpScriptComponent) mpScriptComponent->OnAttachmentUpdate(mtxAdd);
}

//-----------------------------------------------------------------------

// Same speed profile as iLuxProp::UpdateLinearMoving, but a trigger body has no
// dynamics, so the position is set directly.
void iLuxArea::UpdateScriptedMovement(float afTimeStep)
{
	if(mbMovingLinear==false || mpBody==NULL || afTimeStep <= 0) return;

	const cVector3f vPos = mpBody->GetLocalPosition();
	const cVector3f vDelta = mvMoveLinearGoal - vPos;
	const float fDist = vDelta.Length();

	cVector3f vNewPos;
	bool bArrived = false;
	if(fDist <= mfMoveLinearSpeed*afTimeStep*1.05f || fDist < 0.01f)
	{
		vNewPos = mvMoveLinearGoal;
		mfMoveLinearSpeed = 0;
		bArrived = true;
	}
	else
	{
		if(fDist < mfMoveLinearSlowdownDist)
		{
			mfMoveLinearSpeed = (fDist / mfMoveLinearSlowdownDist) * mfMoveLinearMaxSpeed;
		}
		else
		{
			mfMoveLinearSpeed += mfMoveLinearAcc * afTimeStep;
			if(mfMoveLinearSpeed > mfMoveLinearMaxSpeed) mfMoveLinearSpeed = mfMoveLinearMaxSpeed;
		}
		const float fStep = cMath::Min(mfMoveLinearSpeed * afTimeStep, fDist);
		vNewPos = vPos + (vDelta / fDist) * fStep;
	}

	cMatrixf mtx = mpBody->GetLocalMatrix();
	mtx.SetTranslation(vNewPos);
	mpBody->SetMatrix(mtx);

	if(bArrived)
	{
		mbMovingLinear = false;
		if(msMoveLinearCallback != "" && mpMap)
		{
			const tString sCallback = msMoveLinearCallback;
			msMoveLinearCallback = "";
			mpMap->RunTimer(sCallback, msName); // void Func(const tString &in asArea)
		}
	}
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SAVE DATA STUFF
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

kBeginSerializeVirtual(iLuxArea_SaveData, iLuxEntity_SaveData)
kSerializeVar(mvSize,eSerializeType_Vector3f)
kSerializeVar(m_mtxTransform,eSerializeType_Matrixf)
kEndSerialize()


//-----------------------------------------------------------------------

iLuxEntity* iLuxArea_SaveData::CreateEntity(cLuxMap *apMap)
{
	iLuxArea *pArea = CreateArea(apMap);
	apMap->AddEntity(pArea);

	return pArea;
}

//-----------------------------------------------------------------------

void iLuxArea::SaveToSaveData(iLuxEntity_SaveData* apSaveData)
{
	super_class::SaveToSaveData(apSaveData);
	iLuxArea_SaveData *pData = static_cast<iLuxArea_SaveData*>(apSaveData);

    kCopyToVar(pData, mvSize);
	kCopyToVar(pData, m_mtxTransform);
}

//-----------------------------------------------------------------------

void iLuxArea::LoadFromSaveData(iLuxEntity_SaveData* apSaveData)
{
	super_class::LoadFromSaveData(apSaveData);
	iLuxArea_SaveData *pData = static_cast<iLuxArea_SaveData*>(apSaveData);

	kCopyFromVar(pData, mvSize);
	kCopyFromVar(pData, m_mtxTransform);

	// An area from the map file is set up already.
	if(mpBody)
	{
		mpBody->SetMatrix(m_mtxTransform);
		mpBody->SetActive(mbActive);
		return;
	}

	//////////////////////////////
	// Create and set body
	iPhysicsWorld *pPhysicsWorld = mpMap->GetPhysicsWorld();
	iCollideShape* pShape = pPhysicsWorld->CreateBoxShape(mvSize, NULL);
	iPhysicsBody* pBody = pPhysicsWorld->CreateBody(msName,pShape);

	pBody->SetCollide(false);
	pBody->SetCollideCharacter(false);
	pBody->SetMatrix(m_mtxTransform);
	pBody->SetUserData(this);
	pBody->SetActive(mbActive);

	mpBody = pBody;
	
	///////////////////
	//Do setup
	SetupAfterLoad(mpMap->GetWorld());
}

//-----------------------------------------------------------------------

void iLuxArea::SetupSaveData(iLuxEntity_SaveData *apSaveData)
{
	super_class::SetupSaveData(apSaveData);
	iLuxArea_SaveData *pData = static_cast<iLuxArea_SaveData*>(apSaveData);
}

//-----------------------------------------------------------------------

