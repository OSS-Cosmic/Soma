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

bool cLuxLineOfSightCallback::BeforeIntersect(iPhysicsBody *apBody)
{
	if(apBody->IsCharacter() || apBody->GetCollide()==false || (mbCheckShadow && apBody->GetBlocksLight()==false) )
	{
		return false;
	}

	if(mbCheckOnlyStatic && apBody->GetMass() != 0) return false;

	iLuxEntity* pEntity = (iLuxEntity*)apBody->GetUserData();
	if(pEntity && pEntity == mpSkipEntity) return false;
	if(pEntity && pEntity->GetMeshEntity())
	{
		cMeshEntity *pMeshEntity = pEntity->GetMeshEntity();
		if(pMeshEntity)
		{
			bool bFoundSolid = false;
			for(int i=0; i< pMeshEntity->GetSubMeshEntityNum(); ++i)
			{
				cSubMeshEntity *pSubMeshEnt = pMeshEntity->GetSubMeshEntity(i);
				if(pSubMeshEnt->GetEntityParent() != (iEntity3D*)apBody)
				{ 
					continue;
				}

				cMaterial *pMaterial = pSubMeshEnt->GetMaterial(); 
				if(	pMaterial && pMaterial->GetType()->IsTranslucent()==false &&
					(mbCheckShadow==false || pSubMeshEnt->GetRenderFlagBit(eRenderableFlag_ShadowCaster)) )
				{
					bFoundSolid = true;
					break;
				}
			}
			if(bFoundSolid==false)
			{
				//if(bDebug)Log("Out on non solid!\n");
				return false;
			}
		}
		else
		{
			return false;
		}
	}

	return true;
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

	iLuxEntity* pEntity = (iLuxEntity*)apBody->GetUserData();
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
	if(apEntity)	*apEntity = pBodyFound ? (iLuxEntity*)pBodyFound->GetUserData() : NULL;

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


