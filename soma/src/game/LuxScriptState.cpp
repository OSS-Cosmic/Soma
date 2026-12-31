#include "LuxScriptState.h"

#include <angelscript.h>
#include <algorithm>
#include <cstring>

#include "Hpl3ScriptHelpers.h"
#include "LuxAIComponents.h"
#include "LuxArea.h"
#include "LuxArea_Liquid.h"
#include "LuxCritter.h"
#include "LuxDialogHandler.h"
#include "LuxEntityScript.h"
#include "LuxGuiHandler.h"
#include "LuxGuiScreen.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxPathfinder.h"
#include "LuxPlayer.h"
#include "LuxProp_Script.h"
#include "LuxScriptEffect.h"
#include "LuxScriptPlayerState.h"
#include "LuxScriptSerializer.h"
#include "LuxStateArchive.h"
#include "LuxStateMachine.h"
#include "LuxUserModule.h"
#include "LuxVoiceHandler.h"
#include "gui/ImGui.h"
#include "impl/SqScript.h"
#include "physics/CharacterBody.h"
#include "scene/EnvironmentParticles.h"
#include "scene/LensFlare.h"
#include "graphics/PostEffect_ToneMap.h"
#include "scene/LightDirectional.h"
#include "scene/BillBoard.h"
#include "scene/FogArea.h"
#include "scene/Light.h"
#include "scene/ParticleSystem.h"
#include "scene/SoundEntity.h"
#include "scene/World.h"
#include "system/Trace.h"

using hpl::script::tID;

// A FadeTo that was running. Flicker runs its own fades and starts over.
static void SerializeLightFade(cLuxStateArchive &ar, iLight *apLight)
{
	bool bFading = apLight->IsFading() && apLight->GetFlickerActive() == false;
	ar.Var("Fading", bFading);
	if(ar.Get("Fading") == NULL && ar.IsLoading()) return; // older save
	if(bFading == false) return;
	iLight::cFadeState fade = apLight->GetFadeState();
	ar.Var("Fade", fade);
	if(ar.IsLoading()) apLight->SetFadeState(fade);
}

//////////////////////////////////////////////////////////////////////////
// SAVED BLOCK
//////////////////////////////////////////////////////////////////////////

kBeginSerializeBase(cLuxSavedState)
kSerializeVar(msName, eSerializeType_String)
kSerializeVar(msData, eSerializeType_String)
kEndSerialize()

//////////////////////////////////////////////////////////////////////////
// LINKS
//////////////////////////////////////////////////////////////////////////

// Entity ids are the same in every load of a map. Bodies, joints, lights, billboards
// and sounds are identified by their address, so those are saved as the place they
// have in their entity, or by name for the ones that belong to the map.
class cLuxScriptState::cLinks : public iLuxScriptLinks
{
public:
	/** apState is the save being loaded, NULL when saving. */
	cLinks(cLuxMap *apMap, const cLuxScriptState *apState) : mpMap(apMap), mpState(apState)
	{
		for(iLuxEntity *pEntity : apMap->GetEntities())
		{
			const tString sOwner = "e" + cString::ToString(pEntity->GetID());
			for(int i=0; i<pEntity->GetBodyNum(); ++i) Add(sOwner, "body", i, pEntity->GetBody(i));
			if(pEntity->GetEntityType() != eLuxEntityType_Prop) continue;

			iLuxProp *pProp = static_cast<iLuxProp*>(pEntity);
			for(int i=0; i<pProp->GetJointNum(); ++i) Add(sOwner, "joint", i, pProp->GetJointAt(i));
			AddAll(sOwner, "light", pProp->GetLights());
			AddAll(sOwner, "billboard", pProp->GetBillboards());
		}
		// Ids of things that belong to an entity are known by now and stay as they are.
		AddByName("light", apMap->GetWorld()->GetLights());
		AddByName("billboard", apMap->GetWorld()->GetBillboards());
		AddByName("sound", apMap->GetWorld()->GetSoundEntities());
	}

	std::string DescribeID(tID aID) override
	{
		if(aID.IsValid() == false) return "";
		if(aID.mlValue <= 0xFFFFFFFFull) return "n" + std::to_string(aID.mlValue);
		auto it = m_mapNames.find(aID.mlValue);
		return it != m_mapNames.end() ? it->second : "";
	}

	tID ResolveID(const std::string &asText) override
	{
		if(asText.empty()) return tID();
		if(asText[0] == 'n')
		{
			const unsigned long long lId = std::strtoull(asText.c_str()+1, NULL, 10);
			iLuxEntity *pEntity = mpState ? mpState->FindEntity(mpMap, (int)lId) : NULL;
			return tID(pEntity ? pEntity->GetID() : lId);
		}
		auto it = m_mapIds.find(asText);
		return it != m_mapIds.end() ? tID(it->second) : tID();
	}

	bool IsEntityType(const char *asType) override
	{
		for(const char *s : {"iLuxEntity", "cLuxProp", "cLuxArea", "cLuxLiquidArea", "cLuxCritter", "cLuxAgent"})
			if(std::strcmp(s, asType) == 0) return true;
		return false;
	}

	std::string DescribeEntity(void *apEntity) override
	{
		if(apEntity == static_cast<iLuxEntity*>(Interface<cLuxBase>::Get()->mpPlayer->GetEntityProxy())) return "player";
		for(iLuxEntity *pEntity : mpMap->GetEntities())
			if(pEntity == apEntity) return cString::ToString(pEntity->GetID());
		return ""; // destroyed since the script stored it
	}

	void *ResolveEntity(const std::string &asText, const char *asType) override
	{
		iLuxEntity *pEntity = asText == "player" ? Interface<cLuxBase>::Get()->mpPlayer->GetEntityProxy() :
							  mpState->FindEntity(mpMap, cString::ToInt(asText.c_str(), -1));
		if(pEntity == NULL) return NULL;
		const eLuxEntityType type = pEntity->GetEntityType();
		if(std::strcmp(asType, "iLuxEntity") == 0) return pEntity;
		if(std::strcmp(asType, "cLuxArea") == 0 || std::strcmp(asType, "cLuxLiquidArea") == 0)
			return type == eLuxEntityType_Area ? pEntity : NULL;
		return type == eLuxEntityType_Prop ? pEntity : NULL;
	}

private:
	void Add(const tString &asOwner, const char *asKind, size_t alIdx, const void *apObject)
	{
		if(apObject == NULL) return;
		const tString sName = tString(asKind) + ":" + asOwner + ":" + std::to_string(alIdx);
		const uint64_t lId = tID::FromAddress(apObject).mlValue;
		if(m_mapNames.emplace(lId, sName).second) m_mapIds[sName] = lId;
	}
	template <class T> void AddAll(const tString &asOwner, const char *asKind, const std::vector<T*> &avObjects)
	{
		for(size_t i=0; i<avObjects.size(); ++i) Add(asOwner, asKind, i, avObjects[i]);
	}
	template <class C> void AddByName(const char *asKind, const C &avObjects)
	{
		std::map<tString, size_t> mapNum;
		for(auto *pObject : avObjects)
		{
			if(m_mapNames.count(tID::FromAddress(pObject).mlValue)) continue;
			const tString &sName = pObject->GetName();
			Add("w" + sName, asKind, mapNum[sName]++, pObject);
		}
	}

	cLuxMap *mpMap;
	const cLuxScriptState *mpState;
	std::map<uint64_t, tString> m_mapNames;
	std::map<tString, uint64_t> m_mapIds;
};

//////////////////////////////////////////////////////////////////////////
// SCRIPT VARIABLES
//////////////////////////////////////////////////////////////////////////

// Every slot is always there; only the ones that were set are worth the space.
static void SerializeValue(cLuxStateArchive &ar, hpl3script::ScriptValue &aX, iLuxScriptLinks &aLinks)
{
	static const hpl3script::ScriptValue kEmpty;
	const bool bLoad = ar.IsLoading();
	if(bLoad || aX.s != "") ar.Var("s", aX.s);
	if(bLoad || aX.f != 0) ar.Var("f", aX.f);
	if(bLoad || aX.i != 0) ar.Var("i", aX.i);
	if(bLoad || aX.b) ar.Var("b", aX.b);
	if(bLoad || !(aX.c == kEmpty.c)) ar.Var("c", aX.c);
	if(bLoad || !(aX.v2 == kEmpty.v2)) ar.Var("v2", aX.v2);
	if(bLoad || !(aX.v3 == kEmpty.v3)) ar.Var("v3", aX.v3);

	cMatrixf mtx = aX.m;
	if(bLoad || !(mtx == static_cast<cMatrixf>(kEmpty.m))) ar.Var("m", mtx);
	aX.m = hpl::script::ScriptMatrix(mtx);

	if(bLoad == false) { if(aX.id.IsValid()) ar.Set("id", aLinks.DescribeID(aX.id)); }
	else if(const std::string *p = ar.Get("id")) aX.id = aLinks.ResolveID(*p);
}

static void SerializeValues(cLuxStateArchive &ar, hpl3script::tScriptValueMap &aMap, iLuxScriptLinks &aLinks)
{
	std::vector<tString> vNames;
	for(auto &it : aMap) vNames.push_back(it.first);
	ar.Var("Names", vNames);
	if(ar.IsLoading()) aMap.clear();
	for(size_t i=0; i<vNames.size(); ++i)
	{
		cLuxStateArchive::cScope scope(ar, std::to_string(i));
		SerializeValue(ar, aMap[vNames[i]], aLinks);
	}
}

