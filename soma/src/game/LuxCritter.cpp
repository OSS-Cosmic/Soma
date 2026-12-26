#include "LuxCritter.h"
#include "LuxCritterMath.h"

#include "Hpl3ScriptHelpers.h"
#include "LuxEntityScript.h"
#include "LuxMap.h"
#include "LuxMapHelper.h"
#include "LuxPlayer.h"
#include "impl/Reflection.h"
#include "physics/CharacterBody.h"
#include "scriptarray.h"

#include <algorithm>
#include <map>
#include <memory>

// Ported from the retail Linux binary (symbols kept): cLuxCritter 0x9f6ee0 -
// 0xa16bc0, cLuxCritterGroup 0x9f75b0, cLuxCritterRayCallback 0x9f7cc0,
// cLuxBackboneTail 0x9ecb00. Retail queues its rays (DelayedCastRay) and gets
// the result a frame later; here they are cast directly.

namespace {

const float kEpsilon = 0.0001f;
const size_t kDirHistorySize = 20;
const size_t kNormalHistorySize = 6;
// Script calls never see more than this, so a critter coming back from being
// disabled does not get one huge step.
const float kMaxScriptStep = 0.1f;

cVector3f SafeNormalize(const cVector3f& avVec)
{
	const float fLength = avVec.Length();
	return fLength > 1e-8f ? avVec / fLength : avVec;
}

cMatrixf RotationOnly(const cMatrixf& a_mtx)
{
	cMatrixf mtxRot = a_mtx.GetRotation();
	const float fScale = cMath::MatrixMul3x3(mtxRot, cVector3f(1,0,0)).Length();
	if(fScale > 1e-8f)
		for(int i=0; i<3; ++i) for(int j=0; j<3; ++j) mtxRot.m[i][j] /= fScale;
	return mtxRot;
}

/** Sets the world matrix of an entity that may hang under a body. */
void SetWorldMatrix(iEntity3D *apEntity, const cMatrixf& a_mtxWorld)
{
	iEntity3D *pParent = apEntity->GetEntityParent();
	if(pParent) apEntity->SetMatrix(cMath::MatrixMul(cMath::MatrixInverse(pParent->GetWorldMatrix()), a_mtxWorld));
	else		apEntity->SetMatrix(a_mtxWorld);
}

class cCritterRayCallback : public iPhysicsRayCallback
{
public:
	bool BeforeIntersect(iPhysicsBody *apBody) { return apBody->GetCollide() && apBody->IsCharacter()==false; }
	bool OnIntersect(iPhysicsBody *apBody, cPhysicsRayParams *apParams)
	{
		if(apParams->mfT < 0 || apParams->mfT > mfT) return true;
		mbHit = true;
		mfT = apParams->mfT;
		mvNormal = apParams->mvNormal;
		mvPoint = apParams->mvPoint;
		return true;
	}

	bool mbHit = false;
	float mfT = 1.0001f;
	cVector3f mvNormal = 0;
	cVector3f mvPoint = 0;
};

// Groups live as long as they have members.
typedef std::map<std::pair<cLuxMap*, tString>, std::unique_ptr<cLuxCritterGroup>> tCritterGroupMap;
tCritterGroupMap& CritterGroups()
{
	static tCritterGroupMap groups;
	return groups;
}

cQuaternion QuaternionFromAngles(const cVector3f& avAngles, eEulerRotationOrder aOrder)
{
	return cMath::MatrixToQuaternion(cMath::MatrixRotate(avAngles, aOrder));
}

cQuaternion QuaternionConjugate(const cQuaternion& aq)
{
	return cQuaternion(aq.w, -aq.v.x, -aq.v.y, -aq.v.z);
}

cQuaternion QuaternionNlerp(float afT, const cQuaternion& aqA, const cQuaternion& aqB)
{
	const float fDot = aqA.w*aqB.w + aqA.v.x*aqB.v.x + aqA.v.y*aqB.v.y + aqA.v.z*aqB.v.z;
	const float fB = fDot < 0 ? -afT : afT;
	cQuaternion qOut(aqA.w*(1-afT) + aqB.w*fB, aqA.v.x*(1-afT) + aqB.v.x*fB,
					 aqA.v.y*(1-afT) + aqB.v.y*fB, aqA.v.z*(1-afT) + aqB.v.z*fB);
	qOut.Normalize();
	return qOut;
}

} // namespace

cLuxCritter* LuxToCritter(iLuxEntity *apEntity)
{
	return dynamic_cast<cLuxCritter*>(apEntity);
}

//////////////////////////////////////////////////////////////////////////
// GROUP
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxCritterGroup::cLuxCritterGroup(const tString& asName, cLuxMap *apMap, iLuxEntity *apCenterEntity)
	: msName(asName), mpMap(apMap), mlCenterEntityID(apCenterEntity ? apCenterEntity->GetID() : -1)
{
}

iLuxEntity* cLuxCritterGroup::GetCenterEntity()
{
	return mlCenterEntityID < 0 ? NULL : mpMap->GetEntityByID(mlCenterEntityID);
}

const cVector3f& cLuxCritterGroup::GetGroupCenter()
{
	// Once per frame for the whole group.
	const double fTime = Interface<cLuxBase>::Get()->mpEngine->GetGameTime();
	if(fTime == mfCenterTime) return mvCenter;
	mfCenterTime = fTime;

	mvCenter = 0;
	for(cLuxCritter *pCritter : mvCritters) mvCenter += pCritter->GetPosition();
	if(mvCritters.empty()==false) mvCenter = mvCenter / (float)mvCritters.size();
	return mvCenter;
}

//////////////////////////////////////////////////////////////////////////
// LOADER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxCritterLoader::cLuxCritterLoader(const tString& asName, const tString& asScriptFile, const tString& asScriptClass, bool abForceFullGameSave)
	: cLuxPropLoader_Script(asName, asScriptFile, asScriptClass, "cLuxCritter", abForceFullGameSave)
{
}

iLuxProp *cLuxCritterLoader::CreateProp(const tString& asName, int alID, cLuxMap *apMap)
{
	return hplNew(cLuxCritter, (asName, alID, apMap));
}

void cLuxCritterLoader::LoadVariables(iLuxProp *apProp, tinyxml2::XMLElement *apRootElem)
{
	cLuxPropLoader_Script::LoadVariables(apProp, apRootElem);

	cLuxCritter *pCritter = static_cast<cLuxCritter*>(apProp);
	pCritter->mfMaxEnabledDistance = GetVarFloat("MaxEnabledDistance", 0);
	pCritter->mfMaxAnimationDistance = GetVarFloat("MaxAnimationDistance", 10);
	pCritter->mvMeshRotationOffset = cMath::Vector3ToRad(GetVarVector3f("MeshRotationOffset", 0));
}

