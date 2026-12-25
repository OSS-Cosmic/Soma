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

#ifndef LUX_MAP_HELPER_H
#define LUX_MAP_HELPER_H

//----------------------------------------------

#include "LuxBase.h"

//----------------------------------------------

class iLuxEntity;

//----------------------------------------------

class cLuxLineOfSightCallback : public iPhysicsRayCallback
{
public:
	void Reset();

	bool BeforeIntersect(iPhysicsBody *pBody);
	bool OnIntersect(iPhysicsBody *pBody,cPhysicsRayParams *apParams);

	bool GetIntersected(){ return mbIntersected;}
	void SetCheckShadow(bool abX){ mbCheckShadow = abX;}
	void SetCheckOnlyStatic(bool abX){ mbCheckOnlyStatic = abX;}
	void SetSkipEntity(iLuxEntity *apEntity){ mpSkipEntity = apEntity;}

private:
	bool mbIntersected;
	bool mbCheckShadow;
	bool mbCheckOnlyStatic = false;
	iLuxEntity *mpSkipEntity = NULL;
};

//----------------------------------------------

class cLuxClosestEntityCallback : public iPhysicsRayCallback
{
public:
	void Reset();

	bool BeforeIntersect(iPhysicsBody *apBody);
	bool OnIntersect(iPhysicsBody *apBody,cPhysicsRayParams *apParams);
	
	float mfClosestDist;
	iPhysicsBody *mpClosestBody;
	int mlCheckCount;
};

//----------------------------------------------

class cLuxClosestCharColliderCallback : public iPhysicsRayCallback
{
public:
	void Reset();

	bool BeforeIntersect(iPhysicsBody *apBody);
	bool OnIntersect(iPhysicsBody *apBody,cPhysicsRayParams *apParams);

	float mfClosestDist;
	cVector3f mvClosestNormal;
	iPhysicsBody *mpClosestBody;
	int mlCheckCount;
};

//----------------------------------------------

class cLuxAttackRayCallback : public iPhysicsRayCallback
{
public:
	void Setup(iPhysicsBody *apSkipBody);

	bool BeforeIntersect(iPhysicsBody *apBody);
	bool OnIntersect(iPhysicsBody *apBody,cPhysicsRayParams *apParams);

	iPhysicsBody *mpSkipBody;
	bool mbIntersection;
};

//----------------------------------------------

// What cLuxMapHelper::ShapeDamage does to the bodies the shape touches.
class cLuxShapeDamage
{
public:
	cVector3f mvOrigin = 0;		//Pushes away from here; walls between here and a body protect it
	float mfMinDamage = 0;
	float mfMaxDamage = 0;
	float mfForce = 0;			//Impulse, divided by the body's mass
	float mfMaxImpulse = 0;
	int mlStrength = 0;
	float mfHitSpeed = 0;		//Picks the material's hit sound and particles
	int mlDamageType = 0;
	bool mbCheckAgents = false;
	bool mbCheckPlayer = true;
	bool mbCheckProps = true;
	float mfPlayerMinHealth = 1;	//The player is left with at least this much
	tString msSource;
};

//----------------------------------------------

class cLuxMapHelper : public iLuxUpdateable
{
public:	
	cLuxMapHelper();
	~cLuxMapHelper();
	
	void OnStart();
	void Update(float afTimeStep);
	void Reset();

	bool CheckLineOfSight(const cVector3f& avStart, const cVector3f& avEnd, bool abCheckShadows,
						  bool abCheckOnlyStatic=false, iLuxEntity *apSkipEntity=NULL);

	bool GetClosestEntity(	const cVector3f& avStart,const cVector3f& avDir, float afRayLength,
							float *afDistance, iPhysicsBody** apBody, iLuxEntity **apEntity);

	bool GetClosestCharCollider(const cVector3f& avStart,const cVector3f& avDir, float afRayLength,
								float *afDistance, cVector3f *avNormal, iPhysicsBody** apBody);

	void ShapeDamage(iCollideShape *apShape, const cMatrixf& a_mtxTransform, const cLuxShapeDamage& aDamage);
	// A box in front of an attacker: its size, and how far ahead of avPos its centre is.
	void BoxDamage(const cVector3f& avSize, const cVector3f& avPos, const cVector3f& avForward, float afDistance, cLuxShapeDamage aDamage);

	// How lit a world point is, on the base game's 0..1 scale, measured by the
	// renderer's light sensor (cLightProbeQuery) with shadows and bounce light.
	// alKey names the caller's sensor (cLightProbeQuery::Key); ask with the
	// same key each time. The answer is a few frames old. False while there is
	// none yet: leave afLevel's consumer as it was.
	bool SenseLightLevel(uint64_t alKey, const cVector3f& avPos, iLight *apSkipLight, float& afLevel);

private:
	cLuxLineOfSightCallback mLineOfSightCallback;
	cLuxClosestEntityCallback mClosestEntityCallback;
	cLuxClosestCharColliderCallback mClosestharColliderCallback;
	cLuxAttackRayCallback mAttackRayCallback;
	
};

//----------------------------------------------


#endif // LUX_MAP_HELPER_H