static void SerializeEntityVars(cLuxStateArchive &ar, iLuxScriptLinks &aLinks)
{
	auto &mapVars = hpl3script::AllEntityVars();
	std::vector<tString> vNames;
	for(auto &it : mapVars) vNames.push_back(it.first);
	ar.Var("Entities", vNames);

	// The UserVars the map was just loaded with (the variable named "").
	std::map<tString, hpl3script::ScriptValue> mapUserVars;
	if(ar.IsLoading())
	{
		for(auto &it : mapVars)
		{
			auto var = it.second.find("");
			if(var != it.second.end()) mapUserVars[it.first] = var->second;
		}
		mapVars.clear();
	}

	for(size_t i=0; i<vNames.size(); ++i)
	{
		cLuxStateArchive::cScope scope(ar, "e" + std::to_string(i));
		SerializeValues(ar, mapVars[vNames[i]], aLinks);
	}

	// Older saves have none, or an empty one left by a script reading it.
	for(auto &it : mapUserVars)
	{
		hpl3script::ScriptValue &var = mapVars[it.first][""];
		if(var.s == "" && var.i == 0 && var.f == 0 && var.b == false) var = it.second;
	}
}

//////////////////////////////////////////////////////////////////////////
// TIMERS OF ENTITIES AND MODULES
//////////////////////////////////////////////////////////////////////////

template <class T> static void SerializeTimer(cLuxStateArchive &ar, T &aTimer)
{
	ar.Var("Time", aTimer.mfTime);
	ar.Var("Length", aTimer.mfLength);
	ar.Var("Id", aTimer.msId);
	ar.Var("Func", aTimer.msFunc);
	ar.Var("Repeat", aTimer.mbRepeat);
	ar.Var("Paused", aTimer.mbPaused);
	ar.Var("Numeric", aTimer.mbNumeric);
	ar.Var("NumericId", aTimer.mlId);
}

void cLuxEntityScript::cTimer::SerializeState(cLuxStateArchive &ar) { SerializeTimer(ar, *this); }
void cLuxUserModule::cTimer::SerializeState(cLuxStateArchive &ar) { SerializeTimer(ar, *this); }

void cLuxUserModule::SerializeState(cLuxStateArchive &ar) { ar.Var("Timers", m_mapTimers); }

void cLuxEntityScript::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Timers", m_mapTimers);
	ar.Var("AutoSleep", mbAutoSleep);
	ar.Var("Sleeping", mbSleeping);
	ar.Var("UpdateRate", mfVariableUpdateRate);
	ar.Var("UpdateCount", mfVariableUpdateCount);
	ar.Var("CheckCollision", mbCheckCollision);
	ar.Var("CheckCenterInside", mbCheckCenterInside);
	ar.Var("CheckDynamic", mbCheckDynamic);
	ar.Var("CheckStatic", mbCheckStatic);
	ar.Var("CheckCharacters", mbCheckCharacters);
	ar.Var("InteractedWith", mbInteractedWith);
}

//////////////////////////////////////////////////////////////////////////
// CHARACTER BODIES
//////////////////////////////////////////////////////////////////////////

static void SerializeCharBody(cLuxStateArchive &ar, iCharacterBody *apBody)
{
	if(apBody == NULL) return;
	bool bActive = apBody->IsActive(), bCollideCharacter = apBody->GetCollideCharacter(), bTest = apBody->GetTestCollision();
	bool bGravity = apBody->GravityIsActive();
	cVector3f vPosition = apBody->GetPosition(), vVelocity = apBody->GetForceVelocity();
	float fYaw = apBody->GetYaw(), fPitch = apBody->GetPitch(), fRoll = apBody->GetRoll();
	float fForward = apBody->GetMoveSpeed(eCharDir_Forward), fRight = apBody->GetMoveSpeed(eCharDir_Right);
	int lSize = apBody->GetActiveSize(), lOnGround = apBody->GetOnGroundCount();
	ar.Var("Active", bActive);
	ar.Var("CollideCharacter", bCollideCharacter);
	ar.Var("TestCollision", bTest);
	ar.Var("Gravity", bGravity);
	ar.Var("Position", vPosition);
	ar.Var("Velocity", vVelocity);
	ar.Var("Yaw", fYaw);
	ar.Var("Pitch", fPitch);
	ar.Var("Roll", fRoll);
	ar.Var("SpeedForward", fForward);
	ar.Var("SpeedRight", fRight);
	ar.Var("Size", lSize);
	ar.Var("OnGround", lOnGround);
	if(ar.IsLoading() == false) return;

	apBody->SetActive(bActive);
	apBody->SetCollideCharacter(bCollideCharacter);
	apBody->SetTestCollision(bTest);
	apBody->SetGravityActive(bGravity);
	apBody->SetActiveSize(lSize);
	apBody->SetPosition(vPosition);
	apBody->SetForceVelocity(vVelocity);
	apBody->SetOnGroundCount(lOnGround);
	apBody->SetYaw(fYaw);
	apBody->SetPitch(fPitch);
	apBody->SetRoll(fRoll);
	apBody->SetMoveSpeed(eCharDir_Forward, fForward);
	apBody->SetMoveSpeed(eCharDir_Right, fRight);
}

//////////////////////////////////////////////////////////////////////////
// ENTITIES
//////////////////////////////////////////////////////////////////////////

void iLuxProp::SerializeState(cLuxStateArchive &ar)
{
	if(ar.IsLoading()) DetachFromParent();

	tString sParentBody = mpParentAttachBody ? mpParentAttachBody->GetName() : msParentAttachBody;
	ar.Var("ParentEntity", msParentAttachEntity);
	ar.Var("ParentBody", sParentBody);
	ar.Var("ParentIsPlayer", mbParentAttachToPlayer);
	ar.Var("ParentResolved", mbParentAttachResolved);
	ar.Var("ParentUseRotation", mbParentAttachUseRotation);
	ar.Var("ParentSnap", mbParentAttachSnap);
	ar.Var("ParentLocked", mbParentAttachLocked);
	ar.Var("ParentMeshOffset", m_mtxParentAttachMeshOffset);
	ar.Var("ParentOffsets", mvParentAttachOffsets);
	ar.Var("ParentPrevBodies", mvParentAttachPrevBodies);
	if(mbParentAttachResolved) ar.Var("ParentPrev", m_mtxParentAttachPrevParent); // not set before
	if(ar.IsLoading() && msParentAttachEntity != "")
	{
		msParentAttachBody = sParentBody;
		const bool bWrongBodies = mbParentAttachResolved && mvParentAttachOffsets.size() != mvBodies.size();
		if(mbParentAttachResolved && mbParentAttachToPlayer == false)
		{
			iLuxEntity *pParent = mpMap->GetEntityByName(msParentAttachEntity);
			mpParentAttachBody = FindParentAttachBody(pParent, sParentBody);
			mlParentAttachId = pParent ? pParent->GetID() : -1;
			for(iPhysicsBody *pBody : mvBodies)
				if(mpParentAttachBody && pBody != mpParentAttachBody) pBody->SetNoCollideBody(mpParentAttachBody);
		}
		cMatrixf mtxParent;
		if(bWrongBodies || (mbParentAttachResolved && GetParentAttachMatrix(mtxParent) == false))
		{
			HPL_Warning("Game", false, "Could not restore the attachment of '%s' to '%s'", msName.c_str(), msParentAttachEntity.c_str());
			DetachFromParent();
		}
	}

	// Matrix, velocity, mass and character collision are in iLuxProp_SaveData.
	for(size_t i=0; i<mvBodies.size(); ++i)
	{
		cLuxStateArchive::cScope scope(ar, "Body" + std::to_string(i));
		iPhysicsBody *pBody = mvBodies[i];
		bool bCollide = pBody->GetCollide(), bGravity = pBody->GetGravity(), bAutoDisable = pBody->GetAutoDisable();
		float fMaxLinear = pBody->GetMaxLinearSpeed(), fMaxAngular = pBody->GetMaxAngularSpeed();
		float fLinearDamping = pBody->GetLinearDamping(), fAngularDamping = pBody->GetAngularDamping();
		tFlag lCollideFlags = pBody->GetCollideFlags();
		ar.Var("Collide", bCollide);
		ar.Var("CollideFlags", lCollideFlags);
		ar.Var("Gravity", bGravity);
		ar.Var("AutoDisable", bAutoDisable);
		ar.Var("MaxLinearSpeed", fMaxLinear);
		ar.Var("MaxAngularSpeed", fMaxAngular);
		ar.Var("LinearDamping", fLinearDamping);
		ar.Var("AngularDamping", fAngularDamping);
		if(ar.IsLoading() == false) continue;
		pBody->SetCollide(bCollide);
		pBody->SetCollideFlags(lCollideFlags);
		pBody->SetGravity(bGravity);
		pBody->SetAutoDisable(bAutoDisable);
		pBody->SetMaxLinearSpeed(fMaxLinear);
		pBody->SetMaxAngularSpeed(fMaxAngular);
		pBody->SetLinearDamping(fLinearDamping);
		pBody->SetAngularDamping(fAngularDamping);
	}

	// cEngineLight_SaveData skips lights that belong to an entity.
	for(size_t i=0; i<mvLights.size(); ++i)
	{
		cLuxStateArchive::cScope scope(ar, "Light" + std::to_string(i));
		iLight *pLight = mvLights[i];
		bool bActive = pLight->IsActive(), bVisible = pLight->GetVisibleVar(), bFlicker = pLight->GetFlickerActive();
		const bool bFading = pLight->IsFading() && bFlicker == false;
		cColor color = bFlicker ? pLight->GetFlickerOnColor() : bFading ? pLight->GetDestColor() : pLight->GetDiffuseColor();
		float fValue = bFlicker ? pLight->GetFlickerOnValue() : bFading ? pLight->GetDestIntensity() : pLight->GetIntensity();
		float fBrightness = pLight->GetBrightness();
		ar.Var("Active", bActive);
		ar.Var("Visible", bVisible);
		ar.Var("Flicker", bFlicker);
		ar.Var("Color", color);
		ar.Var("Value", fValue);
		ar.Var("Brightness", fBrightness);
		if(ar.IsLoading() == false) continue;
		pLight->SetActive(bActive);
		pLight->SetVisible(bVisible);
		pLight->StopFading();
		pLight->SetDiffuseColor(color);
		pLight->SetIntensity(fValue);
		pLight->SetFlickerActive(bFlicker);
		pLight->SetBrightness(fBrightness);
		SerializeLightFade(ar, pLight);
	}

	ar.Var("MoveLinearCallback", msMoveLinearCallback);
	ar.Var("MoveLinearCallbackReady", mbMoveLinearCallbackReady);
	ar.Var("MoveAngularCallback", msMoveAngularCallback);
	ar.Var("MoveAngularCallbackReady", mbMoveAngularCallbackReady);
	ar.Var("IsDoor", mbIsDoor);
	ar.Var("IsClosedDoor", mbIsClosedDoor);
	ar.Var("InteractedWith", mbIsInteractedWith);

	ar.Var("ColorFadeStart", mEffectBaseColorFadeStart);
	ar.Var("ColorFadeGoal", mEffectBaseColorFadeGoal);
	ar.Var("ColorFadeTime", mfEffectBaseColorFadeTime);
	ar.Var("ColorFadeCount", mfEffectBaseColorFadeCount);

	ar.Var("ShowMesh", mbShowMesh);
	cVector3f vMeshScale = mvMeshScaleMul;
	ar.Var("MeshScale", vMeshScale);
	if(ar.IsLoading() && !(vMeshScale == mvMeshScaleMul)) SetMeshScaleMul(vMeshScale);

	ar.Var("LastAnim", mlLastAnimIndex);
	ar.Var("TransitionAnim", mlTransitionAnimIndex);
	ar.Var("TransitionTarget", mlTransitionTargetIndex);
	ar.Var("TransitionLoop", mbTransitionTargetLoop);
	ar.Var("TransitionCallback", msTransitionTargetCallback);
	bool bGlobalSpaceAnim = mbGlobalSpaceAnimation;
	ar.Var("GlobalSpaceAnim", bGlobalSpaceAnim);
	if(ar.IsLoading() && bGlobalSpaceAnim != mbGlobalSpaceAnimation)
	{
		mbGlobalSpaceAnimation = bGlobalSpaceAnim;
		if(bGlobalSpaceAnim && mpMeshEntity) mpMeshEntity->SetMatrix(cMath::MatrixScale(GetOnLoadScale() * GetMeshScaleMul()));
	}

	for(size_t i=0; i<mvBillboards.size(); ++i)
	{
		cColor color = mvBillboards[i]->GetColor();
		ar.Var("Billboard" + std::to_string(i), color);
		mvBillboards[i]->SetColor(color);
	}

	bool bCollisionCallback = mbScriptCollisionCallbackActive;
	ar.Var("CollisionCallback", bCollisionCallback);
	if(bCollisionCallback != mbScriptCollisionCallbackActive) SetScriptCollisionCallbackActive(bCollisionCallback);
	ar.Var("DisableBreakable", mbDisableBreakable);
	ar.Var("AllowMapTransfer", mbAllowMapTransfer);
	ar.Var("BreakCallback", msBreakCallback);
	ar.Var("CharCollisionUntilStopped", mbCharCollisionUntilStopped);

	// Last: moving a body or changing its joints wakes it.
	std::vector<int> vAsleep;
	for(iPhysicsBody *pBody : mvBodies) vAsleep.push_back(pBody->GetEnabled() == false);
	ar.Var("BodiesAsleep", vAsleep);
	if(ar.IsLoading() == false) return;
	for(size_t i=0; i<mvBodies.size() && i<vAsleep.size(); ++i)
		if(vAsleep[i] && mvBodies[i]->GetMass() > 0) mvBodies[i]->Sleep();
	for(iPhysicsJoint *pJoint : mvJoints)
		if(pJoint && mpWorld->GetPhysicsWorld()->JointExists(pJoint)) pJoint->UpdateDistance();
}