void cLuxCritterLoader::LoadInstanceVariables(iLuxProp *apProp, cResourceVarsObject *apInstanceVars)
{
	cLuxPropLoader_Script::LoadInstanceVariables(apProp, apInstanceVars);

	cLuxCritter *pCritter = static_cast<cLuxCritter*>(apProp);
	pCritter->msGroupEntityName = apInstanceVars->GetVarString("GroupEntityName", "");
	pCritter->mbDisableAtMaxDistance = apInstanceVars->GetVarBool("DisableAtMaxDistance", false);
}

//////////////////////////////////////////////////////////////////////////
// CRITTER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxCritter::cLuxCritter(const tString &asName, int alID, cLuxMap *apMap) : cLuxProp_Script(asName, alID, apMap)
{
	mvDirHistory.resize(kDirHistorySize, cVector3f(0));
	mvNormalHistory.resize(kNormalHistorySize, cVector3f(0));
}

cLuxCritter::~cLuxCritter()
{
	LeaveGroup();
}

void cLuxCritter::BeforePropDestruction()
{
	LeaveGroup();
	super_class::BeforePropDestruction();
}

//-----------------------------------------------------------------------

void cLuxCritter::OnSetupAfterLoad(cWorld *apWorld)
{
	super_class::OnSetupAfterLoad(apWorld);
	if(mpMeshEntity==NULL) return;

	iPhysicsBody *pBody = mvBodies.empty() ? NULL : GetMainBody();
	const cMatrixf mtxMesh = mpMeshEntity->GetWorldMatrix();

	//////////////////////////
	// Start orientation: from the body (or the mesh) as placed in the map.
	const cMatrixf mtxStartRot = RotationOnly(pBody ? pBody->GetWorldMatrix() : mtxMesh);
	mvGroundNormal = SafeNormalize(cMath::MatrixMul3x3(mtxStartRot, cVector3f(0,1,0)));
	mvForward = SafeNormalize(cMath::MatrixMul3x3(mtxStartRot, cVector3f(0,0,1)));
	luxcritter::AnglesFromDir(mvForward.x, mvForward.y, mvForward.z, mvAngles.x, mvAngles.y);
	mvAngles.z = 0;
	const cVector3f vStartPos = pBody ? pBody->GetWorldPosition() : mtxMesh.GetTranslation();

	//////////////////////////
	// Critters move by position only: their bodies keep no rotation and do
	// not collide (retail clears the collide flags the same way).
	for(iPhysicsBody *pCritterBody : mvBodies)
	{
		pCritterBody->SetCollide(false);
		pCritterBody->SetCollideCharacter(false);
		pCritterBody->SetCollideFlags(mpMap->GetCollideFlag("+critter"));
	}

	//////////////////////////
	// Where the mesh sits relative to position * orientation.
	cMatrixf mtxBase = cMath::MatrixRotate(mvAngles, eEulerRotationOrder_XYZ);
	mtxBase.SetTranslation(vStartPos);
	m_mtxMeshOffset = cMath::MatrixMul(cMath::MatrixInverse(mtxBase), mtxMesh);
	if(mvMeshRotationOffset != cVector3f(0))
		m_mtxMeshOffset = cMath::MatrixMul(m_mtxMeshOffset, cMath::MatrixRotate(mvMeshRotationOffset, eEulerRotationOrder_XYZ));
	m_mtxMeshOffsetRot = RotationOnly(m_mtxMeshOffset);

	const cMatrixf mtxInvMesh = cMath::MatrixInverse(mtxMesh);
	mvSubMeshOffsets.clear();
	if(mpMeshEntity->GetMesh()->GetSkeleton()==NULL)
		for(int i=0; i<mpMeshEntity->GetSubMeshEntityNum(); ++i)
			mvSubMeshOffsets.push_back(cMath::MatrixMul(mtxInvMesh, mpMeshEntity->GetSubMeshEntity(i)->GetWorldMatrix()));

	if(pBody) pBody->SetMatrix(cMath::MatrixTranslate(vStartPos));

	if(mpMeshEntity->GetAnimationStateNum() > 0) mpMeshEntity->Play(0, true, true);
}

//-----------------------------------------------------------------------

void cLuxCritter::AfterWorldLoad()
{
	super_class::AfterWorldLoad();
	if(msGroupEntityName != "") SetGroup(msGroupEntityName);
}

//-----------------------------------------------------------------------

cVector3f cLuxCritter::GetPosition()
{
	if(mvBodies.empty()==false) return GetMainBody()->GetWorldPosition();
	return mpMeshEntity ? cMath::MatrixMul(mpMeshEntity->GetWorldMatrix(), cMath::MatrixInverse(m_mtxMeshOffset).GetTranslation()) : cVector3f(0);
}

void cLuxCritter::SetPosition(const cVector3f& avPos)
{
	if(mvBodies.empty()==false) GetMainBody()->SetPosition(avPos);
}

float cLuxCritter::GetDistanceToPlayerSqr()
{
	iCharacterBody *pPlayerBody = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody();
	return pPlayerBody ? (pPlayerBody->GetPosition() - GetPosition()).SqrLength() : 1e12f;
}

float cLuxCritter::GetDistanceToPlayer(bool abPlanar)
{
	iCharacterBody *pPlayerBody = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody();
	return pPlayerBody ? GetDistanceToPos(pPlayerBody->GetPosition(), abPlanar) : 1e6f;
}

float cLuxCritter::GetDistanceToPos(const cVector3f& avPos, bool abPlanar)
{
	cVector3f vDelta = avPos - GetPosition();
	if(abPlanar) vDelta.y = 0;
	return vDelta.Length();
}

bool cLuxCritter::IsFarFromPlayer()
{
	const float fHalf = mfMaxEnabledDistance * 0.5f;
	return GetDistanceToPlayerSqr() > fHalf*fHalf;
}

cVector3f cLuxCritter::RemoveGroundComponent(const cVector3f& avVec)
{
	if(mbIsFlying) return avVec;
	return avVec - mvGroundNormal * cMath::Vector3Dot(mvGroundNormal, avVec);
}

bool cLuxCritter::CastRay(const cVector3f& avStart, const cVector3f& avEnd, float *apT, cVector3f *apNormal, cVector3f *apPoint)
{
	cCritterRayCallback callback;
	mpMap->GetPhysicsWorld()->CastRay(&callback, avStart, avEnd, true, true, true, true);
	if(callback.mbHit==false) return false;
	if(apT) *apT = callback.mfT;
	if(apNormal) *apNormal = callback.mvNormal;
	if(apPoint) *apPoint = callback.mvPoint;
	return true;
}

