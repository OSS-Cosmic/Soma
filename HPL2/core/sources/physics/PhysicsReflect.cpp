#include "physics/PhysicsWorld.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "impl/ScriptBind.h"
#include "impl/ScriptChildIterator.h"
#include "physics/CharacterBody.h"
#include "physics/CollideData.h"
#include "physics/CollideShape.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsJoint.h"
#include "physics/PhysicsJointBall.h"
#include "physics/PhysicsJointHinge.h"
#include "physics/PhysicsJointSlider.h"
#include "physics/PhysicsMaterial.h"
#include "physics/PhysicsRope.h"
#include "physics/SurfaceData.h"
#include "physics/VerletParticle.h"
#include "scene/Entity3D.h"

namespace hpl {

template<class T>
static void BindPhysicsJointMethods(cReflectClass<T> binding) {
  binding.template Method<&T::GetName>("const tString& GetName()");
  binding.template Method<&T::GetUniqueID>("int GetUniqueID()");
  binding.template Method<&T::GetParentBody>("iPhysicsBody@ GetParentBody()");
  binding.template Method<&T::GetChildBody>("iPhysicsBody@ GetChildBody()");
  binding.template Method<&T::RemoveBody>("void RemoveBody(iPhysicsBody @apBody)");
  binding.template Method<&T::GetPivotPoint>("const cVector3f& GetPivotPoint()");
  binding.template Method<&T::GetPinDir>("const cVector3f& GetPinDir()");
  binding.template Method<&T::SetCollideBodies>("void SetCollideBodies(bool abX)");
  binding.template Method<&T::GetCollideBodies>("bool GetCollideBodies()");
  binding.template Method<&T::SetStiffness>("void SetStiffness(float afX)");
  binding.template Method<&T::GetStiffness>("float GetStiffness()");
  binding.template Method<&T::GetVelocity>("cVector3f GetVelocity()");
  binding.template Method<&T::GetAngularVelocity>("cVector3f GetAngularVelocity()");
  binding.template Method<&T::GetForceSize>("float GetForceSize()");
  binding.template Method<&T::GetDistance>("float GetDistance()");
  binding.template Method<&T::GetAngle>("float GetAngle()");
  binding.template Method<&T::SetBreakable>("void SetBreakable(bool abX)");
  binding.template Method<&T::IsBreakable>("bool IsBreakable()");
  binding.template Method<&T::SetLimitAutoSleep>("void SetLimitAutoSleep(bool abX)");
  binding.template Method<&T::GetLimitAutoSleep>("bool GetLimitAutoSleep()");
  binding.template Method<&T::SetStickyMinLimit>("void SetStickyMinLimit(bool abX)");
  binding.template Method<&T::SetStickyMaxLimit>("void SetStickyMaxLimit(bool abX)");
  binding.template Method<&T::GetStickyMinLimit>("bool GetStickyMinLimit()");
  binding.template Method<&T::GetStickyMaxLimit>("bool GetStickyMaxLimit()");
  binding.template Method<&T::Break>("void Break()");
  binding.template Method<&T::IsBroken>("bool IsBroken()");
  binding.template Method<&T::SetMoveSound>("void SetMoveSound(tString&in asName)");
  binding.template Method<&T::SetMinMoveSpeed>("void SetMinMoveSpeed(float afX)");
  // Joint ids from .ent files repeat between entities, so a joint's script id is its address.
  binding.template Adapter<[](T* j) { return script::tID::FromAddress(j); }>("tID GetID()");
  binding.template Adapter<[](T* j, int t) { j->SetMoveSpeedType((ePhysicsJointSpeed)t); }>("void SetMoveSpeedType(ePhysicsJointSpeed aType)");
  binding.template Adapter<[](T* j, const tString& s, float afMinSpeed) {
    j->GetMaxLimit()->msSound = s;
    j->GetMaxLimit()->mfMinSpeed = afMinSpeed;
  }>("void SetMaxLimitSound(const tString&in asSound, float afMinSpeed)");
  binding.template Adapter<[](T* j, const tString& s, float afMinSpeed) {
    j->GetMinLimit()->msSound = s;
    j->GetMinLimit()->mfMinSpeed = afMinSpeed;
  }>("void SetMinLimitSound(const tString&in asSound, float afMinSpeed)");
  binding.template Adapter<[](T*, bool) {}>("void SetAllowPositionReset(bool abX)"); // HPL2 joints have no position reset
  binding.template Adapter<[](T* j) {
    const ePhysicsJointType t = j->GetType();
    return t == ePhysicsJointType_Screw ? (int)ePhysicsJointType_LastEnum : (int)t; // HPL3 has no screw joint
  }>("ePhysicsJointType GetType()");
}

// iCharacterBody methods taking eCharDir; out-of-range directions are ignored.
static bool CharDirOk(int d) { return d >= 0 && d < eCharDir_LastEnum; }

void cSurfaceData::Reflect(IReflection& context) {
  auto binding = context.Class<cSurfaceData>("cSurfaceData");
  binding.Method<&cSurfaceData::GetName>("const tString& GetName() const");
  binding.Method<&cSurfaceData::PreloadData>("void PreloadData()");
  binding.Method<&cSurfaceData::GetImpactData>("cSurfaceImpactData@ GetImpactData(int alIdx)");
  binding.Method<&cSurfaceData::GetImpactDataNum>("int GetImpactDataNum()");
  binding.Method<&cSurfaceData::GetImpactDataFromSpeed>("cSurfaceImpactData@ GetImpactDataFromSpeed(float afSpeed)");
  binding.Method<&cSurfaceData::GetHitData>("cSurfaceImpactData@ GetHitData(int alIdx)");
  binding.Method<&cSurfaceData::GetHitDataNum>("int GetHitDataNum()");
  binding.Method<&cSurfaceData::GetHitDataFromSpeed>("cSurfaceImpactData@ GetHitDataFromSpeed(float afSpeed)");
  binding.Adapter<[](cSurfaceData* self) -> const std::string& { return self->GetStepType(); }>("const tString& GetStepType()");
}

void cSurfaceImpactData::Reflect(IReflection& context) {
  auto binding = context.Class<cSurfaceImpactData>("cSurfaceImpactData");
  binding.Method<&cSurfaceImpactData::GetMinSpeed>("float GetMinSpeed()");
  binding.Method<&cSurfaceImpactData::GetSoundName>("const tString& GetSoundName()");
  binding.Method<&cSurfaceImpactData::GetPSName>("const tString& GetPSName()");
  binding.Method<&cSurfaceImpactData::GetPSPrio>("int GetPSPrio()");
}

void cVerletParticle::Reflect(IReflection& context) {
  auto binding = context.Class<cVerletParticle>("cVerletParticle");
  binding.Method<&cVerletParticle::SetPosition>("void SetPosition(const cVector3f&in avPos, bool abSetPrevPos)");
  binding.Method<&cVerletParticle::AddPosition>("void AddPosition(const cVector3f&in avAdd, bool abSetPrevPos)");
  binding.Method<&cVerletParticle::GetPosition>("const cVector3f& GetPosition() const");
  binding.Method<&cVerletParticle::SetPrevPosition>("void SetPrevPosition(const cVector3f&in avPos)");
  binding.Method<&cVerletParticle::GetPrevPosition>("const cVector3f& GetPrevPosition() const");
  binding.Method<&cVerletParticle::SetSmoothPosition>("void SetSmoothPosition(const cVector3f&in avPos)");
  binding.Method<&cVerletParticle::GetSmoothPosition>("const cVector3f& GetSmoothPosition() const");
  binding.Method<&cVerletParticle::SetInvMass>("void SetInvMass(float afInvMass)");
  binding.Method<&cVerletParticle::GetInvMass>("float GetInvMass() const");
}

void iCharacterBody::Reflect(IReflection& context) {
  auto binding = context.Class<iCharacterBody>("iCharacterBody");
  binding.Method<&iCharacterBody::SetRoll>("void SetRoll(float afX)");
  binding.Method<&iCharacterBody::AddRoll>("void AddRoll(float afX)");
  binding.Method<&iCharacterBody::GetRoll>("float GetRoll()");
  binding.Method<&iCharacterBody::SetEntityPitchAmount>("void SetEntityPitchAmount(float afX)");
  binding.Method<&iCharacterBody::GetEntityPitchAmount>("float GetEntityPitchAmount()");
  binding.Method<&iCharacterBody::GetName>("const tString& GetName()");
  binding.Method<&iCharacterBody::Update>("void Update(float afTimeStep)");
  binding.Method<&iCharacterBody::SetForce>("void SetForce(const cVector3f &in avForce)");
  binding.Method<&iCharacterBody::AddForce>("void AddForce(const cVector3f &in avForce)");
  binding.Method<&iCharacterBody::GetForce>("cVector3f GetForce()");
  binding.Method<&iCharacterBody::StopMovement>("void StopMovement()");
  binding.Method<&iCharacterBody::AddExtraSize>("int AddExtraSize(const cVector3f&in avSize)");
  binding.Method<&iCharacterBody::SetActiveSize>("void SetActiveSize(int alNum)");
  binding.Method<&iCharacterBody::GetActiveSize>("int GetActiveSize()");
  binding.Method<&iCharacterBody::SetActive>("void SetActive(bool abX)");
  binding.Method<&iCharacterBody::IsActive>("bool IsActive()");
  binding.Method<&iCharacterBody::GetMass>("float GetMass()");
  binding.Method<&iCharacterBody::SetMass>("void SetMass(float afMass)");
  binding.Method<&iCharacterBody::GetCurrentShape>("iCollideShape@ GetCurrentShape()");
  binding.Method<&iCharacterBody::GetShape>("iCollideShape@ GetShape(int alIdx)");
  binding.Method<&iCharacterBody::GetCurrentBody>("iPhysicsBody@ GetCurrentBody()");
  binding.Method<&iCharacterBody::SetCollideCharacter>("void SetCollideCharacter(bool abX)");
  binding.Method<&iCharacterBody::GetCollideCharacter>("bool GetCollideCharacter()");
  binding.Method<&iCharacterBody::SetTestCollision>("void SetTestCollision(bool abX)");
  binding.Method<&iCharacterBody::GetTestCollision>("bool GetTestCollision()");
  binding.Method<&iCharacterBody::SetPhysicsBodyActive>("void SetPhysicsBodyActive(bool abX)");
  binding.Method<&iCharacterBody::GetPhysicsBodyActive>("bool GetPhysicsBodyActive()");
  binding.Method<&iCharacterBody::SetDeaccelerateMoveSpeedInAir>("void SetDeaccelerateMoveSpeedInAir(bool abX)");
  binding.Method<&iCharacterBody::GetDeaccelerateMoveSpeedInAir>("bool GetDeaccelerateMoveSpeedInAir()");
  binding.Method<&iCharacterBody::GetVelocity>("cVector3f GetVelocity(float afFrameTime)");
  binding.Method<&iCharacterBody::SetPosition>("void SetPosition(const cVector3f&in avPos, bool abSmooth)");
  binding.Method<&iCharacterBody::GetPosition>("const cVector3f& GetPosition()");
  binding.Method<&iCharacterBody::GetLastPosition>("const cVector3f& GetLastPosition()");
  binding.Method<&iCharacterBody::SetFeetPosition>("void SetFeetPosition(const cVector3f&in avPos, bool abSmooth)");
  binding.Method<&iCharacterBody::GetFeetPosition>("cVector3f GetFeetPosition()");
  binding.Method<&iCharacterBody::SetYaw>("void SetYaw(float afX)");
  binding.Method<&iCharacterBody::AddYaw>("void AddYaw(float afX)");
  binding.Method<&iCharacterBody::GetYaw>("float GetYaw()");
  binding.Method<&iCharacterBody::SetPitch>("void SetPitch(float afX)");
  binding.Method<&iCharacterBody::AddPitch>("void AddPitch(float afX)");
  binding.Method<&iCharacterBody::GetPitch>("float GetPitch()");
  binding.Method<&iCharacterBody::GetForward>("const cVector3f& GetForward()");
  binding.Method<&iCharacterBody::GetRight>("const cVector3f& GetRight()");
  binding.Method<&iCharacterBody::GetUp>("const cVector3f& GetUp()");
  binding.Method<&iCharacterBody::SetGravityActive>("void SetGravityActive(bool abX)");
  binding.Method<&iCharacterBody::GravityIsActive>("bool GravityIsActive()");
  binding.Method<&iCharacterBody::SetMaxGravitySpeed>("void SetMaxGravitySpeed(float afX)");
  binding.Method<&iCharacterBody::GetMaxGravitySpeed>("float GetMaxGravitySpeed()");
  binding.Method<&iCharacterBody::GetCustomGravityActive>("bool GetCustomGravityActive()");
  binding.Method<&iCharacterBody::SetCustomGravityActive>("void SetCustomGravityActive(bool abX)");
  binding.Method<&iCharacterBody::SetCustomGravity>("void SetCustomGravity(const cVector3f&in avCustomGravity)");
  binding.Method<&iCharacterBody::GetCustomGravity>("cVector3f GetCustomGravity()");
  binding.Method<&iCharacterBody::AddForceVelocity>("void AddForceVelocity(const cVector3f&in avVel)");
  binding.Method<&iCharacterBody::SetForceVelocity>("void SetForceVelocity(const cVector3f&in avVel)");
  binding.Method<&iCharacterBody::GetForceVelocity>("cVector3f GetForceVelocity()");
  binding.Method<&iCharacterBody::IsOnGround>("bool IsOnGround()");
  binding.Method<&iCharacterBody::SetMaxOnGroundCount>("void SetMaxOnGroundCount(int alX)");
  binding.Method<&iCharacterBody::GetMaxOnGroundCount>("int GetMaxOnGroundCount()");
  binding.Method<&iCharacterBody::SetCollideFlags>("void SetCollideFlags(uint alX)");
  binding.Method<&iCharacterBody::GetCollideFlags>("uint GetCollideFlags() const");
  binding.Method<&iCharacterBody::SetGroundFriction>("void SetGroundFriction(float afX)");
  binding.Method<&iCharacterBody::GetGroundFriction>("float GetGroundFriction()");
  binding.Method<&iCharacterBody::SetAirFriction>("void SetAirFriction(float afX)");
  binding.Method<&iCharacterBody::GetAirFriction>("float GetAirFriction()");
  binding.Method<&iCharacterBody::SetDisableDiagSpeedBoost>("void SetDisableDiagSpeedBoost(bool abX)");
  binding.Method<&iCharacterBody::GetDisableDiagSpeedBoost>("bool GetDisableDiagSpeedBoost()");
  binding.Method<&iCharacterBody::GetMovedLastUpdate>("bool GetMovedLastUpdate()");
  binding.Method<&iCharacterBody::SetMaxPushMass>("void SetMaxPushMass(float afX)");
  binding.Method<&iCharacterBody::SetMaxPushForce>("void SetMaxPushForce(float afX)");
  binding.Method<&iCharacterBody::SetPushImpulse>("void SetPushImpulse(float afX)");
  binding.Method<&iCharacterBody::GetMaxPushMass>("float GetMaxPushMass()");
  binding.Method<&iCharacterBody::GetMaxPushForce>("float GetMaxPushForce()");
  binding.Method<&iCharacterBody::GetPushImpulse>("float GetPushImpulse()");
  binding.Method<&iCharacterBody::GetPushIn2D>("bool GetPushIn2D()");
  binding.Method<&iCharacterBody::SetPushIn2D>("void SetPushIn2D(bool abX)");
  binding.Method<&iCharacterBody::SetCharacterMaxPushMass>("void SetCharacterMaxPushMass(float afX)");
  binding.Method<&iCharacterBody::SetCharacterPushForce>("void SetCharacterPushForce(float afX)");
  binding.Method<&iCharacterBody::GetCharacterMaxPushMass>("float GetCharacterMaxPushMass()");
  binding.Method<&iCharacterBody::GetCharacterPushForce>("float GetCharacterPushForce()");
  binding.Method<&iCharacterBody::GetCharacterPushIn2D>("bool GetCharacterPushIn2D()");
  binding.Method<&iCharacterBody::SetCharacterPushIn2D>("void SetCharacterPushIn2D(bool abX)");
  binding.Method<&iCharacterBody::SetConstantContactForceMul>("void SetConstantContactForceMul(float afX)");
  binding.Method<&iCharacterBody::GetConstantContactForceMul>("float GetConstantContactForceMul()");
  binding.Method<&iCharacterBody::SetVelocityContactForceMul>("void SetVelocityContactForceMul(float afX)");
  binding.Method<&iCharacterBody::GetVelocityContactForceMul>("float GetVelocityContactForceMul()");
  binding.Method<&iCharacterBody::SetMaxContactForcePerMassUnit>("void SetMaxContactForcePerMassUnit(float afX)");
  binding.Method<&iCharacterBody::GetMaxContactForcePerMassUnit>("float GetMaxContactForcePerMassUnit()");
  binding.Method<&iCharacterBody::SetMaxNoSlideSlopeAngle>("void SetMaxNoSlideSlopeAngle(float afAngle)");
  binding.Method<&iCharacterBody::GetMaxNoSlideSlopeAngle>("float GetMaxNoSlideSlopeAngle()");
  binding.Method<&iCharacterBody::SetStickToSlope>("void SetStickToSlope(bool abX)");
  binding.Method<&iCharacterBody::GetStickToSlope>("bool GetStickToSlope()");
  binding.Method<&iCharacterBody::GetMaxStepSize>("float GetMaxStepSize()");
  binding.Method<&iCharacterBody::SetMaxStepSize>("void SetMaxStepSize(float afSize)");
  binding.Method<&iCharacterBody::GetMaxStepSizeInAir>("float GetMaxStepSizeInAir()");
  binding.Method<&iCharacterBody::SetMaxStepSizeInAir>("void SetMaxStepSizeInAir(float afSize)");
  binding.Method<&iCharacterBody::SetStepClimbSpeed>("void SetStepClimbSpeed(float afX)");
  binding.Method<&iCharacterBody::GetStepClimbSpeed>("float GetStepClimbSpeed()");
  binding.Method<&iCharacterBody::SetAccurateClimbing>("void SetAccurateClimbing(bool abX)");
  binding.Method<&iCharacterBody::GetAccurateClimbing>("bool GetAccurateClimbing()");
  binding.Method<&iCharacterBody::SetClimbForwardMul>("void SetClimbForwardMul(float afX)");
  binding.Method<&iCharacterBody::GetClimbForwardMul>("float GetClimbForwardMul()");
  binding.Method<&iCharacterBody::SetClimbHeightAdd>("void SetClimbHeightAdd(float afX)");
  binding.Method<&iCharacterBody::GetClimbHeightAdd>("float GetClimbHeightAdd()");
  binding.Method<&iCharacterBody::IsClimbing>("bool IsClimbing()");
  binding.Method<&iCharacterBody::ResetClimbing>("void ResetClimbing()");
  binding.Method<&iCharacterBody::SetGroundAngleMin>("void SetGroundAngleMin(float afX)");
  binding.Method<&iCharacterBody::GetGroundAngleMin>("float GetGroundAngleMin()");
  binding.Method<&iCharacterBody::GetLastGroundNormal>("const cVector3f& GetLastGroundNormal()");
  binding.Method<&iCharacterBody::SetRotateYawWhenGravityAttached>("void SetRotateYawWhenGravityAttached(bool abX)");
  binding.Method<&iCharacterBody::GetRotateYawWhenGravityAttached>("bool GetRotateYawWhenGravityAttached()");
  binding.Method<&iCharacterBody::GetGravityAttachedBody>("iPhysicsBody@ GetGravityAttachedBody()");
  binding.Method<&iCharacterBody::GetGravityCollideMaterial>("iPhysicsMaterial@ GetGravityCollideMaterial()");
  binding.Method<&iCharacterBody::SetCamera>("void SetCamera(cCamera@ apCam)");
  binding.Method<&iCharacterBody::GetCamera>("cCamera@ GetCamera()");
  binding.Method<&iCharacterBody::SetCameraPosAdd>("void SetCameraPosAdd(const cVector3f &in avAdd)");
  binding.Method<&iCharacterBody::GetCameraPosAdd>("cVector3f GetCameraPosAdd()");
  binding.Method<&iCharacterBody::SetCameraSmoothPosNum>("void SetCameraSmoothPosNum(int alNum)");
  binding.Method<&iCharacterBody::GetCameraSmoothPosNum>("int GetCameraSmoothPosNum()");
  binding.Method<&iCharacterBody::SetCameraUseSmoothing>("void SetCameraUseSmoothing(bool abX)");
  binding.Method<&iCharacterBody::SetCameraUpdateActive>("void SetCameraUpdateActive(bool abX)");
  binding.Method<&iCharacterBody::GetCameraUpdateActive>("bool GetCameraUpdateActive()");
  binding.Method<&iCharacterBody::SetEntity>("void SetEntity(iEntity3D@ apEntity)");
  binding.Method<&iCharacterBody::GetEntity>("iEntity3D@ GetEntity()");
  binding.Adapter<[](iCharacterBody* self, const script::ScriptMatrix& a0) -> void { self->SetEntityOffset(a0); }>("void SetEntityOffset(const cMatrixf &in a_mtxOffset)");
  binding.Adapter<[](iCharacterBody* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetEntityOffset())); return m; }>("const cMatrixf & GetEntityOffset()");
  binding.Adapter<[](iCharacterBody* self, const script::ScriptMatrix& a0) -> void { self->SetEntityPostOffset(a0); }>("void SetEntityPostOffset(const cMatrixf &in a_mtxOffset)");
  binding.Adapter<[](iCharacterBody* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetEntityPostOffset())); return m; }>("const cMatrixf & GetEntityPostOffset()");
  binding.Method<&iCharacterBody::SetEntitySmoothPosNum>("void SetEntitySmoothPosNum(int alNum)");
  binding.Method<&iCharacterBody::GetEntitySmoothPosNum>("int GetEntitySmoothPosNum()");
  binding.Method<&iCharacterBody::SetUseEntitySmoothYPos>("void SetUseEntitySmoothYPos(bool abX)");
  binding.Method<&iCharacterBody::SetEntitySmoothYPosNum>("void SetEntitySmoothYPosNum(int alX)");
  binding.Method<&iCharacterBody::GetUseEntitySmoothYPos>("bool GetUseEntitySmoothYPos()");
  binding.Method<&iCharacterBody::GetEntitySmoothYPosNum>("int GetEntitySmoothYPosNum()");
  binding.Adapter<[](iCharacterBody* b, int d, float f) { if (CharDirOk(d)) b->Move((eCharDir)d, f); }>("void Move(eCharDir aDir, float afMul)");
  binding.Adapter<[](iCharacterBody* b, int d, float f) { if (CharDirOk(d)) b->SetMaxPositiveMoveSpeed((eCharDir)d, f); }>("void SetMaxPositiveMoveSpeed(eCharDir aDir, float afX)");
  binding.Adapter<[](iCharacterBody* b, int d) { return CharDirOk(d) ? b->GetMaxPositiveMoveSpeed((eCharDir)d) : 0.0f; }>("float GetMaxPositiveMoveSpeed(eCharDir aDir)");
  binding.Adapter<[](iCharacterBody* b, int d, float f) { if (CharDirOk(d)) b->SetMaxNegativeMoveSpeed((eCharDir)d, f); }>("void SetMaxNegativeMoveSpeed(eCharDir aDir, float afX)");
  binding.Adapter<[](iCharacterBody* b, int d) { return CharDirOk(d) ? b->GetMaxNegativeMoveSpeed((eCharDir)d) : 0.0f; }>("float GetMaxNegativeMoveSpeed(eCharDir aDir)");
  binding.Adapter<[](iCharacterBody* b, int d, float f) { if (CharDirOk(d)) b->SetMoveSpeed((eCharDir)d, f); }>("void SetMoveSpeed(eCharDir aDir, float afX)");
  binding.Adapter<[](iCharacterBody* b, int d) { return CharDirOk(d) ? b->GetMoveSpeed((eCharDir)d) : 0.0f; }>("float GetMoveSpeed(eCharDir aDir)");
  binding.Adapter<[](iCharacterBody* b, int d, float f) { if (CharDirOk(d)) b->SetMoveAcc((eCharDir)d, f); }>("void SetMoveAcc(eCharDir aDir, float afX)");
  binding.Adapter<[](iCharacterBody* b, int d) { return CharDirOk(d) ? b->GetMoveAcc((eCharDir)d) : 0.0f; }>("float GetMoveAcc(eCharDir aDir)");
  binding.Adapter<[](iCharacterBody* b, int d, float f) { if (CharDirOk(d)) b->SetMoveDeacc((eCharDir)d, f); }>("void SetMoveDeacc(eCharDir aDir, float afX)");
  binding.Adapter<[](iCharacterBody* b, int d) { return CharDirOk(d) ? b->GetMoveDeacc((eCharDir)d) : 0.0f; }>("float GetMoveDeacc(eCharDir aDir)");
  binding.Adapter<[](iCharacterBody* b, int d, float f) { if (CharDirOk(d)) b->SetMoveOppositeDirAccMul((eCharDir)d, f); }>("void SetMoveOppositeDirAccMul(eCharDir aDir, float afX)");
  binding.Adapter<[](iCharacterBody* b, int d) { return CharDirOk(d) ? b->GetMoveOppositeDirAccMul((eCharDir)d) : 0.0f; }>("float GetMoveOppositeDirAccMul(eCharDir aDir)");
  // HPL2 signatures differ from HPL3's (pointer out-params, by-value returns).
  binding.Adapter<[](iCharacterBody* b) -> const cVector3f& {
    thread_local cVector3f v;
    v = b->GetSize();
    return v;
  }>("const cVector3f& GetSize()");
  binding.Adapter<[](iCharacterBody* b, const cVector3f& avPos, bool abFeet, int alSizeIdx, cVector3f& avOutPush) {
    avOutPush = cVector3f(0);
    return b->CheckCharacterFits(avPos, abFeet, alSizeIdx, &avOutPush);
  }>("bool CheckCharacterFits(const cVector3f &in avPosition, bool abFeetPosition, int alSizeIdx, cVector3f &out avOutPushBackVec)");
  binding.Adapter<[](iCharacterBody* b, const cVector3f& avStart, const cVector3f& avEnd, float& afOutDist, cVector3f& avOutNormal) {
    afOutDist = 0;
    avOutNormal = cVector3f(0);
    return b->CheckRayIntersection(avStart, avEnd, &afOutDist, &avOutNormal);
  }>("bool CheckRayIntersection(const cVector3f &in avStart, const cVector3f &in avEnd, float &out afOutDistance, cVector3f &out avOutNormalVec)");
  binding.Adapter<[](iCharacterBody* b) -> const script::ScriptMatrix& {
    thread_local script::ScriptMatrix m;
    m = script::ScriptMatrix(b->GetMoveMatrix());
    return m;
  }>("const cMatrixf& GetMoveMatrix()");
}