void cLuxProp_Script::SerializeState(cLuxStateArchive &ar)
{
	super_class::SerializeState(ar);
	if(mpAgentCharBody == NULL) return;

	{
		cLuxStateArchive::cScope scope(ar, "Body");
		SerializeCharBody(ar, mpAgentCharBody);
	}
	// The mesh hangs on the body only while the agent moves by itself.
	bool bNavigation = mpAgentCharBody->GetEntity() != NULL;
	ar.Var("Navigation", bNavigation);
	if(ar.IsLoading() && bNavigation && mpAgentCharBody->GetEntity() == NULL)
	{
		const cVector3f vPosition = mpAgentCharBody->GetPosition();
		const float fYaw = mpAgentCharBody->GetYaw();
		EnableNavigation();
		mpAgentCharBody->SetPosition(vPosition);
		mpAgentCharBody->SetYaw(fYaw);
	}
	if(ar.IsLoading() && GetGlobalSpaceAnimationActive()) SetGlobalSpaceAnimationActive(true);

	ar.Var("StaticCollider", mbStaticCollider);
	if(ar.IsLoading()) KeepCharBodySolid();
	ar.Var("Senses", mbSensesActive);
	ar.Var("UpdateDetection", mbUpdateDetection);
	ar.Var("Detected", mbDetected);
	ar.Var("Seen", mbSeen);
	ar.Var("LastSeen", mvLastSeen);
	ar.Var("Sight", mfSight);
	ar.Var("SightMul", mfSightMul);
	ar.Var("Eye", mfEye);
	ar.Var("ViewAngle", mfViewAngle);
	ar.Var("ViewMul", mfViewMul);
	ar.Var("DetectionTime", mfDetectionTime);
	ar.Var("MinDetectionTime", mfMinDetectionTime);
	ar.Var("DetectionUpdateCount", mfDetectionUpdateCount);
	ar.Var("SeenCount", mlSeenCount);
	ar.Var("SightModifiers", mbSightRangeAffectedByModifiers);
	ar.Var("CheckDoors", mbCheckForDoors);
	ar.Var("CheckDoorsCount", mfCheckForDoorsCount);
	ar.Var("CheckDoorsDistance", mfMaxCheckDoorDistance);
	ar.Var("GroundAlign", mbAlignWithGround);
	ar.Var("GroundRayStart", mfAlignRayStart);
	ar.Var("GroundRayMax", mfAlignMaxRayDistance);
	ar.Var("AutoDisable", mbAutoDisable);
	ar.Var("AutoDisableDistance", mfAutoDisableMinDistance);
	ar.Var("AutoDisableCount", mfAutoDisableCount);
	ar.Var("OutOfSightTime", mfOutOfSightTime);
	ar.Var("AutoDisableCallback", msAutoDisableCallback);
}

void cLuxCritter::SerializeState(cLuxStateArchive &ar)
{
	super_class::SerializeState(ar);
	cVector3f vPosition = GetPosition();
	ar.Var("CritterPosition", vPosition);
	if(ar.IsLoading()) SetPosition(vPosition);
	ar.Var("WantedVel", mvWantedVel);
	ar.Var("GravityVel", mvGravityVel);
	ar.Var("GroundNormal", mvGroundNormal);
	ar.Var("Angles", mvAngles);
	ar.Var("Forward", mvForward);
	ar.Var("Speed", mfSpeed);
	ar.Var("AnimState", mlAnimState);
	ar.Var("MoveAnim", msMoveAnim);
	ar.Var("IdleAnim", msIdleAnim);
	ar.Var("MaxVelocity", mfMaxVelocity);
	ar.Var("Flying", mbIsFlying);
	ar.Var("AlignToGround", mbAlignToGround);
}

void iLuxArea::SerializeState(cLuxStateArchive &ar)
{
	cMatrixf mtxBody = mpBody ? mpBody->GetLocalMatrix() : cMatrixf::Identity;
	ar.Var("Body", mtxBody);
	if(ar.IsLoading() && mpBody) mpBody->SetMatrix(mtxBody);

	ar.Var("ParentId", mlParentAttachId);
	ar.Var("ParentPlayer", msParentAttachPlayer);
	ar.Var("ParentBody", msParentAttachBody);
	ar.Var("ParentUseRotation", mbParentAttachUseRotation);
	ar.Var("ParentLocked", mbParentAttachLocked);
	ar.Var("ParentOffset", m_mtxParentAttachOffset);
	ar.Var("ParentPrev", m_mtxParentAttachPrevParent);
	ar.Var("ParentPrevBody", m_mtxParentAttachPrevBody);

	ar.Var("Moving", mbMovingLinear);
	ar.Var("MoveGoal", mvMoveLinearGoal);
	ar.Var("MoveAcc", mfMoveLinearAcc);
	ar.Var("MoveMaxSpeed", mfMoveLinearMaxSpeed);
	ar.Var("MoveSpeed", mfMoveLinearSpeed);
	ar.Var("MoveSlowdown", mfMoveLinearSlowdownDist);
	ar.Var("MoveCallback", msMoveLinearCallback);
}

void cLuxArea_Liquid::SerializeState(cLuxStateArchive &ar)
{
	super_class::SerializeState(ar);
	ar.Var("CameraInside", mbCameraInside);
	if(ar.IsLoading()) UpdateSurface();
}

//////////////////////////////////////////////////////////////////////////
// COMPONENTS
//////////////////////////////////////////////////////////////////////////

void cLuxStateMachine::State::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Current", current);
	ar.Var("Previous", previous);
	ar.Var("Next", next);
}

void cLuxStateMachine::Timer::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Id", id);
	ar.Var("Left", left);
	ar.Var("Due", due);
}

void cLuxStateMachine::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("State", state);
	ar.Var("Sub", sub);
	ar.Var("Timers", timers);
}

void cLuxTrackNode::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Name", name);
	ar.Var("MinWait", minWait);
	ar.Var("MaxWait", maxWait);
	ar.Var("Animation", animation);
	ar.Var("Loop", loop);
}

void cLuxPathfinder::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Track", track);
	ar.Var("Index", index);
	ar.Var("Active", active);
	ar.Var("Paused", paused);
	ar.Var("Loop", loop);
	ar.Var("Waiting", waiting);
	ar.Var("Wait", wait);
	ar.Var("TrackFrequency", trackFrequency);
	ar.Var("TrackCallback", trackCallback);
	ar.Var("EndCallback", endCallback);
	ar.Var("Goal", goal);
	ar.Var("Moving", moving);
	ar.Var("FollowingTrack", followingTrack);
	ar.Var("Exact", exact);
	ar.Var("Frequency", frequency);
	if(ar.IsLoading() == false) return;
	// The path itself is planned again from where the agent stands.
	path.clear();
	goalDistances.clear();
	if(moving) Plan();
}

