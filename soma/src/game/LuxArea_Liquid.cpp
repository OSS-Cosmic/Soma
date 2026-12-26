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

#include "LuxArea_Liquid.h"
#include "system/Trace.h"

#include "LuxMap.h"
#include "LuxPlayer.h"
#include "LuxEntityScript.h"
#include "LuxMapHandler.h"
#include "LuxVoiceHandler.h"
#include "graphics/Graphics.h"
#include "graphics/MeshCreator.h"
#include "resources/HpmMapAdapter.h"
#include "scene/FogArea.h"
#include <angelscript.h>


//////////////////////////////////////////////////////////////////////////
// LOADER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxAreaLoader_Liquid::cLuxAreaLoader_Liquid(const tString& asName) : iLuxAreaLoader(asName)
{

}

cLuxAreaLoader_Liquid::~cLuxAreaLoader_Liquid()
{

}

//-----------------------------------------------------------------------

iLuxArea *cLuxAreaLoader_Liquid::CreateArea(const tString& asName, int alID, cLuxMap *apMap)
{
	cLuxArea_Liquid *pArea = hplNew(cLuxArea_Liquid, (asName, alID, apMap));
	return pArea;
}

//-----------------------------------------------------------------------

void cLuxAreaLoader_Liquid::LoadVariables(iLuxArea *apArea, cWorld *apWorld)
{
	cLuxArea_Liquid *pLiquidArea = static_cast<cLuxArea_Liquid*>(apArea);

	pLiquidArea->mfDensity = GetVarFloat("Density",0);
	pLiquidArea->mfLinearViscosity = GetVarFloat("LinearViscosity",0);
	pLiquidArea->mfAngularViscosity = GetVarFloat("AngularViscosity",0);

	tString sPhysicsMaterial = GetVarString("PhysicsMaterial", "");
	pLiquidArea->mpPhysicsMaterial = apWorld->GetPhysicsWorld()->GetMaterialFromName(sPhysicsMaterial);
	if(pLiquidArea->mpPhysicsMaterial ==NULL)
		HPL_Error("Game", false, "Could not load physics material '%s' for liquid area '%s'!",sPhysicsMaterial.c_str(), pLiquidArea->msName.c_str());

	pLiquidArea->mbHasWaves = GetVarBool("HasWaves",false);
	pLiquidArea->mfWaveAmp = GetVarFloat("WaveAmp",0);
	pLiquidArea->mfWaveFreq = GetVarFloat("WaveFreq",0);

	pLiquidArea->mfPlayerSpeedMul = GetVarFloat("PlayerSpeedMul",0.8f);

	float fMaxWaveDistance = GetVarFloat("MaxWaveDistance",25);
	pLiquidArea->mfMaxWaveDistanceSqr = fMaxWaveDistance*fMaxWaveDistance;

	// Maps keep the authors' absolute paths ("D:/.../redist/textures/liquid/water/waterplane.mat").
	pLiquidArea->msUpperMaterial = HpmNormalizeResourcePath(GetVarString("UpperMaterial", ""));
	pLiquidArea->msLowerMaterial = HpmNormalizeResourcePath(GetVarString("LowerMaterial", ""));
	pLiquidArea->mfGridSize = GetVarFloat("GridSize", 0);
	pLiquidArea->mfTextureTileSize = GetVarFloat("TextureTileSize", 1);

	pLiquidArea->mbUseFog = GetVarBool("UseFog", false);
	pLiquidArea->mFogColor = GetVarColor("FogColor", cColor(1,1));
	pLiquidArea->mfFogStart = GetVarFloat("FogStart", 0);
	pLiquidArea->mfFogEnd = GetVarFloat("FogEnd", 2);
	pLiquidArea->mfFogFalloffExp = GetVarFloat("FogFalloffExp", 2);
	pLiquidArea->mfFogBrightness = GetVarFloat("FogBrightness", 1);
	pLiquidArea->mbFogUnderwater = GetVarBool("FogUnderwater", false);
	pLiquidArea->mbFogSkybox = GetVarBool("FogSkybox", false);

	pLiquidArea->msCameraCollideCallback = GetVarString("CameraCollideCallback", "");
}

void cLuxAreaLoader_Liquid::Load(const tString &asName, int alID, bool abActive, const cVector3f &avSize, const cMatrixf &a_mtxTransform,cWorld *apWorld)
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpCurrentMapLoading;
	if(pMap) pMap->ResetLatestEntity();

	iLuxAreaLoader::Load(asName, alID, abActive, avSize, a_mtxTransform, apWorld);

	iLuxEntity *pEntity = pMap ? pMap->GetLatestEntity() : NULL;
	if(pEntity && pEntity->GetScriptComponent())
		pEntity->GetScriptComponent()->SetupAfterLoad(apWorld, this, NULL, false);
}