//-----------------------------------------------------------------------

void cLuxCritter::LeaveGroup()
{
	if(mpGroup==NULL) return;
	cLuxCritterGroup *pGroup = mpGroup;
	mpGroup = NULL;

	std::vector<cLuxCritter*>& vCritters = pGroup->mvCritters;
	vCritters.erase(std::remove(vCritters.begin(), vCritters.end(), this), vCritters.end());
	if(vCritters.empty()) CritterGroups().erase(std::make_pair(pGroup->mpMap, pGroup->msName));
}

void cLuxCritter::SetGroup(const tString& asEntityName)
{
	iLuxEntity *pEntity = mpMap->GetEntityByName(asEntityName);
	if(pEntity==NULL)
	{
		HPL_Error("Game", false, "Could not find group entity '%s' for critter '%s'", asEntityName.c_str(), msName.c_str());
		return;
	}
	SetGroup(pEntity);
}

void cLuxCritter::SetGroup(iLuxEntity *apEntity)
{
	if(apEntity==NULL) return;
	LeaveGroup();

	// The group is named after its center entity.
	std::unique_ptr<cLuxCritterGroup>& pGroup = CritterGroups()[std::make_pair(mpMap, apEntity->GetName())];
	if(!pGroup) pGroup.reset(new cLuxCritterGroup(apEntity->GetName(), mpMap, apEntity));
	mpGroup = pGroup.get();
	mpGroup->mvCritters.push_back(this);
}

//////////////////////////////////////////////////////////////////////////
// STEERING (script)
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cVector3f cLuxCritter::Move_GetWanderAdd2D(float afLength, float afRadius, float afTimeStep)
{
	afTimeStep = cMath::Min(afTimeStep, kMaxScriptStep);
	// A point on a circle (around the ground normal) ahead of the critter.
	const cVector3f vForward = mvForward - mvGroundNormal * cMath::Vector3Dot(mvGroundNormal, mvForward);
	cQuaternion qRot;
	qRot.FromAngleAxis(cMath::RandRectf(0, k2Pif), mvGroundNormal);
	const cVector3f vCirclePos = cMath::MatrixMul(cMath::MatrixQuaternion(qRot), cVector3f(afRadius, 0, 0));
	return (vForward * afLength + vCirclePos) * afTimeStep;
}

cVector3f cLuxCritter::Move_GetWanderAdd3D(float afLength, float afRadius, float afTimeStep)
{
	afTimeStep = cMath::Min(afTimeStep, kMaxScriptStep);
	const cVector3f vSpherePos = cMath::Vector3SphereSurfacePoint(cMath::RandRectVector2f(cVector2f(0,0), cVector2f(1,1)), afRadius);
	return (mvForward * afLength + vSpherePos) * afTimeStep;
}

cVector3f cLuxCritter::Move_GetTowardPosAdd(const cVector3f& avPos, bool abNormalize, float afTimeStep)
{
	afTimeStep = cMath::Min(afTimeStep, kMaxScriptStep);
	const cVector3f vDelta = RemoveGroundComponent(avPos - GetPosition());
	return abNormalize ? SafeNormalize(vDelta) : vDelta * afTimeStep;
}

cVector3f cLuxCritter::Move_GetTowardPlayerAdd(bool abNormalize, float afTimeStep)
{
	iCharacterBody *pPlayerBody = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody();
	return pPlayerBody ? Move_GetTowardPosAdd(pPlayerBody->GetPosition(), abNormalize, afTimeStep) : cVector3f(0);
}

cVector3f cLuxCritter::Move_GetTowardCenterAdd(float afTimeStep)
{
	iLuxEntity *pCenter = mpGroup ? mpGroup->GetCenterEntity() : NULL;
	if(pCenter==NULL || pCenter->GetAttachEntity()==NULL) return 0;
	return Move_GetTowardPosAdd(pCenter->GetAttachEntity()->GetWorldPosition(), false, afTimeStep);
}

cVector3f cLuxCritter::Move_GetFlockingAdd(float afCenterMul, float afCenterYMul, float afSeparationMul, float afAlignmentMul,
										   float afCohesionMul, int alMaxMemberChecks, float afTimeStep)
{
	if(mpGroup==NULL) return 0;
	afTimeStep = cMath::Min(afTimeStep, kMaxScriptStep);

	const cVector3f vPos = GetPosition();
	cVector3f vAdd = 0;

	////////////////////////////
	// Towards the group's center entity
	iLuxEntity *pCenter = mpGroup->GetCenterEntity();
	if(pCenter && pCenter->GetAttachEntity())
	{
		vAdd = (pCenter->GetAttachEntity()->GetWorldPosition() - vPos) * afCenterMul;
		vAdd.y *= afCenterYMul;
	}

	////////////////////////////
	// Separation from, and velocity of, the next members after this one
	const std::vector<cLuxCritter*>& vCritters = mpGroup->mvCritters;
	const int lSize = (int)vCritters.size();
	if(alMaxMemberChecks <= 0) alMaxMemberChecks = lSize;
	const int lChecks = alMaxMemberChecks < lSize ? alMaxMemberChecks : lSize - 1;

	int lIndex = (int)(std::find(vCritters.begin(), vCritters.end(), this) - vCritters.begin());
	// Retail keeps the last checked member's velocity, not the sum.
	cVector3f vOtherVel = 0;
	for(int i=0; i<lChecks; ++i)
	{
		if(++lIndex >= lSize) lIndex = 0;
		cLuxCritter *pOther = vCritters[lIndex];
		if(pOther == this || pOther->IsActive()==false) continue;

		const cVector3f vDelta = vPos - pOther->GetPosition();
		cVector3f vSeparation;
		luxcritter::SeparationTerm(vDelta.v, afSeparationMul, vSeparation.v);
		vAdd += vSeparation;
		vOtherVel = pOther->mvWantedVel;
	}
	const cVector3f vAverageVel = lChecks > 0 ? vOtherVel / (float)lChecks : mvWantedVel;

	if(afAlignmentMul != 0) vAdd += (vAverageVel - mvWantedVel) * afAlignmentMul;
	if(afCohesionMul != 0)  vAdd += (mpGroup->GetGroupCenter() - vPos) * afCohesionMul;

	return RemoveGroundComponent(vAdd) * afTimeStep;
}

