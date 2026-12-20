#include "LuxEntityComponent.h"
#include "LuxStateMachine.h"
#include "LuxEntityScript.h"
#include "impl/ReflectContext.h"
#include "LuxEntity.h"
#include "LuxProp_Script.h"
#include "physics/CharacterBody.h"
#include "resources/Resources.h"
#include <cmath>
#include <sstream>
#include "LuxComponentMath.h"
#include "LuxMap.h"
#include "scene/World.h"
#include "scene/MeshEntity.h"
#include "scene/Entity3D.h"
#include "graphics/BoneState.h"
#include "graphics/Mesh.h"
#include "graphics/Skeleton.h"
#include "graphics/Bone.h"
#include "math/Quaternion.h"
#include "physics/PhysicsWorld.h"
#include "physics/PhysicsBody.h"
#include "math/Math.h"
iCharacterBody* cLuxCharMover::GetCharBody() {
 if(mpCharBody) return mpCharBody;
 auto* prop=dynamic_cast<cLuxProp_Script*>(mpEntity);
 return prop?prop->GetAgentCharBody():nullptr;
}
void cLuxCharMover::LoadFromVariables(cResourceVarsObject* v) {
 if(!v) return;
 msIdleAnim=v->GetVarString("CharMover_IdleAnim","");
 msWalkAnim=v->GetVarString("CharMover_WalkAnim","");
 msRunAnim=v->GetVarString("CharMover_RunAnim","");
 msBackwardAnim=v->GetVarString("CharMover_BackwardAnim","");
 mlMoveState=eMoveState_None;
}
void cLuxCharMover::StopMoving() {
 mbMoving = false;
 if (auto* body = GetCharBody()) body->SetMoveSpeed(eCharDir_Forward, 0);
}
void cLuxCharMover::Update(float dt) {
 auto* body=GetCharBody();
 if(!body || dt<=0 || !std::isfinite(dt)) return;
 const float fYawStart=body->GetYaw();
 UpdateMovement(body,dt);
 mfTurnSpeed=std::remainder(body->GetYaw()-fYawStart, 2.0f*luxcomponent::Pi)/dt;
 UpdateMoveAnimation(dt);
}
void cLuxCharMover::UpdateMovement(iCharacterBody* body, float dt) {
 if(mbTurning) body->SetYaw(luxcomponent::ApproachAngle(body->GetYaw(),mfYaw,mfTurnMul,mfTurnMax,dt));
 if(!mbMoving) return;
 cVector3f delta=mvGoal-body->GetFeetPosition();
 float distance=std::sqrt(delta.x*delta.x+delta.z*delta.z);
 if(distance<0.05f) { StopMoving(); return; }
 cVector3f direction=Steer(cVector3f(delta.x/distance,0,delta.z/distance));
 body->SetYaw(luxcomponent::ApproachAngle(body->GetYaw(),std::atan2(-direction.x,-direction.z),mfTurnMul,mfTurnMax,dt));
 // Brake while turning away from a waypoint so we do not orbit sharp corners.
 float facing=std::cos(body->GetYaw()-std::atan2(-direction.x,-direction.z));
 float speed=std::min(mfSpeed,distance/dt)*std::max(0.f,facing);
 if(mbSlow) speed=std::min(speed,distance*2.0f);
 body->SetMaxPositiveMoveSpeed(eCharDir_Forward,mfSpeed);
 body->SetMoveSpeed(eCharDir_Forward,speed);
 body->Move(eCharDir_Forward,1.0f);
}

int cLuxCharMover::PlayAnimation(const tString& name, float fade, bool loop,
                                bool transition, const tString& callback) {
 auto* prop = dynamic_cast<iLuxProp*>(mpEntity);
 if (!prop) return -1;
 // The prop owns transitions, animation events and the map callback.
 const int index = prop->PlayAnimation(name, fade, loop, transition, callback);
 if (index >= 0) {
  mlScriptLoop = loop ? index : -1;
  mlMoveState = eMoveState_None;
 }
 return index;
}