void cLuxAreaLoader_Liquid::SetupArea(iLuxArea *apArea, cWorld *apWorld)
{
	// EntityTypes.cfg has this one liquid type. The script does the splash on the lens and the effect presets.
	cLuxEntityScript *pScript = hplNew(cLuxEntityScript, (apArea));
	apArea->SetScriptComponent(pScript);
	if(pScript->Load("areas/LiquidArea_Default.hps", "cScrLiquidAreaDefault", "cLuxLiquidArea")==false)
		apArea->SetScriptComponent(NULL);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxArea_Liquid::cLuxArea_Liquid(const tString &asName, int alID, cLuxMap *apMap)  : iLuxArea(asName,alID,apMap, eLuxAreaType_Liquid)
{
	mpPhysicsMaterial = NULL;
	mbFullGameSave = true;

	mfTimeCount = 0;
}

//-----------------------------------------------------------------------

cLuxArea_Liquid::~cLuxArea_Liquid()
{
	cWorld *pWorld = mpMap->GetWorld();
	if(mpSurface) pWorld->DestroyMeshEntity(mpSurface);
	if(mpFog) pWorld->DestroyFogArea(mpFog);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxArea_Liquid::SetupAfterLoad(cWorld *apWorld)
{
	CreateSurface(apWorld);
	UpdateSurface();
}

//-----------------------------------------------------------------------

void cLuxArea_Liquid::CreateSurface(cWorld *apWorld)
{
	const cVector3f vSize = mpBody->GetShape()->GetSize();

	if(mpSurface==NULL && (msUpperMaterial != "" || msLowerMaterial != ""))
	{
		cMesh *pMesh = Interface<cEngine>::Get()->GetGraphics()->GetMeshCreator()->CreateGridPlane(
			msName+"_LiquidPlane", cVector2f(vSize.x, vSize.z), mfGridSize, mfTextureTileSize, msUpperMaterial, msLowerMaterial);
		mpSurface = apWorld->CreateMeshEntity(msName+"_LiquidPlane", pMesh, false);
		mpSurface->SetIsSaved(false);
		mpSurface->SetRenderFlagBit(eRenderableFlag_ShadowCaster, false);
		if(cSubMeshEntity *pLower = mpSurface->GetSubMeshEntityName("Lower"))
			pLower->SetRenderFlagBit(eRenderableFlag_VisibleInReflection, false);
		mpSurface->SetVisible(mbActive);
	}

	if(mpFog==NULL && mbUseFog)
	{
		mpFog = apWorld->CreateFogArea(msName+"_LiquidFog", false);
		mpFog->SetSize(vSize);
		mpFog->SetColor(mFogColor);
		mpFog->SetStart(mfFogStart);
		mpFog->SetEnd(mfFogEnd);
		mpFog->SetFalloffExp(mfFogFalloffExp);
		mpFog->SetBrightness(mfFogBrightness);
		mpFog->SetUnderwater(mbFogUnderwater);
		mpFog->SetUseSkybox(mbFogSkybox);
		mpFog->SetRenderFlagBit(eRenderableFlag_VisibleInReflection, false);
		mpFog->SetIsSaved(false);
		mpFog->SetVisible(mbActive);
	}
}

void cLuxArea_Liquid::UpdateSurface()
{
	if(mpBody==NULL) return;
	const cMatrixf& mtxArea = mpBody->GetLocalMatrix();
	m_mtxSurfaceArea = mtxArea;
	const float fHalfHeight = mpBody->GetShape()->GetSize().y/2;
	const cVector3f vTop = mtxArea.GetTranslation() + cVector3f(0,fHalfHeight,0);

	mSurfacePlane.FromNormalPoint(cVector3f(0,1,0), cVector3f(0,vTop.y,0));

	if(mpSurface)
	{
		cMatrixf mtxSurface = mtxArea;
		mtxSurface.SetTranslation(vTop);
		mpSurface->SetMatrix(mtxSurface);
	}
	if(mpFog) mpFog->SetMatrix(mtxArea);
}

//-----------------------------------------------------------------------

void cLuxArea_Liquid::OnSetActive(bool abX)
{
	super_class::OnSetActive(abX);
	if(mpSurface) mpSurface->SetVisible(abX);
	if(mpFog) mpFog->SetVisible(abX);

	// Retail forgets the camera without the leave callback, and leaves the underwater effect to the scripts.
	mbCameraInside = false;
}

//-----------------------------------------------------------------------

// Retail tests a small sphere at the camera, but only if the camera itself is in the area's bounds.
void cLuxArea_Liquid::UpdateCamera()
{
	cViewport *pViewport = Interface<cLuxBase>::Get()->mpMapHandler->GetViewport();
	cCamera *pCamera = pViewport ? pViewport->GetCamera() : NULL;
	if(pCamera==NULL || mpMap != Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()) return;

	const cVector3f vLocal = cMath::MatrixMul(cMath::MatrixInverse(mpBody->GetLocalMatrix()), pCamera->GetPosition());
	const cVector3f vHalf = mpBody->GetShape()->GetSize() * 0.5f;
	const bool bInside = std::abs(vLocal.x) <= vHalf.x && std::abs(vLocal.y) <= vHalf.y && std::abs(vLocal.z) <= vHalf.z;
	if(bInside == mbCameraInside) return;

	mbCameraInside = bInside;
	OnCameraChange(bInside);
}

void cLuxArea_Liquid::OnCameraChange(bool abInside)
{
	cLuxVoiceHandler *pVoices = Interface<cLuxBase>::Get()->mpVoiceHandler;
	if(abInside)	pVoices->AddUnderwaterUser();
	else			pVoices->RemoveUnderwaterUser();
	pVoices->SwitchUnderwater(abInside, true); // stays on while anything else needs it

	if(msCameraCollideCallback != "")
		LuxCallMapScript("void", msCameraCollideCallback, "int", [&](asIScriptContext *apCtx) { apCtx->SetArgDWord(0, abInside ? 1 : -1); });

	if(mpScriptComponent)
		mpScriptComponent->GetObject()->CallVoid(abInside ? "void OnCameraEnter()" : "void OnCameraExit()");
}

//-----------------------------------------------------------------------

void cLuxArea_Liquid::OnUpdate(float afTimeStep)
{
	//Do not update this unless it is a proper game update (when eveything is 100% intialized)
	if(afTimeStep < Interface<cEngine>::Get()->GetStepSize()*0.8f) return;

	const bool bMoved = !(mpBody->GetLocalMatrix() == m_mtxSurfaceArea);
	if(bMoved) UpdateSurface();
	UpdateCamera();
	if(mbActive==false) return; // the callback may have drained the area

	///////////////////////////
	// Get data
	iPhysicsWorld *pPhysicsWorld = mpMap->GetPhysicsWorld();
	iPhysicsBody *pAreaBody = mpBody;
	
	float fSurfaceY =	mpBody->GetWorldPosition().y + mpBody->GetShape()->GetSize().y /2;

	cCollideData collideData;
	collideData.SetMaxSize(1);

	///////////////////////////
	// Update count
	mfTimeCount += afTimeStep;

	
	///////////////////////////
	// Iterate bodies
	std::vector<iPhysicsBody*> vBodies;
	pPhysicsWorld->GetBodiesInBV(mpBody->GetBoundingVolume(),&vBodies);
	
	for(size_t i=0; i<vBodies.size(); ++i)
	{
		iPhysicsBody *pBody = vBodies[i];

		if(pBody->GetCollide()==false || pBody->IsActive()==false) continue;
		if(pBody->GetMass()==0 && pBody->IsCharacter()==false) continue;

		bool bInsideWater = true;

		/////////////////////////
		//Bounding volume check
		if(cMath::CheckBVIntersection(*pBody->GetBoundingVolume(), *pAreaBody->GetBoundingVolume())==false)
		{
			bInsideWater = false;
		}

		///////////////////////////////
		//Check for collision
		if(bInsideWater)
		{
			if(pPhysicsWorld->CheckShapeCollision(	pBody->GetShape(),pBody->GetLocalMatrix(), pAreaBody->GetShape(), pAreaBody->GetLocalMatrix(),
													collideData,1, false)==false)
			{
				bInsideWater = false;
			}
		}
		
		/////////////////////////
		//Character specific
		if(pBody->IsCharacter())
		{
			DoBuoyancyOnCharBody(pBody->GetCharacterBody(),fSurfaceY, bInsideWater);
		}
		/////////////////////////
		//Normal body specific
		else
		{
			DoBuoyancyOnBody(pBody, fSurfaceY, bInsideWater, bMoved);
		}
	}
	
}

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

// Retail 0x10013ff80: gravity is left to whatever is holding the prop.
static bool IsHeld(iPhysicsBody *apBody)
{
	iLuxEntity *pEntity = static_cast<iLuxEntity*>(apBody->GetUserData());
	return pEntity && pEntity->GetScriptComponent() && pEntity->GetScriptComponent()->IsInteractedWith();
}

static void SetFloating(iPhysicsBody *apBody, bool abX)
{
	const float fMaxSpeed = abX ? 1.0f : 20.0f;
	apBody->SetIsUnderwater(abX);
	if(IsHeld(apBody)==false) apBody->SetGravity(abX==false);
	apBody->SetMaxLinearSpeed(fMaxSpeed);
	apBody->SetMaxAngularSpeed(fMaxSpeed);
}

void cLuxArea_Liquid::DoBuoyancyOnBody(iPhysicsBody *apBody, float afSurfaceY, bool abInsideWater, bool abMoved)
{
	/////////////////////////
	//Check if in water
	if(abInsideWater==false)
	{
		apBody->SetBuoyancyActive(false);
		if(apBody->GetNoGravityWhenUnderwater() && apBody->GetIsUnderwater()) SetFloating(apBody, false);
		return;
	}
	// A light prop hangs in the water once it is completely below the surface.
	if(apBody->GetNoGravityWhenUnderwater())
		SetFloating(apBody, apBody->GetBoundingVolume()->GetMax().y <= mpBody->GetBoundingVolume()->GetMax().y);

	/////////////////////////
	//Interaction check


	///////////////////////////////
	//Add Buoyancy
	if(apBody->GetBuoyancyActive()==false)
	{
		apBody->SetBuoyancySurface(mSurfacePlane);
		apBody->SetBuoyancyDensity(mfDensity);
		apBody->SetBuoyancyLinearViscosity(mfLinearViscosity);
		apBody->SetBuoyancyAngularViscosity(mfAngularViscosity);

		SplashEffect(apBody, afSurfaceY);

		apBody->SetBuoyancyActive(true);
	}

	////////////////////////
	// Add waves
	cVector3f vCamPos = Interface<cLuxBase>::Get()->mpPlayer->GetCamera()->GetPosition();
	float fDistSqr = cMath::Vector3DistSqr(vCamPos, apBody->GetLocalPosition());
	if(mbHasWaves && fDistSqr < mfMaxWaveDistanceSqr)
	{
		cVector3f vPos = cMath::MatrixMul(apBody->GetLocalMatrix(),apBody->GetMassCentre());

		float fAddX = sin(mfTimeCount * mfWaveFreq + vPos.x * 15)*mfWaveAmp*0.3f;
		float fAddZ = sin(mfTimeCount * mfWaveFreq + vPos.z * 15)*mfWaveAmp*0.3f;

		cPlanef tempPlane;
		tempPlane.FromNormalPoint(	cVector3f(0,1,0), cVector3f(0,afSurfaceY + fAddX + fAddZ,0));

		apBody->SetBuoyancySurface(tempPlane);
		apBody->Enable();
	}
	// The water level has changed around the body.
	else if(abMoved)
	{
		apBody->SetBuoyancySurface(mSurfacePlane);
		apBody->Enable();
	}
}

//-----------------------------------------------------------------------

void cLuxArea_Liquid::DoBuoyancyOnCharBody(iCharacterBody *apCharBody, float afSurfaceY, bool abInsideWater)
{
	// Retail 0x8244b0: only the player is handled; it keeps a list of the
	// liquid areas it is in and splashes when it enters one.
	cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
	if(apCharBody != pPlayer->GetCharacterBody()) return;

	bool bUsed = pPlayer->GetIsLiquidAreaUsed(this);
	if(abInsideWater && bUsed==false)
	{
		SplashEffect(apCharBody->GetCurrentBody(), afSurfaceY);
		pPlayer->AddUsedLiquidArea(this);
	}
	else if(abInsideWater==false && bUsed)
	{
		pPlayer->RemoveUsedLiquidArea(this);
	}
}

//-----------------------------------------------------------------------

void cLuxArea_Liquid::SplashEffect(iPhysicsBody *apBody, float afSurfaceY)
{
	if(mpPhysicsMaterial==NULL) return;

	cSurfaceData *pSurface = mpPhysicsMaterial->GetSurfaceData();

	float fSpeed;
	if(apBody->IsCharacter())
		fSpeed = apBody->GetCharacterBody()->GetForceVelocity().Length();
	else
		fSpeed = apBody->GetLinearVelocity().Length();

	cSurfaceImpactData *pImpact = pSurface->GetImpactDataFromSpeed(fSpeed);

	if(pImpact == NULL) return;

	cVector3f vEffectPos = cMath::MatrixMul(apBody->GetLocalMatrix(),apBody->GetMassCentre());
	vEffectPos.y = afSurfaceY+0.01f;

	cWorld *pWorld = mpMap->GetWorld();

	if(pImpact->GetPSName() != "")
	{
		cParticleSystem *pPS = pWorld->CreateParticleSystem("Splash", pImpact->GetPSName(),1);

		if(pPS) pPS->SetPosition(vEffectPos);
	}

	if(pImpact->GetSoundName() != "")
	{
		cSoundEntity *pSound = pWorld->CreateSoundEntity("Splash",pImpact->GetSoundName(),true);
		
		if(pSound)
		{
			pSound->SetPosition(vEffectPos);
			pSound->SetParam("mass", apBody->GetMass());
			pSound->SetParam("speed", fSpeed);
		}
	}
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SAVE DATA STUFF
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

kBeginSerialize(cLuxArea_Liquid_SaveData, iLuxArea_SaveData)
kSerializeVar(mfDensity, eSerializeType_Float32)
kSerializeVar(mfLinearViscosity, eSerializeType_Float32)
kSerializeVar(mfAngularViscosity, eSerializeType_Float32)

kSerializeVar(msPhysicsMaterial, eSerializeType_String)

kSerializeVar(mbHasWaves, eSerializeType_Bool)
kSerializeVar(mfWaveAmp, eSerializeType_Float32)
kSerializeVar(mfWaveFreq, eSerializeType_Float32)

kSerializeVar(mfPlayerSpeedMul, eSerializeType_Float32)
kSerializeVar(mfMaxWaveDistanceSqr, eSerializeType_Float32)

kEndSerialize()

//-----------------------------------------------------------------------

iLuxArea* cLuxArea_Liquid_SaveData::CreateArea(cLuxMap *apMap)
{
	return hplNew(cLuxArea_Liquid, (msName, mlID, apMap));
}

//-----------------------------------------------------------------------

iLuxEntity_SaveData* cLuxArea_Liquid::CreateSaveData()
{
	return hplNew(cLuxArea_Liquid_SaveData, ());
}

//-----------------------------------------------------------------------

void cLuxArea_Liquid::SaveToSaveData(iLuxEntity_SaveData* apSaveData)
{
	super_class::SaveToSaveData(apSaveData);
	cLuxArea_Liquid_SaveData *pData = static_cast<cLuxArea_Liquid_SaveData*>(apSaveData);

	if(mpPhysicsMaterial)
		pData->msPhysicsMaterial = mpPhysicsMaterial->GetName();

	kCopyToVar(pData, mfDensity);
	kCopyToVar(pData, mfLinearViscosity);
	kCopyToVar(pData, mfAngularViscosity);

	kCopyToVar(pData, mbHasWaves);
	kCopyToVar(pData, mfWaveAmp);
	kCopyToVar(pData, mfWaveFreq);

	kCopyToVar(pData, mfPlayerSpeedMul);
	kCopyToVar(pData, mfMaxWaveDistanceSqr);

}

//-----------------------------------------------------------------------

void cLuxArea_Liquid::LoadFromSaveData(iLuxEntity_SaveData* apSaveData)
{
	super_class::LoadFromSaveData(apSaveData);
	cLuxArea_Liquid_SaveData *pData = static_cast<cLuxArea_Liquid_SaveData*>(apSaveData);

	if(pData->msPhysicsMaterial != "")
	{
		mpPhysicsMaterial = mpMap->GetPhysicsWorld()->GetMaterialFromName(pData->msPhysicsMaterial);
		if(mpPhysicsMaterial ==NULL)
			HPL_Error("Game", false, "Could not load physics material '%s' for liquid area '%s'!",pData->msPhysicsMaterial.c_str(), msName.c_str());
	}

	kCopyFromVar(pData, mfDensity);
	kCopyFromVar(pData, mfLinearViscosity);
	kCopyFromVar(pData, mfAngularViscosity);

	kCopyFromVar(pData, mbHasWaves);
	kCopyFromVar(pData, mfWaveAmp);
	kCopyFromVar(pData, mfWaveFreq);

	kCopyFromVar(pData, mfPlayerSpeedMul);
	kCopyFromVar(pData, mfMaxWaveDistanceSqr);
}

//-----------------------------------------------------------------------

void cLuxArea_Liquid::SetupSaveData(iLuxEntity_SaveData *apSaveData)
{
	super_class::SetupSaveData(apSaveData);

}

//-----------------------------------------------------------------------