cVector3f cLuxCritter::Move_GetTowardsGroundAdd(float afMaxHeight, float afTimeStep)
{
	////////////////////////////
	// Ground distance, checked more seldom far from the player
	if(mfGroundCheckCount > 0)
	{
		mfGroundCheckCount -= afTimeStep;
	}
	else
	{
		mfGroundCheckCount = IsFarFromPlayer() ? cMath::RandRectf(0.4f, 0.5f) : cMath::RandRectf(0.2f, 0.3f);

		const cVector3f vStart = GetPosition();
		float fHalfHeight = 0;
		if(mvBodies.empty()==false && GetMainBody()->GetBoundingVolume())
			fHalfHeight = GetMainBody()->GetBoundingVolume()->GetSize().y * 0.5f;
		const float fLength = fHalfHeight + afMaxHeight;
		const cVector3f vEnd = mbCanRunOnWalls ? vStart - mvGroundNormal * fLength : vStart - cVector3f(0, fLength, 0);

		float fT = 0;
		mfGroundDistance = CastRay(vStart, vEnd, &fT, NULL, NULL) ? fT * fLength : -1.0f;
	}

	if(mfGroundDistance < 0) return 0;
	return mbCanRunOnWalls ? mvGroundNormal * -mfGroundDistance : cVector3f(0, -mfGroundDistance, 0);
}

cVector3f cLuxCritter::Move_GetWallAvoidAdd(float afDistanceForward, float afTimeStep)
{
	const cVector3f vDir = SafeNormalize(mvWantedVel);

	////////////////////////////
	// Ray along the velocity
	if(mfWallAvoidCount > 0)
	{
		mfWallAvoidCount -= afTimeStep;
	}
	else
	{
		mfWallAvoidCount = IsFarFromPlayer() ? cMath::RandRectf(0.1f, 0.15f) : cMath::RandRectf(0.05f, 0.075f);

		const cVector3f vStart = GetPosition();
		mbWallAvoidDetected = CastRay(vStart, vStart + vDir * afDistanceForward, NULL, &mvWallAvoidNormal, &mvWallAvoidPosition);
	}

	if(mbWallAvoidDetected==false) return 0;

	////////////////////////////
	// Bounce off the wall, harder the closer it is
	const float fDistance = cMath::Max((mvWallAvoidPosition - GetPosition()).Length(), 0.05f);
	return cMath::Vector3Reflect(vDir, mvWallAvoidNormal) / fDistance;
}

cVector3f cLuxCritter::Move_GetStopAdd(float afAmount, float afTimeStep)
{
	return mvWantedVel * (cMath::Min(afTimeStep, kMaxScriptStep) * -afAmount);
}

void cLuxCritter::Move_ChangeMaxSpeed(float afGoal, float afAcc, float afTimeStep)
{
	mfMaxVelocity = luxcritter::ChangeMaxSpeed(mfMaxVelocity, afGoal, afAcc, cMath::Min(afTimeStep, kMaxScriptStep));
}

cVector3f cLuxCritter::Move_Normalize(const cVector3f& avVec)
{
	return avVec / (avVec.Length() + kEpsilon);
}

//////////////////////////////////////////////////////////////////////////
// UPDATE
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxCritter::UpdatePropSpecific(float afTimeStep)
{
	super_class::UpdatePropSpecific(afTimeStep);
	if(mpMeshEntity==NULL) return;

	UpdateEnabled(afTimeStep);
	if(mbDisabledByDistance) return;

	UpdateMovement(afTimeStep);
	UpdateMesh(afTimeStep);

	// Animation only near the player.
	if(GetDistanceToPlayerSqr() < mfMaxAnimationDistance*mfMaxAnimationDistance)
		UpdateAnimation(afTimeStep);
}

//-----------------------------------------------------------------------

void cLuxCritter::UpdateEnabled(float afTimeStep)
{
	const bool bDisable = mbDisableAtMaxDistance && mfMaxEnabledDistance > 0 &&
						  GetDistanceToPlayerSqr() > mfMaxEnabledDistance*mfMaxEnabledDistance;
	if(bDisable != mbDisabledByDistance)
	{
		mbDisabledByDistance = bDisable;
		mpMeshEntity->SetVisible(bDisable==false);
	}

	// The script steers 30 times a second near the player, 15 far away and
	// not at all while disabled.
	if(mpScriptComponent)
		mpScriptComponent->SetVariableUpdateRate(mbDisabledByDistance ? 1e30f : (IsFarFromPlayer() ? 1.0f/15.0f : 1.0f/30.0f));
}

//-----------------------------------------------------------------------

void cLuxCritter::UpdateMovement(float afTimeStep)
{
	luxcritter::ClampLength(mvWantedVel.v, mfMaxVelocity);
	luxcritter::ClampLength(mvGravityVel.v, mfMaxGravityVelocity);

	if(mvWantedVel.SqrLength() > kEpsilon)
	{
		const cVector3f vDir = SafeNormalize(mvWantedVel);

		////////////////////////////
		// Heading: average of the last directions
		mvDirHistory[mlDirIndex] = vDir;
		if(mlDirCount < mvDirHistory.size()) ++mlDirCount;
		if(++mlDirIndex >= mvDirHistory.size()) mlDirIndex = 0;

		cVector3f vAverage = 0;
		for(size_t i=0; i<mlDirCount; ++i) vAverage += mvDirHistory[i];
		vAverage = vAverage / (float)mlDirCount;
		if(mfForwardRotationYOffset != 0)
			vAverage = cMath::MatrixMul(cMath::MatrixRotateY(mfForwardRotationYOffset), vAverage);

		////////////////////////////
		// Turn towards it (pitch only when flying)
		cVector3f vGoalAngles = 0;
		luxcritter::AnglesFromDir(vAverage.x, vAverage.y, vAverage.z, vGoalAngles.x, vGoalAngles.y);

		mvAngles.y += cMath::Clamp(cMath::GetAngleDistanceRad(mvAngles.y, vGoalAngles.y) * mfTurnSpeedMul,
								   -mfMaxTurnSpeed, mfMaxTurnSpeed) * afTimeStep;
		if(mbIsFlying)
			mvAngles.x += cMath::Clamp(cMath::GetAngleDistanceRad(mvAngles.x, vGoalAngles.x) * mfTurnSpeedMul,
									   -mfMaxTurnSpeed, mfMaxTurnSpeed) * afTimeStep;

		mvForward = cMath::MatrixMul(cMath::MatrixRotate(mvAngles, eEulerRotationOrder_XYZ), cVector3f(0,0,1));
		if(mfForwardRotationYOffset != 0)
			mvForward = cMath::MatrixMul(cMath::MatrixRotateY(-mfForwardRotationYOffset), mvForward);

		// Full speed only when facing the wanted direction.
		mfSpeed = mvWantedVel.Length() * (cMath::Vector3Dot(mvForward, vDir) * 0.5f + 0.5f);
	}
	else
	{
		mlDirCount = 0;
		mlDirIndex = 0;
		mfSpeed = 0;
	}

	const cVector3f vVelAdd = mvForward * (mfSpeed * afTimeStep);
	const cVector3f vGravityAdd = mvGravityVel * afTimeStep;

	const bool bHasShape = mvBodies.empty()==false && GetMainBody()->GetShape();
	if(mbTestCollision && (mbUseRayCollision || bHasShape==false))	DoRayCollision(vVelAdd, vGravityAdd);
	else if(mbTestCollision)	DoShapeCollision(vVelAdd, vGravityAdd);
	else						SetPosition(GetPosition() + vVelAdd + vGravityAdd);
}