void cLuxCharMover::UpdateMoveAnimation(float dt) {
 if (!mbUseMoveStateAnimations) return;
 auto* prop = dynamic_cast<iLuxProp*>(mpEntity);
 auto* body = GetCharBody();
 auto* mesh = mpEntity->GetMeshEntity();
 if (!prop || !body || !mesh) return;
 // A script animation (or a transition) owns the mesh until it ends.
 if (prop->HasPendingAnimation()) return;
 if (mlScriptLoop >= 0 && prop->GetCurrentAnimIndex() == mlScriptLoop) return;
 mlScriptLoop = -1;

 cVector3f vVel = body->GetVelocity(dt);
 if (mlMoveState == eMoveState_None || mlMoveState == eMoveState_Idle)
  mfGaitVerticalSpeed = 0;
 mfGaitVerticalSpeed = luxcomponent::FilterGaitVerticalSpeed(mfGaitVerticalSpeed, vVel.y, dt);
 vVel.y = mfGaitVerticalSpeed;
 float fSpeed = vVel.Length();
 if (body->GetMoveSpeed(eCharDir_Forward) < 0) fSpeed = -fSpeed;
 const float fTurn = std::fabs(mfTurnSpeed);

 int lState = mlMoveState;
 switch (mlMoveState) {
 case eMoveState_Backward:
  if (fSpeed >= mfStoppedToWalkSpeed) lState = eMoveState_Walk;
  else if (fSpeed >= 0) lState = eMoveState_Idle;
  break;
 case eMoveState_Idle:
  if (fSpeed < -0.05f) lState = eMoveState_Backward;
  else if (fSpeed >= mfStoppedToWalkSpeed || fTurn > mfTurnStoppedToWalkSpeed) lState = eMoveState_Walk;
  break;
 case eMoveState_Walk:
  if (fSpeed >= mfWalkToRunSpeed) lState = eMoveState_Run;
  else if (fSpeed <= mfWalkToStoppedSpeed && fTurn < mfTurnWalkToStoppedSpeed) lState = eMoveState_Idle;
  break;
 case eMoveState_Run:
  if (fSpeed <= mfRunToWalkSpeed) lState = eMoveState_Walk;
  break;
 default:
  lState = eMoveState_Idle;
  break;
 }

 if (lState != mlMoveState) {
  mlMoveState = lState;
  static const float kFade[] = {0.4f, 0.7f, 0.5f, 0.5f};
  const tString* pName[] = {&msBackwardAnim, &msIdleAnim, &msWalkAnim, &msRunAnim};
  const tString& sName = *pName[lState];
  if (!sName.empty() && mesh->GetAnimationStateFromName(sName))
   prop->PlayAnimation(sName, kFade[lState], true, true, "");
  // PlayAnimation may have started a (non-looping) transition; its speed stays as authored.
  if (prop->HasPendingAnimation()) return;
 }

 // Playback speed follows the measured move speed (turning in place counts too).
 if (mlMoveState == eMoveState_Idle) return;
 const int lIdx = prop->GetCurrentAnimIndex();
 cAnimationState* pAnim = lIdx >= 0 ? mesh->GetAnimationState(lIdx) : nullptr;
 if (!pAnim || !pAnim->IsActive()) return;
 float fAnimSpeed;
 if (std::fabs(fSpeed) > 0.05f) {
  fAnimSpeed = std::max(std::fabs(fSpeed), 0.1f) * mfMoveSpeedAnimMul;
  if (mfVerticalMoveSpeedExtraAnimMul > 0) fAnimSpeed += std::fabs(vVel.y) * mfVerticalMoveSpeedExtraAnimMul;
 } else {
  fAnimSpeed = std::max(fTurn * 0.1f, 0.1f) * mfMoveSpeedAnimMul * 2.0f;
 }
 pAnim->SetSpeed(fAnimSpeed);
}
namespace {
struct WallRay: iPhysicsRayCallback {
 iPhysicsBody* self; float distance; cVector3f normal=0;
 explicit WallRay(iPhysicsBody* body,float length):self(body),distance(length) {}
 bool BeforeIntersect(iPhysicsBody* b) { return b!=self && b->GetCollideCharacter() && b->GetCollide(); }
 bool OnIntersect(iPhysicsBody* b,cPhysicsRayParams* hit) {
  if(BeforeIntersect(b) && hit->mfDist<distance) { distance=hit->mfDist; normal=hit->mvNormal; }
  return true;
 }
};
}
cVector3f cLuxCharMover::Steer(const cVector3f& direction) {
 auto* body=GetCharBody(); auto* self=body?body->GetCurrentBody():nullptr;
 if(!self) return direction;
 auto* world=self->GetWorld(); cVector3f result=direction, origin=body->GetPosition();
 if(mbWall && mfWallRadius>0) {
  for(int i=0;i<mlWallSamples;++i) {
   float angle=mlWallSamples==1?0:(float(i)/(mlWallSamples-1)-0.5f)*luxcomponent::Pi;
   float sn=std::sin(angle), cs=std::cos(angle);
   cVector3f ray(direction.x*cs-direction.z*sn,0,direction.x*sn+direction.z*cs);
   WallRay hit(self,mfWallRadius);
   world->CastRay(&hit,origin,origin+ray*mfWallRadius,true,true,false,true);
   float weight=luxcomponent::AvoidanceWeight(hit.distance,mfWallRadius)*mfWallSteer/mlWallSamples;
   result.x+=hit.normal.x*weight; result.z+=hit.normal.z*weight;
  }
 }
 if(mbDynamic && mfDynamicDistance>0) {
  for (auto* other : world->GetBodies()) {
   if(other==self || !other->GetCollide() || !other->GetCollideCharacter() || other->GetMass()<=0 || other->GetMass()<mfDynamicMass) continue;
   cVector3f delta=origin-other->GetWorldPosition();
   if(std::fabs(delta.y)>body->GetSize().y) continue;
   float d=std::sqrt(delta.x*delta.x+delta.z*delta.z);
   if(d<0.0001f) continue;
   float weight=luxcomponent::AvoidanceWeight(d,mfDynamicDistance)*mfDynamicSteer;
   result.x+=delta.x/d*weight; result.z+=delta.z/d*weight;
  }
 }
 return result;
}
void cLuxHeadTracker::SetTrackEntity(iLuxEntity* target) {
 mlTargetID=target && target->GetMap()==mpEntity->GetMap()?target->GetID():-1;
}
void cLuxHeadTracker::Setup(const std::vector<tString>& names,const std::vector<float>& muls) {
 auto* mesh=mpEntity->GetMeshEntity();
 if(mesh) for(const auto& bone:mvBones) if(auto* state=mesh->GetBoneStateFromName(bone.name)) {
  state->SetPostTransform(cMatrixf::Identity); state->SetUsePostTransform(false);
 }
 mvBones.clear();
 for(size_t i=0;i<names.size() && i<muls.size();++i)
  if(std::isfinite(muls[i])) {
   cVector3f axis(0,1,0);
   auto* skeleton=mesh?mesh->GetMesh()->GetSkeleton():nullptr;
   if(skeleton) if(auto* rest=skeleton->GetBoneByName(names[i]))
    axis=cMath::MatrixMul3x3(rest->GetInvWorldTransform(),axis);
   axis.Normalize();
   mvBones.push_back({names[i],muls[i],axis});
  }
}
void cLuxHeadTracker::Update(float dt) {
 auto* mesh=mpEntity->GetMeshEntity();
 if(!mesh || mvBones.empty()) return;
 auto* target=mlTargetID<0?nullptr:mpEntity->GetMap()->GetEntityByID(mlTargetID);
 float wanted=0;
 auto* bone=mesh->GetBoneStateFromName(mvBones.back().name);
 if(mbActive && target && bone && target->GetAttachEntity()) {
  cVector3f delta=target->GetAttachEntity()->GetWorldPosition()-bone->GetWorldPosition();
  cMatrixf frame=mesh->GetWorldMatrix();
  if(!msChestBone.empty()) if(auto* chest=mesh->GetBoneStateFromName(msChestBone)) {
   auto* skeleton=mesh->GetMesh()->GetSkeleton();
   if(skeleton) if(auto* rest=skeleton->GetBoneByName(msChestBone))
    frame=cMath::MatrixMul(chest->GetWorldMatrix(),rest->GetInvWorldTransform());
  }
  delta=cMath::MatrixMul3x3(cMath::MatrixInverse(frame),delta);
  wanted=luxcomponent::BoundedYaw(delta.x,delta.z,mfOffset,mfMaxAngle);
 }
 mfAngle=luxcomponent::ApproachAngle(mfAngle,wanted,mfSpeedMul,mfMaxSpeed,dt);
 for(const auto& entry:mvBones) if(auto* state=mesh->GetBoneStateFromName(entry.name)) {
  state->SetUsePostTransform(true);
  state->SetPostTransform(cMath::MatrixQuaternion(cQuaternion(mfAngle*entry.mul,entry.axis)));
 }
}
void cLuxHeadTracker::LoadFromVariables(cResourceVarsObject* v) {
 if(!v) return;
 SetMoveSpeedMul(v->GetVarFloat("HeadTracker_SpeedMul",0));
 SetMoveMaxSpeed(v->GetVarFloat("HeadTracker_MaxSpeed",0));
 SetMaxAngle(v->GetVarFloat("HeadTracker_MaxAngle",0)*luxcomponent::Pi/180);
 msChestBone=v->GetVarString("HeadTracker_ChestBone","");
 tString nameText=v->GetVarString("HeadTracker_Bones",""), mulText=v->GetVarString("HeadTracker_BoneMuls","");
 for(auto& ch:nameText) if(ch==',') ch=' ';
 for(auto& ch:mulText) if(ch==',') ch=' ';
 std::istringstream names(nameText), muls(mulText);
 std::vector<tString> boneNames; std::vector<float> weights; tString name; float weight;
 while (names >> name)
   boneNames.push_back(name);
 while (muls >> weight)
   weights.push_back(weight);
 Setup(boneNames, weights);
}