void iCollideShape::Reflect(IReflection& context) {
  auto binding = context.Class<iCollideShape>("iCollideShape");
  binding.Method<&iCollideShape::GetSubShape>("iCollideShape@ GetSubShape(int alIdx)");
  binding.Method<&iCollideShape::GetSubShapeNum>("int GetSubShapeNum()");
  binding.Method<&iCollideShape::GetSize>("const cVector3f& GetSize()");
  binding.Method<&iCollideShape::GetHeight>("float GetHeight()");
  binding.Method<&iCollideShape::GetWidth>("float GetWidth()");
  binding.Method<&iCollideShape::GetDepth>("float GetDepth()");
  binding.Adapter<[](iCollideShape* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetOffset())); return m; }>("const cMatrixf& GetOffset()");
  binding.Method<&iCollideShape::GetVolume>("float GetVolume()");
}

void iPhysicsBody::Reflect(IReflection& context) {
  auto binding = context.Class<iPhysicsBody>("iPhysicsBody");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&iPhysicsBody::GetUniqueID>("int GetUniqueID()");
  binding.Method<&iPhysicsBody::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](iPhysicsBody* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&iPhysicsBody::SetName>("void SetName(const tString&in asName)");
  binding.Method<&iPhysicsBody::HasParent>("bool HasParent()");
  binding.Method<&iPhysicsBody::IsActive>("bool IsActive() const");
  binding.Method<&iPhysicsBody::SetActive>("void SetActive(bool abActive)");
  binding.Method<&iPhysicsBody::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](iPhysicsBody* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&iPhysicsBody::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](iPhysicsBody* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&iPhysicsBody::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](iPhysicsBody* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&iPhysicsBody::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](iPhysicsBody* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&iPhysicsBody::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&iPhysicsBody::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&iPhysicsBody::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&iPhysicsBody::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&iPhysicsBody::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&iPhysicsBody::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&iPhysicsBody::GetMaterial>("iPhysicsMaterial@ GetMaterial()");
  binding.Method<&iPhysicsBody::GetShape>("iCollideShape@ GetShape()");
  binding.Method<&iPhysicsBody::GetJoint>("iPhysicsJoint@ GetJoint(int alIndex)");
  binding.Method<&iPhysicsBody::GetJointNum>("int GetJointNum()");
  binding.Method<&iPhysicsBody::RemoveJoint>("void RemoveJoint(iPhysicsJoint @apJoint)");
  binding.Method<&iPhysicsBody::SetLinearVelocity>("void SetLinearVelocity(const cVector3f &in avVel)");
  binding.Method<&iPhysicsBody::GetLinearVelocity>("cVector3f GetLinearVelocity() const");
  binding.Method<&iPhysicsBody::SetAngularVelocity>("void SetAngularVelocity(const cVector3f &in avVel)");
  binding.Method<&iPhysicsBody::GetAngularVelocity>("cVector3f GetAngularVelocity() const");
  binding.Method<&iPhysicsBody::SetLinearDamping>("void SetLinearDamping(float afDamping)");
  binding.Method<&iPhysicsBody::GetLinearDamping>("float GetLinearDamping() const");
  binding.Method<&iPhysicsBody::SetAngularDamping>("void SetAngularDamping(float afDamping)");
  binding.Method<&iPhysicsBody::GetAngularDamping>("float GetAngularDamping() const");
  binding.Method<&iPhysicsBody::SetMaxLinearSpeed>("void SetMaxLinearSpeed(float afSpeed)");
  binding.Method<&iPhysicsBody::GetMaxLinearSpeed>("float GetMaxLinearSpeed() const");
  binding.Method<&iPhysicsBody::SetMaxAngularSpeed>("void SetMaxAngularSpeed(float afDamping)");
  binding.Method<&iPhysicsBody::GetMaxAngularSpeed>("float GetMaxAngularSpeed() const");
  binding.Method<&iPhysicsBody::GetInertiaVector>("cVector3f GetInertiaVector()");
  binding.Adapter<[](iPhysicsBody* self) -> script::ScriptMatrix { return self->GetInertiaMatrix(); }>("cMatrixf GetInertiaMatrix()");
  binding.Method<&iPhysicsBody::SetNoGravityWhenUnderwater>("void SetNoGravityWhenUnderwater(bool abX)");
  binding.Method<&iPhysicsBody::GetNoGravityWhenUnderwater>("bool GetNoGravityWhenUnderwater()");
  binding.Method<&iPhysicsBody::SetIsUnderwater>("void SetIsUnderwater(bool abX)");
  binding.Method<&iPhysicsBody::GetIsUnderwater>("bool GetIsUnderwater()");
  binding.Method<&iPhysicsBody::GetVelocityAtPosition>("cVector3f GetVelocityAtPosition(const cVector3f&in avPos)");
  binding.Method<&iPhysicsBody::GetTorqueFromForceAtPosition>("cVector3f GetTorqueFromForceAtPosition(const cVector3f&in avForce, const cVector3f&in avPos)");
  binding.Method<&iPhysicsBody::SetMass>("void SetMass(float afMass)");
  binding.Method<&iPhysicsBody::GetMass>("float GetMass() const");
  binding.Method<&iPhysicsBody::SetMassCenter>("void SetMassCenter(const cVector3f&in avCentre)");
  binding.Method<&iPhysicsBody::SetMassMulApplied>("void SetMassMulApplied(float afMul)");
  binding.Method<&iPhysicsBody::GetMassMulApplied>("float GetMassMulApplied()");
  binding.Method<&iPhysicsBody::AddForceAtPosition>("void AddForceAtPosition(const cVector3f &in avForce, const cVector3f &in avPos)");
  binding.Method<&iPhysicsBody::AddTorque>("void AddTorque(const cVector3f &in avTorque)");
  binding.Method<&iPhysicsBody::AddImpulseAtPosition>("void AddImpulseAtPosition(const cVector3f &in avImpulse, const cVector3f &in avPos)");
  binding.Method<&iPhysicsBody::Enable>("void Enable()");
  binding.Method<&iPhysicsBody::GetEnabled>("bool GetEnabled() const");
  binding.Method<&iPhysicsBody::SetAutoDisable>("void SetAutoDisable(bool abEnabled)");
  binding.Method<&iPhysicsBody::GetAutoDisable>("bool GetAutoDisable() const");
  binding.Method<&iPhysicsBody::SetAutoDisableLinearThreshold>("void SetAutoDisableLinearThreshold(float afThresold)");
  binding.Method<&iPhysicsBody::GetAutoDisableLinearThreshold>("float GetAutoDisableLinearThreshold() const");
  binding.Method<&iPhysicsBody::SetAutoDisableAngularThreshold>("void SetAutoDisableAngularThreshold(float afThresold)");
  binding.Method<&iPhysicsBody::GetAutoDisableAngularThreshold>("float GetAutoDisableAngularThreshold() const");
  binding.Method<&iPhysicsBody::SetAutoDisableNumSteps>("void SetAutoDisableNumSteps(int alNum)");
  binding.Method<&iPhysicsBody::GetAutoDisableNumSteps>("int GetAutoDisableNumSteps() const");
  binding.Method<&iPhysicsBody::SetContinuousCollision>("void SetContinuousCollision(bool abOn)");
  binding.Method<&iPhysicsBody::GetContinuousCollision>("bool GetContinuousCollision()");
  binding.Method<&iPhysicsBody::SetGravity>("void SetGravity(bool abEnabled)");
  binding.Method<&iPhysicsBody::GetGravity>("bool GetGravity() const");
  binding.Method<&iPhysicsBody::StaticLinearMove>("void StaticLinearMove(const cVector3f&in avVelocity)");
  binding.Method<&iPhysicsBody::StaticAngularMove>("void StaticAngularMove(const cVector3f&in avVelocity)");
  binding.Method<&iPhysicsBody::SetBlocksSound>("void SetBlocksSound(bool abX)");
  binding.Method<&iPhysicsBody::GetBlocksSound>("bool GetBlocksSound()");
  binding.Method<&iPhysicsBody::SetBlocksLight>("void SetBlocksLight(bool abX)");
  binding.Method<&iPhysicsBody::GetBlocksLight>("bool GetBlocksLight()");
  binding.Method<&iPhysicsBody::SetUseSurfaceEffects>("void SetUseSurfaceEffects(bool abX)");
  binding.Method<&iPhysicsBody::GetUseSurfaceEffects>("bool GetUseSurfaceEffects()");
  binding.Method<&iPhysicsBody::SetCollide>("void SetCollide(bool abX)");
  binding.Method<&iPhysicsBody::GetCollide>("bool GetCollide() const");
  binding.Method<&iPhysicsBody::IsCharacter>("bool IsCharacter() const");
  binding.Method<&iPhysicsBody::SetCollideCharacter>("void SetCollideCharacter(bool abX)");
  binding.Method<&iPhysicsBody::GetCollideCharacter>("bool GetCollideCharacter() const");
  binding.Method<&iPhysicsBody::GetCharacterBody>("iCharacterBody@ GetCharacterBody()");
  binding.Method<&iPhysicsBody::SetPushStrength>("void SetPushStrength(int alX)");
  binding.Method<&iPhysicsBody::GetPushStrength>("int GetPushStrength()");
  binding.Method<&iPhysicsBody::SetCollideFlags>("void SetCollideFlags(uint alX)");
  binding.Method<&iPhysicsBody::GetCollideFlags>("uint GetCollideFlags() const");
  binding.Method<&iPhysicsBody::IsRagDoll>("bool IsRagDoll() const");
  binding.Method<&iPhysicsBody::SetCollideRagDoll>("void SetCollideRagDoll(bool abX)");
  binding.Method<&iPhysicsBody::GetCollideRagDoll>("bool GetCollideRagDoll() const");
  binding.Method<&iPhysicsBody::SetVolatile>("void SetVolatile(bool abX)");
  binding.Method<&iPhysicsBody::IsVolatile>("bool IsVolatile() const");
  binding.Method<&iPhysicsBody::SetPushedByCharacterGravity>("void SetPushedByCharacterGravity(bool abX)");
  binding.Method<&iPhysicsBody::GetPushedByCharacterGravity>("bool GetPushedByCharacterGravity() const");
  binding.Method<&iPhysicsBody::SetBuoyancyActive>("void SetBuoyancyActive(bool abX)");
  binding.Method<&iPhysicsBody::SetBuoyancyDensity>("void SetBuoyancyDensity(float afX)");
  binding.Method<&iPhysicsBody::SetBuoyancyLinearViscosity>("void SetBuoyancyLinearViscosity(float afX)");
  binding.Method<&iPhysicsBody::SetBuoyancyAngularViscosity>("void SetBuoyancyAngularViscosity(float afX)");
  binding.Adapter<[](iPhysicsBody* self, const cPlanef& a0) -> void { self->SetBuoyancySurface(a0); }>("void SetBuoyancySurface(const cPlanef &in aP)");
  binding.Method<&iPhysicsBody::GetBuoyancyActive>("bool GetBuoyancyActive()");
  binding.Method<&iPhysicsBody::GetBuoyancyDensity>("float GetBuoyancyDensity()");
  binding.Method<&iPhysicsBody::GetBuoyancyLinearViscosity>("float GetBuoyancyLinearViscosity()");
  binding.Method<&iPhysicsBody::GetBuoyancyAngularViscosity>("float GetBuoyancyAngularViscosity()");
  binding.Method<&iPhysicsBody::GetBuoyancyDensityMul>("float GetBuoyancyDensityMul()");
  binding.Method<&iPhysicsBody::SetBuoyancyDensityMul>("void SetBuoyancyDensityMul(float afX)");
  binding.Method<&iPhysicsBody::SetGravityCanAttachCharacter>("void SetGravityCanAttachCharacter(bool abX)");
  binding.Method<&iPhysicsBody::SetGravityAttachmentRotation>("void SetGravityAttachmentRotation(bool abX)");
  binding.Method<&iPhysicsBody::SetGravityAttachmentVelocity>("void SetGravityAttachmentVelocity(bool abX)");
  binding.Method<&iPhysicsBody::GetGravityCanAttachCharacter>("bool GetGravityCanAttachCharacter()");
  binding.Method<&iPhysicsBody::GetGravityAttachmentRotation>("bool GetGravityAttachmentRotation()");
  binding.Method<&iPhysicsBody::GetGravityAttachmentVelocity>("bool GetGravityAttachmentVelocity()");
  // .ent body ids repeat between entities and areas have -1, so the script id is the address.
  binding.Adapter<[](iPhysicsBody* b) { return script::tID::FromAddress(b); }>("tID GetID()");
  // HPL2 spells it GetMassCentre (local space, as in HPL3).
  binding.Adapter<[](iPhysicsBody* b) { return b->GetMassCentre(); }>("cVector3f GetMassCenter() const");
  // HPL3 "frozen" is Newton's sleep state.
  binding.Adapter<[](iPhysicsBody* b) { return !b->GetEnabled(); }>("bool GetFrozen()");
  binding.Method<&iPhysicsBody::AddForce>("void AddForce(const cVector3f &in avForce)");
  binding.Method<&iPhysicsBody::AddImpulse>("void AddImpulse(const cVector3f &in avImpulse)");
  binding.Adapter<&script::GetChildIterator<iPhysicsBody>>("cEntity3DIterator@ GetChildIterator()");
}

