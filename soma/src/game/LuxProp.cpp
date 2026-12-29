#include "LuxImpact.h"
#include "LuxEntityScript.h"
#include "system/Trace.h"
#include "physics/PhysicsMaterial.h"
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

#include "LuxProp.h"
#include "LuxProp_Script.h"

#include "scene/LensFlare.h"
#include "LuxEntityScript.h"

#include <algorithm>
#include <cmath>

#include "graphics/DebugDraw.h"

#include "Hpl3ScriptHelpers.h"
#include "LuxMap.h"
#include "LuxGuiHandler.h"
#include "LuxArea.h"
#include "LuxPlayer.h"
#include "LuxInteractConnections.h"



//////////////////////////////////////////////////////////////////////////
// LOADER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

static cColor ScaleRgb(const cColor& aColor, float afMul)
{
	return cColor(aColor.r*afMul, aColor.g*afMul, aColor.b*afMul, aColor.a);
}

// The effect brightness as a factor on a colour the renderer squares.
static float SquaredColorMul(float afBrightness)
{
	return std::sqrt(afBrightness);
}

//-----------------------------------------------------------------------

iLuxPropLoader::iLuxPropLoader(const tString& asName) : cEntityLoader_Object(asName)
{
	mfDefaultMaxFocusDistance = Interface<cLuxBase>::Get()->mpGameCfg->GetFloat("Player_Interaction", "Default_DefaultMaxFocusDist",0);

	mbForceFullGameSave = false;
}

//-----------------------------------------------------------------------

void iLuxPropLoader::BeforeLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars)
{

}

//-----------------------------------------------------------------------

void iLuxPropLoader::AfterLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars)
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpCurrentMapLoading;
	if(pMap==NULL)	return;

	iLuxProp *pProp = CreateProp(mpEntity->GetName(), mlID,pMap);

	//////////////////////////////
	// Set data
	pProp->mpWorld = apWorld;
	pProp->msFileName = msFileName;
	pProp->m_mtxOnLoadTransform = a_mtxTransform;
	pProp->mvOnLoadScale = mvScale;

	pProp->mvBodies = mvBodies;
	pProp->mvJoints = mvJoints;

	pProp->mvBodyExtraData = mvBodyExtraData;

	pProp->mvLights = mvLights;
	pProp->mvParticleSystems = mvParticleSystems;
	pProp->mvBillboards = mvBillboards;
	pProp->mvLensFlares = mvLensFlares;
	pProp->mvBeams = mvBeams;
	pProp->mvSoundEntities = mvSoundEntities;

	pProp->mpMeshEntity = mpEntity;
	// A prop with lights (lamps): its glowing mesh is already lit by them, so
	// by default the glow lights nothing (IllumLightMul 0; the instance var
	// overrides it below).
	if(mpEntity && mvLights.empty()==false)
	{
		mpEntity->SetGiEmissionMul(0.0f);
		// Pair the mesh with its lights: a path-tracer bounce ray that hits the
		// lamp's own mesh continues to the light's emitter shape inside it.
		const uint32_t lOwnerId = mpEntity->GetEmitterOwnerId();
		for(size_t i=0; i<mvLights.size(); ++i)
			mvLights[i]->SetEmitterOwnerId(lOwnerId);
	}

	
	//Set body userdata
	for(size_t i=0; i<mvBodies.size(); ++i)
	{
		iPhysicsBody *pBody = mvBodies[i];
		iLuxEntity *pEnt = pProp;
		pBody->SetUserData(pEnt);
	}

	//////////////////////////////
	// Load base properties
	pProp->mfHealth = GetVarFloat("Health", 100);
	pProp->mlToughness = GetVarInt("Toughness", 0);

	// SOMA (HPL3) .ent files name it MaxInteractDistance; Amnesia used MaxFocusDistance.
	pProp->mfMaxFocusDistance = GetVarFloat("MaxInteractDistance", GetVarFloat("MaxFocusDistance", 0));
	pProp->msMainBodyName = GetVarString("MainPhysicsBody", "");
	
	pProp->mbDissolveOnDestruction = GetVarBool("DissolveOnDestruction", false);
	pProp->mfDissolveTime = GetVarFloat("DissolveTime", 1.0f);

	pProp->mbShowMesh = GetVarBool("ShowMesh", true);
	if(mpEntity) mpEntity->SetVisible(pProp->mbShowMesh);

	pProp->mbShowHints = GetVarBool("ShowHints", true);

	pProp->SetBlocksLineOfSight(GetVarString("BlocksLineOfSight", "MaterialBased"));

	// DisableFreezeAtStart needs nothing: bodies are never put to sleep at load here.
	if(GetVarBool("NoGravityWhenUnderwater", false))
		for(iPhysicsBody *pBody : mvBodies)
		{
			pBody->SetNoGravityWhenUnderwater(true);
			pBody->SetIsUnderwater(pBody->GetGravity()==false);
		}

	//////////////////////////////
	// Load effects properties
	pProp->msEffectsOnSound = GetVarString("EffectsOnSound", "");
	pProp->msEffectsOffSound = GetVarString("EffectsOffSound", "");

	pProp->mfEffectsOnTime = GetVarFloat("EffectsOnTime", 1);
	pProp->mfEffectsOffTime = GetVarFloat("EffectsOffTime", 1);

	pProp->mEffectsOffLightColor = GetVarColor("EffectsOffLightColor", cColor(0,0));
	// -1 keeps each light's on value (EntityTypes.cfg's default). Lamp fades
	// drive the ray-traced intensity, so a fixed 1 was 66x a 0.015 light's on
	// value: turning it off parked it there and turning it on flashed.
	pProp->mfEffectsOffLightRadius = GetVarFloat("EffectsOffLightRadius", -1);

	//////////////////////////////
	// Load move properties
	pProp->mbMoveCheckCollision = GetVarBool("StaticMoveCheckCollision", true);
	pProp->msMoveStartSound = GetVarString("StaticMoveStartSound", "");
	pProp->msMoveStopSound = GetVarString("StaticMoveStopSound", "");
	pProp->msMoveLoopSound = GetVarString("StaticMoveLoopSound", "");

	Interface<cLuxBase>::Get()->PreloadSound(pProp->msMoveStartSound);
	Interface<cLuxBase>::Get()->PreloadSound(pProp->msMoveStopSound);
	Interface<cLuxBase>::Get()->PreloadSound(pProp->msMoveLoopSound);

	//////////////////////////////
	// Load misc properties
	if(pProp->mpMeshEntity && pProp->mpMeshEntity->GetAnimationStateNum()>0 && GetVarBool("RandomizeAnimationStart", true))
	{
		cAnimationState *pAnim = pProp->mpMeshEntity->GetAnimationState(0);
		float fLength = pAnim->GetLength();
		float fStartTime = cMath::RandRectf(0, fLength);
		
		pAnim->SetTimePosition(fStartTime);
	}
		
	
	//////////////////////////////
	// Load type specific properties
	LoadVariables(pProp, apRootElem);

	if(GetVarBool("BreakActive", false))
	{
		auto pBreak = std::make_unique<cLuxPropBreakData>();
		pBreak->mbOnlyOnMainBody = GetVarBool("BreakOnlyOnMainBody", false);
		pBreak->mbDestroyJoints = GetVarBool("BreakDestroyJoints", false);
		pBreak->mfMinEnergy = GetVarFloat("BreakMinEnergy", 0);
		pBreak->mfImpulse = GetVarFloat("BreakImpulse", 0);
		pBreak->msEntity = GetVarString("BreakEntity", "");
		pBreak->msEntityAlignBody = GetVarString("BreakEntityAlignBody", "");
		pBreak->msSound = GetVarString("BreakSound", "");
		pBreak->msParticleSystem = GetVarString("BreakParticleSystem", "");

		pMap->PreloadEntity(pBreak->msEntity);
		Interface<cLuxBase>::Get()->PreloadSound(pBreak->msSound);
		Interface<cLuxBase>::Get()->PreloadParticleSystem(pBreak->msParticleSystem);

		pProp->mpBreakData = std::move(pBreak);
		pProp->EnableBodyCollisionCallback();
		if(apInstanceVars)
		{
			pProp->mbDisableBreakable = apInstanceVars->GetVarBool("DisableBreakable", false);
			pProp->msBreakCallback = apInstanceVars->GetVarString("OnBreakCallbackFunc", "");
		}
	}

	//////////////////////////////
	// Extra setup

	//If focus distance is still 0 or below, set it as default.
	if(pProp->mfMaxFocusDistance<=0) pProp->mfMaxFocusDistance = mfDefaultMaxFocusDistance;
	//SOMA's game config has no Amnesia *_DefaultMaxFocusDist keys: use the HPL3 entity default.
	if(pProp->mfMaxFocusDistance<=0) pProp->mfMaxFocusDistance = 2.0f;

	pProp->SetupAfterLoad(apWorld);

	//Add to the current map
	pMap->AddEntity(pProp);

	pProp->SetActive(mbActive);

	///////////////////////////////
	// Instance vars
	if(apInstanceVars)
	{
		if(pProp->mpMeshEntity)
		{
			pProp->mpMeshEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, apInstanceVars->GetVarBool("CastShadows", true));

			// SOMA per-instance tints, as on static objects (WorldLoaderHplMap).
			// IllumBrightness scales the illumination colour.
			pProp->mpMeshEntity->SetColorMul(apInstanceVars->GetVarColor("ColorMul", cColor(1,1)));
			const cColor illumColor = apInstanceVars->GetVarColor("IllumColor", cColor(1,1));
			const float fIllumBrightness = cMath::Max(apInstanceVars->GetVarFloat("IllumBrightness", 1.0f), 0.0f);
			// rgb = tint, a = brightness (decoded by GlobalManagedSets DecodeDisplayIllum).
			pProp->mBaseIllumColor = cColor(illumColor.r, illumColor.g, illumColor.b, fIllumBrightness);
			pProp->mpMeshEntity->SetIllumColor(pProp->mBaseIllumColor);
			// The brightness is display-only: GI glows in the tint's hue at full
			// strength, so IllumBrightness 0 props still give the room its fill.
			pProp->mpMeshEntity->SetRenderFlagBit(eRenderableFlag_GiIgnoreIllumBrightness, true);
			// How much the glow lights the scene (GI / path tracer / probes);
			// 0 for a lamp whose light is a separate light entity. Default:
			// 0 for a prop with its own lights, else 1 (set at load above).
			pProp->mpMeshEntity->SetGiEmissionMul(cMath::Max(apInstanceVars->GetVarFloat("IllumLightMul",
										pProp->mpMeshEntity->GetGiEmissionMul()), 0.0f));
		}

		// Effect base colour: tints the lights, billboards and particles. Set
		// before LoadInstanceVariables, which may light a lamp from mOnColor.
		{
			const cColor effectColor = apInstanceVars->GetVarColor("EffectColorMul", cColor(1,1));
			const float fEffectBrightness = cMath::Max(apInstanceVars->GetVarFloat("EffectBrightnessMul", 1.0f), 0.0f);
			// Retail (cLuxPropLoader::AfterLoad, 0xa36506) multiplies the colour into
			// each light's DiffuseColor and the brightness into its Brightness. A
			// brightness of 0 counts as a black colour here.
			pProp->mfEffectBrightnessMul = fEffectBrightness > 0 ? fEffectBrightness : 1.0f;
			// Not SetEffectBaseColor: as in retail, the loader's tint leaves the mesh illumination alone.
			pProp->mEffectBaseColor = fEffectBrightness > 0 ? effectColor : cColor(0, 0, 0, effectColor.a);
			// A coloured tint recolours the lights as well (red emergency lamps in
			// 05_01_phi_inside). A black one on a glowing lamp only hides the halos:
			// that lamp keeps its light (see EffectLightOnColor). With IllumBrightness
			// 0 as well the lamp is meant to look dead (HubRoomLamp_13 in
			// 01_02_upsilon_inside), so its lights go black too, as in retail.
			const bool bDarkMesh = pProp->mpMeshEntity && apInstanceVars->GetVarFloat("IllumBrightness", 1.0f) <= 0;
			pProp->mbEffectColorTintsLights = pProp->IsEffectBaseColorBlack()==false || bDarkMesh;
			pProp->ApplyEffectBaseColor();
		}

		tString sConnectedProps = apInstanceVars->GetVarString("ConnectedProps", "");
		cString::GetStringVec(sConnectedProps, pProp->mvConnectedProps);

		pProp->msCallbackFunc = apInstanceVars->GetVarString("CallbackFunc", "");
		pProp->msConnectionStateChangeCallback = apInstanceVars->GetVarString("ConnectionStateChangeCallback", "");
		pProp->mbFullGameSave = mbForceFullGameSave ? true : apInstanceVars->GetVarBool("FullGameSave", false);

		pProp->SetPlayerLookAtCallback(	apInstanceVars->GetVarString("PlayerLookAtCallback",""),
										apInstanceVars->GetVarBool("PlayerLookAtCallbackAutoRemove",false) );
		pProp->SetPlayerLookAtChecks(	apInstanceVars->GetVarBool("PlayerLookAtCheckCenterOfScreen", true),
										apInstanceVars->GetVarBool("PlayerLookAtCheckRayIntersection", true),
										apInstanceVars->GetVarFloat("PlayerLookAtMaxDistance", -1),
										apInstanceVars->GetVarFloat("PlayerLookAtCallbackDelay", 0) );

		pProp->SetPlayerInteractCallback(	apInstanceVars->GetVarString("PlayerInteractCallback",""),
											apInstanceVars->GetVarBool("PlayerInteractCallbackAutoRemove",false) );

		// Before LoadInstanceVariables: scripts such as Prop_SlideDoor set their own value.
		pProp->SetInteractionDisabled(apInstanceVars->GetVarBool("InteractionDisabled", false));
		pProp->SetStaticPhysics(apInstanceVars->GetVarBool("StaticPhysics", false));
		pProp->msParentAttachEntity = apInstanceVars->GetVarString("ParentAttachEntity", "");
		pProp->msParentAttachBody = apInstanceVars->GetVarString("ParentAttachBody", "");
		pProp->msParentAttachSocket = apInstanceVars->GetVarString("ParentAttachSocket", "");
		pProp->mbParentAttachUseRotation = apInstanceVars->GetVarBool("ParentAttachUseRotation", true);
		pProp->mbParentAttachSnap = apInstanceVars->GetVarBool("ParentAttachSnap", false);
		pProp->mbParentAttachLocked = apInstanceVars->GetVarBool("ParentAttachLocked", false);

		// HPL3 collide group ("+General" is in a group, "-General" ignores it).
		// "-player" also keeps the bodies from colliding with the player's
		// character body (e.g. a bed the player lies in, which has its own
		// invisible collider instead), next to other groups too ("-player -agent").
		{
			const unsigned int lCollideFlags = pMap->GetCollideFlag(apInstanceVars->GetVarString("CollideGroup", ""));
			if(lCollideFlags != 0)
				for(iPhysicsBody *pBody : pProp->mvBodies) pBody->SetCollideFlags(lCollideFlags);

			tStringVec vGroups;
			cString::GetStringVec(apInstanceVars->GetVarString("CollideGroup", ""), vGroups, NULL);
			for(const tString &sGroup : vGroups)
			{
				if(cString::ToLowerCase(sGroup) != "-player") continue;
				for(size_t i=0; i<pProp->mvBodies.size(); ++i) pProp->mvBodies[i]->SetCollideCharacter(false);
			}
		}

		// Map lights this prop drives (retail cLuxPropLoader::AfterLoad). Type is
		// "Add" or "Mul", case-insensitive.
		const auto ToType = [](const tString &asType)
		{
			return cString::ToLowerCase(asType) == "mul" ? eLuxLampLightConnectionType_Mul
														 : eLuxLampLightConnectionType_Add;
		};
		pProp->msConnectionLight = apInstanceVars->GetVarString("ConnectedLight", "");
		pProp->mfConnectionLightAmount = apInstanceVars->GetVarFloat("ConnectionLightAmount", 1);
		pProp->mbConnectionLightUseOnColor = apInstanceVars->GetVarBool("ConnectionLightUseOnColor", true);
		pProp->mbConnectionLightUseSpec = apInstanceVars->GetVarBool("ConnectionLightUseSpec", false);
		pProp->mConnectionLightType = ToType(apInstanceVars->GetVarString("ConnectionLightType", "Add"));
		pProp->msExtraConnectionLight = apInstanceVars->GetVarString("ExtraConnectedLight", "");
		pProp->mfExtraConnectionLightAmount = apInstanceVars->GetVarFloat("ExtraConnectionLightAmount", 1);
		pProp->mbExtraConnectionLightUseOnColor = apInstanceVars->GetVarBool("ExtraConnectionLightUseOnColor", true);
		pProp->mbExtraConnectionLightUseSpec = apInstanceVars->GetVarBool("ExtraConnectionLightUseSpec", false);
		pProp->mExtraConnectionLightType = ToType(apInstanceVars->GetVarString("ExtraConnectionLightType", "Add"));
		pProp->LoadEntityConnectionVars(apInstanceVars);
		hpl3script::SetEntityUserVar(pProp->GetName(), apInstanceVars->GetVarString("UserVar", ""));

		LoadInstanceVariables(pProp, apInstanceVars);

		// As in retail: props can start with lights, halos, particles and sounds off.
		pProp->SetEffectsActive(apInstanceVars->GetVarBool("EffectsActive", true), false);
	}
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

