#include <cmath>
#include <cstdlib>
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

#include "LuxMapHelper.h"

#include "LuxMapHandler.h"
#include "LuxMap.h"

#include "LuxPlayer.h"
#include "LuxLightProbeBrightness.h"
#include "graphics/Graphics.h"
#include "graphics/LightProbeQuery.h"

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// LINE OF SIGHT CALLBACK
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxLineOfSightCallback::Reset()
{
	mbIntersected = false;
}

//-----------------------------------------------------------------------

// Retail 0x10016b0e0.
bool cLuxLineOfSightCallback::BeforeIntersect(iPhysicsBody *apBody)
{
	if(mbCheckOnlyStatic && apBody->GetMass() != 0) return false;

	iLuxEntity* pEntity = (iLuxEntity*)apBody->GetUserData();
	if(pEntity && pEntity == mpSkipEntity) return false;

	// A shadow ray asks for the material only.
	if(pEntity && mbCheckShadow==false && apBody->IsCharacter()==false)
	{
		if(pEntity->GetBlocksLineOfSight() == eLuxBlocksLineOfSight_Never) return false;
		if(pEntity->GetBlocksLineOfSight() == eLuxBlocksLineOfSight_Always) return true;
	}

	if(apBody->IsCharacter() || apBody->GetCollide()==false || (mbCheckShadow && apBody->GetBlocksLight()==false) )
		return false;

	cMeshEntity *pMeshEntity = pEntity ? pEntity->GetMeshEntity() : NULL;
	if(pMeshEntity==NULL) return true;

	// The sub meshes that move with this body decide, or all of them if none does.
	bool bBodyHasMesh = false, bBodySolid = false, bAnySolid = false;
	for(int i=0; i< pMeshEntity->GetSubMeshEntityNum(); ++i)
	{
		cSubMeshEntity *pSubMeshEnt = pMeshEntity->GetSubMeshEntity(i);
		cMaterial *pMaterial = pSubMeshEnt->GetMaterial();
		const bool bSolid = pMaterial && pMaterial->IsTranslucent()==false &&
							(mbCheckShadow==false || pSubMeshEnt->GetRenderFlagBit(eRenderableFlag_ShadowCaster));
		bAnySolid |= bSolid;
		if(pSubMeshEnt->GetEntityParent() != (iEntity3D*)apBody) continue;
		bBodyHasMesh = true;
		bBodySolid |= bSolid;
	}
	return bBodyHasMesh ? bBodySolid : bAnySolid;
}

//-----------------------------------------------------------------------