void iPhysicsJoint::Reflect(IReflection& context) {
  auto binding = context.Class<iPhysicsJoint>("iPhysicsJoint");
  BindPhysicsJointMethods(binding);
  context.Function<[](iPhysicsJoint* j) { return dynamic_cast<iPhysicsJointBall*>(j); }>("iPhysicsJointBall@ cPhysics_ToJointBall(iPhysicsJoint@ apJoint)");
  context.Function<[](iPhysicsJoint* j) { return dynamic_cast<iPhysicsJointHinge*>(j); }>("iPhysicsJointHinge@ cPhysics_ToJointHinge(iPhysicsJoint@ apJoint)");
  context.Function<[](iPhysicsJoint* j) { return dynamic_cast<iPhysicsJointSlider*>(j); }>("iPhysicsJointSlider@ cPhysics_ToJointSlider(iPhysicsJoint@ apJoint)");
}

void iPhysicsJointBall::Reflect(IReflection& context) {
  auto binding = context.Class<iPhysicsJointBall>("iPhysicsJointBall");
  binding.Cast<iPhysicsJoint>("iPhysicsJoint");
  BindPhysicsJointMethods(binding);
  binding.Method<&iPhysicsJointBall::SetConeLimits>("void SetConeLimits(float afMaxConeAngle, float afMaxTwistAngle)");
  binding.Method<&iPhysicsJointBall::GetAngles>("cVector3f GetAngles()");
  binding.Method<&iPhysicsJointBall::GetMaxConeAngle>("float GetMaxConeAngle()");
  binding.Method<&iPhysicsJointBall::GetMaxTwistAngle>("float GetMaxTwistAngle()");
}