iLuxProp::iLuxProp(const tString &asName, int alID, cLuxMap *apMap, eLuxPropType aPropType) : iLuxEntity(asName,alID,apMap, eLuxEntityType_Prop)
{
	mPropType = aPropType;

	mpAttachmentParent = NULL;

	mbCheckOutsidePlayer = false;
	mbIsInteractedWith = false;
	
	mbEffectsActive = true;
	mfEffectsAlpha = 1;
	mbEffectAlphaFading = true;

	mEffectBaseColor = cColor(1,1);
	mEffectBaseColorFadeStart = cColor(1,1);
	mEffectBaseColorFadeGoal = cColor(1,1);
	mfEffectBaseColorFadeTime = 0;
	mfEffectBaseColorFadeCount = 0;

	mbHasFlickering = false;

	mbInteractionDisabled = false;

	mbStaticPhysics = false;
	mbParentAttachUseRotation = true;
	mbParentAttachSnap = false;
	mbParentAttachResolved = false;
	m_mtxParentAttachMeshOffset = cMatrixf::Identity;
	mpParentAttachBody = NULL;

	mpMainBody = NULL;

	mfMovingVolume =0;
	mfMoveStartCount =0;

	mbMoving = false;
	mbMovingAngular = false;
	mbMovingLinear = false;
	mpMoveLoopSound = NULL;

	mfMoveLinearAcc =0;
	mfMoveLinearSpeed=0;
	mfMoveLinearSlowdownDist=0;
	
	mfMoveAngularAcc =0;
	mfMoveAngularSpeed =0;
	mfMoveAngularSlowdownDist=0;
	
	mlCurrentNonLoopAnimIndex = -1;

	mfFadeInAlpha = 1.0f;
	mfFadeInSpeed =0;
 
	m_mtxLastBodyMoveMatrix = cMatrixf::Identity;
}

//-----------------------------------------------------------------------

class cLuxGameplayPropBodyCallback : public iPhysicsBodyCallback {
public:
	iLuxProp *mpProp;
	explicit cLuxGameplayPropBodyCallback(iLuxProp *p): mpProp(p) {}
	bool OnAABBCollide(iPhysicsBody*, iPhysicsBody*) override { return true; }
	void OnBodyCollide(iPhysicsBody *a, iPhysicsBody *b, cPhysicsContactData *d) override { mpProp->DispatchPhysicsCollision(a,b,d); }
};
void iLuxProp::EnableBodyCollisionCallback() {
	if(mpGameplayBodyCallback) return;
	mpGameplayBodyCallback = new cLuxGameplayPropBodyCallback(this);
	for(auto *body : mvBodies) body->AddBodyCallback(mpGameplayBodyCallback);
}
void iLuxProp::SetScriptCollisionCallbackActive(bool active) {
	mbScriptCollisionCallbackActive = active;
	if(active) EnableBodyCollisionCallback();
}
void iLuxProp::DispatchPhysicsCollision(iPhysicsBody *a, iPhysicsBody *b, cPhysicsContactData *d) {
	if(mpBreakData && d && b && !b->IsCharacter() && IsActive() &&
	   (!mpBreakData->mbOnlyOnMainBody || a == GetMainBody()))
	{
		const float energy = LuxImpactEnergy(a->GetMass(), b->GetMass(), d->mfMaxContactNormalSpeed);
		if(energy > 0 && energy >= mpBreakData->mfMinEnergy) mbBreakPending.store(true);
	}
	if(b && b->IsCharacter() && b->GetCharacterBody() && b->GetCharacterBody()->GetUserData())
	{
		auto *pAgent = dynamic_cast<cLuxProp_Script*>(static_cast<iLuxEntity*>(b->GetCharacterBody()->GetUserData()));
		const float fSpeed = a->GetLinearVelocity().Length();
		if(pAgent && fSpeed >= 0.15f) pAgent->HitByProp(fSpeed, a->GetMass());
	}
	if(!mbScriptCollisionCallbackActive || !d || !GetScriptComponent()) return;
	using A = cLuxScriptObject::cArg;
	A args[] = {A::O(a), A::O(b), A::O(d)};
	GetScriptComponent()->GetObject()->CallArgs("void OnPhysicsCollision(iPhysicsBody@, iPhysicsBody@, cPhysicsContactData&in)", args, 3);
}
void iLuxProp::EnableCharCollisionUntilStopped() {
	mbCharCollisionUntilStopped = true;
	for(auto *body : mvBodies) { body->SetCollideCharacter(true); body->Enable(); }
}

