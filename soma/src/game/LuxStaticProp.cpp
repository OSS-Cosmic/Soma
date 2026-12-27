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

#include "LuxStaticProp.h"
#include "system/Trace.h"

#include "LuxMap.h"
#include "LuxPlayer.h"
#include "LuxInteractConnections.h"



//////////////////////////////////////////////////////////////////////////
// LOADER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxStaticPropLoader::cLuxStaticPropLoader(const tString& asName) : cEntityLoader_Object(asName)
{
	mbLoadAsStatic = true;
	mbCreatesStaticEntity = true;
}

//-----------------------------------------------------------------------

void cLuxStaticPropLoader::BeforeLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars)
{

}

//-----------------------------------------------------------------------

// HPL3 collide group "-player": the bodies do not collide with the player (e.g.
// the apartment bed, which has its own collider). The groups themselves are set
// by cLuxMap::ApplyStaticCollideGroups.
static void ApplyCollideGroup(cResourceVarsObject *apInstanceVars, std::vector<iPhysicsBody*>& avBodies)
{
	if(apInstanceVars==NULL) return;
	tStringVec vGroups;
	cString::GetStringVec(apInstanceVars->GetVarString("CollideGroup", ""), vGroups, NULL);
	for(const tString &sGroup : vGroups)
	{
		if(cString::ToLowerCase(sGroup) != "-player") continue;
		for(iPhysicsBody *pBody : avBodies) pBody->SetCollideCharacter(false);
	}
}

void cLuxStaticPropLoader::AfterLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars)
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpCurrentMapLoading;
	if(pMap==NULL) return;

	ApplyCollideGroup(apInstanceVars, mvBodies);
	if(apInstanceVars) pMap->AddStaticCollideGroup(apInstanceVars->GetVarString("CollideGroup", ""), mvBodies);

	// ATTENTION!
	// The entity classes is only be used if for some reason 
	// static props needs to be turned of or what not.

	/*cLuxStaticProp *pStaticProp = hplNew( cLuxStaticProp, (msName, mlID) );

	//////////////////////////////
	// Set data
	pStaticProp->mpMap = pMap;
	pStaticProp->msFileName = msFileName;
	pStaticProp->m_mtxOnLoadTransform = a_mtxTransform;

	pStaticProp->mvBodies = mvBodies;
	pStaticProp->mvJoints = mvJoints;

	pStaticProp->mvLights = mvLights;
	pStaticProp->mvParticleSystems = mvParticleSystems;
	pStaticProp->mvBillboards = mvBillboards;
	pStaticProp->mvLensFlares = mvLensFlares;
	pStaticProp->mvBeams = mvBeams;
	pStaticProp->mvSoundEntities = mvSoundEntities;

	pStaticProp->mpMeshEntity = mpEntity;


	//////////////////////////////
	//Add to the current map
	pMap->AddStaticProp(pStaticProp);*/
	
	///////////////////////////////
	// Instance vars
	if(apInstanceVars)
	{
		if(mpEntity)
		{
			mpEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, apInstanceVars->GetVarBool("CastShadows", true));

			// SOMA per-instance tints, as in cLuxPropLoader::AfterLoad.
			mpEntity->SetColorMul(apInstanceVars->GetVarColor("ColorMul", cColor(1,1)));
			// rgb = tint, a = brightness (decoded by GlobalManagedSets DecodeDisplayIllum).
			const cColor illumColor = apInstanceVars->GetVarColor("IllumColor", cColor(1,1));
			const float fIllumBrightness = cMath::Max(apInstanceVars->GetVarFloat("IllumBrightness", 1.0f), 0.0f);
			mpEntity->SetIllumColor(cColor(illumColor.r, illumColor.g, illumColor.b, fIllumBrightness));
			// The brightness is display-only: GI uses the tint at full strength.
			mpEntity->SetRenderFlagBit(eRenderableFlag_GiIgnoreIllumBrightness, true);
			mpEntity->SetGiEmissionMul(cMath::Max(apInstanceVars->GetVarFloat("IllumLightMul", mpEntity->GetGiEmissionMul()), 0.0f));
		}
	}
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTOR
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------