void iPhysicsJointHinge::Reflect(IReflection& context) {
  auto binding = context.Class<iPhysicsJointHinge>("iPhysicsJointHinge");
  binding.Cast<iPhysicsJoint>("iPhysicsJoint");
  BindPhysicsJointMethods(binding);
  binding.Method<&iPhysicsJointHinge::SetMaxAngle>("void SetMaxAngle(float afAngle)");
  binding.Method<&iPhysicsJointHinge::SetMinAngle>("void SetMinAngle(float afAngle)");
  binding.Method<&iPhysicsJointHinge::GetMaxAngle>("float GetMaxAngle()");
  binding.Method<&iPhysicsJointHinge::GetMinAngle>("float GetMinAngle()");
}

void iPhysicsJointSlider::Reflect(IReflection& context) {
  auto binding = context.Class<iPhysicsJointSlider>("iPhysicsJointSlider");
  binding.Cast<iPhysicsJoint>("iPhysicsJoint");
  BindPhysicsJointMethods(binding);
  binding.Method<&iPhysicsJointSlider::SetMaxDistance>("void SetMaxDistance(float afX)");
  binding.Method<&iPhysicsJointSlider::SetMinDistance>("void SetMinDistance(float afX)");
  binding.Method<&iPhysicsJointSlider::GetMaxDistance>("float GetMaxDistance()");
  binding.Method<&iPhysicsJointSlider::GetMinDistance>("float GetMinDistance()");
}