iLuxProp::~iLuxProp()
{
	if(mpGameplayBodyCallback) {
		for(auto *body : mvBodies) body->RemoveBodyCallback(mpGameplayBodyCallback);
		delete static_cast<cLuxGameplayPropBodyCallback*>(mpGameplayBodyCallback);
	}
	for(cLuxLampLightConnection *pConnection : mvLightConnections)
		pConnection->RemoveLamp(this);

	cWorld *pWorld = mpWorld;
	iPhysicsWorld *pPhysicsWorld = pWorld->GetPhysicsWorld();

	////////////////////
	// Attachment
	if(mpAttachmentParent && mpMap && mpMap->IsDeletingAllWorldEntities()==false)
	{
		mpAttachmentParent->RemoveAttachedProp(this);
		mpAttachmentParent = NULL;
	}
	for(tLuxProp_AttachedPropListIt it = mlstAttachedProps.begin(); it != mlstAttachedProps.end(); ++it)
	{
		//Map is currently deleting all 
		if(mpMap->IsDeletingAllWorldEntities())
		{
			hplDelete(*it);
		}
		else
		{
			DestroyAttachedProp(*it);
		}
	}
	mlstAttachedProps.clear();


	////////////////////
	// Connections
	STLDeleteAll(mvInteractConnections);


	////////////////////
	// Move stuff
	if(mpMoveLoopSound && pWorld->SoundEntityExists(mpMoveLoopSound,mlMoveLoopSoundID))
	{
		pWorld->DestroySoundEntity(mpMoveLoopSound);
	}
	StopLoopAnimationSound();
	

	////////////////////
	// Check if entity is used
	// TODO?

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
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void iLuxProp::SetupAfterLoad(cWorld *apWorld)
{
	//////////////////////
	// Normal setup
	mvDefaultBodySettings.resize(mvBodies.size());
	for(size_t i=0; i<mvBodies.size(); ++i)
	{
		iPhysicsBody *pBody = mvBodies[i];
        
		mvDefaultBodySettings[i].mbCollideCharacter = pBody->GetCollideCharacter();
	}

	//Get the main body if any
	if(msMainBodyName != "")
	{
		mpMainBody = (iPhysicsBody*)STLFindByName(mvBodies,msName + "_"+ msMainBodyName);
        if(mpMainBody == NULL)
		{
			HPL_Warning("Game", false, "Could not find main physics body '%s'", msName.c_str());
		}
	}
	
	///////////////////////
	// Set body data
	mvBodyData.resize(mvBodies.size());
	for(size_t i=0; i<mvBodyData.size(); ++i)
	{
		mvBodyData[i].mfMass = mvBodies[i]->GetMass();
	}

	///////////////////////
	// Effects stuff
	SetupEffectData();
	
	///////////////////////
	// Setup implemented 
	OnSetupAfterLoad(apWorld);
}

//-----------------------------------------------------------------------

void iLuxProp::OnUpdate(float afTimeStep)
{
	// Impacts are reported by the physics threads; break on the game thread.
	if(mbBreakPending.exchange(false))
	{
		Break();
		return;
	}
	if(mbCharCollisionUntilStopped && !mbCheckOutsidePlayer) {
		bool moving = false;
		for(size_t i=0; i<mvBodies.size(); ++i) {
			auto *body = mvBodies[i];
			if(i < mvDefaultBodySettings.size() && !mvDefaultBodySettings[i].mbCollideCharacter) {
				if(body->GetLinearVelocity().Length() < 0.1f || body->GetAngularVelocity().Length() < 0.1f)
					body->SetCollideCharacter(false);
				else moving = true;
			}
		}
		mbCharCollisionUntilStopped = moving;
	}
	///////////////////////
	// Prop update
	UpdateMoving(afTimeStep);
	UpdateCheckIfOutsidePlayer(afTimeStep);
	UpdateEffectFading(afTimeStep);
	UpdateEffectBaseColorFading(afTimeStep);
	UpdateMeshFading(afTimeStep);
	UpdateAnimation(afTimeStep);
	UpdateAttachedProps(afTimeStep, false);
	UpdateParentAttach();

	///////////////////////
	// Connections
	for(size_t i=0; i<mvInteractConnections.size(); ++i)
	{
		mvInteractConnections[i]->Update(afTimeStep);
		mvInteractConnections[i]->UpdateProp(afTimeStep);
	}

	//////////////////////
	// Map lights driven by this prop (lights exist once the map has loaded)
	if(mbLightConnectionSetup == false)
		SetupLightConnections();

	//////////////////////
	// Specific update
	UpdatePropSpecific(afTimeStep);

	// Consume before entering script: it may start another move, stop this
	// prop, or request destruction. Never touch the prop after that call.
	if(mbMoveLinearCallbackReady || mbMoveAngularCallbackReady) {
		tString callbacks[2];
		if(mbMoveLinearCallbackReady) callbacks[0].swap(msMoveLinearCallback);
		if(mbMoveAngularCallbackReady) callbacks[1].swap(msMoveAngularCallback);
		mbMoveLinearCallbackReady = false;
		mbMoveAngularCallbackReady = false;
		const tString name = msName;
		iScript *script = mpMap ? mpMap->GetScript() : nullptr;
		for(const tString &callback : callbacks)
			if(script && !callback.empty()) script->RunFuncString(callback, name);
	}

	//if(mvLights.size() > 0)
	//	Log("End Color: %s\n", mvLights[0]->GetDiffuseColor().ToString().c_str());
}

//-----------------------------------------------------------------------

void iLuxProp::BeforeEntityDestruction()
{
	msMoveLinearCallback.clear();
	mbMoveLinearCallbackReady = false;
	msMoveAngularCallback.clear();
	mbMoveAngularCallbackReady = false;
	if(mbDissolveOnDestruction && mpMeshEntity)
	{
		mpMap->AddDissolveEntity(mpMeshEntity, mfDissolveTime);
	}

	DoBreakActions();

	BeforePropDestruction();
}

//-----------------------------------------------------------------------

void iLuxProp::Break()
{
	mbBroken = true;
	mpMap->DestroyEntity(this);
}

// Retail cLuxProp::DoBreakActions.
void iLuxProp::DoBreakActions()
{
	if(!mbBroken || !mpBreakData || mvBodies.empty() || mbDisableBreakable) return;
	const cLuxPropBreakData &breakData = *mpBreakData;

	if(breakData.mbDestroyJoints)
	{
		for(iPhysicsJoint *&pJoint : mvJoints)
		{
			if(pJoint) mpWorld->GetPhysicsWorld()->DestroyJoint(pJoint);
			pJoint = NULL;
		}
	}

	cMatrixf mtxBreak = cMatrixf::Identity;
	if(breakData.msEntity != "")
	{
		// The broken version replaces the prop where its align body is now.
		int lBody = 0;
		if(breakData.msEntityAlignBody != "")
		{
			lBody = GetBodyIndexFromName(breakData.msEntityAlignBody);
			if(lBody < 0)
			{
				HPL_Warning("Game", false, "Prop '%s' has no body '%s' to align its broken version with",
							msName.c_str(), breakData.msEntityAlignBody.c_str());
				lBody = 0;
			}
		}
		iPhysicsBody *pAlignBody = mvBodies[lBody];
		mtxBreak = pAlignBody->GetLocalMatrix();
		const cMatrixf mtxEntity = lBody < (int)mvBodyExtraData.size()
			? cMath::MatrixMul(mtxBreak, cMath::MatrixInverse(mvBodyExtraData[lBody].m_mtxLocalTransform))
			: mtxBreak;

		mpMap->ResetLatestEntity();
		mpMap->CreateEntity(msName + "_broken", breakData.msEntity, mtxEntity, mvOnLoadScale);
		iLuxEntity *pEntity = mpMap->GetLatestEntity();
		if(pEntity == NULL)
			HPL_Error("Game", false, "Could not create '%s', the broken version of '%s'",
					  breakData.msEntity.c_str(), msName.c_str());
		else
		{
			// Not in the map file, so a save must hold all of it.
			pEntity->SetFullGameSave(true);
			if(pEntity->GetEntityType() == eLuxEntityType_Prop)
			{
				const cVector3f vVelocity = pAlignBody->GetLinearVelocity();
				for(iPhysicsBody *pBody : static_cast<iLuxProp*>(pEntity)->mvBodies)
				{
					cVector3f vDir = cMath::MatrixMul(pBody->GetLocalMatrix(), pBody->GetMassCentre()) - mtxEntity.GetTranslation();
					if(vDir.Length() > 0.0001f) vDir.Normalize();
					pBody->AddImpulse(vDir * breakData.mfImpulse + vVelocity);
				}
			}
		}
	}
	else
	{
		cVector3f vCentre(0);
		for(iPhysicsBody *pBody : mvBodies) vCentre += pBody->GetLocalPosition();
		mtxBreak = cMath::MatrixTranslate(vCentre / (float)mvBodies.size());
	}

	if(breakData.msSound != "")
	{
		if(cSoundEntity *pSound = mpWorld->CreateSoundEntity(msName + "_BreakSound", breakData.msSound, true))
			pSound->SetPosition(mtxBreak.GetTranslation());
	}
	if(breakData.msParticleSystem != "")
	{
		if(cParticleSystem *pPS = mpWorld->CreateParticleSystem(msName + "_BreakPS", breakData.msParticleSystem, cVector3f(1), true))
			pPS->SetMatrix(mtxBreak);
	}
	if(msBreakCallback != "") mpMap->RunTimer(msBreakCallback, msName);
}

//-----------------------------------------------------------------------

void iLuxProp::OnRenderSolid(DebugDraw* apDebugDraw)
{
	return;
	if(mvBodies.size()<=0) return;

	cBoundingVolume* pBV = mvBodies[0]->GetBoundingVolume();
	apDebugDraw->DebugDrawBoxMinMax(pBV->GetMin(), pBV->GetMax(),cColor(1,1,1,1));
}

//-----------------------------------------------------------------------

void iLuxProp::SetEffectsActive(bool abActive, bool abFadeAndPlaySounds)
{
	if(abActive == mbEffectsActive) return;

	mbEffectsActive = abActive;

	mbEffectAlphaFading = true;

	///////////////////////
	// Effects On stuff
	if(mbEffectsActive)
	{
		////////////////
		// Create particle systems
		for(size_t i=0; i<mvParticleSystems.size(); ++i)
		{
			cLuxProp_PSData *pPSData = &mvEffectPSData[i];
			cParticleSystem *pPS = mpWorld->CreateParticleSystem(pPSData->msName, pPSData->msDataName,1);
			if(pPS)
			{
				pPS->SetColor(pPSData->mColor * ScaleRgb(mEffectBaseColor, SquaredColorMul(mfEffectBrightnessMul)));
				pPS->SetBrightness(pPSData->mfBrightness);
				pPS->SetMatrix(pPSData->m_mtxLocalTransform);
				if(pPSData->mpParent) pPSData->mpParent->AddChild(pPS);
			}

			mvParticleSystems[i] = pPS;
		}

		////////////////
		// Lights
		for(size_t i=0; i<mvLights.size(); ++i)
		{	
			iLight *pLight = mvLights[i];
			cLuxProp_LightData *pLightData = &mvEffectLightData[i];

			if(abFadeAndPlaySounds)
			{
				pLight->FadeTo(pLightData->mOnColor, pLightData->mfOnRadius, mfEffectsOnTime);
			}
			else 
			{
				pLight->SetDiffuseColor(pLightData->mOnColor);
				pLight->SetIntensity(pLightData->mfOnRadius);
				pLight->SetFlickerActive(pLightData->mbFlickering);
			}
		}

		////////////////
		// Sounds
		for(size_t i=0; i<mvSoundEntities.size(); ++i)
		{
			cSoundEntity *pSound = mvSoundEntities[i];

			if(abFadeAndPlaySounds)	pSound->FadeIn(1.0f / mfEffectsOnTime);
			else					pSound->Play(false);
		}

		////////////////
		// Effect alpha
		if(abFadeAndPlaySounds==false) mfEffectsAlpha = 1.0f;
	}
	///////////////////////
	// Effects Off stuff
	else
	{
		////////////////
		// Kill / Destroy particle systems
		for(size_t i=0; i<mvParticleSystems.size(); ++i)
		{
			cParticleSystem *pPS = mvParticleSystems[i];
			mvParticleSystems[i] = NULL;

			if(abFadeAndPlaySounds)	pPS->Kill();
			else					mpWorld->DestroyParticleSystem(pPS);
		}

		////////////////
		// Lights
		for(size_t i=0; i<mvLights.size(); ++i)
		{	
			iLight *pLight = mvLights[i];
			cLuxProp_LightData *pLightData = &mvEffectLightData[i];

			pLight->StopFading();
			pLight->SetFlickerActive(false);
			float fOffRadius = mfEffectsOffLightRadius >=0 ? mfEffectsOffLightRadius : pLightData->mfOnRadius;
			if(abFadeAndPlaySounds)
			{	
				pLight->FadeTo(mEffectsOffLightColor, fOffRadius, mfEffectsOffTime);
			}
			else
			{	
				pLight->SetDiffuseColor(mEffectsOffLightColor);
				pLight->SetIntensity(fOffRadius);
			}
		}

		////////////////
		// Sounds
		for(size_t i=0; i<mvSoundEntities.size(); ++i)
		{
			cSoundEntity *pSound = mvSoundEntities[i];

			if(abFadeAndPlaySounds)	pSound->FadeOut(1.0f / mfEffectsOffTime);
			else					pSound->Stop(false);
		}

		////////////////
		// Effect alpha
		if(abFadeAndPlaySounds==false) mfEffectsAlpha = 0.0f;
	}

	////////////////
	// Play sound
	if(abFadeAndPlaySounds)
	{
		tString sSound = mbEffectsActive ? msEffectsOnSound : msEffectsOffSound;

		if(sSound != "")
		{
			cSoundEntity *pSound = mpWorld->CreateSoundEntity(msName + "_lightlitchange",sSound, true);
			if(pSound)
			{
				pSound->SetPosition(GetWorldCenterPos());
			}
		}
	}
}

//-----------------------------------------------------------------------

void iLuxProp::GiveDamage(float afAmount, int alStrength)
{
	if(alStrength < mlToughness-1)			afAmount =0;
	else if(alStrength == mlToughness-1)	afAmount *= 0.5;
	
	SetHealth(mfHealth - afAmount);

	OnDamage(afAmount, alStrength);
}

//-----------------------------------------------------------------------

void iLuxProp::SetDisableCollisionUntilOutSidePlayer(bool abX)
{
	mbCheckOutsidePlayer = abX;

	if(mbCheckOutsidePlayer)
	{
		for(size_t i=0; i<mvBodies.size(); ++i)
		{
			iPhysicsBody *pBody = mvBodies[i];
			pBody->SetCollideCharacter(false);
		}
	}
}

//-------------------------------------------------------------------

void iLuxProp::MoveLinearTo(const cVector3f& avGoal, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed, const tString& asCallback)
{
	msMoveLinearCallback = asCallback;
	mbMoveLinearCallbackReady = false;
	if(mbMoving == false && mfMoveStartCount <=0)
	{
		PlaySound("MoveStart", msMoveStartSound,true, true);
	}
	mfMoveStartCount = 1.0f;

	mbMoving = true;
	mbMovingLinear = true;
	
	mvMoveLinearGoal = avGoal;
	mfMoveLinearAcc = afAcc;
	mfMoveLinearMaxSpeed = afMaxSpeed;
	mfMoveLinearSlowdownDist = afSlowdownDist;

	if(abResetSpeed) mfMoveLinearSpeed =0;
	mbMoveLinearArrived = false;

	OnStartMove();
}

//-------------------------------------------------------------------

void iLuxProp::MoveAngularTo(const cMatrixf& a_mtxGoal, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed, 
							 bool abUseOffset, const cVector3f &avWorldOffset, const cVector3f &avLocalOffset, const tString& asCallback)
{
	msMoveAngularCallback = asCallback;
	mbMoveAngularCallbackReady = false;

	if(mbMoving == false && mfMoveStartCount <=0)
	{
		PlaySound("MoveStart", msMoveStartSound,true, true);
	}
	mfMoveStartCount = 1.0f;

	mbMoving = true;
	mbMovingAngular = true;
	
	m_mtxMoveAngularGoal = a_mtxGoal;
	mfMoveAngularAcc = afAcc;
	mfMoveAngularMaxSpeed = afMaxSpeed;
	mfMoveAngularSlowdownDist = afSlowdownDist;

	if(abResetSpeed) mfMoveAngularSpeed =0;

	mbMoveAngularUseOffset = abUseOffset;
	mvMoveAngularWorldOffset = avWorldOffset;
	mvMoveAngularLocalOffset = avLocalOffset;

	mbMoveAngularNoGoal = false;

	OnStartMove();
}

//-------------------------------------------------------------------

void iLuxProp::RotateAtSpeed(	float afAcc, float afGoalSpeed, const cVector3f& avAxis, bool abResetSpeed,
								 bool abUseOffset, const cVector3f &avWorldOffset, const cVector3f &avLocalOffset)
{
	if(mbMoving == false && mfMoveStartCount <=0) 
	{
		PlaySound("MoveStart", msMoveStartSound,true, true);
	}
	mfMoveStartCount = 1.0f;

	mbMoving = true;
	mbMovingAngular = true;

	mfMoveAngularAcc = afAcc;
	mfMoveAngularMaxSpeed = afGoalSpeed;
	
	if(abResetSpeed) mfMoveAngularSpeed =0;

	mbMoveAngularNoGoal = true;
	mvMoveAngularNoGoalDir = cMath::Vector3Normalize(avAxis);

	mbMoveAngularUseOffset = abUseOffset;
	mvMoveAngularWorldOffset = avWorldOffset;
	mvMoveAngularLocalOffset = avLocalOffset;

	OnStartMove();
}

//-------------------------------------------------------------------

void iLuxProp::StopMove(bool abCancelCallback)
{
	if(abCancelCallback) {
		msMoveLinearCallback.clear();
		mbMoveLinearCallbackReady = false;
		msMoveAngularCallback.clear();
		mbMoveAngularCallbackReady = false;
	}
	mbMovingLinear=false;
	mbMovingAngular=false;
	mbMoving = false;
	
	if(mfMoveStartCount <=0)
		PlaySound("MoveStop", msMoveStopSound,true, true);
}

//-------------------------------------------------------------------

void iLuxProp::FadeInMeshEntity(float afTime)
{
	mfFadeInAlpha =0;
	mfFadeInSpeed = 1.0f/ cMath::Max(afTime, 0.001f);
	if(mpMeshEntity) mpMeshEntity->SetCoverageAmount(0);
}

//-------------------------------------------------------------------

void iLuxProp::SetMeshScaleMul(const cVector3f& avScale)
{
	if(mpMeshEntity==NULL || avScale == mvMeshScaleMul) { mvMeshScaleMul = avScale; return; }

	if(mvBodies.empty())
	{
		// The mesh entity is the root and its matrix already carries the old multiplier
		// (see the script SetMatrix binding): swap it for the new one.
		cVector3f vRatio(1);
		for(int i=0; i<3; ++i)
			vRatio.v[i] = std::fabs(mvMeshScaleMul.v[i]) > kEpsilonf ? avScale.v[i] / mvMeshScaleMul.v[i] : 1.0f;
		mpMeshEntity->SetMatrix(cMath::MatrixMul(mpMeshEntity->GetLocalMatrix(), cMath::MatrixScale(vRatio)));
	}
	else
	{
		// Mesh parts are children of the bodies: scale their loaded local transforms.
		if(mvMeshScaleBaseLocal.empty())
		{
			if(mpMeshEntity->GetEntityParent())
				mvMeshScaleBaseLocal.push_back({mpMeshEntity, mpMeshEntity->GetLocalMatrix()});
			for(int i=0; i<mpMeshEntity->GetSubMeshEntityNum(); ++i)
			{
				cSubMeshEntity *pSub = mpMeshEntity->GetSubMeshEntity(i);
				if(pSub->GetEntityParent())
					mvMeshScaleBaseLocal.push_back({pSub, pSub->GetLocalMatrix()});
			}
		}
		const cMatrixf mtxScale = cMath::MatrixScale(avScale);
		for(auto& base : mvMeshScaleBaseLocal)
			base.first->SetMatrix(cMath::MatrixMul(mtxScale, base.second));
	}

	mvMeshScaleMul = avScale;
}

//-------------------------------------------------------------------

void iLuxProp::ResetProperties()
{
	msMoveLinearCallback.clear();
	mbMoveLinearCallbackReady = false;
	msMoveAngularCallback.clear();
	mbMoveAngularCallbackReady = false;
	///////////////////////////////////
	// Reset bodies
    for(size_t i=0; i<mvBodies.size(); ++i)
	{
		cMatrixf mtxBody = cMath::MatrixMul(m_mtxOnLoadTransform, mvBodyExtraData[i].m_mtxLocalTransform);
        iPhysicsBody *pBody = mvBodies[i];

		pBody->SetMatrix(mtxBody);
		pBody->SetLinearVelocity(0);
		pBody->SetAngularVelocity(0);
	}
	
	///////////////////////////////////
	// Reset variables
	mbMoving = false;
	mbMovingAngular = false;
	mbMovingLinear = false;
	mpMoveLoopSound = NULL;

	mfMoveAngularSpeed =0;

	mfHealth = 100;

	///////////////////////////////////
	// Reset type specific
	OnResetProperties();
}

//-------------------------------------------------------------------

void iLuxProp::PlayAnimation(const tString& asName, float afFadeTime, bool abLoop, const tString& asCallback)
{
	PlayAnimation(asName, afFadeTime, abLoop, false, asCallback);
}

int iLuxProp::PlayAnimation(const tString& asName, float afFadeTime, bool abLoop, bool abPlayTransition, const tString& asCallback)
{
	return PlayAnimation(asName, afFadeTime, abLoop, abPlayTransition, asCallback, false);
}

int iLuxProp::PlayAnimation(const tString& asName, float afFadeTime, bool abLoop, bool abPlayTransition, const tString& asCallback, bool abGlobalSpace)
{
	if(mpMeshEntity==NULL) return -1;

	int lIdx = mpMeshEntity->GetAnimationStateIndex(asName);
	if(lIdx<0)
	{
		HPL_Error("Game", false, "Could not find animation '%s' for entity '%s'", asName.c_str(), msName.c_str());
		return -1;
	}

	//////////////////////////
	// Global space (retail 0x1000bd0a0)
	if(abGlobalSpace != mbGlobalSpaceAnimation)
	{
		if(abGlobalSpace)
		{
			const cVector3f vScale = GetOnLoadScale() * GetMeshScaleMul();
			cAnimationState *pPrev = mlLastAnimIndex >= 0 ? mpMeshEntity->GetAnimationState(mlLastAnimIndex) : NULL;
			if(pPrev)
			{
				// The fading animation keeps the mesh's world transform (without scale).
				cMatrixf mtxWorld = cMath::MatrixMul(mpMeshEntity->GetWorldMatrix(), cMath::MatrixInverse(cMath::MatrixScale(vScale)));
				cQuaternion qRot;
				qRot.FromRotationMatrix(mtxWorld.GetRotation());
				pPrev->SetRootOffset(mpMeshEntity->GetWorldPosition(), qRot);
			}
			mpMeshEntity->SetMatrix(cMath::MatrixScale(vScale));
		}
		SetGlobalSpaceAnimationActive(abGlobalSpace);
		mbGlobalSpaceAnimation = abGlobalSpace;
	}

	mlTransitionAnimIndex = -1;
	mlTransitionTargetIndex = -1;
	StopLoopAnimationSound();

	//////////////////////////
	// Transition from the animation playing now
	if(abPlayTransition && mlLastAnimIndex >= 0 && mlLastAnimIndex != lIdx)
	{
		cAnimationState *pPrev = mpMeshEntity->GetAnimationState(mlLastAnimIndex);
		float fPrevTime = pPrev && pPrev->IsActive() ? pPrev->GetTimePosition() : -1.0f;
		cAnimationTransition *pTrans = mpMeshEntity->GetAnimationState(lIdx)->GetTransitionFromPrevAnim(mlLastAnimIndex, fPrevTime);
		if(pTrans && pTrans->mlAnimId >= 0 && pTrans->mlAnimId != lIdx)
		{
			mpMeshEntity->PlayFadeTo(pTrans->mlAnimId, false, afFadeTime);
			mpMeshEntity->GetAnimationState(pTrans->mlAnimId)->ClearRootOffset();
			mlTransitionAnimIndex = pTrans->mlAnimId;
			mlTransitionTargetIndex = lIdx;
			mbTransitionTargetLoop = abLoop;
			msTransitionTargetCallback = asCallback;
			mlLastAnimIndex = pTrans->mlAnimId;
			mlCurrentNonLoopAnimIndex = -1;
			msAnimCallback = "";
			return lIdx;
		}
	}

	mpMeshEntity->PlayFadeTo(lIdx, abLoop, afFadeTime);
	// Retail clears it only for local space; a global space target never wants it either.
	mpMeshEntity->GetAnimationState(lIdx)->ClearRootOffset();
	mlLastAnimIndex = lIdx;
	if(abLoop==false)	mlCurrentNonLoopAnimIndex = lIdx;
	else				mlCurrentNonLoopAnimIndex = -1;
	
	if(abLoop==false)	msAnimCallback = asCallback;
	else				msAnimCallback = "";
	return lIdx;
}

//-------------------------------------------------------------------

void iLuxProp::SetHealth(float afX)
{
	mfHealth = afX;
	if(LuxBreaksAtHealth(mpBreakData != nullptr, mfHealth)) Break();

	OnHealthChange();
}

//-------------------------------------------------------------------

iEntity3D* iLuxProp::GetAttachEntity()
{
	if(mvBodies.empty())
	{
		return mpMeshEntity;
	}
	else
	{
		return mpMainBody ? mpMainBody : mvBodies[0];
	}
}

//-------------------------------------------------------------------

void iLuxProp::SetStaticPhysics(bool abX)
{
	if(mbStaticPhysics == abX) return;

	mbStaticPhysics = abX;

    for(size_t i=0; i<mvBodies.size(); ++i)
	{
		iPhysicsBody *pBody = mvBodies[i];

		pBody->SetMass(mbStaticPhysics ? 0 : mvBodyData[i].mfMass);
		pBody->SetLinearVelocity(0);
		pBody->SetAngularVelocity(0);
	}
}

//-------------------------------------------------------------------

void iLuxProp::AddAndAttachProp(const tString& asName, const tString& asFileName, const cMatrixf& a_mtxOffset)
{
	if(GetMainBody()==NULL)
	{
		HPL_Error("Game", false, "Could not attach prop %s to %s because it does not have a main body!", msName.c_str(), asFileName.c_str());
		return;
	}

	/////////////////////////////////
	// Create the entity
	mpMap->ResetLatestEntity();
	mpMap->CreateEntity(asName, asFileName, cMatrixf::Identity,1);
    
	iLuxEntity *pEntity = mpMap->GetLatestEntity();
	if(pEntity==NULL || pEntity->GetEntityType() != eLuxEntityType_Prop || pEntity->GetName() != asName)
	{
		HPL_Error("Game", false, "Could not create attach entity '%s' for prop '%s'", asFileName.c_str(), msName.c_str());
		return;
	}

	iLuxProp* pProp =  static_cast<iLuxProp*>(pEntity);

	/////////////////////////////////
	// This prop shall not be saved!
	pProp->SetIsSaved(false);

	/////////////////////////////////
	// Turn off collision on all bodies and set mass to 0
	for(size_t i=0; i<pProp->mvBodies.size(); ++i)
	{
		iPhysicsBody *pBody = pProp->mvBodies[i];
		pBody->SetMass(0);
		pBody->SetCollide(false);
		pBody->SetCollideCharacter(false);
		pBody->SetActive(false);
	}
	
	/////////////////////////////////
	// Create attachment data
	cLuxProp_AttachedProp *pAttachProp = hplNew(cLuxProp_AttachedProp, ());
	pAttachProp->msName = asName;
	pAttachProp->msFileName = asFileName;
	pAttachProp->m_mtxOffset = a_mtxOffset;
	pAttachProp->mpProp = pProp;

	mlstAttachedProps.push_back(pAttachProp);
	pProp->SetAttachmentParent(this);

	//////////////////////////////////
	// Update the attached prop matrix so it starts out properly!
	UpdateAttachedProps(0, true);
}

//-------------------------------------------------------------------

bool iLuxProp::DestroyAttachedProp(const tString& asName)
{
	tLuxProp_AttachedPropListIt it = mlstAttachedProps.begin(); 
	for(; it != mlstAttachedProps.end(); ++it)
	{
		cLuxProp_AttachedProp *pAttachedProp = *it;
        if(pAttachedProp->msName == asName)
		{
			DestroyAttachedProp(pAttachedProp);
			mlstAttachedProps.erase(it);
			return true;
		}
	}

	return false;
}

//-------------------------------------------------------------------

void iLuxProp::DestroyAttachedProp(cLuxProp_AttachedProp *apAttachedProp)
{
	apAttachedProp->mpProp->mpAttachmentParent = NULL; //Must set this null, else it will try and erase itself when delted!
    mpMap->DestroyEntity(apAttachedProp->mpProp);
	hplDelete(apAttachedProp);
}

//-------------------------------------------------------------------

bool iLuxProp::RemoveAttachedProp(iLuxProp *apProp)
{
	tLuxProp_AttachedPropListIt it = mlstAttachedProps.begin(); 
	for(; it != mlstAttachedProps.end(); ++it)
	{
		cLuxProp_AttachedProp *pAttachedProp = *it;
		if(pAttachedProp->mpProp == apProp)
		{
			apProp->SetAttachmentParent(NULL);
			hplDelete(pAttachedProp);

			mlstAttachedProps.erase(it);
			return true;
		}
	}
	return false;
}

//-------------------------------------------------------------------

int iLuxProp::AddInteractConnection(iLuxInteractConnection *apConnection)
{
	mvInteractConnections.push_back(apConnection);
	return (int) mvInteractConnections.size()-1;
}

iLuxInteractConnection* iLuxProp::GetInteractionConnectionFromIndex(int alIndex)
{
	return mvInteractConnections[alIndex];
}

iLuxInteractConnection* iLuxProp::GetInteractionConnectionFromName(const tString& asName)
{
	return (iLuxInteractConnection*)STLFindByName(mvInteractConnections, asName);
}

void iLuxProp::DestroyInteractConnection(iLuxInteractConnection *apConnection)
{
	STLFindAndDelete(mvInteractConnections, apConnection);
}

//-----------------------------------------------------------------------

void iLuxProp::InteractConnectionLimit(int alState)
{
	for(size_t i=0; i<mvInteractConnections.size(); ++i)
	{
		iLuxInteractConnection *pConnection = mvInteractConnections[i];
        
		if(pConnection->GetInteractionOnly() && mbIsInteractedWith==false) continue;

		mvInteractConnections[i]->OnLimit(alState);	
	}
}

void iLuxProp::InteractConnectionTurn(float afAngle, float afPrevAngle, float afMinAngle, float afMaxAngle)
{
	//if(abs(afAngle - afPrevAngle) < 0.001f) return;

	float fT = (afAngle-afMinAngle)/(afMaxAngle - afMinAngle);

	for(size_t i=0; i<mvInteractConnections.size(); ++i)
	{
		iLuxInteractConnection *pConnection = mvInteractConnections[i];

		if(pConnection->GetInteractionOnly() && mbIsInteractedWith==false) continue;

		pConnection->OnTurn(afAngle - afPrevAngle, fT);	
	}
}

//-----------------------------------------------------------------------

iPhysicsBody* iLuxProp::GetBodyFromID(int alID)
{
	for(size_t i=0; i<mvBodies.size(); ++i)
	{
		iPhysicsBody *pBody = mvBodies[i];
		if(pBody->GetUniqueID() == alID) return pBody;
	}

	return NULL;
}

//-----------------------------------------------------------------------

int iLuxProp::GetBodyIndexFromName(const tString& asName)
{
	tString sFinalName = msName + '_'+asName;
	for(size_t i=0; i<mvBodies.size(); ++i)
	{
		iPhysicsBody *pBody = mvBodies[i];
		if(pBody->GetName() == sFinalName) return (int)i;
	}
	return -1;
}

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void iLuxProp::OnSetActive(bool abX)
{	
	///////////////
	//Bodies
	if(!abX) mbBreakPending.store(false);
	if(!abX) StopLoopAnimationSound();
	for(size_t i=0; i<mvBodies.size(); ++i)
	{
		mvBodies[i]->SetActive(abX);
	}

	///////////////////
	//Mesh entity
	if(mpMeshEntity && mbShowMesh)
	{
		mpMeshEntity->SetActive(abX);
		mpMeshEntity->SetVisible(abX);
	}

	///////////////////
	//Screen
	if(gpGuiHandler) gpGuiHandler->OnPropSetActive(this, abX);

	///////////////////
	//Lights
	for(size_t i=0; i<mvLights.size(); ++i)
	{
		mvLights[i]->SetVisible(abX);
		mvLights[i]->SetActive(abX);
	}

	///////////////////
	//Particle systems
	for(size_t i=0; i<mvParticleSystems.size(); ++i) 
	{
		cParticleSystem *pPS = mvParticleSystems[i];
		if(pPS)
		{
			pPS->SetVisible(abX);
			pPS->SetActive(abX);
		}
	}

	///////////////////
	//Billboards
	for(size_t i=0; i<mvBillboards.size(); ++i)
	{
		mvBillboards[i]->SetActive(abX);
		mvBillboards[i]->SetVisible(abX);
	}
	for(cLensFlare *pFlare : mvLensFlares) pFlare->SetActive(abX);

	///////////////////
	//Beams
	for(size_t i=0; i<mvBeams.size(); ++i)
	{
		mvBeams[i]->SetActive(abX);
		mvBeams[i]->SetVisible(abX);
	}

	///////////////////
	//Sound entities
	for(size_t i=0; i<mvSoundEntities.size(); ++i) 
	{
		cSoundEntity *pSoundEntity = mvSoundEntities[i];

		if(abX)	pSoundEntity->Play(false);
		else	pSoundEntity->Stop(false);	
	}
	
	ImplementedOnSetActive(abX);
}



//-----------------------------------------------------------------------

static cColor TintLightColor(const cColor& aBase, const cColor& aEffect)
{
	return cColor(aBase.r*aEffect.r, aBase.g*aEffect.g, aBase.b*aEffect.b, aBase.a);
}

// A prop light's on-colour. A script colour (SetEffectBaseColor /
// FadeEffectBaseColor) always tints it. The map's EffectColorMul tints it unless
// it is black on a lamp whose mesh still glows: maps set 0 on lit lamps (e.g. fluorescent_tube_slidedoor_medium
// in 01_02_upsilon_inside) to drop their halos while keeping the light, so it
// must not black the light out; a coloured tint (lamp_lower_special_lowpower_*
// in 05_01_phi_inside, 1.5 0 0) is meant to recolour it.
cColor iLuxProp::EffectLightOnColor(iLight *apLight, const cColor& aBase) const
{
	if(mbEffectColorTintsIllum==false && mbEffectColorTintsLights==false) return aBase;

	// Retail point and spot lights square the colour (RetailLightColor), so the
	// linear brightness goes in as its root. Area lights have no retail
	// counterpart and keep the brightness as a plain colour factor.
	const eLightType type = apLight->GetLightType();
	const bool bSquared = type == eLightType_Point || type == eLightType_Spot;
	const float fMul = bSquared ? SquaredColorMul(mfEffectBrightnessMul) : mfEffectBrightnessMul;
	return TintLightColor(aBase, ScaleRgb(mEffectBaseColor, fMul));
}

//-----------------------------------------------------------------------

void iLuxProp::SetupEffectData()
{
	/////////////////////
	// Get particle data
	for(size_t i=0; i<mvParticleSystems.size(); ++i)
	{
		cParticleSystem *pPS = mvParticleSystems[i];
		cLuxProp_PSData psData;

		psData.msName = pPS->GetName().c_str();
		psData.msDataName = pPS->GetDataName();
		psData.m_mtxLocalTransform = pPS->GetLocalMatrix();
		psData.mColor = pPS->GetColor();
		psData.mfBrightness = pPS->GetBrightness();
		psData.mpParent = pPS->GetEntityParent();

		mvEffectPSData.push_back(psData);
	}

	/////////////////////
	// Get light data
	for(size_t i=0; i<mvLights.size(); ++i)
	{
		iLight *pLight = mvLights[i];
		cLuxProp_LightData lightData;

		lightData.mBaseOnColor = pLight->GetDiffuseColor();
		lightData.mOnColor = EffectLightOnColor(pLight, lightData.mBaseOnColor);
		// Legacy radius or ray-traced intensity, whichever the light animates.
		lightData.mfOnRadius = pLight->GetIntensity();
		lightData.mbFlickering = pLight->GetFlickerActive();

		//TODO: Check all lights?
		if(i==0 && pLight->GetFlickerActive()) mbHasFlickering = true;

		mvEffectLightData.push_back(lightData);
	}

	/////////////////////
	// Get billboard data
	for(size_t i=0; i<mvBillboards.size(); ++i)
	{
		cBillboard *pBillboard = mvBillboards[i];
		cLuxProp_BillboardData bbData;

		bbData.mBaseOnColor = pBillboard->GetColor();
		bbData.mOnColor = bbData.mBaseOnColor * ScaleRgb(mEffectBaseColor, mfEffectBrightnessMul);

		mvEffectBillboardData.push_back(bbData);
	}
}

//-----------------------------------------------------------------------

void iLuxProp::SetEffectBaseColor(const cColor& aColor)
{
	mbEffectColorTintsIllum = true;
	mfEffectBaseColorFadeTime = 0;
	mEffectBaseColor = aColor;
	ApplyEffectBaseColor();
}

void iLuxProp::FadeEffectBaseColor(const cColor& aColor, float afTime)
{
	if(afTime <= 0)
	{
		SetEffectBaseColor(aColor);
		return;
	}
	mbEffectColorTintsIllum = true;
	mEffectBaseColorFadeStart = mEffectBaseColor;
	mEffectBaseColorFadeGoal = aColor;
	mfEffectBaseColorFadeTime = afTime;
	mfEffectBaseColorFadeCount = 0;
}

void iLuxProp::UpdateEffectBaseColorFading(float afTimeStep)
{
	if(mfEffectBaseColorFadeTime <= 0) return;

	mfEffectBaseColorFadeCount += afTimeStep;
	const float fT = cMath::Min(mfEffectBaseColorFadeCount / mfEffectBaseColorFadeTime, 1.0f);
	mEffectBaseColor = mEffectBaseColorFadeStart * (1.0f - fT) + mEffectBaseColorFadeGoal * fT;
	if(fT >= 1.0f) mfEffectBaseColorFadeTime = 0;

	ApplyEffectBaseColor();
}

// Re-derive the tinted on-colours and push them to whatever is showing now.
// Lights are left alone: maps set EffectColorMul 0 on lit lamps (e.g. 26 lit
// fluorescent_tube_slidedoor_medium in 01_02_upsilon_inside) to drop their
// halos while keeping the light.
void iLuxProp::ApplyEffectBaseColor()
{
	/////////////////////
	// Lights: the prop's own lights (a lamp's .ent light) take the effect
	// colour, as Lamp_lower_* turning red via Entity_FadeEffectBaseColor or an
	// EffectColorMul instance tint expects. Lights that are off keep their off
	// colour; a light fading on is retargeted to the tinted colour.
	for(size_t i=0; i<mvLights.size() && i<mvEffectLightData.size(); ++i)
	{
		cLuxProp_LightData &lightData = mvEffectLightData[i];
		iLight *pLight = mvLights[i];
		if(pLight==NULL) continue;
		lightData.mOnColor = EffectLightOnColor(pLight, lightData.mBaseOnColor);
		if(mbEffectsActive==false) continue;
		if(pLight->IsFading())
		{
			const float fRemaining = mfEffectsOnTime * (1.0f - pLight->GetFadeProgress());
			pLight->FadeTo(lightData.mOnColor, pLight->GetDestIntensity(), cMath::Max(fRemaining, 0.0001f));
		}
		else
		{
			pLight->SetDiffuseColor(lightData.mOnColor);
		}
	}

	/////////////////////
	// Mesh illumination (retail iLuxEntity::SetEffectBaseColor): script colours
	// such as Prop_Button's ColorChangeOn/Off tint the illum texture.
	if(mbEffectColorTintsIllum && mpMeshEntity)
	{
		const cColor &b = mBaseIllumColor, &e = mEffectBaseColor;
		mpMeshEntity->SetIllumColor(cColor(b.r*e.r, b.g*e.g, b.b*e.b, b.a*e.a));
	}

	/////////////////////
	// Billboards
	for(size_t i=0; i<mvBillboards.size() && i<mvEffectBillboardData.size(); ++i)
	{
		cLuxProp_BillboardData &bbData = mvEffectBillboardData[i];
		bbData.mOnColor = bbData.mBaseOnColor * ScaleRgb(mEffectBaseColor, mfEffectBrightnessMul);
		if(mvBillboards[i]) mvBillboards[i]->SetColor(bbData.mOnColor * mfEffectsAlpha);
	}
	for(cLensFlare *pFlare : mvLensFlares) pFlare->SetEffectColor(ScaleRgb(mEffectBaseColor, mfEffectBrightnessMul) * mfEffectsAlpha);

	/////////////////////
	// Particle systems
	for(size_t i=0; i<mvParticleSystems.size(); ++i)
	{
		if(mvParticleSystems[i] && i<mvEffectPSData.size())
			mvParticleSystems[i]->SetColor(mvEffectPSData[i].mColor * ScaleRgb(mEffectBaseColor, SquaredColorMul(mfEffectBrightnessMul)));
	}
}

//-----------------------------------------------------------------------

void iLuxProp::UpdateEffectFading(float afTimeStep)
{
	if(mbEffectAlphaFading==false) return;

	/////////////////
	// Turn on effect
	if(mbEffectsActive)
	{
		mfEffectsAlpha += (1.0f/mfEffectsOnTime) * afTimeStep;
		if(mfEffectsAlpha > 1.0f)
		{
			mfEffectsAlpha = 1.0f;

			for(size_t i=0; i<mvLights.size(); ++i)
			{	
				iLight *pLight = mvLights[i];
				pLight->SetFlickerActive(mvEffectLightData[i].mbFlickering);
			}
			
			mbEffectAlphaFading = false;
		}
	}
	/////////////////
	// Turn off effect
	else
	{
		mfEffectsAlpha -= (1.0f/mfEffectsOffTime) * afTimeStep;
		if(mfEffectsAlpha < 0)
		{
			mfEffectsAlpha = 0;
			mbEffectAlphaFading = false;
		}
	}


	/////////////////////
	// Billboards
	for(size_t i=0; i<mvBillboards.size(); ++i)
	{
		cBillboard *pBillboard = mvBillboards[i];

		pBillboard->SetColor(mvEffectBillboardData[i].mOnColor * mfEffectsAlpha);
	}
	for(cLensFlare *pFlare : mvLensFlares) pFlare->SetEffectColor(ScaleRgb(mEffectBaseColor, mfEffectBrightnessMul) * mfEffectsAlpha);

	/////////////////////
	// Mesh illumination alpha
	if(mpMeshEntity)
	{
		mpMeshEntity->SetIlluminationAmount(mfEffectsAlpha);
	}
}


//-----------------------------------------------------------------------

void iLuxProp::UpdateMeshFading(float afTimeStep)
{
	if(mfFadeInAlpha >= 1 || mpMeshEntity==NULL) return;

    mfFadeInAlpha = cMath::Min(mfFadeInAlpha + mfFadeInSpeed * afTimeStep, 1.0f);
	mpMeshEntity->SetCoverageAmount(mfFadeInAlpha);
}

//-----------------------------------------------------------------------

void iLuxProp::UpdateAttachedProps(float afTimeStep, bool abForceUpdate)
{
	if(mlstAttachedProps.empty()) return;
	if(abForceUpdate==false && GetMainBody()->GetEnabled()==false) return;

	tLuxProp_AttachedPropListIt it = mlstAttachedProps.begin(); 
	for(; it != mlstAttachedProps.end(); ++it)
	{
		cLuxProp_AttachedProp *pAttachProp = *it;
		iLuxProp *pProp = pAttachProp->mpProp;
		if(pProp->GetBodyNum()<=0) continue;

		iPhysicsBody *pBody = pProp->GetBody(0);
		
		cMatrixf mtxProp = cMath::MatrixMul(GetMainBody()->GetLocalMatrix(), 
											cMath::MatrixMul(pAttachProp->m_mtxOffset, pProp->mvBodyExtraData[0].m_mtxLocalTransform));
		pBody->SetMatrix(mtxProp);
	}
}

//-----------------------------------------------------------------------

iPhysicsBody* iLuxProp::GetParentAttachBodyOf(iLuxEntity *apParent)
{
	if(apParent==NULL) return NULL;
	if(apParent->GetEntityType() == eLuxEntityType_Prop)
		return static_cast<iLuxProp*>(apParent)->GetBodyNum()>0 ? static_cast<iLuxProp*>(apParent)->GetMainBody() : NULL;
	if(apParent->GetEntityType() == eLuxEntityType_Area)
		return static_cast<iLuxArea*>(apParent)->GetBody();
	return NULL;
}

//-----------------------------------------------------------------------

iPhysicsBody* iLuxProp::FindParentAttachBody(iLuxEntity *apParent, const tString &asBodyName)
{
	if(apParent==NULL) return NULL;
	if(asBodyName.empty()) return GetParentAttachBodyOf(apParent);

	// Body names are prefixed with the entity name ("swingdoor_Body_1").
	for(int i=0; i<apParent->GetBodyNum(); ++i)
	{
		iPhysicsBody *pBody = apParent->GetBody(i);
		if(pBody==NULL) continue;
		const tString &sName = pBody->GetName();
		if(sName == asBodyName) return pBody;
		if(sName.size() > asBodyName.size() &&
		   sName.compare(sName.size() - asBodyName.size(), asBodyName.size(), asBodyName) == 0 &&
		   sName[sName.size() - asBodyName.size() - 1] == '_')
			return pBody;
	}
	return NULL;
}

//-----------------------------------------------------------------------

bool iLuxProp::GetParentAttachMatrixOf(iLuxEntity *apParent, const tString &asBodyName, cMatrixf &a_mtxOut)
{
	if(iPhysicsBody *pBody = FindParentAttachBody(apParent, asBodyName))
	{
		a_mtxOut = pBody->GetLocalMatrix();
		return true;
	}
	// Props without physics bodies. Swimming agents such as the leviathan have only a
	// character body, whose own physics body does not turn, so follow its position and angles.
	if(asBodyName.empty()==false || apParent==NULL || apParent->GetEntityType()!=eLuxEntityType_Prop) return false;
	iLuxProp *pProp = static_cast<iLuxProp*>(apParent);
	if(pProp->GetBodyNum()>0) return false;
	cLuxProp_Script *pAgent = dynamic_cast<cLuxProp_Script*>(apParent);
	if(pAgent && pAgent->GetAgentCharBody())
	{
		// Not GetMoveMatrix(): it is unset until the body's first update, and areas attach at load.
		iCharacterBody *pCharBody = pAgent->GetAgentCharBody();
		a_mtxOut = cMath::MatrixRotate(cVector3f(pCharBody->GetPitch(), pCharBody->GetYaw(), 0), eEulerRotationOrder_XYZ);
		a_mtxOut.SetTranslation(pCharBody->GetPosition());
		return true;
	}
	// A prop that is only a mesh (e.g. a distant silhouette moved by script).
	if(pProp->GetMeshEntity()==NULL) return false;
	a_mtxOut = pProp->GetMeshEntity()->GetWorldMatrix();
	return true;
}

//-----------------------------------------------------------------------

void iLuxProp::AttachToParentBody(iLuxEntity *apParent, iPhysicsBody *apParentBody, bool abUseRotation, bool abSnapToParent, bool abLocked)
{
	cMatrixf mtxCheck;
	if(apParent==NULL || apParent==this) return;
	if(apParentBody==NULL && GetParentAttachMatrixOf(apParent, "", mtxCheck)==false) return;

	msParentAttachEntity = apParent->GetName();
	mlParentAttachId = apParent->GetID();
	mbParentAttachToPlayer = false;
	mbParentAttachUseRotation = abUseRotation;
	mbParentAttachResolved = true;
	mpParentAttachBody = apParentBody;
	SetupParentAttachOffsets(abSnapToParent, abLocked);
}

//-----------------------------------------------------------------------

bool iLuxProp::GetPlayerAttachMatrix(const tString &asParentName, cMatrixf &a_mtxOut)
{
	const tString sName = cString::ToLowerCase(asParentName);
	cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
	if(pPlayer==NULL) return false;

	if(sName == "camera" && pPlayer->GetCamera())
	{
		a_mtxOut = cMath::MatrixInverse(pPlayer->GetCamera()->GetViewMatrix());
		return true;
	}
	if(sName == "player" && pPlayer->GetCharacterBody())
	{
		iCharacterBody *pCharBody = pPlayer->GetCharacterBody();
		a_mtxOut = cMath::MatrixRotateY(pCharBody->GetYaw());
		a_mtxOut.SetTranslation(pCharBody->GetPosition());
		return true;
	}
	return false;
}

bool iLuxProp::AttachToPlayer(const tString &asParentName, bool abUseRotation, bool abSnapToParent, bool abLocked)
{
	cMatrixf mtxParent;
	if(GetPlayerAttachMatrix(asParentName, mtxParent)==false) return false;

	msParentAttachEntity = asParentName;
	mbParentAttachToPlayer = true;
	mbParentAttachUseRotation = abUseRotation;
	mbParentAttachResolved = true;
	mpParentAttachBody = NULL;
	mlParentAttachId = -1;
	SetupParentAttachOffsets(abSnapToParent, abLocked);
	return true;
}

bool iLuxProp::GetParentAttachMatrix(cMatrixf &a_mtxOut)
{
	if(mpParentAttachBody)
		a_mtxOut = mpParentAttachBody->GetLocalMatrix();
	else if(mbParentAttachToPlayer)
	{
		if(GetPlayerAttachMatrix(msParentAttachEntity, a_mtxOut)==false) return false;
	}
	else if(mlParentAttachId<0 || GetParentAttachMatrixOf(mpMap->GetEntityByID(mlParentAttachId), "", a_mtxOut)==false)
		return false;

	if(mbParentAttachUseRotation==false)
		a_mtxOut = cMath::MatrixTranslate(a_mtxOut.GetTranslation());
	return true;
}

//-----------------------------------------------------------------------

void iLuxProp::SetupParentAttachOffsets(bool abSnapToParent, bool abLocked)
{
	mbParentAttachLocked = abLocked;
	mvParentAttachPrevBodies.clear();
	if(GetParentAttachMatrix(m_mtxParentAttachPrevParent)==false) return;
	cMatrixf mtxInvParent = cMath::MatrixInverse(m_mtxParentAttachPrevParent);

	// Snapping puts the main body on the parent; the other bodies keep their
	// placement relative to it.
	cMatrixf mtxSnap = cMatrixf::Identity;
	iPhysicsBody *pMain = GetBodyNum()>0 ? GetMainBody() : NULL;
	if(abSnapToParent && pMain)
		mtxSnap = cMath::MatrixInverse(pMain->GetLocalMatrix());

	mvParentAttachOffsets.resize(mvBodies.size());
	for(size_t i=0; i<mvBodies.size(); ++i)
	{
		if(abSnapToParent && pMain)
			mvParentAttachOffsets[i] = cMath::MatrixMul(mtxSnap, mvBodies[i]->GetLocalMatrix());
		else
			mvParentAttachOffsets[i] = cMath::MatrixMul(mtxInvParent, mvBodies[i]->GetLocalMatrix());
		if(mpParentAttachBody && mvBodies[i] != mpParentAttachBody)
			mvBodies[i]->SetNoCollideBody(mpParentAttachBody);
	}

	// No bodies: the mesh entity (with its billboards etc. as children) follows.
	if(mvBodies.empty() && mpMeshEntity)
	{
		const cMatrixf &mtxMesh = mpMeshEntity->GetLocalMatrix();
		if(abSnapToParent)
		{
			// Sit on the parent, keeping only the mesh's own scale.
			// Axes are the rotation-part columns (translation is m[*][3]).
			cVector3f vScale;
			for(int c=0; c<3; ++c)
				vScale.v[c] = cVector3f(mtxMesh.m[0][c], mtxMesh.m[1][c], mtxMesh.m[2][c]).Length();
			m_mtxParentAttachMeshOffset = cMath::MatrixScale(vScale);
		}
		else
			m_mtxParentAttachMeshOffset = cMath::MatrixMul(mtxInvParent, mtxMesh);
	}
}

//-----------------------------------------------------------------------

void iLuxProp::DetachFromParent()
{
	msParentAttachEntity = "";
	mbParentAttachResolved = false;
	mbParentAttachToPlayer = false;
	mpParentAttachBody = NULL;
	mlParentAttachId = -1;
	mvParentAttachOffsets.clear();
	mvParentAttachPrevBodies.clear();
	msParentAttachBody = "";
	m_mtxParentAttachMeshOffset = cMatrixf::Identity;
}

//-----------------------------------------------------------------------

void iLuxProp::AfterWorldLoad()
{
	super_class::AfterWorldLoad();
	ResolveParentAttach();
}

void iLuxProp::ResolveParentAttach()
{
	if(msParentAttachEntity.empty()) return;

	// Resolved once every map entity exists (first update for props created later). The offsets
	// are the bodies' load-time placement relative to the parent's body.
	if(mbParentAttachResolved==false)
	{
		mbParentAttachResolved = true;
		iLuxEntity *pParent = mpMap ? mpMap->GetEntityByName(msParentAttachEntity) : NULL;
		if(msParentAttachSocket != "" &&
		   hpl3script::AttachEntityToSocket(this, pParent, msParentAttachSocket, mbParentAttachUseRotation, mbParentAttachSnap, mbParentAttachLocked))
		{
			msParentAttachEntity = ""; // the socket attachment moves the prop from now on
			return;
		}
		iPhysicsBody *pParentBody = FindParentAttachBody(pParent, msParentAttachBody);
		cMatrixf mtxParent;
		if(pParentBody==NULL && GetParentAttachMatrixOf(pParent, msParentAttachBody, mtxParent)==false)
		{
			HPL_Warning("Game", false, "Prop '%s': parent attach entity '%s' (body '%s') not found or cannot be followed",
					msName.c_str(), msParentAttachEntity.c_str(), msParentAttachBody.c_str());
			msParentAttachEntity = "";
			return;
		}
		AttachToParentBody(pParent, pParentBody, mbParentAttachUseRotation, mbParentAttachSnap, mbParentAttachLocked);
	}
}

//-----------------------------------------------------------------------

void iLuxProp::UpdateParentAttach()
{
	if(msParentAttachEntity.empty() || mbUpdatingParentAttach) return;

	ResolveParentAttach();

	// The parent may follow something else: place it first. The flag stops loops.
	if(iLuxEntity *pParent = mpParentAttachBody ? static_cast<iLuxEntity*>(mpParentAttachBody->GetUserData()) :
							 mlParentAttachId>=0 ? mpMap->GetEntityByID(mlParentAttachId) : NULL)
	{
		mbUpdatingParentAttach = true;
		if(pParent->GetEntityType() == eLuxEntityType_Prop)
			static_cast<iLuxProp*>(pParent)->UpdateParentAttach();
		mbUpdatingParentAttach = false;
	}

	cMatrixf mtxParent;
	if(GetParentAttachMatrix(mtxParent)==false) return;

	const bool bParentMoved = !(mtxParent == m_mtxParentAttachPrevParent);
	const cMatrixf mtxAdd = bParentMoved ? GetAttachmentMovement(mtxParent, m_mtxParentAttachPrevParent) : cMatrixf::Identity;

	const bool bCheckMoved = mbParentAttachLocked==false && mvParentAttachPrevBodies.size() == mvBodies.size();
	mvParentAttachPrevBodies.resize(mvBodies.size());
	for(size_t i=0; i<mvBodies.size(); ++i)
	{
		// The physics own a dynamic body (a lid on its hinge), but it still rides along.
		iPhysicsBody *pBody = mvBodies[i];
		if(pBody->GetMass() != 0)
		{
			if(bParentMoved) pBody->SetMatrix(cMath::MatrixMul(mtxAdd, pBody->GetLocalMatrix()));
			continue;
		}

		// Something else moved the prop since the last update: continue from there.
		if(bCheckMoved && !(pBody->GetLocalMatrix() == mvParentAttachPrevBodies[i]))
			mvParentAttachOffsets[i] = cMath::MatrixMul(cMath::MatrixInverse(m_mtxParentAttachPrevParent), pBody->GetLocalMatrix());

		pBody->SetMatrix(cMath::MatrixMul(mtxParent, mvParentAttachOffsets[i]));
		mvParentAttachPrevBodies[i] = pBody->GetLocalMatrix();
	}
	m_mtxParentAttachPrevParent = mtxParent;
	if(mvBodies.empty() && mpMeshEntity)
		mpMeshEntity->SetMatrix(cMath::MatrixMul(mtxParent, m_mtxParentAttachMeshOffset));

	if(bParentMoved) OnAttachmentUpdate(mtxAdd);
}

// Retail cLuxProp::OnAttachmentUpdate: what the prop remembers in world space moves too.
void iLuxProp::OnAttachmentUpdate(const cMatrixf &a_mtxTransformAdd)
{
	m_mtxLastBodyMoveMatrix = cMath::MatrixMul(a_mtxTransformAdd, m_mtxLastBodyMoveMatrix);
	if(mbMovingAngular)
	{
		m_mtxMoveAngularGoal = cMath::MatrixMul(a_mtxTransformAdd.GetRotation(), m_mtxMoveAngularGoal);
		mvMoveAngularWorldOffset = cMath::MatrixMul(a_mtxTransformAdd, mvMoveAngularWorldOffset);
	}
	if(mbMovingLinear)
		mvMoveLinearGoal = cMath::MatrixMul(a_mtxTransformAdd, mvMoveLinearGoal);

	if(mpScriptComponent) mpScriptComponent->OnAttachmentUpdate(a_mtxTransformAdd);
}

//-----------------------------------------------------------------------

void iLuxProp::StopLoopAnimationSound()
{
	if(mpLoopAnimSound && mpWorld->SoundEntityExists(mpLoopAnimSound, mlLoopAnimSoundID))
		mpLoopAnimSound->FadeOut(3.0f);
	mpLoopAnimSound = NULL;
	msLoopAnimSound = "";
}

//-----------------------------------------------------------------------

// Retail iLuxEntity::UpdateAnimation (0x1000cb3b0): only the current animation's events
// count, not those of animations that are fading out.
void iLuxProp::UpdateAnimationEvents()
{
	if(mlLastAnimIndex < 0 || mlLastAnimIndex >= mpMeshEntity->GetAnimationStateNum()) return;
	cAnimationState *pState = mpMeshEntity->GetAnimationState(mlLastAnimIndex);
	if(pState->IsActive()==false || pState->IsPaused()) return;

	for(int i=0; i<pState->GetEventNum(); ++i)
	{
		cAnimationEvent *pEvent = pState->GetEvent(i);
		if(pEvent->mfTime < pState->GetPreviousTimePosition() || pEvent->mfTime >= pState->GetTimePosition()) continue;

		if(pEvent->mType == eAnimationEventType_StopLoopSound)
		{
			StopLoopAnimationSound();
		}
		else if(pEvent->mType == eAnimationEventType_PlayLoopSound)
		{
			const bool bPlaying = mpLoopAnimSound && mpWorld->SoundEntityExists(mpLoopAnimSound, mlLoopAnimSoundID);
			if(bPlaying && msLoopAnimSound == pEvent->msValue) continue;
			StopLoopAnimationSound();
			if(pEvent->msValue == "") continue;

			cSoundEntity *pSound = mpWorld->CreateSoundEntity(msName + "_LoopAnimSound", pEvent->msValue, true);
			if(pSound==NULL) continue;
			pSound->SetIsSaved(false);
			mpMeshEntity->AttachAnimationEventEntity(pEvent->msDestSocket, pSound);
			pSound->FadeIn(3.0f);
			mpLoopAnimSound = pSound;
			mlLoopAnimSoundID = pSound->GetCreationID();
			msLoopAnimSound = pEvent->msValue;
		}
		else if(pEvent->mType == eAnimationEventType_Message && mpScriptComponent)
		{
			mpScriptComponent->OnRecieveMessage(eLuxEntityMessage_AnimationMessageEvent);
			// The script may have started another animation.
			if(mlLastAnimIndex < 0 || pState != mpMeshEntity->GetAnimationState(mlLastAnimIndex)) return;
		}
	}
}

//-----------------------------------------------------------------------

void iLuxProp::UpdateAnimation(float afTimeStep)
{
	if(mpMeshEntity==NULL) return;

	UpdateAnimationEvents();

	//////////////////////////
	// Transition done: switch to the target. Retail waits for the end and hardly fades: the
	// target starts in the same pose, but with global space animations its root bones can
	// be placed very differently, and blending those swings the whole body around.
	if(mlTransitionAnimIndex >= 0)
	{
		cAnimationState *pTrans = mpMeshEntity->GetAnimationState(mlTransitionAnimIndex);
		if(pTrans->IsOver() || pTrans->IsActive()==false)
		{
			const int lTarget = mlTransitionTargetIndex;
			mlTransitionAnimIndex = -1;
			mlTransitionTargetIndex = -1;
			mpMeshEntity->PlayFadeTo(lTarget, mbTransitionTargetLoop, 0.01f);
			mpMeshEntity->GetAnimationState(lTarget)->ClearRootOffset();
			mlLastAnimIndex = lTarget;
			mlCurrentNonLoopAnimIndex = mbTransitionTargetLoop ? -1 : lTarget;
			msAnimCallback = mbTransitionTargetLoop ? tString("") : msTransitionTargetCallback;
		}
		return;
	}

	if(mlCurrentNonLoopAnimIndex<0) return;

	cAnimationState *pAnimState = mpMeshEntity->GetAnimationState(mlCurrentNonLoopAnimIndex);	
	if(pAnimState->IsOver())
	{
		// Cleared first: the callback or message handler may start another animation.
		const tString sAnim = pAnimState->GetName();
		const tString sCallback = msAnimCallback;
		mlCurrentNonLoopAnimIndex = -1;
		msAnimCallback = "";

		// Retail SOMA (iLuxEntity::UpdateAnimation) runs Callback(entity, anim) and then
		// broadcasts eLuxEntityMessage_AnimationOver. Amnesia maps take (prop) only.
		if(sCallback != "")
		{
			if(mpMap->HasScriptClass())
				mpMap->RunScript(sCallback + "(\""+ msName + "\", \"" + sAnim + "\")");
			else
				mpMap->RunScript(sCallback + "(\""+ msName + "\")");
		}
		if(mpScriptComponent)
			mpScriptComponent->OnRecieveMessage(eLuxEntityMessage_AnimationOver);
	}
}

//-----------------------------------------------------------------------

void iLuxProp::UpdateMoveSoundVolume()
{
	if(mpMoveLoopSound==NULL) return;

	cSoundEntry *pEntry = mpMoveLoopSound->GetSoundEntry(eSoundEntityType_Main, true);
	if(pEntry) pEntry->SetVolumeMul(mfMovingVolume);
}

//-----------------------------------------------------------------------

void iLuxProp::UpdateMoving(float afTimeStep)
{
	if(mbMoveLinearArrived)
	{
		mbMoveLinearArrived = false;
		mfMoveLinearSpeed = 0;
	}

	////////////////////////////////
	// Update move start count
	if(mfMoveStartCount > 0)
	{
		mfMoveStartCount -= afTimeStep;
	}

	////////////////////////////////
	// Check if moving and update move sound
	if(mbMoving ==false)
	{
		//Fade out move sound
		if(mfMovingVolume >0)
		{
			mfMovingVolume -= afTimeStep;
			if(mfMovingVolume < 0)
			{
				mfMovingVolume =0;
				if(mpMoveLoopSound)
				{
					mpMoveLoopSound->Stop(false);
					mpMap->GetWorld()->DestroySoundEntity(mpMoveLoopSound);

					mpMoveLoopSound = NULL;
				}
			}
			else
			{
				UpdateMoveSoundVolume();
			}
		}

		return;
	}

	//////////////////////////////
	//Check if speed is enough!
	bool bHasMoveSpeed = false;
	if(mbMovingLinear)
	{
		const float fMinLinear = 0.001f * (1.0f/60.0f);

		float fSpeedSqr = cMath::Vector3DistSqr(m_mtxLastBodyMoveMatrix.GetTranslation(), GetMainBody()->GetLocalMatrix().GetTranslation());
		if(fSpeedSqr > fMinLinear*fMinLinear) bHasMoveSpeed = true;
	}
	if(bHasMoveSpeed == false && mbMovingAngular)
	{
		const float fMinAngular = 0.001f * (1.0f/60.0f);

		cVector3f vVel = cMath::MatrixEulerAngleDistance(m_mtxLastBodyMoveMatrix.GetRotation(), GetMainBody()->GetLocalMatrix().GetRotation());
		float fSpeedSqr = vVel.SqrLength();
		if(fSpeedSqr > fMinAngular*fMinAngular) bHasMoveSpeed = true;
	}

	//////////////////////////////
	//Fade in move sound
	if(bHasMoveSpeed && mfMovingVolume < 1)
	{
		//////////////////////////////
		// If no move sound, start it!
		if(mpMoveLoopSound==NULL && msMoveLoopSound != "")
		{
			mpMoveLoopSound = PlaySound("MoveLoop",msMoveLoopSound,false, true);
			if(mpMoveLoopSound)
			{
				mlMoveLoopSoundID = mpMoveLoopSound->GetCreationID();
				mpMoveLoopSound->Play(false);
				
				cSoundEntry* pEntry = mpMoveLoopSound->GetSoundEntry(eSoundEntityType_Main, true);
				if(pEntry) pEntry->SetVolumeMul(0);
			}
		}

		//////////////////////////////
		// Increase volume
		mfMovingVolume += afTimeStep*1.2f;//Important that sounds fades in faster than out! (in case mbMoving "flickers" )
		if(mfMovingVolume >1) mfMovingVolume =1.0f;
		
		//////////////////////////////
		// Update sound
		UpdateMoveSoundVolume();
	}
	//////////////////////////////
	//Fade out move sound
	else if(bHasMoveSpeed==false && mfMovingVolume > 0)
	{
		mfMovingVolume -= afTimeStep;
		if(mfMovingVolume <0)
		{
			mfMovingVolume =0;
			if(mpMoveLoopSound && mpMap->GetWorld()->SoundEntityExists(mpMoveLoopSound, mlMoveLoopSoundID))
			{
				mpMoveLoopSound->Stop(false);
				mpMap->GetWorld()->DestroySoundEntity(mpMoveLoopSound);
				
				mpMoveLoopSound = NULL;
				mlMoveLoopSoundID = -1;
			}
		}
		else
		{
			UpdateMoveSoundVolume();
		}
	}

	///////////////////////////
	// Save the last matrix before updating.
	m_mtxLastBodyMoveMatrix = GetMainBody()->GetLocalMatrix();

	///////////////////////////
	// Update movement matrix
    UpdateLinearMoving(afTimeStep);    
	UpdateAngularMoving(afTimeStep);

	///////////////////////////
	// Stop movement
	if(mbMovingLinear==false && mbMovingAngular==false)
	{
		StopMove(false);
	}
}

//-----------------------------------------------------------------------

void iLuxProp::UpdateLinearMoving(float afTimeStep)
{
	if(mbMovingLinear==false || afTimeStep<=0) return;
	
	iPhysicsBody *pBody = GetMainBody();

    cVector3f vDelta = mvMoveLinearGoal - pBody->GetLocalPosition();

	float fDist = vDelta.Length();

	cVector3f vMoveVel = 0;

	/////////////
	//Check if almost at goal
	if(fDist <= mfMoveLinearSpeed*afTimeStep*1.05f || fDist < 0.01)
	{
		vMoveVel = vDelta / afTimeStep;
		// StaticLinearMove is applied by the physics step. Do not report
		// arrival merely because this frame can reach the goal (collision may
		// still prevent it). Confirm the resulting position on the next update.
		if(fDist < 0.01f) {
			mbMovingLinear = false;
			mbMoveLinearCallbackReady = true;
			// Retail clears the speed only if the callback starts no new move, so
			// chained moves flow on. OnUpdate clears it next time (mbMoveLinearArrived).
			mbMoveLinearArrived = true;
		}
	}
	/////////////
	//Update speed
	else
	{
		cVector3f vDir = vDelta / fDist;

		if(fDist < mfMoveLinearSlowdownDist)
		{
			mfMoveLinearSpeed = (fDist / mfMoveLinearSlowdownDist) * mfMoveLinearMaxSpeed;
		}
		else
		{
			mfMoveLinearSpeed += mfMoveLinearAcc * afTimeStep;
			if(mfMoveLinearSpeed > mfMoveLinearMaxSpeed) mfMoveLinearSpeed = mfMoveLinearMaxSpeed;
		}

		vMoveVel = vDir * mfMoveLinearSpeed;
	}

	//////////////////////////
	//Check collision, if force == 0 skip!
	if(mbMoveCheckCollision)
		CheckMoveCollision(vMoveVel, mfMoveLinearSpeed, afTimeStep);

	//////////////////////////
	//Update body position
	if(vMoveVel != 0)
	{
		pBody->StaticLinearMove(vMoveVel);
	}
}

//-----------------------------------------------------------------------

void iLuxProp::UpdateAngularMoving(float afTimeStep)
{
	if(mbMovingAngular==false) return;

	iPhysicsBody *pBody = GetMainBody();
	cVector3f vMoveVel =0;
	
	//Not used! Old stuff. The angles returned can be quite different at times when no rotaiton is needed (0,0,0) (360,0,360)
	//cVector3f vCurrentAngles =	cMath::MatrixToEulerAngles(pBody->GetLocalMatrix(), eEulerRotationOrder_XYZ);
	//cVector3f vWantedAngles =	cMath::MatrixToEulerAngles(m_mtxMoveAngularGoal, eEulerRotationOrder_XYZ);
	//cVector3f vDelta = cMath::Vector3AngleDistanceRad(vCurrentAngles, vWantedAngles);
	//Log("B---------------\n");
	//Log("Angles %s -> %s\n", cMath::Vector3ToDeg(vCurrentAngles).ToString().c_str(), cMath::Vector3ToDeg(vWantedAngles).ToString().c_str());
	
	/////////////////////////////////
	// Move without goal
	if(mbMoveAngularNoGoal)
	{
		float fAcc = mfMoveAngularMaxSpeed < mfMoveAngularSpeed ? -mfMoveAngularAcc : mfMoveAngularAcc;

		mfMoveAngularSpeed += fAcc * afTimeStep;
		if( (fAcc < 0 && mfMoveAngularSpeed < mfMoveAngularMaxSpeed) ||
			(fAcc > 0 && mfMoveAngularSpeed > mfMoveAngularMaxSpeed) )
		{
			mfMoveAngularSpeed = mfMoveAngularMaxSpeed;
			if(mfMoveAngularSpeed == 0)
			{
				mbMovingAngular = false;
			}
		}

		vMoveVel = mvMoveAngularNoGoalDir * mfMoveAngularSpeed;
	}
	/////////////////////////////////
	// Move with goal
	else
	{
		cVector3f vDelta = cMath::MatrixEulerAngleDistance(pBody->GetLocalMatrix(), m_mtxMoveAngularGoal);

		float fDist = vDelta.Length();
		
		/////////////
		//Check if almost at goal
		if(fDist <= mfMoveAngularSpeed*afTimeStep*1.05f || fDist < 0.01)
		{
			mfMoveAngularSpeed =0;
			vMoveVel = vDelta / afTimeStep;
			mbMovingAngular = false;
			mbMoveAngularCallbackReady = true;
		}
		/////////////
		//Update speed
		else
		{
			cVector3f vDir = vDelta / fDist;

			if(fDist < mfMoveAngularSlowdownDist)
			{
				mfMoveAngularSpeed = (fDist / mfMoveAngularSlowdownDist) * mfMoveAngularMaxSpeed;
			}
			else
			{
				mfMoveAngularSpeed += mfMoveAngularAcc * afTimeStep;
				if(mfMoveAngularSpeed > mfMoveAngularMaxSpeed) mfMoveAngularSpeed = mfMoveAngularMaxSpeed;
			}

			vMoveVel = vDir * mfMoveAngularSpeed;
		}
	}

	//Log("Move speed: %s\n", vMoveVel.ToString().c_str());

	/////////////////////////////////
	// Rotate the body
	pBody->StaticAngularMove(vMoveVel);

	/////////////
	//Update position too.
	if(mbMoveAngularUseOffset)
	{
		cMatrixf mtxNewBody = cMath::MatrixMul(cMath::MatrixRotate(vMoveVel*afTimeStep,eEulerRotationOrder_XYZ), pBody->GetLocalMatrix().GetRotation());
		mtxNewBody.SetTranslation(pBody->GetLocalMatrix().GetTranslation());
		cVector3f vOffset = cMath::MatrixMul(mtxNewBody, mvMoveAngularLocalOffset);

		cVector3f vDiff = mvMoveAngularWorldOffset - vOffset;
		pBody->StaticLinearMove(vDiff / afTimeStep );
    }
}


//-----------------------------------------------------------------------

void iLuxProp::CheckMoveCollision(cVector3f& avMoveVel, float &afSpeed, float afTimeStep)
{
	if(avMoveVel==0) return;

	iPhysicsWorld *pPhysicsWorld = mpMap->GetPhysicsWorld();
	iPhysicsBody *pBody = GetMainBody();

	//Get matrix after movement
	cMatrixf mtxNew = pBody->GetLocalMatrix();
	cVector3f vAdd = avMoveVel*afTimeStep;
	mtxNew.SetTranslation(mtxNew.GetTranslation() + vAdd);

	//Log("Checking collision!\n");

	//Check collision and get push back
	cVector3f vPushVec(0);
	pPhysicsWorld->CheckShapeWorldCollision(&vPushVec,pBody->GetShape(),mtxNew, NULL, true, false);
	if(vPushVec == 0) return;
	
	//See how much of the velocity that needs to be "removed".
	float fAddLengthSqr  = vAdd.SqrLength();
	float fVelAmount = 1.0f - cMath::Vector3Dot(vPushVec, vAdd*-1.0f)/fAddLengthSqr;
	//fVelAmount -= 0.001f;
	if(fVelAmount < 0) fVelAmount =0;
	
	//Update speed and velocity
	afSpeed = afSpeed * fVelAmount;
	avMoveVel =  avMoveVel * fVelAmount;	
}

//-----------------------------------------------------------------------

void iLuxProp::UpdateCheckIfOutsidePlayer(float afTimeStep)
{
	if(mbCheckOutsidePlayer==false) return;

	///////////////////////
	// Set up variables
    bool bNotColliding = true;
	iPhysicsWorld *pPhysicsWorld = mpWorld->GetPhysicsWorld();

	cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
	iPhysicsBody *pPlayerBody = pPlayer->GetCharacterBody()->GetCurrentBody();

	cCollideData collideData;
	collideData.SetMaxSize(1);
	
	///////////////////////
	// Iterate bodies
	for(size_t i=0; i<mvBodies.size(); ++i)
	{
		iPhysicsBody *pBody = mvBodies[i];
		
		//Check this body is disabled.
		if(pBody->GetCollideCharacter()==true || mvDefaultBodySettings[i].mbCollideCharacter==false)
		{
			continue;
		}

        // Check shape collision
        cVector3f vPush(0);
		bool bCollide = pPhysicsWorld->CheckShapeCollision(	pBody->GetShape(),pBody->GetLocalMatrix(),
															pPlayerBody->GetShape(), pPlayerBody->GetLocalMatrix(),
															collideData,1,false);
		if(bCollide)
		{
			bNotColliding = false;

			/////////////////////////////////////////
			//Add a small impulse away from the player
			//  and be sure to make sure the speed in that dir is not too much!
			cVector3f vDir = pBody->GetLocalPosition() - pPlayerBody->GetLocalPosition();
			vDir.y *=0.1f; //Do not have much in the ydir!
			vDir.Normalize();
			
			cVector3f vVel = pBody->GetLinearVelocity();
			cVector3f vRelVel =  vDir * cMath::Vector3Dot(vVel, vDir);
			if(vRelVel.Length() < 0.5f)
			{
				pBody->AddImpulse(vDir *0.5f);
			}
		}
		else
		{
			pBody->SetCollideCharacter(true);
		}
	}

	///////////////////////
	// See if all bodies are outside of player
	if(bNotColliding)
	{
		mbCheckOutsidePlayer = false;
	}
}

//-----------------------------------------------------------------------

cVector3f iLuxProp::GetWorldCenterPos()
{
	cVector3f vCenterPos = 0;
	if(mvBodies.empty()==false)
	{
		iPhysicsBody *pBody = mpMainBody ? mpMainBody : mvBodies[0];
		vCenterPos = pBody->GetWorldPosition();
	}
	else
	{
		vCenterPos = mpMeshEntity->GetBoundingVolume()->GetWorldCenter();
	}
	return vCenterPos;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SAVE DATA STUFF
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

kBeginSerializeBase(cLuxPropConnectedProp)
kSerializeVar(msName, eSerializeType_String)
kEndSerialize()


//-----------------------------------------------------------------------

kBeginSerializeVirtual(iLuxProp_SaveData, iLuxEntity_SaveData)

kSerializeVar(msFileName, eSerializeType_String)
kSerializeVar(m_mtxOnLoadTransform, eSerializeType_Matrixf)
kSerializeVar(mvOnLoadScale, eSerializeType_Vector3f)

kSerializeVar(mfHealth, eSerializeType_Float32)

kSerializeVar(mbCheckOutsidePlayer, eSerializeType_Bool)

kSerializeVar(mbEffectsActive, eSerializeType_Bool)
kSerializeVar(mfEffectsAlpha, eSerializeType_Float32)
kSerializeVar(mEffectBaseColor, eSerializeType_Color)
kSerializeVar(mbEffectColorTintsIllum, eSerializeType_Bool)
kSerializeVar(mbEffectBrightnessSeparate, eSerializeType_Bool)

kSerializeVar(mbStaticPhysics, eSerializeType_Bool)

kSerializeVar(mbMoving, eSerializeType_Bool)

kSerializeVar(mbMovingLinear, eSerializeType_Bool)
kSerializeVar(mfMoveLinearMaxSpeed, eSerializeType_Float32)
kSerializeVar(mfMoveLinearAcc, eSerializeType_Float32)
kSerializeVar(mfMoveLinearSpeed, eSerializeType_Float32)
kSerializeVar(mfMoveLinearSlowdownDist, eSerializeType_Float32)
kSerializeVar(mvMoveLinearGoal, eSerializeType_Vector3f)

kSerializeVar(mbMovingAngular, eSerializeType_Bool)
kSerializeVar(mfMoveAngularMaxSpeed, eSerializeType_Float32)
kSerializeVar(mfMoveAngularAcc, eSerializeType_Float32)
kSerializeVar(mfMoveAngularSpeed, eSerializeType_Float32)
kSerializeVar(mfMoveAngularSlowdownDist, eSerializeType_Float32)
kSerializeVar(m_mtxMoveAngularGoal, eSerializeType_Matrixf)
kSerializeVar(mbMoveAngularUseOffset, eSerializeType_Bool)
kSerializeVar(mvMoveAngularWorldOffset, eSerializeType_Vector3f)
kSerializeVar(mvMoveAngularLocalOffset, eSerializeType_Vector3f)

kSerializeVar(mbMoveAngularNoGoal, eSerializeType_Bool)
kSerializeVar(mvMoveAngularNoGoalDir, eSerializeType_Vector3f)

kSerializeVar(mlCurrentNonLoopAnimIndex, eSerializeType_Int32)
kSerializeVar(msAnimCallback, eSerializeType_String)

kSerializeClassContainer(mvAttachedProps, cLuxProp_AttachedProp, eSerializeType_Class)

kSerializeClassContainer(mvConnectedProps, cLuxPropConnectedProp, eSerializeType_Class)

kSerializeVar(mMeshEntity, eSerializeType_Class)
kSerializeClassContainer(mvBodies, cEngineBody_SaveData, eSerializeType_Class)
kSerializeClassContainer(mvJoints, cEngineJoint_SaveData, eSerializeType_Class)
kSerializeClassContainer(mvPS, cEnginePS_SaveData, eSerializeType_Class)
kSerializeClassContainer(mvBeams, cEngineBeam_SaveData, eSerializeType_Class)
kSerializeClassContainer(mvLights, cEngineLight_SaveData, eSerializeType_Class)
kSerializeClassContainer(mvSounds, cEngineSound_SaveData, eSerializeType_Class)
kSerializeClassContainer(mvBillboards, cEngineBillboard_SaveData, eSerializeType_Class)

kSerializeClassContainer(mvInteractConnections, iLuxInteractConnection_SaveData, eSerializeType_ClassPointer)

kEndSerialize()

//-----------------------------------------------------------------------

iLuxProp_SaveData::~iLuxProp_SaveData()
{
	for(size_t i=0; i<mvInteractConnections.size(); ++i)
	{
		iLuxInteractConnection_SaveData *pSaveConn = mvInteractConnections[i];
		hplDelete(pSaveConn);
	}
}

//-----------------------------------------------------------------------

cEnginePS_SaveData* iLuxProp_SaveData::GetParticleSystem(cParticleSystem* apPS)
{
	if(apPS==NULL) return NULL;

	for(size_t i=0; i<mvPS.size();++i)
		if(mvPS[i].msName == apPS->GetName()) return &mvPS[i];

	return NULL;
}
cEngineSound_SaveData* iLuxProp_SaveData::GetSoundEntity(cSoundEntity* apSound)
{
	for(size_t i=0; i<mvSounds.size();++i)
		if(mvSounds[i].msName == apSound->GetName()) return &mvSounds[i];

	return NULL;
}
cEngineJoint_SaveData* iLuxProp_SaveData::GetJoint(iPhysicsJoint* apJoint)
{
	for(size_t i=0; i<mvJoints.size();++i)
		if(mvJoints[i].msName == apJoint->GetName()) return &mvJoints[i];

	return NULL;
}

//-----------------------------------------------------------------------

iLuxEntity* iLuxProp_SaveData::CreateEntity(cLuxMap *apMap)
{
	cWorld *pWorld = apMap->GetWorld();
	apMap->ResetLatestEntity();
	pWorld->CreateEntity(msName,m_mtxOnLoadTransform, msFileName, mlID, true, mvOnLoadScale);

	return apMap->GetLatestEntity();
}

//-----------------------------------------------------------------------

void iLuxProp::SaveToSaveData(iLuxEntity_SaveData* apSaveData)
{
	///////////////////////
	// Init
	super_class::SaveToSaveData(apSaveData);
	iLuxProp_SaveData *pData = static_cast<iLuxProp_SaveData*>(apSaveData);

    cWorld *pWorld = mpWorld;
	iPhysicsWorld *pPhysicsWorld = pWorld->GetPhysicsWorld();

	///////////////////////
	//Properties
	kCopyToVar(pData, msFileName);
	kCopyToVar(pData, m_mtxOnLoadTransform);
	kCopyToVar(pData, mvOnLoadScale);

	kCopyToVar(pData, mfHealth);

	kCopyToVar(pData, mbCheckOutsidePlayer);

	kCopyToVar(pData, mbEffectsActive);
	kCopyToVar(pData, mfEffectsAlpha);
	kCopyToVar(pData, mEffectBaseColor);
	kCopyToVar(pData, mbEffectColorTintsIllum);
	pData->mbEffectBrightnessSeparate = true;

	kCopyToVar(pData, mbStaticPhysics);

	kCopyToVar(pData, mbMoving);

	kCopyToVar(pData, mbMovingLinear);
	kCopyToVar(pData, mfMoveLinearMaxSpeed);
	kCopyToVar(pData, mfMoveLinearAcc);
	kCopyToVar(pData, mfMoveLinearSpeed);
	kCopyToVar(pData, mfMoveLinearSlowdownDist);
	kCopyToVar(pData, mvMoveLinearGoal);

	kCopyToVar(pData, mbMovingAngular);
	kCopyToVar(pData, mfMoveAngularMaxSpeed);
	kCopyToVar(pData, mfMoveAngularAcc);
	kCopyToVar(pData, mfMoveAngularSpeed);
	kCopyToVar(pData, mfMoveAngularSlowdownDist);
	kCopyToVar(pData, m_mtxMoveAngularGoal);
	
	kCopyToVar(pData, mbMoveAngularNoGoal);
	kCopyToVar(pData, mvMoveAngularNoGoalDir);

	kCopyToVar(pData, mbMoveAngularUseOffset);
	kCopyToVar(pData, mvMoveAngularWorldOffset);
	kCopyToVar(pData, mvMoveAngularLocalOffset);

	kCopyToVar(pData, mlCurrentNonLoopAnimIndex);
	kCopyToVar(pData, msAnimCallback);

	///////////////////////
	//Attached props
    tLuxProp_AttachedPropListIt attachIt = mlstAttachedProps.begin();
	for(; attachIt != mlstAttachedProps.end(); ++attachIt)
	{
		cLuxProp_AttachedProp attachProp = *(*attachIt);
		attachProp.mpProp = NULL;
        pData->mvAttachedProps.push_back(attachProp);
	}

	///////////////////////
	//Connection
	pData->mvConnectedProps.resize(mvConnectedProps.size());
	for(size_t i=0; i<mvConnectedProps.size(); ++i)
		pData->mvConnectedProps[i].msName = mvConnectedProps[i];

	///////////////////////
	//Mesh Entity
	if(mpMeshEntity)
		pData->mMeshEntity.FromMeshEntity(mpMeshEntity);

	///////////////////////
	//Bodies
	pData->mvBodies.resize(mvBodies.size());
	for(size_t i=0; i<mvBodies.size(); ++i)
	{
		pData->mvBodies[i].FromBody(mvBodies[i]);
	}

	///////////////////////
	//Joints
	pData->mvJoints.resize(mvJoints.size());
	for(size_t i=0; i<mvJoints.size(); ++i)
	{
		pData->mvJoints[i].FromJoint(mvJoints[i], pPhysicsWorld);
	}

	///////////////////////
	//Particle Systems
	pData->mvPS.resize(mvParticleSystems.size());
	for(size_t i=0; i<mvParticleSystems.size(); ++i)
	{
		if(pWorld->ParticleSystemExists(mvParticleSystems[i])==false)
		{
			mvParticleSystems[i] = NULL;
			HPL_Warning("Game", false, "particle system %d in %s does not exist anymore!",i,GetName().c_str());
		}

		pData->mvPS[i].FromPS(mvParticleSystems[i]);
	}
	
	///////////////////////
	//Lights
	pData->mvLights.resize(mvLights.size());
	for(size_t i=0; i<mvLights.size(); ++i)
	{
		pData->mvLights[i].FromLight(mvLights[i]);
	}
	
	///////////////////////
	//Sounds
	pData->mvSounds.resize(mvSoundEntities.size());
	for(size_t i=0; i<mvSoundEntities.size(); ++i)
	{
		pData->mvSounds[i].FromSound(mvSoundEntities[i]);
	}

	///////////////////////
	//Billboards
	pData->mvBillboards.resize(mvBillboards.size());
	for(size_t i=0; i<mvBillboards.size(); ++i)
	{
		pData->mvBillboards[i].FromBillboard(mvBillboards[i]);
	}

	///////////////////////
	//Interact connections
	for(size_t i=0; i<mvInteractConnections.size(); ++i)
	{
		iLuxInteractConnection *pConn = mvInteractConnections[i];

        iLuxInteractConnection_SaveData *pSaveConn = pConn->CreateSaveData();
		pSaveConn->FromConnection(pConn);
		pData->mvInteractConnections.push_back(pSaveConn);
	}
}

//-----------------------------------------------------------------------

void iLuxProp::LoadFromSaveData(iLuxEntity_SaveData* apSaveData)
{
	///////////////////////
	// Init
	super_class::LoadFromSaveData(apSaveData);
	iLuxProp_SaveData *pData = static_cast<iLuxProp_SaveData*>(apSaveData);

	cWorld *pWorld = mpWorld;
	iPhysicsWorld *pPhysicsWorld = pWorld->GetPhysicsWorld();

	///////////////////////
	//Properties
	kCopyFromVar(pData, m_mtxOnLoadTransform);
	kCopyFromVar(pData, mvOnLoadScale);
	
	kCopyFromVar(pData, mfHealth);

	kCopyFromVar(pData, mbCheckOutsidePlayer);

	SetEffectsActive(pData->mbEffectsActive, false);
	kCopyFromVar(pData, mfEffectsAlpha); 
	mfEffectBaseColorFadeTime = 0;
	kCopyFromVar(pData, mEffectBaseColor);
	kCopyFromVar(pData, mbEffectColorTintsIllum);
	if(pData->mbEffectBrightnessSeparate==false && mbEffectColorTintsIllum==false)
		mEffectBaseColor = ScaleRgb(mEffectBaseColor, 1.0f / mfEffectBrightnessMul);
	ApplyEffectBaseColor();

	SetStaticPhysics(pData->mbStaticPhysics);

	kCopyFromVar(pData, mbMoving);
	kCopyFromVar(pData, mbMovingLinear);
	kCopyFromVar(pData, mfMoveLinearMaxSpeed);
	kCopyFromVar(pData, mfMoveLinearAcc);
	kCopyFromVar(pData, mfMoveLinearSpeed);
	kCopyFromVar(pData, mfMoveLinearSlowdownDist);
	kCopyFromVar(pData, mvMoveLinearGoal);

	kCopyFromVar(pData, mbMovingAngular);
	kCopyFromVar(pData, mfMoveAngularMaxSpeed);
	kCopyFromVar(pData, mfMoveAngularAcc);
	kCopyFromVar(pData, mfMoveAngularSpeed);
	kCopyFromVar(pData, mfMoveAngularSlowdownDist);
	kCopyFromVar(pData, m_mtxMoveAngularGoal);
	
	kCopyFromVar(pData, mbMoveAngularNoGoal);
	kCopyFromVar(pData, mvMoveAngularNoGoalDir);
	
	kCopyFromVar(pData, mbMoveAngularUseOffset);
	kCopyFromVar(pData, mvMoveAngularWorldOffset);
	kCopyFromVar(pData, mvMoveAngularLocalOffset);

	kCopyFromVar(pData, mlCurrentNonLoopAnimIndex);
	kCopyFromVar(pData, msAnimCallback);

	
	///////////////////////
	//Connections
	mvConnectedProps.resize(pData->mvConnectedProps.size());
	for(size_t i=0; i<mvConnectedProps.size(); ++i)
		mvConnectedProps[i] = pData->mvConnectedProps[i].msName;

	///////////////////////
	//Mesh Entity
	if(mpMeshEntity)
		pData->mMeshEntity.ToMeshEntity(mpMeshEntity);

	///////////////////////
	//Bodies
	for(size_t i=0; i<mvBodies.size() && i<pData->mvBodies.size(); ++i)
	{
		pData->mvBodies[i].ToBody(mvBodies[i]);
	}

	///////////////////////
	//Joints
	// Entity updates can add joints that are absent from older saves. Keep
	// those joints at their authored defaults and ignore surplus saved joints.
	// Preserve index matching: broken joints are saved without a name.
	for(size_t i=0; i<mvJoints.size() && i<pData->mvJoints.size(); ++i)
	{
		if(pData->mvJoints[i].mbBroken)
		{
			pPhysicsWorld->DestroyJoint(mvJoints[i]);
			mvJoints[i] = NULL;
		}
		else
		{
			pData->mvJoints[i].ToJoint(mvJoints[i]);
		}
	}

	///////////////////////
	//Lights
	for(size_t i=0; i<mvLights.size(); ++i)
	{
		cEngineLight_SaveData *pSaveLight = FindSavedChildLight(pData->mvLights, mvLights[i], i);
		if(pSaveLight) pSaveLight->ToLight(mvLights[i]);
	}
	
	///////////////////////
	//Particle Systems
	int lCount=0;
	for(std::vector<cParticleSystem*>::iterator it = mvParticleSystems.begin(); it != mvParticleSystems.end();)
	{
		cParticleSystem *pPS = *it;

		cEnginePS_SaveData *pSavePS = pData->GetParticleSystem(pPS);
		if(pSavePS)
		{
			pSavePS->ToPS(pPS);
			++it;
		}
		else
		{
			//check if a null was previously saved
			if(pData->mvPS.size() == mvParticleSystems.size() && pData->mvPS[lCount].msType == "")
			{
				++it;
			}
			//a particle system has been removed.
			else
			{
				pWorld->DestroyParticleSystem(pPS);
				it = mvParticleSystems.erase(it);
			}
		}

		++lCount;
	}

	///////////////////////
	//Sounds
	for(std::vector<cSoundEntity*>::iterator it = mvSoundEntities.begin(); it != mvSoundEntities.end(); )
	{
		cSoundEntity *pSound = *it;
		cEngineSound_SaveData *pSaveSound = pData->GetSoundEntity(pSound);
		if(pSaveSound)
		{
			pSaveSound->ToSound(pSound);
			++it;
		}
		else
		{
			pWorld->DestroySoundEntity(pSound);
			it = mvSoundEntities.erase(it);
		}
	}

	///////////////////////
	//Billboards
	for(size_t i=0; i<mvBillboards.size(); ++i)
	{
		if(i < pData->mvBillboards.size()) pData->mvBillboards[i].ToBillboard(mvBillboards[i]);
	}
}

//-----------------------------------------------------------------------

void iLuxProp::TransferTo(iLuxProp *apTo, const cMatrixf &a_mtxOldToNew)
{
	std::unique_ptr<iLuxEntity_SaveData> pSaveData(CreateSaveData());
	iLuxProp_SaveData *pData = static_cast<iLuxProp_SaveData*>(pSaveData.get());
	SaveToSaveData(pData);

	// The id, the callbacks and the connections are those of the new map.
	apTo->iLuxEntity::SaveToSaveData(pData);
	pData->mbActive = IsActive();
	pData->mvConnectedProps.resize(apTo->mvConnectedProps.size());
	for(size_t i=0; i<apTo->mvConnectedProps.size(); ++i) pData->mvConnectedProps[i].msName = apTo->mvConnectedProps[i];

	pData->m_mtxOnLoadTransform = cMath::MatrixMul(a_mtxOldToNew, pData->m_mtxOnLoadTransform);
	pData->mvMoveLinearGoal = cMath::MatrixMul(a_mtxOldToNew, pData->mvMoveLinearGoal);
	pData->m_mtxMoveAngularGoal = cMath::MatrixMul(a_mtxOldToNew, pData->m_mtxMoveAngularGoal);
	pData->mvMoveAngularNoGoalDir = cMath::MatrixMul3x3(a_mtxOldToNew, pData->mvMoveAngularNoGoalDir);
	pData->mvMoveAngularWorldOffset = cMath::MatrixMul3x3(a_mtxOldToNew, pData->mvMoveAngularWorldOffset);
	if(mpMeshEntity && mpMeshEntity->GetParent() == NULL && mpMeshEntity->GetEntityParent() == NULL)
		pData->mMeshEntity.m_mtxTransform = cMath::MatrixMul(a_mtxOldToNew, pData->mMeshEntity.m_mtxTransform);
	for(size_t i=0; i<pData->mvBodies.size(); ++i)
	{
		cEngineBody_SaveData &body = pData->mvBodies[i];
		body.m_mtxTransform = cMath::MatrixMul(a_mtxOldToNew, body.m_mtxTransform);
		body.mvLinearVelocity = cMath::MatrixMul3x3(a_mtxOldToNew, body.mvLinearVelocity);
		body.mvAngularVelocity = cMath::MatrixMul3x3(a_mtxOldToNew, body.mvAngularVelocity);
	}

	apTo->LoadFromSaveData(pData);
}

//-----------------------------------------------------------------------

void iLuxProp::SetupSaveData(iLuxEntity_SaveData *apSaveData)
{
	super_class::SetupSaveData(apSaveData);
	iLuxProp_SaveData *pData = static_cast<iLuxProp_SaveData*>(apSaveData);

	///////////////////////
	//Attached props (want it in setup so it does not mess with set)
	for(cLuxProp_AttachedProp *pAttached : mlstAttachedProps) DestroyAttachedProp(pAttached);
	mlstAttachedProps.clear();
	for(size_t i=0; i<pData->mvAttachedProps.size(); ++i)
	{
		cLuxProp_AttachedProp &attachProp = pData->mvAttachedProps[i];

		AddAndAttachProp(attachProp.msName, attachProp.msFileName, attachProp.m_mtxOffset);
	}

	///////////////////////
	//Interact connections
	STLDeleteAll(mvInteractConnections);
	for(size_t i=0; i<pData->mvInteractConnections.size(); ++i)
	{
		iLuxInteractConnection_SaveData *pSaveConn = pData->mvInteractConnections[i];
		iLuxInteractConnection *pConn = pSaveConn->CreateConnection(mpMap);

		if(pConn) mvInteractConnections.push_back(pConn);
	}
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// MAP LIGHT CONNECTIONS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// LAMP LIGHT CONNECTION
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxLampLightConnection::cLuxLampLightConnection(iLight *apLight)
{
	mpLight = apLight;
}

cLuxLampLightConnection::~cLuxLampLightConnection()
{
	tLuxLampLightConnection_LampListIt it = mlstLamps.begin();
	for(; it != mlstLamps.end(); ++it)
	{
		cLuxLampLightConnection_Lamp *pLampConnection = *it;
		std::vector<cLuxLampLightConnection*> &vConnections = pLampConnection->mpProp->mvLightConnections;
		vConnections.erase(std::remove(vConnections.begin(), vConnections.end(), this), vConnections.end());
	}

	STLDeleteAll(mlstLamps);
}

//-----------------------------------------------------------------------

// Retail SOMA cLuxPropLightConnection::Update (0xa3fc70):
//   Add entries: colorSum += (useOnColor ? onColor * alpha : lamp light colour) * amount
//   Mul entries: mulSum += amount, litSum += amount * alpha
//   final = default * (any Mul ? 1 - mulSum + litSum : 1) + colorSum
void cLuxLampLightConnection::Update(float afTimeStep)
{
	const cColor defaultColor = mpLight->GetDefaultDiffuseColor();
	cColor colorSum(0, 0);
	float fMulSum = 0;
	float fLitSum = 0;
	bool bHasMul = false;

	tLuxLampLightConnection_LampListIt it = mlstLamps.begin();
	for(; it != mlstLamps.end(); ++it)
	{
		cLuxLampLightConnection_Lamp *pLampConnection = *it;
		iLuxProp *pLamp = pLampConnection->mpProp;
		const float fAlpha = pLamp->GetEffectsAlpha();

		if(pLampConnection->mType == eLuxLampLightConnectionType_Mul)
		{
			fMulSum += pLampConnection->mfAmount;
			fLitSum += pLampConnection->mfAmount * fAlpha;
			bHasMul = true;
			continue;
		}

		if(pLamp->mvLights.empty()) continue;

		cColor lightColor = pLamp->mvLights[0]->GetDiffuseColor();
		if(pLampConnection->mbUseLightOnColor && pLamp->mvEffectLightData.empty()==false)
		{
			// A lamp the map blacked out still drives its connected light with its
			// own colour (CommRoomLamp_1 in 01_03_upsilon_outside).
			const cLuxProp_LightData &lightData = pLamp->mvEffectLightData[0];
			const bool bMapBlack = pLamp->mbEffectColorTintsIllum==false && pLamp->IsEffectBaseColorBlack();
			lightColor = (bMapBlack ? lightData.mBaseOnColor : lightData.mOnColor) * fAlpha;
		}
		if(pLampConnection->mbUseLightSpec==false) lightColor.a = 0;

		colorSum = colorSum + lightColor * pLampConnection->mfAmount;
	}

	const float fDefaultMul = bHasMul ? 1.0f - fMulSum + fLitSum : 1.0f;
	mpLight->SetDiffuseColor(defaultColor * fDefaultMul + colorSum);
}

//-----------------------------------------------------------------------

void cLuxLampLightConnection::AddLamp(iLuxProp *apProp, float afAmount, bool abUseOnColor, bool abUseSpec,
									  eLuxLampLightConnectionType aType)
{
	// One entry per prop and type: setup runs again after a save load.
	cLuxLampLightConnection_Lamp *pLampConnection = NULL;
	for(cLuxLampLightConnection_Lamp *pEntry : mlstLamps)
		if(pEntry->mpProp == apProp && pEntry->mType == aType) pLampConnection = pEntry;

	if(pLampConnection == NULL)
	{
		pLampConnection = hplNew( cLuxLampLightConnection_Lamp, () );
		mlstLamps.push_back(pLampConnection);
	}
	pLampConnection->mpProp = apProp;
	pLampConnection->mfAmount = afAmount;
	pLampConnection->mbUseLightOnColor = abUseOnColor;
	pLampConnection->mbUseLightSpec = abUseSpec;
	pLampConnection->mType = aType;
}

//-----------------------------------------------------------------------

void cLuxLampLightConnection::RemoveLamp(iLuxProp *apLamp)
{
	tLuxLampLightConnection_LampListIt it = mlstLamps.begin();
	for(; it != mlstLamps.end(); )
	{
		cLuxLampLightConnection_Lamp *pLampConnection = *it;
		if(pLampConnection->mpProp == apLamp)
		{
			hplDelete(pLampConnection);
			it = mlstLamps.erase(it);
        }
		else
		{
			++it;
		}
	}
}

//-----------------------------------------------------------------------


// Retail cLuxProp::SetupLampLightConnection (0xa66690): connect every unparented
// map light whose name matches any entry of the list.
void iLuxProp::ConnectLights(const tString &asNames, float afAmount, bool abUseOnColor, bool abUseSpec,
							 eLuxLampLightConnectionType aType)
{
	if(asNames == "" || mpWorld == NULL || mpMap == NULL) return;

	tString sSeparators = " ,";
	tStringVec vPatterns;
	cString::GetStringVec(asNames, vPatterns, &sSeparators);

	bool bFound = false;
	for (iLight *pLight : mpWorld->GetLights())
	{
		if(pLight->GetEntityParent() != NULL) continue; // a light of some entity

		for(const tString &sPattern : vPatterns)
		{
			if(cString::MatchWildcard(pLight->GetName().c_str(), sPattern.c_str()) == false) continue;

			cLuxLampLightConnection *pConnection =
				mpMap->AddLampLightConnection(this, pLight, afAmount, abUseOnColor, abUseSpec, (int)aType);
			if(std::find(mvLightConnections.begin(), mvLightConnections.end(), pConnection) == mvLightConnections.end())
				mvLightConnections.push_back(pConnection);
			bFound = true;
			break;
		}
	}

	if(bFound == false)
		HPL_Error("Game", false, "Light '%s' that is connected to prop '%s' does not exist!", asNames.c_str(), msName.c_str());
}

//-----------------------------------------------------------------------

void iLuxProp::SetupLightConnections()
{
	ConnectLights(msConnectionLight, mfConnectionLightAmount, mbConnectionLightUseOnColor,
				  mbConnectionLightUseSpec, mConnectionLightType);
	ConnectLights(msExtraConnectionLight, mfExtraConnectionLightAmount, mbExtraConnectionLightUseOnColor,
				  mbExtraConnectionLightUseSpec, mExtraConnectionLightType);
	mbLightConnectionSetup = true;
}

//-----------------------------------------------------------------------