cLuxStaticProp::cLuxStaticProp(const tString &asName, int alID)
{
	msName = asName;
	mlID = alID;
}

cLuxStaticProp::~cLuxStaticProp()
{
	cWorld *pWorld = mpMap->GetWorld();
	iPhysicsWorld *pPhysicsWorld = pWorld->GetPhysicsWorld();

	////////////////////
	// Destroy physics
	{
		//Joints
		for(size_t i=0; i<mvJoints.size(); ++i)
		{
			iPhysicsJoint *pJoint = mvJoints[i];

			if(pJoint && pPhysicsWorld->JointExists(pJoint))
			{
				pPhysicsWorld->DestroyJoint(pJoint);
			}
		}

		//Bodies
		for(size_t i=0; i<mvBodies.size(); ++i)
		{
			iPhysicsBody *pBody = mvBodies[i];

			pWorld->GetPhysicsWorld()->DestroyBody(pBody);
		}
	}

	////////////////////
	// Destroy graphics
	{
		//Mesh entity
		if(mpMeshEntity) pWorld->DestroyMeshEntity(mpMeshEntity);

		//Lights
		for(size_t i=0; i<mvLights.size(); ++i) pWorld->DestroyLight(mvLights[i]);

		//Particle systems
		for(size_t i=0; i<mvParticleSystems.size(); ++i) 
		{
			cParticleSystem *pPS = mvParticleSystems[i];
			if(pPS && pWorld->ParticleSystemExists(pPS)) pPS->Kill();
		}

		//Billboards
		for(size_t i=0; i<mvBillboards.size(); ++i)	pWorld->DestroyBillboard(mvBillboards[i]);
		for(cLensFlare *pFlare : mvLensFlares)		pWorld->DestroyLensFlare(pFlare);

		//Beams
		for(size_t i=0; i<mvBeams.size(); ++i)		pWorld->DestroyBeam(mvBeams[i]);

		//Sound entities
		for(size_t i=0; i<mvSoundEntities.size(); ++i) 	pWorld->DestroySoundEntity(mvSoundEntities[i]);
	}	
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SAVE DATA STUFF
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

kBeginSerializeBase(iLuxStaticProp_SaveData)

kSerializeVar(msName, eSerializeType_String)
kSerializeVar(mlID, eSerializeType_Int32)

kSerializeVar(msFileName, eSerializeType_String)
kSerializeVar(m_mtxOnLoadTransform, eSerializeType_Matrixf)

kEndSerialize()

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

void cLuxStaticColliderLoader::AfterLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars)
{
	cLuxStaticPropLoader::AfterLoad(apRootElem, a_mtxTransform, apWorld, apInstanceVars);

	if(mpEntity)
	{
		mpEntity->SetVisible(false);
		mpEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, false);
	}

	if(apInstanceVars == NULL) return;

	tString sMaterial = apInstanceVars->GetVarString("PhysicsMaterial", "");
	iPhysicsMaterial *pMaterial = NULL;
	if(sMaterial != "" && apWorld)
	{
		pMaterial = apWorld->GetPhysicsWorld()->GetMaterialFromName(sMaterial);
		if(pMaterial == NULL) HPL_Error("Game", false, "StaticCollider '%s': physics material '%s' does not exist!", msName.c_str(), sMaterial.c_str());
	}

	for(iPhysicsBody *pBody : mvBodies)
	{
		pBody->SetCollideCharacter(apInstanceVars->GetVarBool("CollideCharacter", pBody->GetCollideCharacter()));
		pBody->SetCollide(apInstanceVars->GetVarBool("CollideNonCharacter", pBody->GetCollide()));
		pBody->SetBlocksLight(apInstanceVars->GetVarBool("BlocksLightAndLOS", false));
		if(pMaterial) pBody->SetMaterial(pMaterial);
	}
	ApplyCollideGroup(apInstanceVars, mvBodies);
}

//-----------------------------------------------------------------------