//-----------------------------------------------------------------------

void cLuxCritter::DoRayCollision(const cVector3f& avVelAdd, const cVector3f& avGravityAdd)
{
	float fRadius = 0;
	if(mvBodies.empty()==false && GetMainBody()->GetShape()) fRadius = GetMainBody()->GetShape()->GetRadius();

	cVector3f vPos = GetPosition();

	////////////////////////////
	// Velocity: blocked moves lose the part going into the surface
	const float fVelLength = avVelAdd.Length();
	if(fVelLength > 1e-6f)
	{
		cVector3f vNormal;
		if(CastRay(vPos, vPos + avVelAdd * ((fVelLength + fRadius) / fVelLength), NULL, &vNormal, NULL))
		{
			vNormal.y = 0;
			vNormal = SafeNormalize(vNormal);
			mvWantedVel -= vNormal * cMath::Vector3Dot(vNormal, mvWantedVel);
			mvWantedVel.y = 0;
		}
		else vPos += avVelAdd;
	}

	////////////////////////////
	// Gravity: stops on the ground
	const float fGravityLength = avGravityAdd.Length();
	if(fGravityLength > 1e-6f)
	{
		if(CastRay(vPos, vPos + avGravityAdd * ((fGravityLength + fRadius) / fGravityLength), NULL, NULL, NULL))
			mvGravityVel = 0;
		else
			vPos += avGravityAdd;
	}

	SetPosition(vPos);
}

//-----------------------------------------------------------------------

// Crabs and spiders: moves first, then the body's shape is pushed out of what
// it hit. Retail (0x100074a80, results in 0x100063810) gets the pushes from a
// queue a little later; here they apply at once.
void cLuxCritter::DoShapeCollision(const cVector3f& avVelAdd, const cVector3f& avGravityAdd)
{
	iPhysicsWorld *pPhysicsWorld = mpWorld->GetPhysicsWorld();
	iPhysicsBody *pBody = GetMainBody();
	cVector3f vPos = GetPosition();
	cVector3f vPush;

	////////////////////////////
	// Velocity: loses the part going into the surface
	if(avVelAdd != cVector3f(0))
	{
		vPos += avVelAdd;
		if(pPhysicsWorld->CheckShapeWorldCollision(&vPush, pBody->GetShape(), cMath::MatrixTranslate(vPos), pBody))
			luxcritter::RemovePushDir(mvWantedVel.v, vPush.v);
	}

	////////////////////////////
	// Gravity: also moves the critter out
	if(avGravityAdd != cVector3f(0))
	{
		vPos += avGravityAdd;
		if(pPhysicsWorld->CheckShapeWorldCollision(&vPush, pBody->GetShape(), cMath::MatrixTranslate(vPos), pBody))
		{
			vPos += vPush;
			luxcritter::GravityPushResponse(mvGravityVel.v, vPush.v, mvGroundNormal.v);
		}
	}

	SetPosition(vPos);
}

//-----------------------------------------------------------------------

void cLuxCritter::UpdateGroundAlign(float afTimeStep)
{
	if(mfGroundAlignCount > 0)
	{
		mfGroundAlignCount -= afTimeStep;
		return;
	}
	mfGroundAlignCount = IsFarFromPlayer() ? 0.1f : 0.05f;

	////////////////////////////
	// Ray from the bottom of the body to the ground
	float fRadius = 0;
	if(mvBodies.empty()==false && GetMainBody()->GetShape()) fRadius = GetMainBody()->GetShape()->GetRadius();
	cVector3f vStart = GetPosition();
	vStart.y -= fRadius*0.5f - 0.05f;
	const cVector3f vEnd = mbCanRunOnWalls ? vStart + cVector3f(0,-1,0) : vStart - mvGroundNormal;

	cVector3f vNormal = mbCanRunOnWalls ? mvGroundNormal : cVector3f(0,1,0);
	CastRay(vStart, vEnd, NULL, &vNormal, NULL);

	////////////////////////////
	// Ground normal: average of the last ones
	mvNormalHistory[mlNormalIndex] = vNormal;
	if(mlNormalCount < mvNormalHistory.size()) ++mlNormalCount;
	if(++mlNormalIndex >= mvNormalHistory.size()) mlNormalIndex = 0;

	mvGroundNormal = 0;
	for(size_t i=0; i<mlNormalCount; ++i) mvGroundNormal += mvNormalHistory[i];
	mvGroundNormal = mvGroundNormal / (float)mlNormalCount;
}

//-----------------------------------------------------------------------

void cLuxCritter::UpdateMesh(float afTimeStep)
{
	cMatrixf mtxOrientation = cMath::MatrixRotate(mvAngles, eEulerRotationOrder_XYZ);

	if(mbAlignToGround)
	{
		UpdateGroundAlign(afTimeStep);

		const cVector3f vBack = cMath::MatrixMul(mtxOrientation, cVector3f(0,0,-1));
		const cVector3f vRight = SafeNormalize(cMath::Vector3Cross(vBack, mvGroundNormal));
		const cVector3f vForward = SafeNormalize(cMath::Vector3Cross(vRight, mvGroundNormal));
		mtxOrientation = cMath::MatrixUnitVectors(vRight, mvGroundNormal, vForward, 0);
	}

	mtxOrientation.SetTranslation(GetPosition());
	const cMatrixf mtxMesh = cMath::MatrixMul(mtxOrientation, m_mtxMeshOffset);

	SetWorldMatrix(mpMeshEntity, mtxMesh);
	for(size_t i=0; i<mvSubMeshOffsets.size() && (int)i<mpMeshEntity->GetSubMeshEntityNum(); ++i)
		SetWorldMatrix(mpMeshEntity->GetSubMeshEntity((unsigned int)i), cMath::MatrixMul(mtxMesh, mvSubMeshOffsets[i]));
}