namespace hpl3script {
void *RetainEntityMessageData(void *);
}

namespace {
// Script timer names and H64 comparisons must share a stable, case-sensitive
// ID.
uint64_t TimerId(const tString &name) {
  uint64_t id = 14695981039346656037ull;
  for (unsigned char ch : name)
    id = (id ^ ch) * 1099511628211ull;
  return id;
}
} // namespace

void cLuxStateMachine::Reflect(hpl::ReflectContext &context) {
  auto b = context.Class<cLuxStateMachine>("cLuxStateMachine");
  b.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  using M = cLuxStateMachine;
  context.Function<[](iLuxEntity *e) -> M * {
    return e ? e->GetOrCreateComponent<M>() : nullptr;
  }>("cLuxStateMachine@ cLux_CreateEntityComponent_StateMachine(iLuxEntity "
     "@apEntity)");
  b.Method<&M::GetEntity>("iLuxEntity@ GetEntity()");
  b.Method<&M::GetType>("eLuxEntityComponentType GetType()");
  b.Method<&M::AddTimer>("void AddTimer(uint64 alId, float afTime)");
  b.Method<&M::StopTimer>("void StopTimer(uint64 alId)");
  b.Method<&M::TimerExists>("bool TimerExists(uint64 alId)");
  b.Adapter<[](M *m, const tString &name, float time) {
    m->AddTimer(TimerId(name), time);
  }>("void AddTimer(const tString& in asId, float afTime)");
  b.Adapter<[](M *m, const tString &name) { m->StopTimer(TimerId(name)); }>(
      "void StopTimer(const tString& in asId)");
  b.Adapter<[](M *m, const tString &name) {
    return m->TimerExists(TimerId(name));
  }>("bool TimerExists(const tString& in asId)");
  b.Adapter<[](M *m) {
    return hpl3script::RetainEntityMessageData(m->message);
  }>("cLuxEntityMessageData@ GetCurrentMessageData()");
  context.Function<[](const tString &s) { return TimerId(s); }>(
      "uint64 H64(const tString&in asStr)");
  context.Function<[](const tString &s) { return TimerId(s); }>(
      "uint64 cString_GetHash64(const tString&in asStr)");
  b.Adapter<[](M *m, const tString &name, int id) { m->state.Add(name, id); }>(
      "void AddState(const tString&in asName, int alId)");
  b.Adapter<[](M *m, int id) { m->state.next = id; }>(
      "void ChangeState(int alState)");
  b.Adapter<[](M *m) { return m->state.current; }>("int GetCurrentState()");
  b.Adapter<[](M *m) { return m->state.next; }>("int GetNextState()");
  b.Adapter<[](M *m) { return m->state.previous; }>("int GetPrevState()");
  b.Adapter<[](M *m, const tString &name, int id) { m->sub.Add(name, id); }>(
      "void AddSubState(const tString&in asName, int alId)");
  b.Adapter<[](M *m, int id) { m->sub.next = id; }>(
      "void ChangeSubState(int alState)");
  b.Adapter<[](M *m) { return m->sub.current; }>("int GetCurrentSubState()");
  b.Adapter<[](M *m) { return m->sub.next; }>("int GetNextSubState()");
  b.Adapter<[](M *m) { return m->sub.previous; }>("int GetPrevSubState()");
}