bool cLuxLineOfSightCallback::OnIntersect(iPhysicsBody *pBody, cPhysicsRayParams *apParams)
{
	mbIntersected = true;
	return false;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CLOSEST ENTITY CALLBACK
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

// An agent has no bodies of its own: its entity is on its character body.
static iLuxEntity* GetBodyEntity(iPhysicsBody *apBody)
{
	void *pData = apBody->GetUserData();
	if(pData==NULL && apBody->IsCharacter() && apBody->GetCharacterBody())
		pData = apBody->GetCharacterBody()->GetUserData();
	return (iLuxEntity*)pData;
}

//-----------------------------------------------------------------------

void cLuxClosestEntityCallback::Reset()
{
	mfClosestDist = 9999999.0f;
	mpClosestBody = NULL;
	mlCheckCount =0;
}

//-----------------------------------------------------------------------

bool cLuxClosestEntityCallback::BeforeIntersect(iPhysicsBody *apBody)
{
	//LogUpdate("Testing: %s\n", apBody->GetName().c_str());

	mlCheckCount++;

	iLuxEntity* pEntity = GetBodyEntity(apBody);
	if(pEntity)
	{
		if(pEntity->IsActive()==false) return false;
		if(apBody->GetCollide()==false && pEntity->CanInteract(apBody)==false) return false;
	}
	else
	{
		if(apBody->IsCharacter()) return false; 
		if(apBody->GetCollide()==false) return false;
	}
	
	return true;
}

//-----------------------------------------------------------------------

bool cLuxClosestEntityCallback::OnIntersect(iPhysicsBody *apBody,cPhysicsRayParams *apParams)
{
	if(apParams->mfDist < mfClosestDist)
	{
		mfClosestDist = apParams->mfDist;
        mpClosestBody = apBody;
	}

	return true;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CLOSEST CHAR COLLIDER CALLBACK
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxClosestCharColliderCallback::Reset()
{
	mfClosestDist = 9999999.0f;
	mpClosestBody = NULL;
	mlCheckCount =0;
	mvClosestNormal =0;
}

//-----------------------------------------------------------------------

bool cLuxClosestCharColliderCallback::BeforeIntersect(iPhysicsBody *apBody)
{
	return apBody->GetCollideCharacter() && apBody->IsCharacter()==false;
}

//-----------------------------------------------------------------------

bool cLuxClosestCharColliderCallback::OnIntersect(iPhysicsBody *apBody,cPhysicsRayParams *apParams)
{
	if(apParams->mfDist < mfClosestDist)
	{
		mfClosestDist = apParams->mfDist;
		mvClosestNormal = apParams->mvNormal;
		mpClosestBody = apBody;
	}

	return true;
}


//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// ATTACK RAY CALLBACK
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxAttackRayCallback::Setup(iPhysicsBody *apSkipBody)
{
	mpSkipBody = apSkipBody;
	mbIntersection = false;
}

//-----------------------------------------------------------------------

bool cLuxAttackRayCallback::BeforeIntersect(iPhysicsBody *apBody)
{
	if(apBody->IsCharacter() || apBody->GetCollide()==false || mpSkipBody == apBody)
	{
		return false;
	}
	return true;
}

bool cLuxAttackRayCallback::OnIntersect(iPhysicsBody *apBody,cPhysicsRayParams *apParams)
{
	mbIntersection = true;

	return false;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxMapHelper::cLuxMapHelper() : iLuxUpdateable("LuxMapHelper")
{
	
}

//-----------------------------------------------------------------------

cLuxMapHelper::~cLuxMapHelper()
{
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMapHelper::OnStart()
{
	
}

//-----------------------------------------------------------------------

void cLuxMapHelper::Update(float afTimeStep)
{
}

//-----------------------------------------------------------------------

void cLuxMapHelper::Reset()
{

}

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------


bool cLuxMapHelper::CheckLineOfSight(const cVector3f& avStart, const cVector3f& avEnd, bool abCheckShadows,
									 bool abCheckOnlyStatic, iLuxEntity *apSkipEntity)
{
	////////////////////////////
	//Check so there really is a world
	cLuxMap *pCurrentMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	if(pCurrentMap==NULL) return false;

	iPhysicsWorld *pPhysicsWorld = pCurrentMap->GetPhysicsWorld();

	mLineOfSightCallback.Reset();
	mLineOfSightCallback.SetCheckShadow(abCheckShadows);
	mLineOfSightCallback.SetCheckOnlyStatic(abCheckOnlyStatic);
	mLineOfSightCallback.SetSkipEntity(apSkipEntity);
	pPhysicsWorld->CastRay(	&mLineOfSightCallback, avStart,avEnd,false,false,false,true);

	return mLineOfSightCallback.GetIntersected()==false;
}
//-----------------------------------------------------------------------

bool cLuxMapHelper::GetClosestEntity(	const cVector3f& avStart,const cVector3f& avDir, float afRayLength,
										float *afDistance, iPhysicsBody** apBody, iLuxEntity **apEntity)
{
	cLuxMap *pCurrentMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	if(pCurrentMap==NULL) return false;

	iPhysicsWorld *pPhysicsWorld = pCurrentMap->GetPhysicsWorld();

	mClosestEntityCallback.Reset();
	cVector3f vEnd = avStart + avDir*afRayLength;
	pPhysicsWorld->CastRay(	&mClosestEntityCallback, avStart,vEnd,true,false,false,true);

	//LogUpdate(" - Bodies checked: %d, Length: %f\n", mClosestEntityCallback.mlCheckCount, (vEnd - avStart).Length());

	iPhysicsBody *pBodyFound = mClosestEntityCallback.mpClosestBody;
	if(afDistance)	*afDistance = mClosestEntityCallback.mfClosestDist;
	if(apBody)		*apBody = pBodyFound;
	if(apEntity)	*apEntity = pBodyFound ? GetBodyEntity(pBodyFound) : NULL;

	return *apEntity != NULL;
}

//-----------------------------------------------------------------------

bool cLuxMapHelper::GetClosestCharCollider(const cVector3f& avStart,const cVector3f& avDir, float afRayLength, float *afDistance, cVector3f *avNormal, iPhysicsBody** apBody)
{
	cLuxMap *pCurrentMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	if(pCurrentMap==NULL) return false;

	iPhysicsWorld *pPhysicsWorld = pCurrentMap->GetPhysicsWorld();

	mClosestharColliderCallback.Reset();
	cVector3f vEnd = avStart + avDir*afRayLength;
	pPhysicsWorld->CastRay(	&mClosestharColliderCallback, avStart,vEnd,true,true,false,true);

	iPhysicsBody *pBodyFound = mClosestharColliderCallback.mpClosestBody;
	if(afDistance)	*afDistance = mClosestharColliderCallback.mfClosestDist;
	if(avNormal)	*avNormal = mClosestharColliderCallback.mvClosestNormal;
	if(apBody)		*apBody = pBodyFound;
	
	return  pBodyFound!=NULL;
}

//-----------------------------------------------------------------------

// Retail cLuxMapHelper::ShapeDamage and cLuxAttackShapeCallback (0x16c090). Retail
// gets the bodies a frame later; here the damage is done on return.
void cLuxMapHelper::ShapeDamage(iCollideShape *apShape, const cMatrixf& a_mtxTransform, const cLuxShapeDamage& aDamage)
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	if(pMap==NULL || apShape==NULL) return;
	iPhysicsWorld *pPhysicsWorld = pMap->GetPhysicsWorld();
	cWorld *pWorld = pMap->GetWorld();
	cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
	iPhysicsBody *pPlayerBody = pPlayer->GetCharacterBody() ? pPlayer->GetCharacterBody()->GetCurrentBody() : NULL;

	cBoundingVolume shapeBV = apShape->GetBoundingVolume();
	shapeBV.SetTransform(cMath::MatrixMul(a_mtxTransform, shapeBV.GetTransform()));
	std::vector<iPhysicsBody*> vBodies;
	pPhysicsWorld->GetBodiesInBV(&shapeBV, &vBodies);

	for(iPhysicsBody *pBody : vBodies)
	{
		if(pBody->IsActive()==false || pBody->GetCollide()==false) continue;

		const bool bPlayer = pBody == pPlayerBody;
		iLuxEntity *pEntity = (iLuxEntity*)pBody->GetUserData();
		if(bPlayer)						{ if(aDamage.mbCheckPlayer==false) continue; pEntity = NULL; }
		else if(pBody->IsCharacter())
		{
			if(aDamage.mbCheckAgents==false) continue;
			if(pBody->GetCharacterBody()) pEntity = (iLuxEntity*)pBody->GetCharacterBody()->GetUserData();
		}
		else if(pEntity && aDamage.mbCheckProps==false) continue;

		if(cMath::CheckBVIntersection(shapeBV, *pBody->GetBoundingVolume())==false) continue;
		cCollideData collideData;
		collideData.SetMaxSize(4);
		if(pPhysicsWorld->CheckShapeCollision(apShape, a_mtxTransform, pBody->GetShape(), pBody->GetLocalMatrix(), collideData, 4, false)==false) continue;

		// Behind something?
		mAttackRayCallback.Setup(pBody);
		pPhysicsWorld->CastRay(&mAttackRayCallback, aDamage.mvOrigin, pBody->GetWorldPosition(), false, false, false, true);
		if(mAttackRayCallback.mbIntersection) continue;

		cVector3f vHitPos = 0;
		for(int i=0; i<collideData.mlNumOfPoints; ++i) vHitPos += collideData.mvContactPoints[i].mvPoint;
		if(collideData.mlNumOfPoints > 0) vHitPos = vHitPos / (float)collideData.mlNumOfPoints;

		////////////////////
		// Push
		iCharacterBody *pCharBody = pBody->IsCharacter() ? pBody->GetCharacterBody() : NULL;
		const float fMass = pCharBody ? pCharBody->GetMass() : pBody->GetMass();
		if(fMass > 0)
		{
			cVector3f vDir = vHitPos - aDamage.mvOrigin;
			if(vDir.Length() > 0.0001f) vDir.Normalize();
			const cVector3f vImpulse = vDir * cMath::Min(aDamage.mfForce / fMass, aDamage.mfMaxImpulse);
			if(pCharBody)	pCharBody->AddForceVelocity(vImpulse);
			else			pBody->AddImpulseAtPosition(vImpulse, vHitPos);
		}

		////////////////////
		// Sound and particles of the material
		cSurfaceData *pSurface = pBody->GetMaterial() ? pBody->GetMaterial()->GetSurfaceData() : NULL;
		if(cSurfaceImpactData *pHit = pSurface ? pSurface->GetHitDataFromSpeed(aDamage.mfHitSpeed) : NULL)
		{
			if(pHit->GetSoundName() != "")
				if(cSoundEntity *pSound = pWorld->CreateSoundEntity("HitSound", pHit->GetSoundName(), true)) pSound->SetPosition(vHitPos);
			if(pHit->GetPSName() != "")
				if(cParticleSystem *pPS = pWorld->CreateParticleSystem("HitPS", pHit->GetPSName(), 1)) pPS->SetPosition(vHitPos);
		}

		////////////////////
		// Damage
		const float fDamage = cMath::RandRectf(aDamage.mfMinDamage, aDamage.mfMaxDamage);
		if(bPlayer)			pPlayer->GiveDamage(fDamage, aDamage.mlStrength, aDamage.mlDamageType, aDamage.mfPlayerMinHealth, aDamage.msSource);
		else if(pEntity)	pEntity->GiveDamage(fDamage, aDamage.mlStrength);
	}
}

//-----------------------------------------------------------------------

void cLuxMapHelper::BoxDamage(const cVector3f& avSize, const cVector3f& avPos, const cVector3f& avForward, float afDistance, cLuxShapeDamage aDamage)
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	if(pMap==NULL) return;
	iCollideShape *pShape = pMap->GetPhysicsWorld()->CreateBoxShape(avSize, NULL);
	cMatrixf mtxTransform = cMath::MatrixRotateY(std::atan2(avForward.x, avForward.z));
	mtxTransform.SetTranslation(avPos + avForward * afDistance);
	aDamage.mvOrigin = avPos;
	ShapeDamage(pShape, mtxTransform, aDamage);
	pMap->GetPhysicsWorld()->DestroyShape(pShape);
}

//-----------------------------------------------------------------------

bool cLuxMapHelper::SenseLightLevel(uint64_t alKey, const cVector3f& avPos, iLight *apSkipLight, float& afLevel)
{
	cGraphics *pGraphics = Interface<cEngine>::Get()->GetGraphics();
	cLightProbeQuery *pProbe = pGraphics ? pGraphics->lightProbe : NULL;
	if(pProbe==NULL) return false;

	cVector3f vIrradiance;
	if(pProbe->Sense(alKey, avPos, apSkipLight, vIrradiance)==false) return false;

	afLevel = LuxLightLevelFromIrradiance(vIrradiance.x, vIrradiance.y, vIrradiance.z);
	return true;
}

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------