void cLuxCharMover::cSpeedState::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Forward", mfForward);
	ar.Var("Backward", mfBackward);
	ar.Var("Sideways", mfSideways);
	ar.Var("TurnBreakMul", mfTurnBreakMul);
	ar.Var("TurnSpeedMul", mfTurnSpeedMul);
	ar.Var("TurnMaxSpeed", mfTurnMaxSpeed);
	ar.Var("ForwardAcc", mfForwardAcc);
	ar.Var("ForwardDeacc", mfForwardDeacc);
	ar.Var("SidewayAcc", mfSidewayAcc);
	ar.Var("SidewayDeacc", mfSidewayDeacc);
}

void cLuxCharMover::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Direction", mlDirection);
	ar.Var("MaxForward", mfMaxForwardSpeed);
	ar.Var("MaxBackward", mfMaxBackwardSpeed);
	ar.Var("Use3D", mbUse3D);
	ar.Var("SpeedStates", m_mapSpeedStates);
	ar.Var("SetupSpeedState", mlSetupSpeedState);

	ar.Var("TurnMinBreakAngle", mfTurnMinBreakAngle);
	ar.Var("TurnBreakMul", mfTurnBreakMul);
	ar.Var("TurnSpeedMul", mfTurnSpeedMul);
	ar.Var("TurnMaxSpeed", mfTurnMaxSpeed);
	ar.Var("Turning", mbTurning);
	ar.Var("GoalYaw", mfGoalYaw);
	ar.Var("GoalPitch", mfGoalPitch);
	ar.Var("TurnSpeed", mfTurnSpeed);
	ar.Var("TurnGoalSpeed", mfTurnGoalSpeed);
	ar.Var("TurnSign", mfTurnSign);
	ar.Var("TurnedCallback", msTurnedCallback);

	ar.Var("StoppedToWalk", mfStoppedToWalkSpeed);
	ar.Var("WalkToRun", mfWalkToRunSpeed);
	ar.Var("WalkToStopped", mfWalkToStoppedSpeed);
	ar.Var("RunToWalk", mfRunToWalkSpeed);
	ar.Var("TurnStoppedToWalk", mfTurnStoppedToWalkSpeed);
	ar.Var("TurnWalkToStopped", mfTurnWalkToStoppedSpeed);
	ar.Var("MoveSpeedAnimMul", mfMoveSpeedAnimMul);
	ar.Var("VerticalAnimMul", mfVerticalMoveSpeedExtraAnimMul);

	ar.Var("Banking", mbBankingActive);
	ar.Var("WallAvoidance", mbWallAvoidance);
	ar.Var("WallRadius", mfWallRadius);
	ar.Var("WallSteer", mfWallSteer);
	ar.Var("WallSamples", mlWallSamples);
	ar.Var("DynamicAvoidance", mbDynamicAvoidance);
	ar.Var("DynamicDistance", mfDynamicDistance);
	ar.Var("DynamicMinMass", mfDynamicMinMass);
	ar.Var("DynamicSteer", mfDynamicSteer);

	for(int i=0; i<4; ++i) ar.Var("Anim" + std::to_string(i), mvAnimNames[i]);
	ar.Var("UseMoveAnims", mbUseMoveStateAnimations);
	ar.Var("MoveState", mlMoveState);
	ar.Var("ScriptLoop", mlScriptLoop);
	ar.Var("IdleExtra", msIdleExtraAnim);
	ar.Var("IdleExtraMin", mfIdleExtraMinWait);
	ar.Var("IdleExtraMax", mfIdleExtraMaxWait);
	ar.Var("IdleExtraWait", mfIdleExtraWait);
	ar.Var("IdleExtraActive", mbIdleExtraActive);
}

void cLuxHeadTracker::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Active", mbActive);
	ar.Var("MaxAngle", mfMaxAngle);
	ar.Var("SpeedMul", mfSpeedMul);
	ar.Var("MaxSpeed", mfMaxSpeed);
	ar.Var("Offset", mfOffset);
	ar.Var("Target", mlTargetID);
	ar.Var("Angle", mfAngle);
	ar.Var("Paused", mbPaused);
}

void cLuxSoundListener::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Active", mbActive);
	ar.Var("HearRadius", mfHearRadius);
	ar.Var("IgnoreRadius", mfIgnoreSoundRadius);
	ar.Var("RadiusMul", mfSoundRadiusMul);
	ar.Var("MinRadius", mfSoundMinRadius);
	ar.Var("MaxRadius", mfSoundMaxRadius);
	ar.Var("MaxInteractTime", mfMaxPlayerPhysicsInteractTime);
	ar.Var("MinPrio", mlMinHearPrio);
}

void cLuxForceEmitter::SerializeState(cLuxStateArchive &ar)
{
	bool bActive = mbActive;
	ar.Var("Active", bActive);
	if(bActive != mbActive) SetActive(bActive);
	ar.Var("MinSpeed", mfMinForceSpeed);
	ar.Var("MaxSpeed", mfMaxForceSpeed);
}

void cLuxBarkMachine::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Active", mbActive);
	ar.Var("State", mlState);
	ar.Var("SoundWait", mfSoundWait);
	ar.Var("VoiceWait", mfVoiceWait);
	ar.Var("NextCheck", mfNextCheck);
}

void cLuxEdgeGlow::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Active", mbActive);
	ar.Var("Color", mColor);
	ar.Var("Alpha", mfAlpha);
	ar.Var("Thickness", mfEdgeThickness);
	ar.Var("LightLimit", mfLightLimit);
}

//////////////////////////////////////////////////////////////////////////
// PLAYER
//////////////////////////////////////////////////////////////////////////

void cLuxPlayer::cScriptMoveVector::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Pos", mvPos);
	ar.Var("Goal", mvGoal);
	ar.Var("Acc", mfAcc);
	ar.Var("Speed", mfSpeed);
	ar.Var("MaxSpeed", mfMaxSpeed);
	ar.Var("SlowdownDist", mfSlowdownDist);
	ar.Var("Moving", mbMoving);
}

void cLuxPlayer::cScriptRoll::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Roll", mfRoll);
	ar.Var("Goal", mfGoal);
	ar.Var("SpeedMul", mfSpeedMul);
	ar.Var("MaxSpeed", mfMaxSpeed);
}

void cLuxPlayer::SerializeState(cLuxStateArchive &ar)
{
	// The states were entered before the save: their own members say how, so OnEnterState
	// must not run again.
	int lState = GetCurrentStateId(), lMoveState = GetCurrentMoveStateId();
	ar.Var("State", lState);
	ar.Var("MoveState", lMoveState);
	if(ar.IsLoading())
	{
		auto it = m_mapScriptStates.find(lState);
		if(it != m_mapScriptStates.end()) mpCurrentScriptState = it->second;
		auto itMove = m_mapScriptMoveStates.find(lMoveState);
		if(itMove != m_mapScriptMoveStates.end()) mpCurrentScriptMoveState = itMove->second;
	}

	if(mpCharBody)
	{
		{
			cLuxStateArchive::cScope scope(ar, "Body");
			SerializeCharBody(ar, mpCharBody);
		}
		bool bHasCamera = mpCharBody->GetCamera() != NULL;
		ar.Var("BodyHasCamera", bHasCamera);
		if(ar.IsLoading()) mpCharBody->SetCamera(bHasCamera ? mpCamera : NULL);
		// Saves from before this was stored have the camera follow the body.
		bool bCameraUpdate = ar.IsLoading() ? true : mpCharBody->GetCameraUpdateActive();
		ar.Var("BodyCameraUpdate", bCameraUpdate);
		if(ar.IsLoading()) mpCharBody->SetCameraUpdateActive(bCameraUpdate);
	}
	cVector3f vCamera = mpCamera->GetPosition();
	ar.Var("CameraPosition", vCamera);
	if(ar.IsLoading()) mpCamera->SetPosition(vCamera);

	ar.Var("MaxHealth", mfMaxHealth);
	ar.Var("ExplorationMode", mbExplorationMode);
	ar.Var("BaseCameraPosAdd", mvBaseCameraPosAdd);
	ar.Var("CameraPosAddSum", mvCameraPosAddSum);
	ar.Var("CameraPosAdds", m_mapCameraPosAdds);
	ar.Var("CameraRolls", mvCameraRolls);
	ar.Var("FOVGoal", mfFOVGoal);
	ar.Var("FOVSpeed", mfFOVSpeed);
	ar.Var("FOVFading", mbFOVFading);
	// Relative to the user's setting, which may change between save and load.
	float fFOVMul = mfUserFOV > 0 ? mfFOV / mfUserFOV : 1.0f;
	ar.Var("FOV", fFOVMul);
	if(ar.IsLoading()) mfFOV = mfUserFOV * fFOVMul;

	ar.Var("CameraLock", mbCameraLockActive);
	ar.Var("CameraRotate", mbCameraRotateActive);
	ar.Var("CameraRotateTarget", mvCameraRotateTarget);
	ar.Var("CameraRotateLocal", mbCameraRotateLocal);
	ar.Var("CameraRotateAcc", mfCameraRotateAcc);
	ar.Var("CameraRotateSpeedMul", mfCameraRotateSpeedMul);
	ar.Var("CameraRotateMaxSpeed", mfCameraRotateMaxSpeed);
	ar.Var("CameraRotateSpeed", mvCameraRotateSpeed);
	ar.Var("Automove", mbAutomoveActive);
	ar.Var("AutomoveTarget", mvAutomoveTarget);
	ar.Var("AutomoveAcc", mfAutomoveAcc);
	ar.Var("AutomoveSpeedMul", mfAutomoveSpeedMul);
	ar.Var("AutomoveMaxSpeed", mfAutomoveMaxSpeed);

	ar.Var("VisibilityRangeMul", m_mapVisibilityRangeMul);
	ar.Var("VisibilityMaxRange", m_mapVisibilityMaxRange);
	ar.Var("PhysicsInteractTime", mfTimeSincePhysicsInteraction);

	ar.Var("ParentId", mlParentAttachId);
	ar.Var("ParentBody", msParentAttachBody);
	ar.Var("ParentUseRotation", mbParentAttachUseRotation);
	ar.Var("ParentPrev", m_mtxParentAttachPrev);
}