cLuxScriptObject *cLuxStateMachine::Script() {
  auto *component = mpEntity->GetScriptComponent();
  return component ? component->GetObject() : nullptr;
}

tString cLuxStateMachine::State::Callback(const char *prefix,
                                          const char *suffix) const {
  auto it = names.find(current);
  return it == names.end() ? tString() : prefix + it->second + suffix;
}

void cLuxStateMachine::AddTimer(uint64_t id, float seconds) {
  StopTimer(id);
  timers.push_back({id, seconds});
}

void cLuxStateMachine::StopTimer(uint64_t id) {
  std::erase_if(timers, [id](auto &t) { return t.id == id; });
}

bool cLuxStateMachine::TimerExists(uint64_t id) const {
  return std::any_of(timers.begin(), timers.end(),
                     [id](auto &t) { return t.id == id; });
}

void cLuxStateMachine::Transitions() {
  auto *script = Script();
  if (!script)
    return;
  // Enter callbacks can immediately request another state (Idle -> Wait).
  for (int i = 0; i < 32 && (state.next >= 0 || sub.next >= 0); ++i) {
    bool main = state.next >= 0;
    auto &s = main ? state : sub;
    const char *prefix = main ? "void State_" : "void SubState_";
    int target = s.next;
    if (!s.names.count(target)) {
      s.next = -1;
      continue;
    }
    if (s.current >= 0)
      script->CallVoid(s.Callback(prefix, "_Leave()").c_str());
    if (main)
      timers.clear();
    s.previous = s.current;
    s.current = target;
    s.next = -1;
    script->CallVoid(s.Callback(prefix, "_Enter()").c_str());
  }
}