//-----------------------------------------------------------------------

void cLuxCritter::UpdateAnimation(float afTimeStep)
{
	if(mpMeshEntity->GetAnimationStateNum()==0 || mbUpdateAnimation==false) return;

	const float fSpeed = mvWantedVel.Length();

	////////////////////////////
	// Moving: the animation plays as fast as the critter wants to move
	if(mlAnimState == 1)
	{
		if(cAnimationState *pMoveState = mpMeshEntity->GetAnimationStateFromName(msMoveAnim))
			pMoveState->SetSpeed(fSpeed);

		if(fSpeed < 0.05f)
		{
			if(mpMeshEntity->GetAnimationStateFromName(msIdleAnim))
				mpMeshEntity->PlayFadeToName(msIdleAnim, true, 0.3f);
			mlAnimState = 0;
		}
	}
	////////////////////////////
	// Idle
	else if(mlAnimState == 0)
	{
		if(fSpeed > 0.1f)
		{
			mpMeshEntity->PlayFadeToName(msMoveAnim, true, 0.3f);
			mlAnimState = 1;
		}
	}
}

//////////////////////////////////////////////////////////////////////////
// BACKBONE TAIL
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

namespace {
/** What the tail follows: a critter's own angles, or an agent's character body. */
struct cTailFrame
{
	cVector3f mvAngles = 0;
	eEulerRotationOrder mOrder = eEulerRotationOrder_XYZ;
	cMatrixf m_mtxMeshOffsetRot = cMatrixf::Identity;
};

bool GetTailFrame(iLuxEntity *apEntity, cTailFrame& aFrame)
{
	if(cLuxCritter *pCritter = LuxToCritter(apEntity))
	{
		aFrame.mvAngles = pCritter->GetOrientationAngles();
		aFrame.m_mtxMeshOffsetRot = pCritter->GetMeshOffsetRotation();
		return true;
	}
	if(cLuxProp_Script *pAgent = hpl3script::ScriptAgent(apEntity))
	{
		// Same rotation order as iCharacterBody::UpdateEntity gives the mesh.
		iCharacterBody *pBody = pAgent->GetAgentCharBody();
		aFrame.mvAngles = cVector3f(pBody->GetPitch(), pBody->GetYaw(), pBody->GetRoll());
		aFrame.mOrder = eEulerRotationOrder_ZXY;
		aFrame.m_mtxMeshOffsetRot = RotationOnly(pBody->GetEntityOffset());
		return true;
	}
	return false;
}
}

//-----------------------------------------------------------------------

void cLuxBackboneTail::SetMaxTrailSize(int alX)
{
	if(alX <= 0) return;
	mvTrail.assign((size_t)alX, cTrail());
	mlTrailCount = 0;
	mlTrailIndex = 0;
}

void cLuxBackboneTail::LoadFromVariables(cResourceVarsObject *apVars)
{
	if(apVars==NULL) return;
	SetAddTrailFreq(apVars->GetVarFloat("Backbone_AddTrailFreq", 10));
	SetStiffness(apVars->GetVarFloat("Backbone_Stiffness", 1));
	SetMaxTrailSize(apVars->GetVarInt("Backbone_MaxTrailSize", 10));

	tStringVec vBoneNames;
	tString sSeparators = " ,";
	cString::GetStringVec(apVars->GetVarString("Backbone_Bones", ""), vBoneNames, &sSeparators);
	Setup(vBoneNames);
}

//-----------------------------------------------------------------------

void cLuxBackboneTail::Setup(const std::vector<tString>& avBoneNames)
{
	for(cBone& bone : mvBones)
	{
		bone.mpState->SetPostTransform(cMatrixf::Identity);
		bone.mpState->SetUsePostTransform(false);
	}
	mvBones.clear();
	mfTotalLength = 0;

	cMeshEntity *pMesh = mpEntity->GetMeshEntity();
	cSkeleton *pSkeleton = pMesh ? pMesh->GetMesh()->GetSkeleton() : NULL;
	if(pSkeleton==NULL) return;

	// Bone distances are in world units: the skeleton's rest pose times the
	// scale the mesh was placed with.
	const float fScale = cMath::MatrixMul3x3(pMesh->GetWorldMatrix(), cVector3f(1,0,0)).Length();

	hpl::cBone *pPrevBone = NULL;
	for(const tString& sName : avBoneNames)
	{
		cBoneState *pState = pMesh->GetBoneStateFromName(sName);
		hpl::cBone *pBone = pSkeleton->GetBoneByName(sName);
		if(pState==NULL || pBone==NULL)
		{
			HPL_Error("Game", false, "Backbone bone '%s' does not exist in entity '%s'", sName.c_str(), mpEntity->GetName().c_str());
			continue;
		}

		if(pPrevBone)
			mfTotalLength += (pBone->GetWorldTransform().GetTranslation() - pPrevBone->GetWorldTransform().GetTranslation()).Length() * fScale;
		pPrevBone = pBone;

		cBone bone;
		bone.mpState = pState;
		bone.mfDistance = mfTotalLength;
		bone.m_mtxParentRot = pBone->GetParent() ? RotationOnly(pBone->GetParent()->GetWorldTransform()) : cMatrixf::Identity;
		bone.mvLocalPos = pBone->GetLocalTransform().GetTranslation();
		mvBones.push_back(bone);
	}

	cTailFrame frame;
	GetTailFrame(mpEntity, frame);
	mvLastAngles = frame.mvAngles;
	mvLastPos = mpEntity->GetAttachEntity() ? mpEntity->GetAttachEntity()->GetWorldPosition() : cVector3f(0);
}

//-----------------------------------------------------------------------

const cLuxBackboneTail::cTrail& cLuxBackboneTail::Trail(size_t alAge) const
{
	return mvTrail[(mlTrailIndex + mvTrail.size() - 1 - alAge) % mvTrail.size()];
}

//-----------------------------------------------------------------------