void cLuxScriptMoveState::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("AutoSpeed", mbAutoUpdateSpeedSettings);
	ar.Var("MaxForward", mData.mfMaxForwardSpeed);
	ar.Var("MaxBackward", mData.mfMaxBackwardSpeed);
	ar.Var("MaxSideway", mData.mfMaxSidwaySpeed);
	ar.Var("ForwardAcc", mData.mfForwardAcc);
	ar.Var("SidewayAcc", mData.mfSidewayAcc);
	ar.Var("ForwardDeacc", mData.mfForwardDeacc);
	ar.Var("SidewayDeacc", mData.mfSidewayDeacc);
	ar.Var("ForwardOppositeMul", mData.mfForwardOppositeDirAccMul);
	ar.Var("SidewayOppositeMul", mData.mfSidewayOppositeDirAccMul);
	ar.Var("MaxForwardMul", mData.mfMaxForwardSpeedMul);
	ar.Var("MaxBackwardMul", mData.mfMaxBackwardSpeedMul);
	ar.Var("MaxSidewayMul", mData.mfMaxSidwaySpeedMul);
}

//////////////////////////////////////////////////////////////////////////
// PROP SCREENS
//////////////////////////////////////////////////////////////////////////

void cLuxGuiHandler::SerializeState(cLuxStateArchive &ar)
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	if(pMap == NULL) return;

	std::map<std::string, cLuxGuiCameraTexture::cCameraSettings> mapCameras;
	for(auto &pTexture : mvCameraTextures)
		if(pTexture->GetMap() == pMap) mapCameras[pTexture->GetName()] = pTexture->GetSettings();
	ar.Var("CameraTextures", mapCameras);
	if(ar.IsLoading())
		for(auto &it : mapCameras)
		{
			DestroyCameraTexture(it.first);
			mvCameraTextures.push_back(std::make_unique<cLuxGuiCameraTexture>(it.first, pMap, it.second));
		}

	std::vector<int> vIds;
	int lFocused = -1;
	for(auto &it : mmapPropGuis)
	{
		if(it.first.first != pMap) continue;
		vIds.push_back(it.first.second);
		if(it.second.mpImGui == mpInputFocusImGui) lFocused = it.first.second;
	}
	bool bShowMouse = mbShowMouse;
	ar.Var("Screens", vIds);
	ar.Var("Focused", lFocused);
	ar.Var("ShowMouse", bShowMouse);

	for(int lId : vIds)
	{
		cLuxStateArchive::cScope scope(ar, std::to_string(lId));
		cPropGui info;
		if(ar.IsLoading() == false) info = mmapPropGuis[tPropGuiKey(pMap, lId)];
		ar.Var("SubMesh", info.msSubMesh);
		ar.Var("ColorMul", info.mColorMul);
		ar.Var("ClearColor", info.mClearColor);
		ar.Var("OfflineColor", info.mOfflineColor);
		ar.Var("ScreenSize", info.mvScreenSize);

		iLuxEntity *pEntity = pMap->GetEntityByID(lId);
		if(ar.IsLoading() && pEntity)
			CreatePropGui(pEntity, info.msSubMesh, info.mColorMul, info.mClearColor, info.mOfflineColor, info.mvScreenSize);
		cPropGui *pGui = GetPropGui(pEntity);
		if(pGui == NULL) continue;

		ar.Var("Function", pGui->msFunction);
		ar.Var("Active", pGui->mbActive);
		ar.Var("FPS", pGui->mfVariableFPS);
		ar.Var("UpdateOutOfView", pGui->mbUpdateWhenOutOfView);
		ar.Var("UseInput", pGui->mbUseInput);
		if(pGui->mpScreen) ar.Var("Screen", *pGui->mpScreen);
		// Older saves have the screen off for a prop activated after it was made. A
		// screen that was turned off on purpose is not visible either.
		if(ar.IsLoading() && pGui->mpScreen && pGui->mpScreen->IsVisible() && pEntity->IsActive()) pGui->mbActive = true;
		if(pGui->mpImGui) ar.Var("ImGui", *pGui->mpImGui);
		pGui->mbForceUpdate = true;
	}

	if(ar.IsLoading() && lFocused >= 0)
		if(iLuxEntity *pEntity = pMap->GetEntityByID(lFocused)) SetPropGuiFocused(pEntity, true, bShowMouse);
}

//////////////////////////////////////////////////////////////////////////
// VOICES AND DIALOGS
//////////////////////////////////////////////////////////////////////////

void cLuxVoiceSource::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Entity", msEntity);
	ar.Var("MinDist", mfMinDist);
	ar.Var("MaxDist", mfMaxDist);
	ar.Var("3D", mb3D);
	ar.Var("MaxListeningDist", mfMaxListeningDist);
	ar.Var("MinFreq", mfMinFreq);
	ar.Var("MaxFreq", mfMaxFreq);
	ar.Var("Filter", mlFilter);
}

void cLuxVoiceHandler::cCharCallback::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Character", msChar);
	ar.Var("Function", msFunc);
	ar.Var("Speaking", mbSpeaking);
}

namespace {

// A line as "subject" and "index"; lines live as long as the map's voice file.
void SerializeLine(cLuxStateArchive &ar, const tString &asName, cLuxVoiceHandler *apHandler, cLuxVoiceLine *&apLine)
{
	cLuxStateArchive::cScope scope(ar, asName);
	tString sSubject = apLine ? apLine->mpSubject->msName : "";
	int lIdx = apLine ? apLine->mlIndex : -1;
	ar.Var("Subject", sSubject);
	ar.Var("Index", lIdx);
	if(ar.IsLoading() == false) return;
	cLuxVoiceSubject *pSubject = sSubject != "" ? apHandler->GetSubject(sSubject) : NULL;
	apLine = pSubject && lIdx >= 0 && lIdx < (int)pSubject->mvLines.size() ? pSubject->mvLines[lIdx].get() : NULL;
}

} // namespace

void cLuxVoiceSceneInstance::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Volume", mfVolume);
	ar.Var("TargetVolume", mfTargetVolume);
	ar.Var("FadeSpeed", mfFadeSpeed);

	std::vector<cLuxVoiceLine*> vPlayed(m_setPlayedOnce.begin(), m_setPlayedOnce.end());
	int lPlayed = (int)vPlayed.size();
	ar.Var("PlayedNum", lPlayed);
	vPlayed.resize(std::max(lPlayed, 0));
	for(int i=0; i<lPlayed; ++i) SerializeLine(ar, "Played" + std::to_string(i), mpHandler, vPlayed[i]);
	if(ar.IsLoading())
	{
		m_setPlayedOnce.clear();
		for(cLuxVoiceLine *pLine : vPlayed) if(pLine) m_setPlayedOnce.insert(pLine);
	}

	bool bActive = mbActive, bPaused = mbPaused;
	int lPrio = mlCurPrio, lSound = mpCurSound ? mpCurSound->mlIndex : -1, lQueued = (int)mlstLineQueue.size();
	tString sSubject = mpCurSubject ? mpCurSubject->msName : "", sCallback = msCallback;
	cLuxVoiceLine *pLine = mpCurLine;
	ar.Var("Active", bActive);
	if(bActive == false) return;
	ar.Var("Paused", bPaused);
	ar.Var("Prio", lPrio);
	ar.Var("Subject", sSubject);
	ar.Var("Callback", sCallback);
	ar.Var("Sound", lSound);
	SerializeLine(ar, "Line", mpHandler, pLine);
	ar.Var("QueuedNum", lQueued);
	std::vector<cLuxVoiceLine*> vQueue(mlstLineQueue.begin(), mlstLineQueue.end());
	vQueue.resize(std::max(lQueued, 0));
	for(int i=0; i<lQueued; ++i) SerializeLine(ar, "Queued" + std::to_string(i), mpHandler, vQueue[i]);
	if(ar.IsLoading() == false) return;

	mpCurSubject = mpHandler->GetSubject(sSubject);
	if(mpCurSubject == NULL) return;
	mlCurPrio = lPrio;
	msCallback = sCallback;
	mlstLineQueue.clear();
	for(cLuxVoiceLine *p : vQueue) if(p) mlstLineQueue.push_back(p);
	mlstSoundQueue.clear();
	// The line's own callback already ran, so not PlayLine.
	if(pLine && lSound >= 0 && lSound < (int)pLine->mvSounds.size())
	{
		mpCurLine = pLine;
		mlSoundIdx = lSound;
		PlaySound(pLine->mvSounds[lSound].get());
		for(size_t i=lSound+1; i<pLine->mvSounds.size(); ++i) mlstSoundQueue.push_back(pLine->mvSounds[i].get());
	}
	mbActive = true;
	if(bPaused) SetPaused(true);
}

void cLuxVoiceHandler::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Sources", m_mapVoiceSources);
	ar.Var("Callbacks", mvCharCallbacks);
	ar.Var("FocusScene", mlFocusScene);
	ar.Var("ForcedFocusScene", mlForcedFocusScene);
	ar.Var("UnderwaterUsers", mlUnderwaterUsers);
	bool bUnderwater = mbUnderwaterEffects;
	ar.Var("Underwater", bUnderwater);
	if(bUnderwater != mbUnderwaterEffects) SwitchUnderwater(bUnderwater, false);

	for(auto &pInst : mvSceneInstances)
		if(pInst) ar.Var("Scene_" + pInst->GetScene()->msName, *pInst);
}