void cLuxStateMachine::Update(float dt) {
  auto *script = Script();
  if (!script)
    return;
  Transitions();
  if (state.current < 0)
    return;
  for (auto &t : timers) {
    t.left -= dt;
    t.due = t.left <= 0;
  }
  // Remove before dispatch. A callback may cancel or reschedule any timer.
  while (true) {
    auto it = std::find_if(timers.begin(), timers.end(),
                           [](auto &t) { return t.due; });
    if (it == timers.end())
      break;
    auto arg = cLuxScriptObject::cArg::Q(it->id);
    timers.erase(it);
    script->CallArgs(state.Callback("void State_", "_TimerUp(uint64)").c_str(),
                     &arg, 1);
    if (state.next >= 0)
      break;
  }
  Transitions();
  script->CallFloat(state.Callback("void State_", "_Update(float)").c_str(),
                    dt);
  if (sub.current >= 0)
    script->CallFloat(sub.Callback("void SubState_", "_Update(float)").c_str(),
                      dt);
  Transitions();
}

void cLuxStateMachine::Message(int id, void *data) {
  auto *script = Script();
  if (!script)
    return;
  if (state.current < 0 && mpEntity->IsActive())
    Transitions();
  if (state.current < 0)
    return;
  auto *previous = message;
  message = data;
  bool handled = false;
  auto arg = cLuxScriptObject::cArg::I(id);
  if (sub.current >= 0)
    script->CallArgs(sub.Callback("bool SubState_", "_Message(int)").c_str(),
                     &arg, 1, &handled);
  if (!handled)
    script->CallArgs(state.Callback("bool State_", "_Message(int)").c_str(),
                     &arg, 1, &handled);
  if (!handled)
    script->CallArgs("bool State_Default_Message(int)", &arg, 1);
  message = previous;
}