void cLuxBackboneTail::Update(float afTimeStep)
{
	cLuxCritter *pCritter = LuxToCritter(mpEntity);
	if(pCritter && pCritter->IsDisabledByDistance()) return;
	cTailFrame frame;
	if(mvTrail.empty() || mpEntity->GetAttachEntity()==NULL || GetTailFrame(mpEntity, frame)==false) return;

	const cVector3f vAngles = frame.mvAngles;
	const cVector3f vPos = mpEntity->GetAttachEntity()->GetWorldPosition();

	////////////////////////////
	// Age the trail by the distance moved and turned
	const float fMoved = (mvLastPos - vPos).Length();
	const float fPitchDist = cMath::GetAngleDistanceRad(mvLastAngles.x, vAngles.x);
	const float fYawDist = cMath::GetAngleDistanceRad(mvLastAngles.y, vAngles.y);
	const float fTurned = std::sqrt(fPitchDist*fPitchDist + fYawDist*fYawDist);
	const float fAdd = (fMoved + fTurned / k2Pif * mfTotalLength) * mfStiffness;
	for(size_t i=0; i<mlTrailCount; ++i)
		mvTrail[(mlTrailIndex + mvTrail.size() - 1 - i) % mvTrail.size()].mfDistance += fAdd;

	mvLastPos = vPos;
	mvLastAngles = vAngles;

	////////////////////////////
	// Add the current orientation
	const cQuaternion qCurrent = QuaternionFromAngles(vAngles, frame.mOrder);
	const cQuaternion qInvCurrent = QuaternionConjugate(qCurrent);

	mfAddTrailCount += afTimeStep;
	if(mfAddTrailCount >= mfAddTrailInterval || mlTrailCount == 0)
	{
		mfAddTrailCount = 0;
		mvTrail[mlTrailIndex].mqRotation = qCurrent;
		mvTrail[mlTrailIndex].mfDistance = 0;
		if(mlTrailCount < mvTrail.size()) ++mlTrailCount;
		if(++mlTrailIndex >= mvTrail.size()) mlTrailIndex = 0;
	}

	cMeshEntity *pMesh = mpEntity->GetMeshEntity();
	if(pMesh==NULL || pMesh->IsVisible()==false || mvBones.empty()) return;

	////////////////////////////
	// Each bone gets the orientation from its distance back in the trail,
	// relative to the current one.
	std::vector<float> vDistances(mlTrailCount);
	for(size_t i=0; i<mlTrailCount; ++i) vDistances[i] = Trail(i).mfDistance;

	const cMatrixf& mtxMeshOffsetRot = frame.m_mtxMeshOffsetRot;
	const cMatrixf mtxInvMeshOffsetRot = cMath::MatrixInverse(mtxMeshOffsetRot);

	cMatrixf mtxPrevModelRot = cMatrixf::Identity;
	for(cBone& bone : mvBones)
	{
		float fBlend = 0;
		const int lNewer = luxcritter::TrailSample(vDistances.data(), mlTrailCount, bone.mfDistance, fBlend);

		cQuaternion qRot = lNewer < 0 ? cQuaternion::Identity : cMath::QuaternionMul(qInvCurrent, Trail((size_t)lNewer).mqRotation);
		if(fBlend > 0 && (size_t)(lNewer + 1) < mlTrailCount)
			qRot = QuaternionNlerp(fBlend, qRot, cMath::QuaternionMul(qInvCurrent, Trail((size_t)(lNewer + 1)).mqRotation));

		// From the critter's frame to mesh model space.
		const cMatrixf mtxModelRot = cMath::MatrixMul(cMath::MatrixMul(mtxInvMeshOffsetRot, cMath::MatrixQuaternion(qRot)), mtxMeshOffsetRot);

		// The parent bone already carries the previous bone's rotation: add
		// only the difference, in the parent's space, around the joint.
		const cMatrixf mtxDelta = cMath::MatrixMul(cMath::MatrixInverse(mtxPrevModelRot), mtxModelRot);
		cMatrixf mtxLocal = cMath::MatrixMul(cMath::MatrixMul(cMath::MatrixInverse(bone.m_mtxParentRot), mtxDelta), bone.m_mtxParentRot);
		mtxLocal = cMath::MatrixMul(cMath::MatrixMul(cMath::MatrixTranslate(bone.mvLocalPos), mtxLocal), cMath::MatrixTranslate(bone.mvLocalPos * -1));

		bone.mpState->SetUsePostTransform(true);
		bone.mpState->SetPostTransform(mtxLocal);
		mtxPrevModelRot = mtxModelRot;
	}
}

//////////////////////////////////////////////////////////////////////////
// SCRIPT
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

namespace {
// Script handles to entities are iLuxEntity pointers.
template <class Field> int CritterOffset(Field cLuxCritter::*apField)
{
	cLuxCritter *pCritter = reinterpret_cast<cLuxCritter*>(static_cast<uintptr_t>(0x10000));
	iLuxEntity *pEntity = pCritter;
	return (int)(reinterpret_cast<const char*>(&(pCritter->*apField)) - reinterpret_cast<const char*>(pEntity));
}
}

