#ifndef LUX_ENTITY_COMPONENT_H
#define LUX_ENTITY_COMPONENT_H

namespace hpl { class ReflectContext; }

#include "LuxBase.h"
#include <vector>
#include <map>
class iLuxEntity;
class iLuxEntityComponent {
public:
  static void Reflect(hpl::ReflectContext& context);
 explicit iLuxEntityComponent(iLuxEntity* entity, int type): mpEntity(entity), mlType(type) {}
 virtual ~iLuxEntityComponent() {}
 iLuxEntity* GetEntity() const { return mpEntity; }
 int GetType() const { return mlType; }
 virtual void Update(float) {}
 virtual void PostUpdate(float) {}
protected:
 iLuxEntity* mpEntity;
 int mlType;
};
// Iterator borrows the owning entity's component list; valid during its lifetime.
class cLuxEntityComponentIterator {
public:
  static void Reflect(hpl::ReflectContext& context);
 explicit cLuxEntityComponentIterator(const std::vector<iLuxEntityComponent*>& items): mpItems(&items) {}
 bool HasNext() const { return mlIndex<mpItems->size(); }
 iLuxEntityComponent* PeekNext() const { return HasNext()?(*mpItems)[mlIndex]:nullptr; }
 iLuxEntityComponent* Next() { auto* c=PeekNext(); if(c) ++mlIndex; return c; }
private:
 const std::vector<iLuxEntityComponent*>* mpItems;
 size_t mlIndex=0;
};
class cLuxCharMover: public iLuxEntityComponent {
public:
  static void Reflect(hpl::ReflectContext& context);
 explicit cLuxCharMover(iLuxEntity* e): iLuxEntityComponent(e,2) {}
 void MoveToPos(const cVector3f& pos, bool slow=false) { mvGoal=pos; mbMoving=true; mbSlow=slow; }
 void TurnToAngle(float angle) { mfYaw=angle; mbTurning=true; }
 void SetTurnSpeedMul(float x) { mfTurnMul=x; }
 void SetTurnMaxSpeed(float x) { mfTurnMax=x; }
 void SetupWallAvoidance(float radius,float steer,int samples) { mfWallRadius=radius; mfWallSteer=steer; mlWallSamples=std::max(1,std::min(64,samples)); }
 void SetupDynamicObjectAvoidance(float distance,float mass,float steer) { mfDynamicDistance=distance; mfDynamicMass=mass; mfDynamicSteer=steer; }
 void SetWallAvoidanceActive(bool x) { mbWall=x; }
 void SetDynamicObjectAvoidanceActive(bool x) { mbDynamic=x; }
 int PlayAnimation(const tString& name, float fade, bool loop, bool transition, const tString& callback);
 void SetUseMoveStateAnimations(bool enabled) {
  if (mbUseMoveStateAnimations == enabled) return;
  mbUseMoveStateAnimations = enabled;
  mlMoveState = eMoveState_None;
 }
 bool GetUseMoveStateAnimations() const { return mbUseMoveStateAnimations; }
 void StopMoving();
 void AddSpeedState(int id) { mlConfigSpeed = id; mSpeeds[id] = mfSpeed; }
 void SetSpeedState_Forward(float speed) { mSpeeds[mlConfigSpeed] = speed; }
 void SetSpeedState(int id) {
  auto it = mSpeeds.find(id);
  if (it != mSpeeds.end()) SetMaxForwardSpeed(it->second);
 }
 void StopTurning() { mbTurning=false; }
 // Move-state animation thresholds (m/s, turning in rad/s), as retail cLuxCharMover.
 void SetStoppedToWalkSpeed(float x) { mfStoppedToWalkSpeed=x; }
 void SetWalkToRunSpeed(float x) { mfWalkToRunSpeed=x; }
 void SetWalkToStoppedSpeed(float x) { mfWalkToStoppedSpeed=x; }
 void SetRunToWalkSpeed(float x) { mfRunToWalkSpeed=x; }
 void SetTurnStoppedToWalkSpeed(float x) { mfTurnStoppedToWalkSpeed=x; }
 void SetTurnWalkToStoppedSpeed(float x) { mfTurnWalkToStoppedSpeed=x; }
 void SetMoveSpeedAnimMul(float x) { mfMoveSpeedAnimMul=x; }
 void SetVerticalMoveSpeedExtraAnimMul(float x) { mfVerticalMoveSpeedExtraAnimMul=x; }
 void SetMaxForwardSpeed(float x) { mfSpeed=x>0?x:0; }
 float GetMoveSpeed() const { return mbMoving?mfSpeed:0; }
 void SetCharacterBody(iCharacterBody* body) { mpCharBody=body; }
 iCharacterBody* GetCharBody();
 void LoadFromVariables(cResourceVarsObject* vars);
 void Update(float dt);
private:
 iCharacterBody* mpCharBody=nullptr;
 cVector3f mvGoal=0;
 float mfSpeed=1, mfYaw=0, mfTurnMul=5, mfTurnMax=3;
 float mfWallRadius=1, mfWallSteer=1, mfDynamicDistance=2, mfDynamicMass=0, mfDynamicSteer=1;
 int mlWallSamples=5;
 bool mbWall=false, mbDynamic=false;
 bool mbUseMoveStateAnimations = true;
 int mlConfigSpeed = 0;
 std::map<int, float> mSpeeds;
 int mlScriptLoop = -1;
 tString msIdleAnim, msWalkAnim, msRunAnim, msBackwardAnim;
 // Retail move-state machine (cLuxCharMover::UpdateMoveAnimation): the state
 // follows the body's measured speed with hysteresis, so re-paths and
 // waypoint switches do not flip idle/walk.
 enum { eMoveState_Backward, eMoveState_Idle, eMoveState_Walk, eMoveState_Run, eMoveState_None };
 int mlMoveState = eMoveState_None;
 float mfStoppedToWalkSpeed=0.05f, mfWalkToRunSpeed=1.0f, mfWalkToStoppedSpeed=0.1f, mfRunToWalkSpeed=0.9f;
 float mfTurnStoppedToWalkSpeed=0.07f, mfTurnWalkToStoppedSpeed=0.03f;
 float mfMoveSpeedAnimMul=1.0f, mfVerticalMoveSpeedExtraAnimMul=0.0f;
 float mfTurnSpeed=0;
 float mfGaitVerticalSpeed=0;
 cVector3f Steer(const cVector3f& direction);
 void UpdateMovement(iCharacterBody* body, float dt);
 void UpdateMoveAnimation(float dt);
 bool mbMoving=false, mbTurning=false, mbSlow=false;
};
class cLuxHeadTracker: public iLuxEntityComponent {
public:
  static void Reflect(hpl::ReflectContext& context);
 explicit cLuxHeadTracker(iLuxEntity* e): iLuxEntityComponent(e,5) {}
 void SetActive(bool x) { mbActive=x; }
 bool IsActive() const { return mbActive; }
 void SetMaxAngle(float x) { mfMaxAngle=x; }
 float GetMaxAngle() const { return mfMaxAngle; }
 void SetMoveSpeedMul(float x) { mfSpeedMul=x; }
 void SetMoveMaxSpeed(float x) { mfMaxSpeed=x; }
 void SetAngleOffset(float x) { mfOffset=x; }
 void Setup(const std::vector<tString>& names,const std::vector<float>& muls);
 void SetTrackEntity(iLuxEntity* x);
 void Update(float dt);
 void LoadFromVariables(cResourceVarsObject* vars);
private:
 bool mbActive=true;
 float mfMaxAngle=1.57f, mfSpeedMul=1, mfMaxSpeed=3, mfOffset=0;
 int mlTargetID=-1;
 struct Bone { tString name; float mul; cVector3f axis; };
 tString msChestBone;
 std::vector<Bone> mvBones;
 float mfAngle=0;
};
#endif