void iPhysicsMaterial::Reflect(IReflection& context) {
  auto binding = context.Class<iPhysicsMaterial>("iPhysicsMaterial");
  binding.Method<&iPhysicsMaterial::GetName>("const tString& GetName() const");
  binding.Method<&iPhysicsMaterial::GetElasticity>("float GetElasticity()");
  binding.Method<&iPhysicsMaterial::GetStaticFriction>("float GetStaticFriction()");
  binding.Method<&iPhysicsMaterial::GetKineticFriction>("float GetKineticFriction()");
  binding.Method<&iPhysicsMaterial::GetSurfaceData>("cSurfaceData@ GetSurfaceData()");
}

void iPhysicsRope::Reflect(IReflection& context) {
  auto binding = context.Class<iPhysicsRope>("iPhysicsRope");
  binding.Cast<iVerletParticleContainer>("iVerletParticleContainer");
  binding.Method<&iPhysicsRope::GetName>("const tString& GetName()");
  binding.Method<&iPhysicsRope::GetUniqueID>("int GetUniqueID()");
  binding.Method<&iPhysicsRope::RemoveAttachedBody>("void RemoveAttachedBody(iPhysicsBody @apBody, bool abRemoveContainerFromBody)");
  binding.Method<&iPhysicsRope::SetGravityForce>("void SetGravityForce(const cVector3f&in avX)");
  binding.Method<&iPhysicsRope::GetGravityForce>("const cVector3f& GetGravityForce()");
  binding.Method<&iPhysicsRope::SetDamping>("void SetDamping(float afX)");
  binding.Method<&iPhysicsRope::GetDamping>("float GetDamping()");
  binding.Method<&iPhysicsRope::SetParticleRadius>("void SetParticleRadius(float afX)");
  binding.Method<&iPhysicsRope::GetParticleRadius>("float GetParticleRadius()");
  binding.Method<&iPhysicsRope::SetSlideAmount>("void SetSlideAmount(float afX)");
  binding.Method<&iPhysicsRope::GetSlideAmount>("float GetSlideAmount()");
  binding.Method<&iPhysicsRope::SetCollide>("void SetCollide(bool abX)");
  binding.Method<&iPhysicsRope::GetCollide>("bool GetCollide()");
  binding.Method<&iPhysicsRope::SetSleeping>("void SetSleeping(bool abX)");
  binding.Method<&iPhysicsRope::GetUpdateCount>("int GetUpdateCount() const");
  binding.Method<&iPhysicsRope::IncUpdateCount>("void IncUpdateCount()");
  binding.Method<&iPhysicsRope::SetActive>("void SetActive(bool abX)");
  binding.Method<&iPhysicsRope::GetActive>("bool GetActive()");
  binding.Method<&iPhysicsRope::GetParticleNum>("int GetParticleNum()");
  binding.Method<&iPhysicsRope::GetParticle>("cVerletParticle@ GetParticle(int alIdx)");
  binding.Method<&iPhysicsRope::SetMotorActive>("void SetMotorActive(bool abX)");
  binding.Method<&iPhysicsRope::GetMotorActive>("bool GetMotorActive()");
  binding.Method<&iPhysicsRope::SetMotorWantedLength>("void SetMotorWantedLength(float afX)");
  binding.Method<&iPhysicsRope::SetMotorSpeedMul>("void SetMotorSpeedMul(float afX)");
  binding.Method<&iPhysicsRope::SetMotorMaxSpeed>("void SetMotorMaxSpeed(float afX)");
  binding.Method<&iPhysicsRope::SetMotorMinSpeed>("void SetMotorMinSpeed(float afX)");
  binding.Method<&iPhysicsRope::GetMotorWantedLength>("float GetMotorWantedLength()");
  binding.Method<&iPhysicsRope::GetMotorSpeedMul>("float GetMotorSpeedMul()");
  binding.Method<&iPhysicsRope::GetMotorMaxSpeed>("float GetMotorMaxSpeed()");
  binding.Method<&iPhysicsRope::GetMotorMinSpeed>("float GetMotorMinSpeed()");
  binding.Method<&iPhysicsRope::SetMotorSound>("void SetMotorSound(const tString&in asSound)");
  binding.Method<&iPhysicsRope::SetMotorSoundStartSpeed>("void SetMotorSoundStartSpeed(float afX)");
  binding.Method<&iPhysicsRope::SetMotorSoundStopSpeed>("void SetMotorSoundStopSpeed(float afX)");
  binding.Method<&iPhysicsRope::GetMotorSound>("const tString& GetMotorSound()");
  binding.Method<&iPhysicsRope::GetMotorSoundStartSpeed>("float GetMotorSoundStartSpeed()");
  binding.Method<&iPhysicsRope::GetMotorSoundStopSpeed>("float GetMotorSoundStopSpeed()");
  binding.Method<&iPhysicsRope::SetAutoMoveActive>("void SetAutoMoveActive(bool abX)");
  binding.Method<&iPhysicsRope::SetAutoMoveAcc>("void SetAutoMoveAcc(float afX)");
  binding.Method<&iPhysicsRope::SetAutoMoveMaxSpeed>("void SetAutoMoveMaxSpeed(float afX)");
  binding.Method<&iPhysicsRope::SetAutoMoveSpeed>("void SetAutoMoveSpeed(float afX)");
  binding.Method<&iPhysicsRope::GetAutoMoveActive>("bool GetAutoMoveActive()");
  binding.Method<&iPhysicsRope::GetAutoMoveAcc>("float GetAutoMoveAcc()");
  binding.Method<&iPhysicsRope::GetAutoMoveMaxSpeed>("float GetAutoMoveMaxSpeed()");
  binding.Method<&iPhysicsRope::GetAutoMoveSpeed>("float GetAutoMoveSpeed()");
  binding.Method<&iPhysicsRope::GetStartParticle>("cVerletParticle@ GetStartParticle()");
  binding.Method<&iPhysicsRope::GetEndParticle>("cVerletParticle@ GetEndParticle()");
  binding.Method<&iPhysicsRope::SetAttachedStartBody>("void SetAttachedStartBody(iPhysicsBody @apBody)");
  binding.Method<&iPhysicsRope::SetAttachedEndBody>("void SetAttachedEndBody(iPhysicsBody @apBody)");
  binding.Method<&iPhysicsRope::GetAttachedStartBody>("iPhysicsBody@ GetAttachedStartBody()");
  binding.Method<&iPhysicsRope::GetAttachedEndBody>("iPhysicsBody@ GetAttachedEndBody()");
  binding.Method<&iPhysicsRope::SetTotalLength>("void SetTotalLength(float afX)");
  binding.Method<&iPhysicsRope::GetTotalLength>("float GetTotalLength()");
  binding.Method<&iPhysicsRope::SetMinTotalLength>("void SetMinTotalLength(float afX)");
  binding.Method<&iPhysicsRope::SetMaxTotalLength>("void SetMaxTotalLength(float afX)");
  binding.Method<&iPhysicsRope::GetMinTotalLength>("float GetMinTotalLength()");
  binding.Method<&iPhysicsRope::GetMaxTotalLength>("float GetMaxTotalLength()");
  binding.Method<&iPhysicsRope::SetSegmentLength>("void SetSegmentLength(float afX)");
  binding.Method<&iPhysicsRope::GetSegmentLength>("float GetSegmentLength()");
  binding.Method<&iPhysicsRope::SetMaxIterations>("void SetMaxIterations(int alX)");
  binding.Method<&iPhysicsRope::GetMaxIterations>("int GetMaxIterations()");
  binding.Method<&iPhysicsRope::SetStrength>("void SetStrength(float afX)");
  binding.Method<&iPhysicsRope::GetStrength>("float GetStrength()");
  binding.Method<&iPhysicsRope::SetStiffness>("void SetStiffness(float afX)");
  binding.Method<&iPhysicsRope::GetStiffness>("float GetStiffness()");
  binding.Method<&iPhysicsRope::SetCollideAttachments>("void SetCollideAttachments(bool abX)");
  binding.Method<&iPhysicsRope::GetCollideAttachments>("bool GetCollideAttachments()");
  binding.Method<&iPhysicsRope::SetPhysicsActive>("void SetPhysicsActive(bool abX)");
  binding.Method<&iPhysicsRope::GetPhysicsActive>("bool GetPhysicsActive()");
  binding.Method<&iPhysicsRope::GetFirstSegmentLength>("float GetFirstSegmentLength()");
  binding.Method<&iPhysicsRope::UpdateConstraints>("void UpdateConstraints()");
}