void cLuxDialogBranchEvent::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Type", mlType);
	ar.Var("Value", mfValue);
	ar.Var("Var", msVar);
	ar.Var("NewBranch", msNewBranch);
	ar.Var("AtEnd", mbAtEndOfSubject);
}

void cLuxDialogVarRule::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Type", mlType);
	ar.Var("Var", msVar);
	ar.Var("Value", mlValue);
}

void cLuxDialogResponseOption::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Entry", msEntry);
	ar.Var("Branch", msBranch);
	ar.Var("Callback", msCallback);
	ar.Var("Id", mlOptionId);
	ar.Var("Conditions", mvConditions);
	ar.Var("Events", mvEvents);
}

void cLuxDialogSubject::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Subject", msSubject);
	ar.Var("Callback", msCallback);
	ar.Var("PauseTime", mfPauseTime);
	ar.Var("TimeLimit", mfResponseTimeLimit);
	ar.Var("Events", mvEvents);
	ar.Var("Options", mvOptions);
}

void cLuxDialogBranch::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Name", msName);
	ar.Var("NextBranch", msNextBranch);
	ar.Var("Subjects", mvSubjects);
}

void cLuxDialogCharacter::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Name", msName);
	ar.Var("NotLookingTime", mfNotLookingTime);
}

void cLuxDialogInstance::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Characters", mvCharacters);
	ar.Var("Branches", mvBranches);
	ar.Var("Responses", mvVisibleResponses);
	ar.Var("Active", mbActive);
	ar.Var("WaitingForResponse", mbWaitingForResponse);
	ar.Var("InPause", mbInPause);
	ar.Var("Branch", mlCurrentBranch);
	ar.Var("Subject", mlCurrentSubject);
	ar.Var("LastLine", mlLastLineIdx);
	ar.Var("PauseTimer", mfPauseTimer);
	ar.Var("LookCheckTimer", mfLookCheckTimer);
	int lScene = mpSceneInstance ? mpSceneInstance->GetScene()->mlId : -1;
	ar.Var("Scene", lScene);
	if(ar.IsLoading()) mpSceneInstance = lScene >= 0 ? Interface<cLuxBase>::Get()->mpVoiceHandler->GetSceneInstance(lScene) : NULL;
}

void cLuxDialogHandler::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("Vars", m_mapVars);
	ar.Var("ActiveCharacters", mvActiveCharacters);
	std::vector<tString> vNames;
	for(auto &pInst : mvInstances) vNames.push_back(pInst->msName);
	ar.Var("Names", vNames);
	if(ar.IsLoading())
	{
		mvInstances.clear();
		for(const tString &sName : vNames) mvInstances.push_back(std::make_unique<cLuxDialogInstance>(sName, this));
	}
	for(size_t i=0; i<mvInstances.size(); ++i) ar.Var(std::to_string(i), *mvInstances[i]);
}

//////////////////////////////////////////////////////////////////////////
// MAP AND WORLD
//////////////////////////////////////////////////////////////////////////

void cLuxScriptState::SerializeMap(cLuxStateArchive &ar, cLuxMap *apMap)
{
	ar.Var("TimeStamp", apMap->mlTimeStamp);
	ar.Var("Underwater", apMap->mbIsUnderwater);
	ar.Var("MaxInteractDistance", apMap->mfMaxInteractDistance);
	bool bTerrainCollision = apMap->mbPlayerTerrainCollision;
	ar.Var("PlayerTerrainCollision", bTerrainCollision);
	if(bTerrainCollision != apMap->mbPlayerTerrainCollision) apMap->SetPlayerTerrainCollision(bTerrainCollision);

	int lNum = (int)apMap->mlstTimers.size();
	if(ar.IsLoading()) lNum = -1;
	ar.Var("TimerNum", lNum);
	if(ar.IsLoading())
	{
		if(lNum < 0) return;
		STLDeleteAll(apMap->mlstTimers);
		apMap->msetPausedTimers.clear();
		apMap->mmapTimerIntervals.clear();
	}
	for(int i=0; i<lNum; ++i)
	{
		cLuxStateArchive::cScope scope(ar, "Timer" + std::to_string(i));
		if(ar.IsLoading()) apMap->mlstTimers.push_back(new cLuxEventTimer());
		cLuxEventTimer *pTimer = apMap->mlstTimers[i];
		auto itInterval = apMap->mmapTimerIntervals.find(pTimer);
		float fInterval = itInterval != apMap->mmapTimerIntervals.end() ? itInterval->second : pTimer->mfCount;
		bool bPaused = apMap->msetPausedTimers.count(pTimer) != 0;
		// A save from inside a timer callback: the timer that is running has done its work.
		bool bDestroy = pTimer->mbDestroyMe || (pTimer == apMap->mpCurrentTimer && pTimer->mfCount <= 0);
		if(ar.IsLoading()) bDestroy = false;

		ar.Var("Name", pTimer->msName);
		ar.Var("Function", pTimer->msFunction);
		ar.Var("Count", pTimer->mfCount);
		ar.Var("Destroy", bDestroy);
		ar.Var("Interval", fInterval);
		ar.Var("Paused", bPaused);
		ar.Var("UserString", pTimer->msUserVar);
		ar.Var("UserFloat", pTimer->mfUserVar);
		ar.Var("UserInt", pTimer->mlUserVar);
		if(ar.IsLoading() == false) continue;

		pTimer->mbDestroyMe = bDestroy;
		apMap->mmapTimerIntervals[pTimer] = fInterval;
		if(bPaused) apMap->msetPausedTimers.insert(pTimer);
	}
}

// Lights, sounds and particle systems are in cLuxSavedMap.
static void SerializeEnvParticles(cLuxStateArchive &ar, cEnvironmentParticles *apParticles)
{
	bool bVisible = apParticles->GetVisibleVar();
	cColor color = apParticles->GetColor();
	float fBrightness = apParticles->GetBrightness(), fIterations = apParticles->GetIterationNum();
	cVector3f vGravity = apParticles->GetGravityVelocity(), vWind = apParticles->GetWindVelocity(), vRotate = apParticles->GetRotateVelocity();
	float fDistance = apParticles->GetBoxDistance();
	float fInStart = apParticles->GetFadeInStart(), fInEnd = apParticles->GetFadeInEnd();
	float fOutStart = apParticles->GetFadeOutStart(), fOutEnd = apParticles->GetFadeOutEnd();
	auto vClips = apParticles->GetClipAreas();
	ar.Var("Visible", bVisible);
	ar.Var("Color", color);
	ar.Var("Brightness", fBrightness);
	ar.Var("Iterations", fIterations);
	ar.Var("Gravity", vGravity);
	ar.Var("Wind", vWind);
	ar.Var("Rotate", vRotate);
	ar.Var("BoxDistance", fDistance);
	ar.Var("FadeInStart", fInStart);
	ar.Var("FadeInEnd", fInEnd);
	ar.Var("FadeOutStart", fOutStart);
	ar.Var("FadeOutEnd", fOutEnd);
	int lClips = (int)vClips.size();
	ar.Var("ClipNum", lClips);
	if(ar.IsLoading()) vClips.resize(cMath::Max(lClips, 0));
	for(int i=0; i<lClips; ++i)
	{
		cLuxStateArchive::cScope scope(ar, "Clip" + std::to_string(i));
		ar.Var("Name", vClips[i].msName);
		ar.Var("Body", vClips[i].mbBody);
		ar.Var("Subtractive", vClips[i].mbSubtractive);
	}
	if(ar.IsLoading() == false) return;
	apParticles->SetVisible(bVisible);
	apParticles->SetColor(color);
	apParticles->SetBrightness(fBrightness);
	apParticles->SetIterationNum(fIterations);
	apParticles->SetGravityVelocity(vGravity);
	apParticles->SetWindVelocity(vWind);
	apParticles->SetRotateVelocity(vRotate);
	apParticles->SetBoxDistance(fDistance);
	apParticles->SetFadeInStart(fInStart);
	apParticles->SetFadeInEnd(fInEnd);
	apParticles->SetFadeOutStart(fOutStart);
	apParticles->SetFadeOutEnd(fOutEnd);
	apParticles->SetClipAreas(vClips);
}

// The first fog's basics are in cLuxSavedMap.
static void SerializeWorldFog(cLuxStateArchive &ar, cWorld *apWorld)
{
	cLuxStateArchive::cScope scope(ar, "Fog");
	auto var = [&](const char *asName, auto x, auto aSet) {
		ar.Var(asName, x);
		if(ar.IsLoading()) aSet(x);
	};
	var("Brightness", apWorld->GetFogBrightness(), [&](float x) { apWorld->SetFogBrightness(x); });
	var("Underwater", apWorld->GetFogUnderwater(), [&](bool x) { apWorld->SetFogUnderwater(x); });
	var("UseSkybox", apWorld->GetFogUseSkybox(), [&](bool x) { apWorld->SetFogUseSkybox(x); });
	var("AfterAreas", apWorld->GetFogApplyAfterFogAreas(), [&](bool x) { apWorld->SetFogApplyAfterFogAreas(x); });
	var("SecondaryActive", apWorld->GetSecondaryFogActive(), [&](bool x) { apWorld->SetSecondaryFogActive(x); });
	var("SecondaryStart", apWorld->GetSecondaryFogStart(), [&](float x) { apWorld->SetSecondaryFogStart(x); });
	var("SecondaryEnd", apWorld->GetSecondaryFogEnd(), [&](float x) { apWorld->SetSecondaryFogEnd(x); });
	var("SecondaryFalloffExp", apWorld->GetSecondaryFogFalloffExp(), [&](float x) { apWorld->SetSecondaryFogFalloffExp(x); });
	var("SecondaryColor", cColor(apWorld->GetSecondaryFogColor()), [&](const cColor &x) { apWorld->SetSecondaryFogColor(x); });
	var("SecondaryBrightness", apWorld->GetSecondaryFogBrightness(), [&](float x) { apWorld->SetSecondaryFogBrightness(x); });
	cFogNoise noise = apWorld->GetFogNoise();
	ar.Var("NoiseStrength", noise.mfStrength);
	ar.Var("NoiseSize", noise.mfSize);
	ar.Var("NoiseTurbulence", noise.mvTurbulence);
	if(ar.IsLoading()) apWorld->SetFogNoise(noise);
}

