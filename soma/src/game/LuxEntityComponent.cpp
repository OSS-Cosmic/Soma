#include "LuxEntityComponent.h"
#include "LuxStateMachine.h"
#include "LuxEntityScript.h"
#include "impl/Reflection.h"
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
void cLuxHeadTracker::SetTrackEntity(iLuxEntity* target) {
 mlTargetID=target && target->GetMap()==mpEntity->GetMap()?target->GetID():-1;
}
void cLuxHeadTracker::Setup(const std::vector<tString>& names,const std::vector<float>& muls) {
 auto* mesh=mpEntity->GetMeshEntity();
 if(mesh) for(const auto& bone:mvBones) if(auto* state=mesh->GetBoneStateFromName(bone.name)) {
  state->SetPreTransform(cMatrixf::Identity); state->SetUsePreTransform(false);
 }
 mvBones.clear();
 for(size_t i=0;i<names.size() && i<muls.size();++i)
  if(std::isfinite(muls[i])) {
   cVector3f axis(0,1,0);
   auto* skeleton=mesh?mesh->GetMesh()->GetSkeleton():nullptr;
   if(skeleton) if(auto* rest=skeleton->GetBoneByName(names[i]))
    axis=cMath::MatrixMul(rest->GetInvWorldTransform(),axis); // with the translation: the BoneMuls are tuned to retail's result
   axis.Normalize();
   mvBones.push_back({names[i],muls[i],axis});
  }
}
void cLuxHeadTracker::OnRecieveMessage(const cLuxEntityMessage &message) {
 if(message.mlId==eLuxEntityMessage_ProceduralAnimPause) mbPaused=message.mlX>0;
}
void cLuxHeadTracker::Update(float dt) {
 auto* mesh=mpEntity->GetMeshEntity();
 if(!mesh || mvBones.empty()) return;
 auto* target=mlTargetID<0?nullptr:mpEntity->GetMap()->GetEntityByID(mlTargetID);
 // Without a target the head stays as it is; switched off or paused it turns back.
 if(target && target->GetAttachEntity()) {
  float wanted=0;
  if(mbActive && !mbPaused) {
   cMatrixf frame=mesh->GetWorldMatrix();
   if(!msChestBone.empty()) if(auto* chest=mesh->GetBoneStateFromName(msChestBone)) {
    auto* skeleton=mesh->GetMesh()->GetSkeleton();
    if(skeleton) if(auto* rest=skeleton->GetBoneByName(msChestBone))
     frame=cMath::MatrixMul(chest->GetWorldMatrix(),rest->GetInvWorldTransform());
   }
   auto flat=[](cVector3f v) { v.y=0; v.Normalize(); return v; };
   cVector3f right=flat(cMath::MatrixMul3x3(frame,cVector3f(1,0,0)));
   cVector3f forward=flat(cMath::MatrixMul3x3(frame,cVector3f(0,0,1)));
   if(mfOffset!=0) {
    const cMatrixf turn=cMath::MatrixRotateY(mfOffset);
    right=cMath::MatrixMul(turn,right); forward=cMath::MatrixMul(turn,forward);
   }
   const cVector3f delta=target->GetAttachEntity()->GetWorldPosition()-mesh->GetBoundingVolume()->GetWorldCenter();
   wanted=luxcomponent::BoundedYaw(cMath::Vector3Dot(right,delta),cMath::Vector3Dot(forward,delta),mfMaxAngle);
  }
  mfAngle=luxcomponent::ApproachAngle(mfAngle,wanted,mfSpeedMul,mfMaxSpeed,dt);
 }
 for(const auto& entry:mvBones) if(auto* state=mesh->GetBoneStateFromName(entry.name)) {
  state->SetUsePreTransform(mfAngle!=0);
  state->SetPreTransform(cMath::MatrixQuaternion(cQuaternion(mfAngle*entry.mul,entry.axis)));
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
 while (names >> name) {
   std::replace(name.begin(), name.end(), '$', ' '); // "Bip001$Head" is the bone "Bip001 Head"
   boneNames.push_back(name);
 }
 while (muls >> weight)
   weights.push_back(weight);
 Setup(boneNames, weights);
}

namespace hpl3script {
void *RetainEntityMessageData(void *);
}

// Script timer names and H64 comparisons must share a stable, case-sensitive
// ID.
uint64_t LuxTimerId(const tString &name) {
  uint64_t id = 14695981039346656037ull;
  for (unsigned char ch : name)
    id = (id ^ ch) * 1099511628211ull;
  return id;
}

void cLuxStateMachine::Reflect(hpl::IReflection &context) {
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
    m->AddTimer(LuxTimerId(name), time);
  }>("void AddTimer(const tString& in asId, float afTime)");
  b.Adapter<[](M *m, const tString &name) { m->StopTimer(LuxTimerId(name)); }>(
      "void StopTimer(const tString& in asId)");
  b.Adapter<[](M *m, const tString &name) {
    return m->TimerExists(LuxTimerId(name));
  }>("bool TimerExists(const tString& in asId)");
  b.Adapter<[](M *m) {
    return hpl3script::RetainEntityMessageData(m->message);
  }>("cLuxEntityMessageData@ GetCurrentMessageData()");
  context.Function<[](const tString &s) { return LuxTimerId(s); }>(
      "uint64 H64(const tString&in asStr)");
  context.Function<[](const tString &s) { return LuxTimerId(s); }>(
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
  // One may also switch the entity off: the machine then waits until it is on again.
  for (int i = 0; i < 32 && mpEntity->IsActive() && (state.next >= 0 || sub.next >= 0); ++i) {
    bool main = state.next >= 0;
    auto &s = main ? state : sub;
    const char *prefix = main ? "void State_" : "void SubState_";
    int target = s.next;
    if (!s.IsChange()) {
      s.next = -1;
      continue;
    }
    if (s.current >= 0)
      script->CallVoid(s.Callback(prefix, "_Leave()").c_str());
    if (!mpEntity->IsActive())
      return;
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
  if (state.current < 0)
    return;
  script->CallFloat(state.Callback("void State_", "_Update(float)").c_str(),
                    dt);
  if (sub.current >= 0)
    script->CallFloat(sub.Callback("void SubState_", "_Update(float)").c_str(),
                      dt);
  Transitions();
}

// Retail cLuxStateMachine::OnReset (0x95a120): it starts over from state 0.
void cLuxStateMachine::OnSetActive(bool) {
  timers.clear();
  state.Reset(0);
  sub.Reset(-1);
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