void iVerletParticleContainer::Reflect(IReflection& context) {
  auto binding = context.Class<iVerletParticleContainer>("iVerletParticleContainer");
  binding.Method<&iVerletParticleContainer::GetName>("const tString& GetName()");
  binding.Method<&iVerletParticleContainer::GetUniqueID>("int GetUniqueID()");
  binding.Method<&iVerletParticleContainer::RemoveAttachedBody>("void RemoveAttachedBody(iPhysicsBody @apBody, bool abRemoveContainerFromBody)");
  binding.Method<&iVerletParticleContainer::SetGravityForce>("void SetGravityForce(const cVector3f&in avX)");
  binding.Method<&iVerletParticleContainer::GetGravityForce>("const cVector3f& GetGravityForce()");
  binding.Method<&iVerletParticleContainer::SetDamping>("void SetDamping(float afX)");
  binding.Method<&iVerletParticleContainer::GetDamping>("float GetDamping()");
  binding.Method<&iVerletParticleContainer::SetParticleRadius>("void SetParticleRadius(float afX)");
  binding.Method<&iVerletParticleContainer::GetParticleRadius>("float GetParticleRadius()");
  binding.Method<&iVerletParticleContainer::SetSlideAmount>("void SetSlideAmount(float afX)");
  binding.Method<&iVerletParticleContainer::GetSlideAmount>("float GetSlideAmount()");
  binding.Method<&iVerletParticleContainer::SetCollide>("void SetCollide(bool abX)");
  binding.Method<&iVerletParticleContainer::GetCollide>("bool GetCollide()");
  binding.Method<&iVerletParticleContainer::SetSleeping>("void SetSleeping(bool abX)");
  binding.Method<&iVerletParticleContainer::GetUpdateCount>("int GetUpdateCount() const");
  binding.Method<&iVerletParticleContainer::IncUpdateCount>("void IncUpdateCount()");
  binding.Method<&iVerletParticleContainer::SetActive>("void SetActive(bool abX)");
  binding.Method<&iVerletParticleContainer::GetActive>("bool GetActive()");
  binding.Method<&iVerletParticleContainer::GetParticleNum>("int GetParticleNum()");
  binding.Method<&iVerletParticleContainer::GetParticle>("cVerletParticle@ GetParticle(int alIdx)");
}

void ReflectPhysics(IReflection& context) {
  iPhysicsWorld::Reflect(context);
  cCollideData::Reflect(context);
  cSurfaceData::Reflect(context);
  cSurfaceImpactData::Reflect(context);
  cVerletParticle::Reflect(context);
  iCharacterBody::Reflect(context);
  iCollideShape::Reflect(context);
  iPhysicsBody::Reflect(context);
  iPhysicsJoint::Reflect(context);
  iPhysicsJointBall::Reflect(context);
  iPhysicsJointHinge::Reflect(context);
  iPhysicsJointSlider::Reflect(context);
  iPhysicsMaterial::Reflect(context);
  iPhysicsRope::Reflect(context);
  iVerletParticleContainer::Reflect(context);
}

} // namespace hpl