void cLuxScriptState::SerializeWorld(cLuxStateArchive &ar, cLuxMap *apMap)
{
	{
		cWorld *pWorld = apMap->GetWorld();
		float fSkyBrightness = pWorld->GetSkyBoxBrightness();
		bool bTerrain = pWorld->GetTerrainActive();
		ar.Var("SkyBoxBrightness", fSkyBrightness);
		ar.Var("TerrainActive", bTerrain);
		if(ar.IsLoading())
		{
			pWorld->SetSkyBoxBrightness(fSkyBrightness);
			pWorld->SetTerrainActive(bTerrain);
		}
		SerializeWorldFog(ar, pWorld);
		ar.Var("ToneMapping", pWorld->GetToneMapping());
		bool bDirLight = pWorld->HasDirectionalLight();
		ar.Var("DirLight", bDirLight);
		if(bDirLight)
		{
			cLuxStateArchive::cScope scope(ar, "DirLight");
			cLightDirectional *pLight = pWorld->GetDirectionalLight();
			bool bVisible = pLight->GetVisibleVar();
			cVector3f vDir = pLight->GetDirection();
			cColor sky = pLight->GetAmbientColorSky(), ground = pLight->GetAmbientColorGround();
			ar.Var("Visible", bVisible);
			ar.Var("Direction", vDir);
			ar.Var("AmbientSky", sky);
			ar.Var("AmbientGround", ground);
			if(ar.IsLoading())
			{
				pLight->SetVisible(bVisible);
				pLight->SetDirection(vDir);
				pLight->SetAmbientColorSky(sky);
				pLight->SetAmbientColorGround(ground);
			}
		}
		for(int i=0; i<pWorld->GetEnvironmentParticleNum(); ++i)
		{
			cLuxStateArchive::cScope scope(ar, "EnvParticles" + std::to_string(i));
			bool bActive = pWorld->GetEnvironmentParticlesActive();
			ar.Var("Active", bActive);
			if(ar.IsLoading()) pWorld->SetEnvironmentParticlesActive(bActive);
			SerializeEnvParticles(ar, pWorld->GetEnvironmentParticles(i));
		}
	}

	std::map<tString, int> mapNum;
	auto key = [&](const char *asKind, const tString &asName) {
		const tString sKey = tString(asKind) + asName;
		return sKey + "#" + std::to_string(mapNum[sKey]++);
	};

	for(cBillboard *pBillboard : apMap->GetWorld()->GetBillboards())
	{
		if(pBillboard->GetEntityParent() || pBillboard->GetParent()) continue; // the owner's business
		cLuxStateArchive::cScope scope(ar, key("b_", pBillboard->GetName()));
		bool bVisible = pBillboard->GetVisibleVar();
		cColor color = pBillboard->GetColor();
		float fBrightness = pBillboard->GetBrightness();
		ar.Var("Visible", bVisible);
		ar.Var("Color", color);
		ar.Var("Brightness", fBrightness);
		if(ar.IsLoading() == false) continue;
		pBillboard->SetVisible(bVisible);
		pBillboard->SetColor(color);
		pBillboard->SetBrightness(fBrightness);
	}

	for(iLight *pLight : apMap->GetWorld()->GetLights())
	{
		if(pLight->IsSaved() == false || pLight->GetEntityParent() || pLight->GetParent()) continue;
		cLuxStateArchive::cScope scope(ar, key("l_", pLight->GetName()));
		SerializeLightFade(ar, pLight);
	}

	for(cLensFlare *pFlare : apMap->GetWorld()->GetLensFlares())
	{
		cLuxStateArchive::cScope scope(ar, key("lf_", pFlare->GetName()));
		bool bVisible = pFlare->IsVisible();
		ar.Var("Visible", bVisible);
		if(ar.IsLoading()) pFlare->SetVisible(bVisible);
	}

	for(cFogArea *pFog : apMap->GetWorld()->GetFogAreas())
	{
		cLuxStateArchive::cScope scope(ar, key("f_", pFog->GetName()));
		bool bVisible = pFog->GetVisibleVar();
		cColor color = pFog->GetColor();
		float fStart = pFog->GetStart(), fEnd = pFog->GetEnd(), fExp = pFog->GetFalloffExp(), fBrightness = pFog->GetBrightness();
		ar.Var("Visible", bVisible);
		ar.Var("Color", color);
		ar.Var("Start", fStart);
		ar.Var("End", fEnd);
		ar.Var("FalloffExp", fExp);
		ar.Var("Brightness", fBrightness);
		if(ar.IsLoading() == false) continue;
		pFog->SetVisible(bVisible);
		pFog->SetColor(color);
		pFog->SetStart(fStart);
		pFog->SetEnd(fEnd);
		pFog->SetFalloffExp(fExp);
		pFog->SetBrightness(fBrightness);
	}
}

//////////////////////////////////////////////////////////////////////////
// SAVE AND LOAD
//////////////////////////////////////////////////////////////////////////

void cLuxScriptState::SerializeScript(cLuxStateArchive &ar, asIScriptObject *apObject, cLinks &aLinks)
{
	if(apObject == NULL) return;
	cLuxStateArchive::cScope scope(ar, "Script");
	cLuxScriptSerializer(ar, aLinks).Object(apObject);
}

void cLuxScriptState::SerializeEntity(cLuxStateArchive &ar, iLuxEntity *apEntity, cLinks &aLinks)
{
	bool bActive = apEntity->IsActive();
	ar.Var("Active", bActive);
	if(bActive != apEntity->IsActive()) apEntity->SetActive(bActive);
	{
		cLuxStateArchive::cScope scope(ar, "Native");
		apEntity->SerializeState(ar);
	}

	// Scripts make the components in their setup, except socket attachments.
	bool bAttachment = false;
	for(iLuxEntityComponent *pComponent : apEntity->GetComponents()) bAttachment |= pComponent->GetType() == 0;
	const bool bHadAttachment = bAttachment;
	ar.Var("Attachment", bAttachment);
	if(bAttachment && bHadAttachment == false) hpl3script::AddSocketAttachment(apEntity);
	std::map<int, int> mapNum;
	for(iLuxEntityComponent *pComponent : apEntity->GetComponents())
	{
		const int lType = pComponent->GetType();
		ar.Var("Component" + std::to_string(lType) + "_" + std::to_string(mapNum[lType]++), *pComponent);
	}

	if(cLuxEntityScript *pScript = apEntity->GetScriptComponent())
	{
		ar.Var("Host", *pScript);
		SerializeScript(ar, pScript->GetObject()->GetObject(), aLinks);
	}
}

template <class F> void cLuxScriptState::ForEachBlock(cLuxMap *apMap, bool abWholeGame, cLinks &aLinks, F aFunc)
{
	cLuxBase *pBase = Interface<cLuxBase>::Get();
	cLuxPlayer *pPlayer = pBase->mpPlayer;

	aFunc("EntityVars", [&](cLuxStateArchive &ar) { SerializeEntityVars(ar, aLinks); });
	aFunc("World", [&](cLuxStateArchive &ar) { SerializeWorld(ar, apMap); });
	aFunc("Map", [&](cLuxStateArchive &ar) {
		SerializeMap(ar, apMap);
		if(cSqScript *pScript = dynamic_cast<cSqScript*>(apMap->mpScript.Get())) SerializeScript(ar, pScript->GetScriptObject(), aLinks);
	});
	if(abWholeGame == false) return;

	aFunc("ToneMap", [&](cLuxStateArchive &ar) {
		auto *pToneMap = static_cast<cPostEffect_ToneMap*>(pBase->mpMapHandler->GetPostEffect_ToneMap());
		cPostEffect_ToneMap::ScriptParams params = pToneMap->GetScriptParams();
		ar.Var("Params", params);
		if(ar.IsLoading()) pToneMap->SetScriptParams(params);
	});
	aFunc("GlobalVars", [&](cLuxStateArchive &ar) { SerializeValues(ar, hpl3script::AllGlobalVars(), aLinks); });
	aFunc("Player", [&](cLuxStateArchive &ar) {
		pPlayer->SerializeState(ar);
		if(pPlayer->mpScriptPlayer) SerializeScript(ar, pPlayer->mpScriptPlayer->GetObject(), aLinks);
	});
	for(auto &it : pPlayer->m_mapScriptStates)
		aFunc("PlayerState/" + it.second->GetName(), [&](cLuxStateArchive &ar) { SerializeScript(ar, it.second->GetScript()->GetObject(), aLinks); });
	for(auto &it : pPlayer->m_mapScriptMoveStates)
		aFunc("MoveState/" + it.second->GetName(), [&](cLuxStateArchive &ar) {
			it.second->SerializeState(ar);
			SerializeScript(ar, it.second->GetScript()->GetObject(), aLinks);
		});
	for(auto &it : cLuxUserModule::GetAll())
	{
		// "Save and exit" saves with the menu open, and it must not come back with the game.
		if(it.second->GetName() == "MenuHandler") continue;
		aFunc("Module/" + it.second->GetName(), [&](cLuxStateArchive &ar) {
			it.second->SerializeState(ar);
			// Older saves can hold a hint with no display time, which would block every later one.
			if(ar.IsLoading() && it.second->GetName() == "HintHandler")
			{
				const std::string *pTime = ar.Get("Script.mCurrentHint.mfTimeToDisplay");
				if(pTime && *pTime == "0") ar.Set("Script.mCurrentHint.mlID", "-1");
			}
			SerializeScript(ar, it.second->GetScriptInstance(), aLinks);
		});
	}
	for(auto &it : cLuxScriptEffect::GetAll())
		aFunc("Effect/" + it.second->GetName(), [&](cLuxStateArchive &ar) {
			bool bActive = it.second->IsActive();
			ar.Var("Active", bActive);
			it.second->SetActive(bActive);
			SerializeScript(ar, it.second->GetScriptInstance(), aLinks);
		});
	aFunc("Gui", [&](cLuxStateArchive &ar) { gpGuiHandler->SerializeState(ar); });
	aFunc("Voice", [&](cLuxStateArchive &ar) { pBase->mpVoiceHandler->SerializeState(ar); });
	aFunc("Dialog", [&](cLuxStateArchive &ar) { pBase->mpDialogHandler->SerializeState(ar); });
}