void cLuxCritter::Reflect(hpl::IReflection& context)
{
	using C = cLuxCritter;
	auto b = context.Class<C>("cLuxCritter");

	b.Property("cVector3f mvWantedVel", CritterOffset(&C::mvWantedVel));
	b.Property("cVector3f mvGravityVel", CritterOffset(&C::mvGravityVel));
	b.Property("cVector3f mvGroundNormal", CritterOffset(&C::mvGroundNormal));
	b.Property("cVector3f mvWallAvoidNormal", CritterOffset(&C::mvWallAvoidNormal));
	b.Property("cVector3f mvWallAvoidPosition", CritterOffset(&C::mvWallAvoidPosition));
	b.Property("bool mbWallAvoidDetected", CritterOffset(&C::mbWallAvoidDetected));
	b.Property("int mlAnimState", CritterOffset(&C::mlAnimState));
	b.Property("tString msMoveAnim", CritterOffset(&C::msMoveAnim));
	b.Property("tString msIdleAnim", CritterOffset(&C::msIdleAnim));
	b.Property("float mfMaxVelocity", CritterOffset(&C::mfMaxVelocity));
	b.Property("float mfMaxGravityVelocity", CritterOffset(&C::mfMaxGravityVelocity));
	b.Property("float mfTurnSpeedMul", CritterOffset(&C::mfTurnSpeedMul));
	b.Property("float mfMaxTurnSpeed", CritterOffset(&C::mfMaxTurnSpeed));
	b.Property("float mfForwardRotationYOffset", CritterOffset(&C::mfForwardRotationYOffset));

	b.Adapter<[](C *c) { return c->GetDistanceToPlayer(false); }>("float GetDistanceToPlayer()");
	b.Adapter<[](C *c) { return c->GetDistanceToPlayer(true); }>("float GetDistanceToPlayer2D()");
	b.Adapter<[](C *c, const cVector3f& pos) { return c->GetDistanceToPos(pos, false); }>("float GetDistanceToPos(const cVector3f&in avPos)");
	b.Adapter<[](C *c, const cVector3f& pos) { return c->GetDistanceToPos(pos, true); }>("float GetDistanceToPos2D(const cVector3f&in avPos)");

	b.Adapter<[](C *c, const cVector3f &size, const cVector3f &offset, const cVector2f &damage, float force, float maxImpulse, int type,
               float hitSpeed, int strength, bool agents, bool player, bool props, bool) {
    cLuxShapeDamage data;
    data.mfMinDamage = damage.x;
    data.mfMaxDamage = damage.y;
    data.mfForce = force;
    data.mfMaxImpulse = maxImpulse;
    data.mlDamageType = type;
    data.mfHitSpeed = hitSpeed;
    data.mlStrength = strength;
    data.mbCheckAgents = agents;
    data.mbCheckPlayer = player;
    data.mbCheckProps = props;
    data.msSource = c->GetName();
    // Retail uses only the forward part of the offset, and never kills: abLethalForPlayer is ignored.
    Interface<cLuxBase>::Get()->mpMapHelper->BoxDamage(size, c->GetMainBody()->GetLocalPosition(), c->mvForward, offset.z, data);
  }>("void DoDamageBox(const cVector3f&in avSize, const cVector3f&in avLocalOffset, const cVector2f&in avMinMaxDamage, float afForce, float afMaxImpulse, int aDamageType, float afHitSpeed=2, int alStrength=0, bool abCheckAgents=false, bool abCheckPlayer=true, bool abCheckProps=true, bool abLethalForPlayer=true)");
	b.Adapter<[](C *c, bool x) { c->mbTestCollision = x; }>("void SetTestCollision(bool abX)");
	b.Adapter<[](C *c) { return c->mbTestCollision; }>("bool GetTestCollision()");
	b.Adapter<[](C *c, bool x) { c->mbUseRayCollision = x; }>("void SetUseRayCollision(bool abX)");
	b.Adapter<[](C *c) { return c->mbUseRayCollision; }>("bool GetUseRayCollision()");
	b.Adapter<[](C *c, bool x) { c->mbIsFlying = x; }>("void SetIsFlying(bool abX)");
	b.Adapter<[](C *c) { return c->mbIsFlying; }>("bool IsFlying()");
	b.Adapter<[](C *c, bool x) { c->mbCanRunOnWalls = x; }>("void SetCanRunOnWalls(bool abX)");
	b.Adapter<[](C *c) { return c->mbCanRunOnWalls; }>("bool GetCanRunOnWalls()");
	b.Adapter<[](C *c, bool x) { c->mbAlignToGround = x; }>("void SetAlignToGround(bool abX)");
	b.Adapter<[](C *c) { return c->mbAlignToGround; }>("bool GetAlignToGround()");
	b.Adapter<[](C *c) { return c->mfNotRenderedCount; }>("float GetNotRenderedCount()");

	b.Adapter<[](C *c, const tString& name) { c->SetGroup(name); }>("void SetGroup(const tString&in asEntityName)");
	b.Adapter<[](C *c, iLuxEntity *entity) { c->SetGroup(entity); }>("void SetGroup(iLuxEntity @apEntity)");

	b.Method<&C::Move_GetWanderAdd2D>("cVector3f Move_GetWanderAdd2D(float afLength, float afRadius, float afTimeStep)");
	b.Method<&C::Move_GetWanderAdd3D>("cVector3f Move_GetWanderAdd3D(float afLength, float afRadius, float afTimeStep)");
	b.Method<&C::Move_GetTowardPlayerAdd>("cVector3f Move_GetTowardPlayerAdd(bool abNormalize, float afTimeStep)");
	b.Method<&C::Move_GetTowardPosAdd>("cVector3f Move_GetTowardPosAdd(const cVector3f&in avPos, bool abNormalize, float afTimeStep)");
	b.Method<&C::Move_GetTowardCenterAdd>("cVector3f Move_GetTowardCenterAdd(float afTimeStep)");
	b.Method<&C::Move_GetFlockingAdd>("cVector3f Move_GetFlockingAdd(float afCenterMul, float afCenterYMul, float afSeparationMul, float afAlignmentMul, float afCohesionMul, int alMaxMemberChecks, float afTimeStep)");
	b.Method<&C::Move_GetTowardsGroundAdd>("cVector3f Move_GetTowardsGroundAdd(float afMaxHeight, float afTimeStep)");
	b.Method<&C::Move_GetWallAvoidAdd>("cVector3f Move_GetWallAvoidAdd(float afDistanceForward, float afTimeStep)");
	b.Method<&C::Move_GetStopAdd>("cVector3f Move_GetStopAdd(float afAmount, float afTimeStep)");
	b.Method<&C::Move_ChangeMaxSpeed>("void Move_ChangeMaxSpeed(float afGoal, float afAcc, float afTimeStep)");
	b.Method<&C::Move_Normalize>("cVector3f Move_Normalize(const cVector3f &in avVec)");

	context.Function<[](iLuxEntity *entity) -> iLuxEntity* { return LuxToCritter(entity); }>("cLuxCritter@ cLux_ToCritter(iLuxEntity @apEntity)");
}

//-----------------------------------------------------------------------

void cLuxBackboneTail::Reflect(hpl::IReflection& context)
{
	using T = cLuxBackboneTail;
	auto b = context.Class<T>("cLuxBackboneTail");
	b.Cast<iLuxEntityComponent>("iLuxEntityComponent");
	b.Method<&T::GetEntity>("iLuxEntity@ GetEntity()");
	b.Method<&T::GetType>("eLuxEntityComponentType GetType()");
	b.Adapter<[](T *self, CScriptArray& names) {
		std::vector<tString> vNames;
		for(asUINT i=0; i<names.GetSize(); ++i) vNames.push_back(*static_cast<tString*>(names.At(i)));
		self->Setup(vNames);
	}>("void Setup(array<tString> &in avBoneNames)");
	b.Method<&T::LoadFromVariables>("void LoadFromVariables(cResourceVarsObject@ apVars)");
	b.Method<&T::SetStiffness>("void SetStiffness(float afX)");
	b.Method<&T::SetMaxTrailSize>("void SetMaxTrailSize(int alX)");
	b.Method<&T::SetAddTrailFreq>("void SetAddTrailFreq(float afX)");
	context.Function<[](iLuxEntity *entity) -> T* {
		return entity ? entity->GetOrCreateComponent<T>() : nullptr;
	}>("cLuxBackboneTail@ cLux_CreateEntityComponent_BackboneTail(iLuxEntity@ apEntity)");
}