void cLuxScriptState::Save(cLuxMap *apMap, bool abWholeGame, tLuxSavedStateList &alstOut)
{
	cLinks links(apMap, NULL);
	auto add = [&](const tString &asName, const cLuxStateArchive &aArchive) {
		cLuxSavedState state;
		state.msName = asName;
		state.msData = aArchive.ToString();
		alstOut.push_back(state);
	};

	for(iLuxEntity *pEntity : apMap->GetEntities())
	{
		if(pEntity->GetDestroyMe()) continue;
		cLuxStateArchive ar;
		tString sName = pEntity->GetName();
		int lType = pEntity->GetEntityType();
		ar.Var("Name", sName);
		ar.Var("Type", lType);
		if(abWholeGame || pEntity->GetFullGameSave()) SerializeEntity(ar, pEntity, links);
		add("Entity/" + cString::ToString(pEntity->GetID()), ar);
	}
	ForEachBlock(apMap, abWholeGame, links, [&](const tString &asName, auto aSerialize) {
		cLuxStateArchive ar;
		aSerialize(ar);
		add(asName, ar);
	});
}

cLuxScriptState::cLuxScriptState(tLuxSavedStateList &alstStates)
{
	for(cLuxSavedState &state : alstStates)
	{
		m_mapBlocks[state.msName] = state.msData;
		if(state.msName.compare(0, 7, "Entity/") != 0) continue;

		cLuxStateArchive ar(state.msData);
		cEntityName &entity = m_mapEntities[cString::ToInt(state.msName.c_str()+7, -1)];
		ar.Var("Name", entity.msName);
		ar.Var("Type", entity.mlType);
	}
}

cLuxScriptState::~cLuxScriptState() = default;

iLuxEntity* cLuxScriptState::FindEntity(cLuxMap *apMap, int alSavedId) const
{
	auto it = m_mapEntities.find(alSavedId);
	if(it == m_mapEntities.end()) return NULL;
	auto matches = [&](iLuxEntity *e) {
		return e && e->GetDestroyMe() == false && e->GetName() == it->second.msName && e->GetEntityType() == it->second.mlType;
	};
	iLuxEntity *pEntity = apMap->GetEntityByID(alSavedId);
	if(matches(pEntity)) return pEntity;
	// The map file was changed after the game was saved.
	pEntity = apMap->GetEntityByName(it->second.msName);
	if(matches(pEntity)==false) return NULL;
	// Names are not unique (a tool makes two hud objects): one that is another saved
	// entity must not stand in for this one, or this one is never created again.
	auto own = m_mapEntities.find(pEntity->GetID());
	if(own != m_mapEntities.end() && own->second.msName == pEntity->GetName() && own->second.mlType == pEntity->GetEntityType()) return NULL;
	return pEntity;
}

void cLuxScriptState::DestroyMissingEntities(cLuxMap *apMap)
{
	std::set<iLuxEntity*> setFound;
	for(auto &it : m_mapEntities) setFound.insert(FindEntity(apMap, it.first));
	const tLuxEntityList lstEntities = apMap->GetEntities();
	for(iLuxEntity *pEntity : lstEntities)
		if(setFound.count(pEntity) == 0) apMap->DestroyEntity(pEntity);
	apMap->UpdateToBeDesotroyedEntities(false);
}

void cLuxScriptState::LoadGlobalStrings()
{
	auto it = m_mapBlocks.find("GlobalVars");
	if(it == m_mapBlocks.end()) return;
	cLuxStateArchive ar(it->second);
	std::vector<tString> vNames;
	ar.Var("Names", vNames);
	for(size_t i=0; i<vNames.size(); ++i)
	{
		cLuxStateArchive::cScope scope(ar, std::to_string(i));
		ar.Var("s", hpl3script::AllGlobalVars()[vNames[i]].s);
	}
}

void cLuxScriptState::LoadExplorationMode()
{
	bool bActive = false; // saves from before this was stored
	auto it = m_mapBlocks.find("Player");
	if(it != m_mapBlocks.end())
	{
		cLuxStateArchive ar(it->second);
		ar.Var("ExplorationMode", bActive);
	}
	Interface<cLuxBase>::Get()->mpPlayer->SetExplorationMode(bActive);
}

void cLuxScriptState::LoadAll(cLuxMap *apMap, bool abWholeGame)
{
	cLinks links(apMap, this);
	auto report = [](const tString &asBlock, const cLuxStateArchive &aArchive) {
		for(const tString &sName : aArchive.GetUnusedNames())
			HPL_Warning("Game", false, "Saved value '%s' of '%s' is not used any more", sName.c_str(), asBlock.c_str());
	};

	for(auto &it : m_mapEntities)
	{
		iLuxEntity *pEntity = FindEntity(apMap, it.first);
		if(pEntity == NULL)
		{
			HPL_Warning("Game", false, "Saved entity '%s' (id %d) could not be restored", it.second.msName.c_str(), it.first);
			continue;
		}
		cLuxStateArchive ar(m_mapBlocks["Entity/" + cString::ToString(it.first)]);
		tString sName;
		int lType;
		ar.Var("Name", sName);
		ar.Var("Type", lType);
		if(ar.Get("Active") == NULL) continue; // only listed
		SerializeEntity(ar, pEntity, links);
		report(it.second.msName, ar);
	}
	ForEachBlock(apMap, abWholeGame, links, [&](const tString &asName, auto aSerialize) {
		auto it = m_mapBlocks.find(asName);
		if(it == m_mapBlocks.end()) return;
		cLuxStateArchive ar(it->second);
		aSerialize(ar);
		report(asName, ar);
	});
}

//////////////////////////////////////////////////////////////////////////
// MAP TRANSFER
//////////////////////////////////////////////////////////////////////////

static std::vector<iLuxProp*> GetPropsInArea(cLuxMap *apMap, iLuxArea *apArea)
{
	cBoundingVolume *pAreaBV = apArea->GetBody()->GetBoundingVolume();
	std::vector<iLuxProp*> vProps;
	for(iLuxEntity *pEntity : apMap->GetEntities())
	{
		if(pEntity->GetEntityType() != eLuxEntityType_Prop || pEntity->GetDestroyMe()) continue;
		cBoundingVolume *pBV = pEntity->GetMeshEntity() ? pEntity->GetMeshEntity()->GetBoundingVolume() :
							   pEntity->GetBodyNum() > 0 ? pEntity->GetBody(0)->GetBoundingVolume() : NULL;
		if(pBV && cMath::CheckAABBIntersection(pAreaBV->GetMin(), pAreaBV->GetMax(), pBV->GetMin(), pBV->GetMax()))
			vProps.push_back(static_cast<iLuxProp*>(pEntity));
	}
	return vProps;
}

// Retail cLuxMapHandler::MapTransferData, 0x100166a60 (OS X).
void cLuxScriptState::TransferProps(cLuxMap *apFrom, iLuxArea *apFromArea, cLuxMap *apTo, iLuxArea *apToArea, const cMatrixf &a_mtxOldToNew)
{
	const std::vector<iLuxProp*> vTargets = GetPropsInArea(apTo, apToArea);
	std::vector<std::pair<iLuxProp*, iLuxProp*>> vPairs;
	for(iLuxProp *pFrom : GetPropsInArea(apFrom, apFromArea))
	{
		if(pFrom->GetAllowMapTransfer() == false) continue;

		auto it = std::find_if(vTargets.begin(), vTargets.end(), [&](iLuxProp *p) { return p->GetName() == pFrom->GetName(); });
		iLuxProp *pTo = it != vTargets.end() ? *it : NULL;
		if(pTo && cString::ToLowerCase(pTo->GetFileName()) != cString::ToLowerCase(pFrom->GetFileName())) continue; // only shares the name
		if(pTo == NULL && pFrom->IsActive())
		{
			apTo->ResetLatestEntity();
			apTo->CreateEntity(pFrom->GetName(), pFrom->GetFileName(), cMath::MatrixMul(a_mtxOldToNew, pFrom->GetOnLoadTransform()), pFrom->GetOnLoadScale());
			iLuxEntity *pNew = apTo->GetLatestEntity();
			if(pNew && pNew->GetEntityType() == eLuxEntityType_Prop) pTo = static_cast<iLuxProp*>(pNew);
		}
		if(pTo) vPairs.emplace_back(pFrom, pTo);
	}

	// Scripts refer to entities by id. Listing the old ids with their names finds the same ones in the new map.
	tLuxSavedStateList lstNames;
	for(iLuxEntity *pEntity : apFrom->GetEntities())
	{
		cLuxStateArchive ar;
		tString sName = pEntity->GetName();
		int lType = pEntity->GetEntityType();
		ar.Var("Name", sName);
		ar.Var("Type", lType);
		cLuxSavedState state;
		state.msName = "Entity/" + cString::ToString(pEntity->GetID());
		state.msData = ar.ToString();
		lstNames.push_back(state);
	}
	cLuxScriptState names(lstNames);
	cLinks fromLinks(apFrom, NULL), toLinks(apTo, &names);

	for(auto &pair : vPairs)
	{
		pair.first->TransferTo(pair.second, a_mtxOldToNew);

		cLuxStateArchive saved;
		SerializeEntity(saved, pair.first, fromLinks);
		cLuxStateArchive loaded(saved.ToString());
		SerializeEntity(loaded, pair.second, toLinks);
	}
	HPL_Info("Game", "Transferred %d props through '%s'", (int)vPairs.size(), apFromArea->GetName().c_str());
}
