#include <cstring>
#include <cstdlib>
// HPL3 script API: entity base-object methods (iLuxEntity / cLuxArea /
// cLuxProp / cLuxCritter / cLuxAgent).
//
// Every script entity type is a raw iLuxEntity* (the casts between them keep
// the pointer), so each method has one implementation registered on all the
// entity types. Entity scripts reach these through mBaseObj; map scripts
// through the iLuxEntity@ that Map_GetEntity returns.

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptApi_Structs.h"
#include "impl/ScriptBind.h"
#include "impl/ScriptMathTypes.h"
#include "scriptarray.h"

#include <map>
#include <memory>
#include <vector>
#include <string>

#include "physics/CharacterBody.h"
#include "LuxGuiHandler.h"
#include "LuxBase.h"
#include "LuxEntity.h"
#include "LuxEntityScript.h"
#include "LuxArea.h"
#include "LuxProp.h"
#include "LuxProp_Script.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxMapHelper.h"
#include "LuxPlayer.h"
#include "scene/World.h"
#include "scene/LightSpot.h"
#include "scene/LightPoint.h"
#include "scene/SoundEntity.h"
#include "physics/PhysicsWorld.h"
#include "physics/PhysicsBody.h"
#include "LuxScriptEffect.h"
#include "LuxEffectHandler.h"
#include "scene/Camera.h"
#include "scene/Viewport.h"
#include "graphics/PostEffectComposite.h"
#include "physics/PhysicsJointBall.h"
#include "physics/PhysicsJointHinge.h"
#include "physics/PhysicsJointSlider.h"
#include "scene/MeshEntity.h"
#include "scene/AnimationState.h"
#include "graphics/BoneState.h"

using namespace hpl;

namespace hpl3script {

namespace {

using hpl::script::IsNullObject;
using hpl::script::ScriptMatrix;

iLuxEntity *Ent(iLuxEntity *e) { return IsNullObject(e) ? nullptr : e; }
cLuxEntityScript *Comp(iLuxEntity *e) { return Ent(e) ? e->GetScriptComponent() : nullptr; }
iLuxArea *AsArea(iLuxEntity *e) {
  return Ent(e) && e->GetEntityType() == eLuxEntityType_Area ? static_cast<iLuxArea *>(e) : nullptr;
}
iLuxProp *AsProp(iLuxEntity *e) {
  return Ent(e) && e->GetEntityType() == eLuxEntityType_Prop ? static_cast<iLuxProp *>(e) : nullptr;
}

const std::string kEmpty;

// ------------------------------------------------------------------ identity

const std::string &GetName(iLuxEntity *e) { return Ent(e) ? e->GetName() : kEmpty; }
const std::string &GetClassName(iLuxEntity *e) { return cLuxEntityScript::GetEntityClassName(Ent(e)); }
const std::string &GetEventTag(iLuxEntity *) { return kEmpty; }
const std::string &GetFileName(iLuxEntity *e) {
  if (iLuxProp *p = AsProp(e)) return p->GetFileName();
  return kEmpty;
}
// Parent (eParentType): Area_Sticky parents what it holds so PlayerState_Interact
// can ask it to let go (_Global_BodyIsInteractedWith) and Prop_Grab can refuse
// eParentType_StickyStuck.
int GetParentType(iLuxEntity *e) { return Ent(e) ? e->GetParentType() : -1; }
void SetupParent(iLuxEntity *e, int alType, hpl::script::tID aId, const std::string &asName) {
  if (Ent(e)) e->SetupParent(alType, aId.IsValid() ? (int)aId.mlValue : -1, asName);
}
hpl::script::tID GetParentId(iLuxEntity *e) {
  return Ent(e) && e->GetParentId() >= 0 ? hpl::script::tID((uint64_t)e->GetParentId()) : hpl::script::tID();
}
const std::string &GetParentName(iLuxEntity *e) { return Ent(e) ? e->GetParentName() : kEmpty; }

void SetActive(iLuxEntity *e, bool b) { if (Ent(e)) e->SetActive(b); }
bool IsActive(iLuxEntity *e) { return Ent(e) && e->IsActive(); }

// ------------------------------------------------------------------ transform / bodies

int GetBodyNum(iLuxEntity *e) {
  if (AsArea(e)) return AsArea(e)->GetBody() ? 1 : 0;
  if (iLuxProp *p = AsProp(e)) return p->GetBodyNum();
  return 0;
}
iPhysicsBody *GetBody(iLuxEntity *e, int i) {
  if (iLuxArea *a = AsArea(e)) return i == 0 ? a->GetBody() : nullptr;
  if (iLuxProp *p = AsProp(e)) return i >= 0 && i < p->GetBodyNum() ? p->GetBody(i) : nullptr;
  return nullptr;
}
iPhysicsBody *GetMainBody(iLuxEntity *e) {
  if (iLuxArea *a = AsArea(e)) return a->GetBody();
  if (iLuxProp *p = AsProp(e)) return p->GetBodyNum() > 0 ? p->GetMainBody() : nullptr;
  return nullptr;
}
int GetBodyIndexFromName(iLuxEntity *e, const std::string &n) {
  int num = GetBodyNum(e);
  for (int i = 0; i < num; ++i) {
    iPhysicsBody *b = GetBody(e, i);
    if (!b) continue;
    // Body names are "<entity>_<body>" in the world; match either form.
    const tString &bn = b->GetName();
    if (bn == n || (bn.size() > n.size() && bn.compare(bn.size() - n.size(), n.size(), n) == 0 &&
                    bn[bn.size() - n.size() - 1] == '_'))
      return i;
  }
  return -1;
}
iPhysicsBody *GetBodyFromName(iLuxEntity *e, const std::string &n) {
  int i = GetBodyIndexFromName(e, n);
  return i >= 0 ? GetBody(e, i) : nullptr;
}
iEntity3D *GetAttachEntity(iLuxEntity *e) { return Ent(e) ? e->GetAttachEntity() : nullptr; }

// Body-less props carry SetMeshScaleMul in their mesh entity's matrix; scripts see
// and set the matrix without it.
cVector3f MeshScaleMulOf(iLuxEntity *e) {
  iLuxProp *p = AsProp(e);
  return p && p->GetBodyNum() == 0 ? p->GetMeshScaleMul() : cVector3f(1);
}
ScriptMatrix GetMatrix(iLuxEntity *e) {
  iEntity3D *a = GetAttachEntity(e);
  if (!a) return ScriptMatrix(cMatrixf::Identity);
  const cVector3f s = MeshScaleMulOf(e);
  if (s == cVector3f(1) || s.x == 0 || s.y == 0 || s.z == 0) return ScriptMatrix(a->GetWorldMatrix());
  return ScriptMatrix(cMath::MatrixMul(a->GetWorldMatrix(), cMath::MatrixScale(cVector3f(1.0f / s.x, 1.0f / s.y, 1.0f / s.z))));
}
cVector3f GetPosition(iLuxEntity *e) {
  iEntity3D *a = GetAttachEntity(e);
  return a ? a->GetWorldPosition() : cVector3f(0);
}
void SetMatrix(iLuxEntity *e, const ScriptMatrix &m) {
  cMatrixf mtx = m;
  if (iPhysicsBody *b = GetMainBody(e)) { b->SetMatrix(mtx); return; }
  if (iEntity3D *a = GetAttachEntity(e)) {
    const cVector3f s = MeshScaleMulOf(e);
    a->SetMatrix(s == cVector3f(1) ? mtx : cMath::MatrixMul(mtx, cMath::MatrixScale(s)));
  }
}
void SetPosition(iLuxEntity *e, const cVector3f &v) {
  if (iPhysicsBody *b = GetMainBody(e)) { b->SetPosition(v); return; }
  if (iEntity3D *a = GetAttachEntity(e)) a->SetPosition(v);
}
const cVector3f &GetOnLoadScale(iLuxEntity *e) {
  static const cVector3f kOne(1);
  if (iLuxProp *p = AsProp(e)) return p->GetOnLoadScale();
  return kOne;
}
ScriptMatrix GetOnLoadTransform(iLuxEntity *e) {
  if (iLuxProp *p = AsProp(e)) return ScriptMatrix(p->GetOnLoadTransform());
  if (iLuxArea *a = AsArea(e)) return ScriptMatrix(a->GetOnLoadTransform());
  return GetMatrix(e);
}

// ------------------------------------------------------------------ sound / effects

cSoundEntity *PlaySound(iLuxEntity *e, const std::string &n, const std::string &f, bool remove, bool attach) {
  return Ent(e) ? e->PlaySound(n, f, remove, attach) : nullptr;
}
cParticleSystem *CreateParticleSystem(iLuxEntity *e, const std::string &n, const std::string &f, bool remove, bool attach) {
  if (!Ent(e) || f.empty()) return nullptr;
  cParticleSystem *ps = e->GetMap()->GetWorld()->CreateParticleSystem(e->GetName() + "_" + n, f, 1, remove);
  iEntity3D *a = e->GetAttachEntity();
  if (ps && a) {
    if (attach) a->AddChild(ps);
    else ps->SetMatrix(a->GetWorldMatrix());
  }
  return ps;
}

// ------------------------------------------------------------------ interaction / callbacks

bool IsLookedAtByPlayer(iLuxEntity *e) { return Ent(e) && e->IsLookedAtByPlayer(); }
void SetIsInteractedWith(iLuxEntity *e, bool b) { if (Comp(e)) Comp(e)->SetIsInteractedWith(b); }
bool IsInteractedWith(iLuxEntity *e) { return Comp(e) && Comp(e)->IsInteractedWith(); }
void SetMaxInteractDistance(iLuxEntity *e, float f) { if (Ent(e)) e->SetMaxFocusDistance(f); }
// Retail iLuxEntity +0x2b0, default 2.0 (the port's max focus distance).
float GetMaxInteractDistance(iLuxEntity *e) { return Ent(e) ? e->GetMaxFocusDistance() : 0.0f; }
void SetInteractionDisabled(iLuxEntity *e, bool b) { if (Ent(e)) e->SetInteractionDisabled(b); }
void SetPlayerInteractCallback(iLuxEntity *e, const std::string &f, bool remove) {
  if (Ent(e)) e->SetPlayerInteractCallback(f, remove);
}
void SetPlayerLookAtCallback(iLuxEntity *e, const std::string &f, bool remove, bool, bool, float, float) {
  if (Ent(e)) e->SetPlayerLookAtCallback(f, remove);
}
bool HasPlayerInteractCallback(iLuxEntity *e) { return Ent(e) && e->HasPlayerInteractCallback(); }

// Retail iLuxEntity::CanInteract/OnInteract/GetInteractIconId (0xb4da30/0xb4db70/0xb4dfb0):
// forward to the entity's script class; OnInteract first runs the player interact callback.
bool CanInteract(iLuxEntity *e, int alType, iPhysicsBody *apBody) {
  if (!Ent(e)) return false;
  if (cLuxEntityScript *c = Comp(e)) return c->CanInteract(alType, apBody, e->HasPlayerInteractCallback());
  return e->CanInteract(apBody);
}
bool OnInteract(iLuxEntity *e, int alType, iPhysicsBody *apBody, const cVector3f &avPos, const std::string &asData) {
  if (!Ent(e)) return false;
  if (getenv("HPL_DEBUG_PLAYER")) {
    cCamera *pCam = gpBase->mpPlayer ? gpBase->mpPlayer->GetCamera() : nullptr;
    cVector3f vCam = pCam ? pCam->GetPosition() : cVector3f(0);
    Log("[pdbg] OnInteract '%s' body '%s' focus %s cam %s dist %g bodypos %s\n", e->GetName().c_str(),
        apBody ? apBody->GetName().c_str() : "", avPos.ToString().c_str(), vCam.ToString().c_str(),
        cMath::Vector3Dist(avPos, vCam), apBody ? apBody->GetWorldPosition().ToString().c_str() : "");
  }
  if (cLuxEntityScript *c = Comp(e)) {
    const bool bHadCallback = e->HasPlayerInteractCallback();
    e->RunInteractCallbackFunc();
    return c->OnInteract(alType, apBody, avPos, asData, bHadCallback);
  }
  return e->OnInteract(apBody, avPos);
}
int GetInteractIconId(iLuxEntity *e, int alType, iPhysicsBody *apBody) {
  if (cLuxEntityScript *c = Comp(e)) return c->GetInteractIconId(alType, apBody, -1);
  return -1;
}
void ChangeConnectionState(iLuxEntity *e, int s) { if (Ent(e)) e->SendConnectionStateChange(s); }

// ------------------------------------------------------------------ sleep / update

void WakeUp(iLuxEntity *e) { if (Comp(e)) Comp(e)->WakeUp(); }
void SetAutoSleep(iLuxEntity *e, bool b) { if (Comp(e)) Comp(e)->SetAutoSleep(b); }
bool GetAutoSleep(iLuxEntity *e) { return Comp(e) && Comp(e)->GetAutoSleep(); }
bool IsSleeping(iLuxEntity *e) { return Comp(e) && Comp(e)->IsSleeping(); }
void SetVariableUpdateRate(iLuxEntity *e, float f) { if (Comp(e)) Comp(e)->SetVariableUpdateRate(f); }
void SetSaveDataIsUpdated(iLuxEntity *, bool) {}

// ------------------------------------------------------------------ timers

std::string Num(uint64_t id) { return cLuxEntityScript::NumericTimerId(id); }

void TimerClearAll(iLuxEntity *e) { if (Comp(e)) Comp(e)->TimerClearAll(); }
void TimerAddN(iLuxEntity *e, uint64_t id, float t, const std::string &f, bool create, bool repeat) {
  if (Comp(e)) Comp(e)->TimerAdd(Num(id), true, id, t, f, create, repeat);
}
void TimerRemoveN(iLuxEntity *e, uint64_t id) { if (Comp(e)) Comp(e)->TimerRemove(Num(id)); }
bool TimerExistsN(iLuxEntity *e, uint64_t id) { return Comp(e) && Comp(e)->TimerExists(Num(id)); }
float TimerGetTimeLeftN(iLuxEntity *e, uint64_t id) { return Comp(e) ? Comp(e)->TimerGetTimeLeft(Num(id)) : 0.0f; }
void TimerSetPausedN(iLuxEntity *e, uint64_t id, bool b) { if (Comp(e)) Comp(e)->TimerSetPaused(Num(id), b); }
bool TimerTimeHasPassedN(iLuxEntity *e, uint64_t id, float l) {
  return !Comp(e) || Comp(e)->TimerTimeHasPassed(Num(id), true, id, l);
}
float TimerGetValueN(iLuxEntity *e, uint64_t id, float a, float b, int, bool) {
  return Comp(e) ? Comp(e)->TimerGetValue(Num(id), a, b) : b;
}
void TimerAddS(iLuxEntity *e, const std::string &id, float t, const std::string &f, bool create, bool repeat) {
  if (Comp(e)) Comp(e)->TimerAdd(id, false, 0, t, f, create, repeat);
}
void TimerRemoveS(iLuxEntity *e, const std::string &id) { if (Comp(e)) Comp(e)->TimerRemove(id); }
bool TimerExistsS(iLuxEntity *e, const std::string &id) { return Comp(e) && Comp(e)->TimerExists(id); }
float TimerGetTimeLeftS(iLuxEntity *e, const std::string &id) { return Comp(e) ? Comp(e)->TimerGetTimeLeft(id) : 0.0f; }
void TimerSetPausedS(iLuxEntity *e, const std::string &id, bool b) { if (Comp(e)) Comp(e)->TimerSetPaused(id, b); }
bool TimerTimeHasPassedS(iLuxEntity *e, const std::string &id, float l) {
  return !Comp(e) || Comp(e)->TimerTimeHasPassed(id, false, 0, l);
}
float TimerGetValueS(iLuxEntity *e, const std::string &id, float a, float b, int, bool) {
  return Comp(e) ? Comp(e)->TimerGetValue(id, a, b) : b;
}

// ------------------------------------------------------------------ cLuxArea

iPhysicsBody *GetAreaBody(iLuxEntity *e) { return AsArea(e) ? AsArea(e)->GetBody() : nullptr; }
void SetCheckCollision(iLuxEntity *e, bool b) { if (Comp(e)) Comp(e)->SetCheckCollision(b); }
bool GetCheckCollision(iLuxEntity *e) { return Comp(e) && Comp(e)->GetCheckCollision(); }
void SetupCheckCollision(iLuxEntity *e, bool center, bool dyn, bool stat, bool chars) {
  if (Comp(e)) Comp(e)->SetupCheckCollision(center, dyn, stat, chars);
}
const cVector3f &GetSize(iLuxEntity *e) {
  static const cVector3f kZero(0);
  return AsArea(e) ? AsArea(e)->GetSize() : kZero;
}
void AreaMoveLinearTo(iLuxEntity *e, const cVector3f &avGoal, float afAcc, float afMaxSpeed, float afSlowdownDist,
                      bool abResetSpeed, const std::string &asCallback) {
  if (iLuxArea *a = AsArea(e)) a->MoveLinearTo(avGoal, afAcc, afMaxSpeed, afSlowdownDist, abResetSpeed, asCallback);
}
bool CheckCharacterCollision(iLuxEntity *e, iCharacterBody *b, cLuxMap *) {
  iLuxArea *a = AsArea(e);
  if (!a || !b || !a->GetBody()) return false;
  cBoundingVolume *bv = a->GetBody()->GetBoundingVolume();
  cVector3f p = b->GetPosition();
  return cMath::CheckPointInAABBIntersection(p, bv->GetMin(), bv->GetMax());
}

// ------------------------------------------------------------------ cLuxProp

// abGlobalSpace (root motion in world space) is not supported; the animation plays in local space.
int PropPlayAnimation(iLuxEntity *e, const std::string &n, float fade, bool loop, bool transition, const std::string &cb, bool) {
  iLuxProp *p = AsProp(e);
  if (!p || !p->GetMeshEntity()) return -1;
  if (p->GetMeshEntity()->GetAnimationStateIndex(n) < 0) return -1;
  return p->PlayAnimation(n, fade, loop, transition, cb);
}

// cLuxAgent (scripted agents are cLuxProp_Script with a character body).
cLuxProp_Script *AsAgent(iLuxEntity *e) { return dynamic_cast<cLuxProp_Script *>(AsProp(e)); }
iCharacterBody *AgentGetCharBody(iLuxEntity *e) {
  cLuxProp_Script *a = AsAgent(e);
  iCharacterBody *b = a ? a->GetAgentCharBody() : nullptr;
  return b ? b : static_cast<iCharacterBody *>(hpl::script::NullObject());
}
bool AgentGetStaticCollider(iLuxEntity *e) {
  cLuxProp_Script *a = AsAgent(e);
  return a ? a->GetStaticCollider() : true;
}
void AgentSetStaticCollider(iLuxEntity *e, bool x) {
  if (cLuxProp_Script *a = AsAgent(e)) a->SetStaticCollider(x);
}
// Retail iLuxEntity::GetAnimationIsPlaying (0xb35b10): only the animation the
// entity last started counts. Checking every state kept looping or fading
// states "playing" forever, so e.g. the handheld terminal's leave state (which
// waits for the hands animation) never ended and interaction stayed off.
bool PropGetAnimationIsPlaying(iLuxEntity *e) {
  iLuxProp *p = AsProp(e);
  cMeshEntity *m = p ? p->GetMeshEntity() : nullptr;
  if (!m) return false;
  const int idx = p->GetCurrentAnimIndex();
  if (idx < 0 || idx >= m->GetAnimationStateNum()) return false;
  return !m->GetAnimationState(idx)->IsOver();
}
void PropSetNormalizeAnimationWeights(iLuxEntity *, bool) {}
void PropStopAllAnimations(iLuxEntity *e, float fade) {
  iLuxProp *p = AsProp(e);
  if (p && p->GetMeshEntity()) {
    p->GetMeshEntity()->Stop();
    p->ClearCurrentAnim(); // retail StopAllAnimations resets the current animation
  }
}
void PropStopAnimationIdx(iLuxEntity *e, int idx, float fade) {
  iLuxProp *p = AsProp(e);
  cMeshEntity *m = p ? p->GetMeshEntity() : nullptr;
  if (m && idx >= 0 && idx < m->GetAnimationStateNum()) m->GetAnimationState(idx)->FadeOut(fade);
}
void PropStopAnimationName(iLuxEntity *e, const std::string &n, float fade) {
  iLuxProp *p = AsProp(e);
  cMeshEntity *m = p ? p->GetMeshEntity() : nullptr;
  if (m) PropStopAnimationIdx(e, m->GetAnimationStateIndex(n), fade);
}
cMeshEntity *PropGetMeshEntity(iLuxEntity *e) { return Ent(e) ? e->GetMeshEntity() : nullptr; }
void PropSetEffectsActive(iLuxEntity *e, bool b, bool fade) { if (iLuxProp *p = AsProp(e)) p->SetEffectsActive(b, fade); }
bool PropGetEffectsActive(iLuxEntity *e) { return AsProp(e) && AsProp(e)->GetEffectsActive(); }
float PropGetEffectsOnTime(iLuxEntity *e) { return AsProp(e) ? AsProp(e)->GetEffectsOnTime() : 1.0f; }
float PropGetEffectsOffTime(iLuxEntity *e) { return AsProp(e) ? AsProp(e)->GetEffectsOffTime() : 1.0f; }
void PropSetEffectBaseColor(iLuxEntity *e, const cColor &c) { if (iLuxProp *p = AsProp(e)) p->SetEffectBaseColor(c); }
void PropFadeEffectBaseColor(iLuxEntity *e, const cColor &c, float t) { if (iLuxProp *p = AsProp(e)) p->FadeEffectBaseColor(c, t); }
const cColor &PropGetEffectBaseColor(iLuxEntity *e) {
  static const cColor kWhite(1, 1);
  return AsProp(e) ? AsProp(e)->GetEffectBaseColor() : kWhite;
}
void PropSetIsDoor(iLuxEntity *, bool) {}
void PropSetIsClosedDoor(iLuxEntity *, bool) {}
iPhysicsJoint *PropGetJoint(iLuxEntity *e, int i) { return AsProp(e) ? AsProp(e)->GetJointAt(i) : nullptr; }
int PropGetJointNum(iLuxEntity *e) { return AsProp(e) ? AsProp(e)->GetJointNum() : 0; }
void PropSetHealth(iLuxEntity *e, float f) { if (iLuxProp *p = AsProp(e)) p->SetHealth(f); }
float PropGetHealth(iLuxEntity *e) { return AsProp(e) ? AsProp(e)->GetHealth() : 0.0f; }
bool PropGetStaticPhysics(iLuxEntity *e) { return AsProp(e) && AsProp(e)->IsStaticPhysics(); }
void PropSetStaticPhysics(iLuxEntity *e, bool b) { if (iLuxProp *p = AsProp(e)) p->SetStaticPhysics(b); }

// ------------------------------------------------------------------ cCamera

// HPL3 cCamera::GetMatrix is the camera's world transform (inverse view).
ScriptMatrix CameraGetMatrix(cCamera *c) {
  return IsNullObject(c) ? ScriptMatrix(cMatrixf::Identity) : ScriptMatrix(cMath::MatrixInverse(c->GetViewMatrix()));
}
ScriptMatrix CameraGetRotationMatrix(cCamera *c) {
  return IsNullObject(c) ? ScriptMatrix(cMatrixf::Identity) : ScriptMatrix(c->GetRotationMatrix());
}
void CameraSetVelocity(cCamera *, const cVector3f &) {} // motion blur input; unused here
void CameraSetRotateMode(cCamera *c, int m) { if (!IsNullObject(c)) c->SetRotateMode((eCameraRotateMode)m); }
int CameraGetRotateMode(cCamera *c) { return IsNullObject(c) ? 0 : (int)c->GetRotateMode(); }
void CameraSetRotationMatrix(cCamera *c, const ScriptMatrix &m) { if (!IsNullObject(c)) c->SetRotationMatrix(cMatrixf(m)); }

// ------------------------------------------------------------------ physics joints

int JointGetType(iPhysicsJoint *j) {
  if (IsNullObject(j)) return ePhysicsJointType_LastEnum;
  ePhysicsJointType t = j->GetType();
  return t == ePhysicsJointType_Screw ? (int)ePhysicsJointType_LastEnum : (int)t; // HPL3 has no screw joint
}
iPhysicsJointBall *ToJointBall(iPhysicsJoint *j) { return IsNullObject(j) ? nullptr : dynamic_cast<iPhysicsJointBall *>(j); }
iPhysicsJointHinge *ToJointHinge(iPhysicsJoint *j) { return IsNullObject(j) ? nullptr : dynamic_cast<iPhysicsJointHinge *>(j); }
iPhysicsJointSlider *ToJointSlider(iPhysicsJoint *j) { return IsNullObject(j) ? nullptr : dynamic_cast<iPhysicsJointSlider *>(j); }

// ------------------------------------------------------------------ id lookups
// HPL3 tID for entities is the entity id; bodies use their unique id.

cLuxMap *IdMap() { return gpBase && gpBase->mpMapHandler ? gpBase->mpMapHandler->GetCurrentMap() : nullptr; }
// tID is an app-primitive value type: by value it sits inline in the argument
// slot, so read it as its uint64.
iLuxEntity *IdEntity(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = IdMap();
  if (!m || !id.IsValid()) return nullptr;
  if (id.mlValue == (uint64_t)cLuxPlayerEntityProxy::kID)
    return gpBase->mpPlayer ? gpBase->mpPlayer->GetEntityProxy() : nullptr;
  return m->GetEntityByID((int)id.mlValue);
}
iPhysicsBody *IdBody(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = IdMap();
  if (!m || !id.IsValid() || !m->GetPhysicsWorld()) return nullptr;
  cPhysicsBodyIterator it = m->GetPhysicsWorld()->GetBodyIterator();
  while (it.HasNext()) {
    iPhysicsBody *b = it.Next();
    if ((uint64_t)(uintptr_t)b == id.mlValue) return b;
  }
  return nullptr;
}

iLuxEntity *IdProp(uint64_t alId) { return AsProp(IdEntity(alId)); }

// Joint ids from .ent files repeat between entities, so a joint's script id is
// its address; cLux_ID_Joint only returns joints that still exist in the world.
hpl::script::tID JointGetID(iPhysicsJoint *j) {
  return IsNullObject(j) || !j ? hpl::script::tID() : hpl::script::tID((uint64_t)(uintptr_t)j);
}
iPhysicsJoint *IdJoint(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = IdMap();
  if (!m || !id.IsValid() || !m->GetPhysicsWorld()) return nullptr;
  cPhysicsJointIterator it = m->GetPhysicsWorld()->GetJointIterator();
  while (it.HasNext()) {
    iPhysicsJoint *j = it.Next();
    if ((uint64_t)(uintptr_t)j == id.mlValue) return j;
  }
  return nullptr;
}
// HPL3 joint sound setters onto HPL2's joint (ePhysicsJointSpeed values match).
template <class J> void JointSetMoveSpeedType(J *j, int t) { if (!IsNullObject(j)) j->SetMoveSpeedType((ePhysicsJointSpeed)t); }
template <class J> void JointSetMaxLimitSound(J *j, const std::string &s, float afMinSpeed) {
  if (IsNullObject(j)) return;
  j->GetMaxLimit()->msSound = s;
  j->GetMaxLimit()->mfMinSpeed = afMinSpeed;
}
template <class J> void JointSetMinLimitSound(J *j, const std::string &s, float afMinSpeed) {
  if (IsNullObject(j)) return;
  j->GetMinLimit()->msSound = s;
  j->GetMinLimit()->mfMinSpeed = afMinSpeed;
}
template <class J> void JointSetAllowPositionReset(J *, bool) {} // HPL2 joints have no position reset
template <class J> hpl::script::tID JointGetIDT(J *j) { return JointGetID(j); }
template <class J> void RegisterJointMethods(const char *asType) {
  hpl::script::RegMethod(asType, "tID GetID()", &hpl::script::GenObj<&JointGetIDT<J>>);
  hpl::script::RegMethod(asType, "void SetMoveSpeedType(ePhysicsJointSpeed aType)", &hpl::script::GenObj<&JointSetMoveSpeedType<J>>);
  hpl::script::RegMethod(asType, "void SetMaxLimitSound(const tString&in asSound, float afMinSpeed)",
                         &hpl::script::GenObj<&JointSetMaxLimitSound<J>>);
  hpl::script::RegMethod(asType, "void SetMinLimitSound(const tString&in asSound, float afMinSpeed)",
                         &hpl::script::GenObj<&JointSetMinLimitSound<J>>);
  hpl::script::RegMethod(asType, "void SetAllowPositionReset(bool abX)", &hpl::script::GenObj<&JointSetAllowPositionReset<J>>);
}
iLuxEntity *IdArea(uint64_t alId) { return AsArea(IdEntity(alId)); }
iLuxEntity *ToProp(iLuxEntity *e) { return AsProp(e); }
iLuxEntity *ToArea(iLuxEntity *e) { return AsArea(e); }

// Retail cGlobalScriptFuncs::Entity_CallEntityInteract (0x93ad60): the named body
// (or the main body), focus at the body's position plus the offset, then the
// entity's OnInteract.
void CallEntityInteract(const std::string &asEntity, const std::string &asBody, const cVector3f &avPos,
                        const std::string &asData) {
  cLuxMap *m = IdMap();
  iLuxEntity *e = m ? m->GetEntityByName(asEntity) : nullptr;
  if (!e) {
    Error("Entity_CallEntityInteract: could not find entity '%s'\n", asEntity.c_str());
    return;
  }
  iPhysicsBody *b = asBody.empty() ? GetMainBody(e) : GetBodyFromName(e, asBody);
  if (!asBody.empty() && !b) {
    Error("Entity_CallEntityInteract: entity '%s' has no body '%s'\n", asEntity.c_str(), asBody.c_str());
    return;
  }
  const cVector3f vPos = (b ? b->GetWorldPosition() : GetPosition(e)) + avPos;
  OnInteract(e, 0, b, vPos, asData);
}

// ------------------------------------------------------------------ character body directions
// iCharacterBody methods taking eCharDir (the generator has no mapping for it).
bool CharDirOk(iCharacterBody *b, int d) { return b && !IsNullObject(b) && d >= 0 && d < eCharDir_LastEnum; }
#define CHAR_DIR_SET(Name) \
  void Char##Name(iCharacterBody *b, int d, float f) { if (CharDirOk(b, d)) b->Name((eCharDir)d, f); }
#define CHAR_DIR_GET(Name) \
  float Char##Name(iCharacterBody *b, int d) { return CharDirOk(b, d) ? b->Name((eCharDir)d) : 0.0f; }
CHAR_DIR_SET(Move)
CHAR_DIR_SET(SetMaxPositiveMoveSpeed) CHAR_DIR_GET(GetMaxPositiveMoveSpeed)
CHAR_DIR_SET(SetMaxNegativeMoveSpeed) CHAR_DIR_GET(GetMaxNegativeMoveSpeed)
CHAR_DIR_SET(SetMoveSpeed) CHAR_DIR_GET(GetMoveSpeed)
CHAR_DIR_SET(SetMoveAcc) CHAR_DIR_GET(GetMoveAcc)
CHAR_DIR_SET(SetMoveDeacc) CHAR_DIR_GET(GetMoveDeacc)
CHAR_DIR_SET(SetMoveOppositeDirAccMul) CHAR_DIR_GET(GetMoveOppositeDirAccMul)
#undef CHAR_DIR_SET
#undef CHAR_DIR_GET

// iCharacterBody methods whose HPL2 signatures differ from HPL3's
// (pointer out-params, by-value returns).
const cVector3f &CharGetSize(iCharacterBody *b) {
  static thread_local cVector3f v;
  v = b && !IsNullObject(b) ? b->GetSize() : cVector3f(0);
  return v;
}
bool CharCheckCharacterFits(iCharacterBody *b, const cVector3f &avPos, bool abFeet, int alSizeIdx, cVector3f &avOutPush) {
  avOutPush = cVector3f(0);
  return b && !IsNullObject(b) && b->CheckCharacterFits(avPos, abFeet, alSizeIdx, &avOutPush);
}
bool CharCheckRayIntersection(iCharacterBody *b, const cVector3f &avStart, const cVector3f &avEnd, float &afOutDist,
                              cVector3f &avOutNormal) {
  afOutDist = 0;
  avOutNormal = cVector3f(0);
  return b && !IsNullObject(b) && b->CheckRayIntersection(avStart, avEnd, &afOutDist, &avOutNormal);
}
const ScriptMatrix &CharGetMoveMatrix(iCharacterBody *b) {
  static thread_local ScriptMatrix m;
  m = ScriptMatrix(b && !IsNullObject(b) ? b->GetMoveMatrix() : cMatrixf::Identity);
  return m;
}

// ------------------------------------------------------------------ prop screens
// cLuxProp GUI: run by cLuxGuiHandler, drawn onto the screen submesh (cLuxGuiScreen).
void PropCreateAndSetupGui(iLuxEntity *e, std::string asSubMesh, const cColor &aColorMul, const cColor &aClearColor,
                           const cColor &aOfflineColor, const cVector2f &avScreenSize) {
  if (AsProp(e) && gpGuiHandler)
    gpGuiHandler->CreatePropGui(e, asSubMesh, aColorMul, aClearColor, aOfflineColor, avScreenSize);
}
void PropSetOnGuiFunction(iLuxEntity *e, const std::string &asFunc) {
  if (AsProp(e) && gpGuiHandler) gpGuiHandler->SetPropGuiFunction(e, asFunc);
}
void PropSetGuiActive(iLuxEntity *e, bool abX, float afFadeTime) {
  if (AsProp(e) && gpGuiHandler) gpGuiHandler->SetPropGuiActive(e, abX, afFadeTime);
}
bool PropIsGuiActive(iLuxEntity *e) { return AsProp(e) && gpGuiHandler && gpGuiHandler->IsPropGuiActive(e); }
bool PropHasActiveGui(iLuxEntity *e) { return PropIsGuiActive(e); }
bool PropSetGuiIsFocused(iLuxEntity *e, bool abX, bool abShowMouse) {
  return AsProp(e) && gpGuiHandler && gpGuiHandler->SetPropGuiFocused(e, abX, abShowMouse);
}
bool PropIsGuiFocused(iLuxEntity *e) { return AsProp(e) && gpGuiHandler && gpGuiHandler->IsPropGuiFocused(e); }
void PropSetGuiUpdateWhenOutOfView(iLuxEntity *e, bool abX) {
  if (AsProp(e) && gpGuiHandler) gpGuiHandler->SetPropGuiUpdateWhenOutOfView(e, abX);
}
void PropSetGuiVariableFPS(iLuxEntity *e, float afX) {
  if (AsProp(e) && gpGuiHandler) gpGuiHandler->SetPropGuiVariableFPS(e, afX);
}
void PropSetGuiSetUseInput(iLuxEntity *e, bool abX) {
  if (AsProp(e) && gpGuiHandler) gpGuiHandler->SetPropGuiUseInput(e, abX);
}
void PropForceGuiCacheUpdate(iLuxEntity *e) {
  if (AsProp(e) && gpGuiHandler) gpGuiHandler->ForcePropGuiUpdate(e);
}
// Retail picks the cache resolution from the projected screen size; the port
// renders every screen at its virtual size, so the factor has no effect.
void PropSetGuiCacheAtScreenSize(iLuxEntity *, float) {}

// ------------------------------------------------------------------ socket attachments
// iLuxEntity::AttachToSocket / UpdateEntityAttachment / RemoveEntityAttachment
// (retail 0xb36590 / 0xb3a880 / 0xb26390). The port's meshes keep sockets as
// bones named "Socket_<name>"; the attached entity follows the bone's world
// matrix (plus the offset it had when attached, unless snapped).
struct Attachment {
  int mlParentId;
  tString msSocket;
  bool mbUseRotation;
  cMatrixf m_mtxOffset;
};
std::map<int, Attachment> gmapAttachments; // child entity id -> attachment

cBoneState *FindSocketBone(iLuxEntity *apParent, const tString &asSocket) {
  cMeshEntity *pMesh = Ent(apParent) ? apParent->GetMeshEntity() : nullptr;
  if (!pMesh) return nullptr;
  if (cBoneState *b = pMesh->GetBoneStateFromName("Socket_" + asSocket)) return b;
  return pMesh->GetBoneStateFromName(asSocket);
}
void AttachToSocket(iLuxEntity *e, iLuxEntity *apParent, const std::string &asSocket, bool abUseRotation,
                    bool abSnapToParent, bool) {
  if (!Ent(e) || !Ent(apParent)) return;
  cBoneState *pBone = FindSocketBone(apParent, asSocket);
  if (!pBone) {
    Error("AttachToSocket: '%s' has no socket '%s'\n", apParent->GetName().c_str(), asSocket.c_str());
    return;
  }
  Attachment att{apParent->GetID(), asSocket, abUseRotation, cMatrixf::Identity};
  if (!abSnapToParent)
    att.m_mtxOffset = cMath::MatrixMul(cMath::MatrixInverse(pBone->GetWorldMatrix()), static_cast<cMatrixf>(GetMatrix(e)));
  gmapAttachments[e->GetID()] = att;
}
// Retail global Entity_AttachToSocket(name, parent, socket, useRotation, snap).
bool EntityAttachToSocketByName(const std::string &asName, const std::string &asParent, const std::string &asSocket,
                                bool abUseRotation, bool abSnapToParent) {
  cLuxMap *m = IdMap();
  iLuxEntity *e = m ? m->GetEntityByName(asName) : nullptr;
  iLuxEntity *pParent = m ? m->GetEntityByName(asParent) : nullptr;
  if (!e || !pParent || !FindSocketBone(pParent, asSocket)) {
    Error("Entity_AttachToSocket: could not attach '%s' to socket '%s' of '%s'\n", asName.c_str(), asSocket.c_str(),
          asParent.c_str());
    return false;
  }
  AttachToSocket(e, pParent, asSocket, abUseRotation, abSnapToParent, false);
  return true;
}
void RemoveEntityAttachment(iLuxEntity *e) {
  if (Ent(e)) gmapAttachments.erase(e->GetID());
}
void UpdateEntityAttachment(iLuxEntity *e) {
  if (!Ent(e)) return;
  auto it = gmapAttachments.find(e->GetID());
  if (it == gmapAttachments.end()) return;
  cLuxMap *m = IdMap();
  iLuxEntity *pParent = m ? m->GetEntityByID(it->second.mlParentId) : nullptr;
  cBoneState *pBone = pParent ? FindSocketBone(pParent, it->second.msSocket) : nullptr;
  if (!pBone) {
    gmapAttachments.erase(it);
    return;
  }
  cMatrixf mtx = cMath::MatrixMul(pBone->GetWorldMatrix(), it->second.m_mtxOffset);
  if (!it->second.mbUseRotation) {
    cMatrixf mtxOwn = GetMatrix(e);
    mtxOwn.SetTranslation(mtx.GetTranslation());
    mtx = mtxOwn;
  }
  SetMatrix(e, ScriptMatrix(mtx));
}
hpl::script::tID BodyGetID(iPhysicsBody *b) {
  // .ent body ids repeat between entities and areas have -1, so the script id is the address.
  return IsNullObject(b) || !b ? hpl::script::tID() : hpl::script::tID((uint64_t)(uintptr_t)b);
}
void PropSetAllowMapTransfer(iLuxEntity *, bool) {} // single-map port: nothing transfers

// HPL3 "frozen" is Newton's sleep state. Prop_Slide wakes the frozen bodies
// resting in a drawer on first interact (GetBodiesInAABB + GetFrozen + Enable);
// a body asleep in contact is not woken by the drawer starting to move.
bool BodyGetFrozen(iPhysicsBody *b) { return !IsNullObject(b) && b && !b->GetEnabled(); }

void WorldGetBodiesInAABB(asIScriptGeneric *g) {
  auto *world = static_cast<iPhysicsWorld *>(g->GetObject());
  const cVector3f &vMin = **static_cast<cVector3f **>(g->GetAddressOfArg(0));
  const cVector3f &vMax = **static_cast<cVector3f **>(g->GetAddressOfArg(1));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(2));
  if (IsNullObject(world) || !world || !out) return;
  cBoundingVolume bv;
  bv.SetLocalMinMax(vMin, vMax);
  std::vector<iPhysicsBody *> vBodies;
  world->GetBodiesInBV(&bv, &vBodies);
  for (iPhysicsBody *pBody : vBodies) out->InsertLast(&pBody);
}
// TEMP_DRAWER: trace forces the slide state applies.
void TempBodyAddForce(iPhysicsBody *b, const cVector3f &f) {
  if (IsNullObject(b) || !b) return;
  static int n = 0;
  if ((n++ % 20) == 0)
    Log("TEMP_DRAWER AddForce '%s' force %s mass %g enabled %d vel %s joints %d pos %s\n", b->GetName().c_str(), f.ToString().c_str(), b->GetMass(), (int)b->GetEnabled(), b->GetLinearVelocity().ToString().c_str(), b->GetJointNum(), b->GetWorldPosition().ToString().c_str());
  b->AddForce(f);
}
// [pdbg] trace throw impulses.
void PDbgBodyAddImpulse(iPhysicsBody *b, const cVector3f &v) {
  if (IsNullObject(b) || !b) return;
  b->AddImpulse(v);
  if (getenv("HPL_DEBUG_PLAYER"))
    Log("[pdbg] AddImpulse '%s' impulse %s mass %g vel after %s\n", b->GetName().c_str(), v.ToString().c_str(), b->GetMass(),
        b->GetLinearVelocity().ToString().c_str());
}
// ------------------------------------------------------------ swing door support

// HPL2 spells it GetMassCentre (local space, as in HPL3).
cVector3f BodyGetMassCenter(iPhysicsBody *b) { return IsNullObject(b) || !b ? cVector3f(0) : b->GetMassCentre(); }

// cEntityBodyExtraData@: a new ref struct (refcount 1, handed to the script
// as is) holding the body's local transform in the entity.
void PropGetBodyExtraDataGeneric(asIScriptGeneric *g) {
  iLuxProp *p = AsProp(static_cast<iLuxEntity *>(g->GetObject()));
  const int lIdx = *static_cast<int *>(g->GetAddressOfArg(0));
  S_cEntityBodyExtraData *pData = nullptr;
  if (p && lIdx >= 0 && lIdx < p->GetBodyExtraDataNum()) {
    pData = static_cast<S_cEntityBodyExtraData *>(NewScriptRefStruct("cEntityBodyExtraData"));
    if (pData) pData->m_mtxLocalTransform = ScriptMatrix(p->GetBodyExtraData(lIdx).m_mtxLocalTransform);
  }
  *static_cast<void **>(g->GetAddressOfReturnLocation()) = pData;
}

// Scripts hold cEntity3DIterator@ handles but HPL2's iterator is a value type:
// hand out slots of a ring (iterators are used right away, one loop at a time).
cEntity3DIterator *NewChildIterator(iEntity3D *apEntity) {
  static std::vector<std::unique_ptr<cEntity3DIterator>> vRing(32);
  static size_t lNext = 0;
  std::unique_ptr<cEntity3DIterator> &slot = vRing[lNext++ % vRing.size()];
  slot = std::make_unique<cEntity3DIterator>(apEntity->GetChildIterator());
  return slot.get();
}
template <class T> cEntity3DIterator *EntityGetChildIterator(T *e) {
  return IsNullObject(e) || !e ? nullptr : NewChildIterator(static_cast<iEntity3D *>(e));
}
bool ChildItHasNext(cEntity3DIterator *it) { return !IsNullObject(it) && it && it->HasNext(); }
iEntity3D *ChildItNext(cEntity3DIterator *it) { return IsNullObject(it) || !it ? nullptr : it->Next(); }
iEntity3D *ChildItPeekNext(cEntity3DIterator *it) { return IsNullObject(it) || !it ? nullptr : it->PeekNext(); }

// Plays the animation on top of the current ones (no fade-out of the others).
void AppendAnimation(iLuxEntity *e, const std::string &asName, bool abLoop) {
  iLuxProp *p = AsProp(e);
  cMeshEntity *pMesh = p ? p->GetMeshEntity() : nullptr;
  if (!pMesh) return;
  const int lIdx = pMesh->GetAnimationStateIndex(asName);
  if (lIdx < 0) {
    Error("Could not find animation '%s' for entity '%s'\n", asName.c_str(), p->GetName().c_str());
    return;
  }
  pMesh->Play(lIdx, abLoop, false);
}

// By the body's .ent id (what iPhysicsBody::GetUniqueID returns).
iPhysicsBody *PropGetBodyFromID(iLuxEntity *e, int alID) {
  iLuxProp *p = AsProp(e);
  return p ? p->GetBodyFromID(alID) : nullptr;
}
cSubMesh *MeshGetSubMesh(cMesh *m, unsigned int alIdx) {
  return IsNullObject(m) || !m || alIdx >= (unsigned int)m->GetSubMeshNum() ? nullptr : m->GetSubMesh(alIdx);
}
void MapPreloadParticleSystem(cLuxMap *, const std::string &asFile) { gpBase->PreloadParticleSystem(asFile); }
cMesh *ResourcesCreateMesh(const std::string &asName) {
  return gpBase->mpEngine->GetResources()->GetMeshManager()->CreateMesh(asName);
}
void PreloadParticleSystem(const std::string &asFile) { gpBase->PreloadParticleSystem(asFile); }
void PreloadEntity(const std::string &asFile) {
  cLuxMap *m = gpBase->mpMapHandler ? gpBase->mpMapHandler->GetCurrentMap() : nullptr;
  if (!m) m = gpBase->mpCurrentMapLoading;
  if (m) m->PreloadEntity(asFile);
}

// Grabbed props ignore the player until they are outside the character body.
void PropSetMeshScaleMul(iLuxEntity *e, const cVector3f &v) {
  if (iLuxProp *p = AsProp(e)) p->SetMeshScaleMul(v);
}
void PropFadeInMeshEntity(iLuxEntity *e, float t) {
  if (iLuxProp *p = AsProp(e)) p->FadeInMeshEntity(t);
}
void PropSetDisableCollisionUntilOutSidePlayer(iLuxEntity *e, bool b) {
  if (iLuxProp *p = AsProp(e)) p->SetDisableCollisionUntilOutSidePlayer(b);
}
// Deferred: cLuxMap destroys queued entities after the update.
bool MapDestroyEntity(cLuxMap *m, iLuxEntity *e) {
  if (IsNullObject(m) || !Ent(e)) return false;
  m->DestroyEntity(e);
  return true;
}
float LightLevelAtPos(const cVector3f &avPos, iLight *apSkip, float afRadiusAdd) {
  std::vector<iLight *> vSkip;
  if (apSkip && !IsNullObject(apSkip)) vSkip.push_back(apSkip);
  return gpBase->mpMapHelper->GetLightLevelAtPos(avPos, vSkip.empty() ? nullptr : &vSkip, afRadiusAdd);
}

// ------------------------------------------------------------------ script effects

void EffectSetActive(cLuxScriptEffectBase *b, bool x) { if (!IsNullObject(b) && b) b->mbActive = x; }
bool EffectIsActive(cLuxScriptEffectBase *b) { return !IsNullObject(b) && b && b->mbActive; }
asIScriptObject *EffectHandlerGetEffect(cLuxEffectHandler *, int id) {
  cLuxScriptEffect *e = cLuxScriptEffect::GetFromID(id);
  return e ? e->GetScriptInstance() : nullptr;
}

// ------------------------------------------------------------------ bodies / joints by name
// Retail cGlobalScriptFuncs Body_* / Joint_*: names are the world names
// ("<entity>_<body>"); a missing name is ignored, as maps break joints that
// are not always there (e.g. 01_02 "<tentacle>_connection_joint").

iPhysicsBody *BodyByName(const std::string &asName) {
  cLuxMap *m = IdMap();
  return m && m->GetPhysicsWorld() ? m->GetPhysicsWorld()->GetBody(asName) : nullptr;
}
iPhysicsJoint *JointByName(const std::string &asName) {
  cLuxMap *m = IdMap();
  return m && m->GetPhysicsWorld() ? m->GetPhysicsWorld()->GetJoint(asName) : nullptr;
}
cVector3f BodyToWorldDir(iPhysicsBody *b, const cVector3f &v, bool abLocal) {
  return abLocal ? cMath::MatrixMul3x3(b->GetWorldMatrix(), v) : v;
}
void BodyAddForceByName(const std::string &n, const cVector3f &v, bool abLocal) {
  if (iPhysicsBody *b = BodyByName(n)) b->AddForce(BodyToWorldDir(b, v, abLocal));
}
void BodyAddImpulseByName(const std::string &n, const cVector3f &v, bool abLocal) {
  if (iPhysicsBody *b = BodyByName(n)) {
    b->Enable();
    b->AddImpulse(BodyToWorldDir(b, v, abLocal));
  }
}
void BodySetCollidesByName(const std::string &n, bool abX) {
  if (iPhysicsBody *b = BodyByName(n)) b->SetCollide(abX);
}
std::string BodyGetEntityName(const std::string &n) {
  iPhysicsBody *b = BodyByName(n);
  iLuxEntity *e = b ? static_cast<iLuxEntity *>(b->GetUserData()) : nullptr;
  return e ? e->GetName() : std::string();
}
void JointBreakByName(const std::string &n) {
  if (iPhysicsJoint *j = JointByName(n)) j->Break();
}
bool JointIsBrokenByName(const std::string &n) {
  iPhysicsJoint *j = JointByName(n);
  return j ? j->IsBroken() : false;
}
void JointSetBreakableByName(const std::string &n, bool abX) {
  if (iPhysicsJoint *j = JointByName(n)) j->SetBreakable(abX);
}
float JointGetForceSizeByName(const std::string &n) {
  iPhysicsJoint *j = JointByName(n);
  return j ? j->GetForceSize() : 0.0f;
}
iLuxEntity *GetBodyEntity(iPhysicsBody *b) {
  return IsNullObject(b) || !b ? nullptr : static_cast<iLuxEntity *>(b->GetUserData());
}

// Sound entities have no HPL2 id; as with bodies the script id is the address.
hpl::script::tID SoundEntityGetID(cSoundEntity *s) {
  return IsNullObject(s) || !s ? hpl::script::tID() : hpl::script::tID((uint64_t)(uintptr_t)s);
}
cSoundEntity *IdSoundEntity(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = IdMap();
  if (!m || !id.IsValid() || !m->GetWorld()) return nullptr;
  cSoundEntityIterator it = m->GetWorld()->GetSoundEntityIterator();
  while (it.HasNext()) {
    cSoundEntity *s = it.Next();
    if ((uint64_t)(uintptr_t)s == id.mlValue) return s;
  }
  return nullptr;
}
// Billboards have no HPL2 id either. cLux_ID_Billboard must return a real null
// for a gone billboard: Effect_Screen destroys whatever non-null it gets back.
hpl::script::tID BillboardGetID(cBillboard *b) {
  return IsNullObject(b) || !b ? hpl::script::tID() : hpl::script::tID((uint64_t)(uintptr_t)b);
}
cBillboard *IdBillboard(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = IdMap();
  if (!m || !id.IsValid() || !m->GetWorld()) return nullptr;
  cBillboardIterator it = m->GetWorld()->GetBillboardIterator();
  while (it.HasNext()) {
    cBillboard *b = it.Next();
    if ((uint64_t)(uintptr_t)b == id.mlValue) return b;
  }
  return nullptr;
}

// Lights have no HPL2 id either: the script id is the iLight address.
// cLux_ID_Light must return a real null for a gone light (the player
// flashlight checks the cast result against null every frame).
hpl::script::tID LightGetID(iLight *l) {
  return IsNullObject(l) || !l ? hpl::script::tID() : hpl::script::tID((uint64_t)(uintptr_t)l);
}
iLight *IdLight(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = IdMap();
  if (!m || !id.IsValid() || !m->GetWorld()) return nullptr;
  cLightListIterator it = m->GetWorld()->GetLightIterator();
  while (it.HasNext()) {
    iLight *l = it.Next();
    if ((uint64_t)(uintptr_t)l == id.mlValue) return l;
  }
  return nullptr;
}
// Retail script lights start at Brightness 1 with intensity = radius * Brightness;
// HPL2 lights start dark, so let SetRadius drive the intensity.
cLightSpot *WorldCreateLightSpot(cWorld *w, const std::string &asName, const std::string &asGobo, bool abStatic) {
  if (IsNullObject(w) || !w) return nullptr;
  cLightSpot *l = w->CreateLightSpot(asName, asGobo, abStatic);
  if (l) l->SetIntensityFollowsRadius(true);
  return l;
}
cLightPoint *WorldCreateLightPoint(cWorld *w, const std::string &asName, const std::string &asGobo, bool abStatic) {
  if (IsNullObject(w) || !w) return nullptr;
  cLightPoint *l = w->CreateLightPoint(asName, asGobo, abStatic);
  if (l) l->SetIntensityFollowsRadius(true);
  return l;
}
hpl::script::tID WorldCreateLightSpotID(cWorld *w, const std::string &n, const std::string &g, bool s) {
  return LightGetID(WorldCreateLightSpot(w, n, g, s));
}
hpl::script::tID WorldCreateLightPointID(cWorld *w, const std::string &n, const std::string &g, bool s) {
  return LightGetID(WorldCreateLightPoint(w, n, g, s));
}

// Retail Entity_GetCollide: do the bodies of the two entities touch. "Player"
// is the player's character body.
bool EntityGetCollide(const std::string &a, const std::string &b) {
  cLuxMap *m = IdMap();
  if (!m) return false;
  const std::string &sContainer = b == "Player" ? b : a;
  const std::string &sEntity = b == "Player" ? a : b;
  iLuxEntity *pEntity = m->GetEntityByName(sEntity);
  if (!pEntity) return false;
  iLuxCollideCallbackContainer *pContainer = nullptr;
  if (sContainer == "Player") pContainer = gpBase->mpPlayer;
  else pContainer = m->GetEntityByName(sContainer);
  return pContainer && pContainer->CheckEntityCollision(pEntity, m);
}

// ------------------------------------------------------------------ viewport / post effects
// SOMA effect scripts look up post effects the renderer here does not have
// (ChromaticAberration, ImageTrail, ...). Hand out the inert object instead of
// null so they keep running with no visible effect.

void *ViewportGetPostEffectComposite(cViewport *v) {
  cPostEffectComposite *c = IsNullObject(v) ? nullptr : v->GetPostEffectComposite();
  return c ? (void *)c : hpl::script::NullObject();
}
void CompositeAddPostEffect(cPostEffectComposite *c, iPostEffect *p, int prio) {
  if (!IsNullObject(c) && c && p) c->AddPostEffect(p, prio);
}

// ------------------------------------------------------------------ registration

const char *const kScriptEntityTypes[] = {"iLuxEntity", "cLuxArea", "cLuxProp", "cLuxCritter", "cLuxAgent"};

// Retail iLuxEntity::CheckEntityCollision(iLuxEntity*): do the bodies of the two
// entities touch, in the current map. The engine's version also takes the map,
// so the generated binding never matched (Area_DoorwayTrigger saw no player).
bool EntityCheckEntityCollision(iLuxEntity *e, iLuxEntity *other) {
  cLuxMap *m = IdMap();
  if (!m || IsNullObject(e) || !e || IsNullObject(other) || !other) return false;
  return e->CheckEntityCollision(other, m);
}

// Retail iLuxEntity::CheckShapeCollision: does the shape at a_mtx touch any of
// the entity's bodies.
bool EntityCheckShapeCollision(iLuxEntity *e, iCollideShape *apShape, const ScriptMatrix &a_mtx, cLuxMap *apMap) {
  if (IsNullObject(e) || !e || !apShape) return false;
  cLuxMap *m = apMap ? apMap : IdMap();
  if (!m) return false;
  iPhysicsWorld *pWorld = m->GetPhysicsWorld();
  const cMatrixf mtx = a_mtx;
  cCollideData collideData;
  collideData.SetMaxSize(1);
  for (int i = 0; i < e->GetBodyNum(); ++i) {
    iPhysicsBody *pBody = e->GetBody(i);
    if (!pBody || !pBody->GetShape()) continue;
    if (pWorld->CheckShapeCollision(apShape, mtx, pBody->GetShape(), pBody->GetLocalMatrix(), collideData, 1, false))
      return true;
  }
  return false;
}

iCollideShape *WorldCreateSphereShape(iPhysicsWorld *w, const cVector3f &avRadii, const ScriptMatrix &a_mtx) {
  cMatrixf mtx = a_mtx;
  return w ? w->CreateSphereShape(avRadii, &mtx) : nullptr;
}
iCollideShape *WorldCreateCylinderShape(iPhysicsWorld *w, float afRadius, float afHeight, const ScriptMatrix &a_mtx) {
  cMatrixf mtx = a_mtx;
  return w ? w->CreateCylinderShape(afRadius, afHeight, &mtx) : nullptr;
}

struct M {
  const char *decl;
  asGENFUNC_t func;
  bool areaOnly;
};

#define G(f) &hpl::script::GenObj<&f>
const M kEntityMethods[] = {
    {"const tString& GetName()", G(GetName), false},
    {"const tString& GetClassName()", G(GetClassName), false},
    {"const tString& GetEventTag()", G(GetEventTag), false},
    {"const tString& GetFileName()", G(GetFileName), false},
    {"void AppendAnimation(const tString&in asName, bool abLoop)", G(AppendAnimation), false},
    {"int GetParentType()", G(GetParentType), false},
    {"void SetupParent(int alTypeId, tID alId, const tString &in asName)", G(SetupParent), false},
    {"tID GetParentId()", G(GetParentId), false},
    {"const tString& GetParentName()", G(GetParentName), false},
    {"void SetActive(bool abX)", G(SetActive), false},
    {"bool IsActive()", G(IsActive), false},
    {"int GetBodyNum()", G(GetBodyNum), false},
    {"iPhysicsBody@ GetBody(int alIdx)", G(GetBody), false},
    {"iPhysicsBody@ GetMainBody()", G(GetMainBody), false},
    {"int GetBodyIndexFromName(const tString&in asName)", G(GetBodyIndexFromName), false},
    {"iPhysicsBody@ GetBodyFromName(const tString&in asName)", G(GetBodyFromName), false},
    {"iEntity3D@ GetAttachEntity()", G(GetAttachEntity), false},
    {"cMatrixf GetMatrix()", G(GetMatrix), false},
    {"cVector3f GetPosition()", G(GetPosition), false},
    {"void SetMatrix(const cMatrixf&in a_mtxTransform)", G(SetMatrix), false},
    {"void SetPosition(const cVector3f&in avPos)", G(SetPosition), false},
    {"const cVector3f& GetOnLoadScale()", G(GetOnLoadScale), false},
    {"cMatrixf GetOnLoadTransform()", G(GetOnLoadTransform), false},
    {"cSoundEntity@ PlaySound(const tString&in asName, const tString&in asFile, bool abRemoveWhenDone, bool abAttach)", G(PlaySound), false},
    {"cParticleSystem@ CreateParticleSystem(const tString&in asName, const tString&in asFile, bool abRemoveWhenDone, bool abAttach)", G(CreateParticleSystem), false},
    {"bool IsLookedAtByPlayer()", G(IsLookedAtByPlayer), false},
    {"void SetIsInteractedWith(bool abX)", G(SetIsInteractedWith), false},
    {"bool IsInteractedWith()", G(IsInteractedWith), false},
    {"void SetMaxInteractDistance(float afX)", G(SetMaxInteractDistance), false},
    {"float GetMaxInteractDistance()", G(GetMaxInteractDistance), false},
    {"void SetInteractionDisabled(bool abX)", G(SetInteractionDisabled), false},
    {"void SetPlayerInteractCallback(const tString &in asCallbackFunc, bool abRemoveWhenInteracted)", G(SetPlayerInteractCallback), false},
    {"void SetPlayerLookAtCallback(const tString &in asCallbackFunc, bool abRemoveWhenLookedAt, bool abCheckCenterOfScreen, bool abCheckRayIntersection, float afMaxDistance, float afCallbackDelay)", G(SetPlayerLookAtCallback), false},
    {"bool HasPlayerInteractCallback()", G(HasPlayerInteractCallback), false},
    {"bool CanInteract(int alType, iPhysicsBody@ apBody)", G(CanInteract), false},
    {"bool OnInteract(int alType, iPhysicsBody@ apBody, const cVector3f &in avFocusPos, const tString&in asData)", G(OnInteract), false},
    {"int GetInteractIconId(int alType, iPhysicsBody@ apBody)", G(GetInteractIconId), false},
    {"void AttachToSocket(iLuxEntity@ apEntity, const tString&in asSocket, bool abUseRotation, bool abSnapToParent, bool abLocked=false)", G(AttachToSocket), false},
    {"void RemoveEntityAttachment()", G(RemoveEntityAttachment), false},
    {"void UpdateEntityAttachment()", G(UpdateEntityAttachment), false},
    {"void ChangeConnectionState(int alState)", G(ChangeConnectionState), false},
    {"void WakeUp()", G(WakeUp), false},
    {"void SetAutoSleep(bool abX)", G(SetAutoSleep), false},
    {"bool GetAutoSleep()", G(GetAutoSleep), false},
    {"bool IsSleeping()", G(IsSleeping), false},
    {"void SetVariableUpdateRate(float afX)", G(SetVariableUpdateRate), false},
    {"void SetSaveDataIsUpdated(bool abX)", G(SetSaveDataIsUpdated), false},
    {"void Timer_ClearAll()", G(TimerClearAll), false},
    {"void Timer_Add(uint64 alID, float afTime, const tString&in asFunc=\"\", bool abCreateIfExist=true, bool abRepeat=false)", G(TimerAddN), false},
    {"void Timer_Remove(uint64 alID)", G(TimerRemoveN), false},
    {"bool Timer_Exists(uint64 alID)", G(TimerExistsN), false},
    {"float Timer_GetTimeLeft(uint64 alID)", G(TimerGetTimeLeftN), false},
    {"void Timer_SetPaused(uint64 alID, bool abX)", G(TimerSetPausedN), false},
    {"bool Timer_TimeHasPassed(uint64 alID, float afLength)", G(TimerTimeHasPassedN), false},
    {"float Timer_GetValue(uint64 alID, float afMin=0, float afMax=1, eEasing aEasing=eEasing_Linear, bool abAbsValue=false)", G(TimerGetValueN), false},
    {"void Timer_Add(const tString&in asID, float afTime, const tString&in asFunc=\"\", bool abCreateIfExist=true, bool abRepeat=false)", G(TimerAddS), false},
    {"void Timer_Remove(const tString&in asID)", G(TimerRemoveS), false},
    {"bool Timer_Exists(const tString&in asID)", G(TimerExistsS), false},
    {"float Timer_GetTimeLeft(const tString&in asID)", G(TimerGetTimeLeftS), false},
    {"void Timer_SetPaused(const tString&in asID, bool abX)", G(TimerSetPausedS), false},
    {"bool Timer_TimeHasPassed(const tString&in asID, float afLength)", G(TimerTimeHasPassedS), false},
    {"float Timer_GetValue(const tString&in asID, float afMin=0, float afMax=1, eEasing aEasing=eEasing_Linear, bool abAbsValue=false)", G(TimerGetValueS), false},
    {"iPhysicsBody@ GetAreaBody()", G(GetAreaBody), true},
    {"void SetCheckCollision(bool abX)", G(SetCheckCollision), true},
    {"bool GetCheckCollision()", G(GetCheckCollision), true},
    {"void SetupCheckCollision(bool abCheckIfCenterInSide, bool abCheckDynamic, bool abCheckStatic, bool abCheckCharacters)", G(SetupCheckCollision), true},
    {"const cVector3f& GetSize()", G(GetSize), true},
    {"bool CheckCharacterCollision(iCharacterBody @apBody, cLuxMap @apMap)", G(CheckCharacterCollision), true},
    {"void MoveLinearTo(const cVector3f&in avGoal, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed, const tString&in asCallback=\"\")", G(AreaMoveLinearTo), true},
};
const M kPropMethods[] = {
    {"int PlayAnimation(const tString&in asName, float afFadeTime=0.3f, bool abLoop=false, bool abPlayTransition=true, const tString&in asCallback=\"\", bool abGlobalSpace=false)", G(PropPlayAnimation), false},
    {"bool GetAnimationIsPlaying()", G(PropGetAnimationIsPlaying), false},
    {"void SetNormalizeAnimationWeights(bool abX)", G(PropSetNormalizeAnimationWeights), false},
    {"void StopAllAnimations(float afFadeTime)", G(PropStopAllAnimations), false},
    {"void StopAnimation(const tString&in asName, float afFadeTime)", G(PropStopAnimationName), false},
    {"void StopAnimation(int alIdx, float afFadeTime)", G(PropStopAnimationIdx), false},
    {"cMeshEntity@ GetMeshEntity()", G(PropGetMeshEntity), false},
    {"void SetEffectBaseColor(const cColor&in aColor)", G(PropSetEffectBaseColor), false},
    {"void FadeEffectBaseColor(const cColor &in aDestColor, float afTime)", G(PropFadeEffectBaseColor), false},
    {"const cColor& GetEffectBaseColor()", G(PropGetEffectBaseColor), false},
    {"void SetEffectsActive(bool abActive, bool abFadeAndPlaySounds)", G(PropSetEffectsActive), false},
    {"bool GetEffectsActive()", G(PropGetEffectsActive), false},
    {"float GetEffectsOnTime()", G(PropGetEffectsOnTime), false},
    {"float GetEffectsOffTime()", G(PropGetEffectsOffTime), false},
    {"void SetIsDoor(bool abX)", G(PropSetIsDoor), false},
    {"void SetIsClosedDoor(bool abX)", G(PropSetIsClosedDoor), false},
    {"iPhysicsJoint@ GetJoint(int alIdx)", G(PropGetJoint), false},
    {"int GetJointNum()", G(PropGetJointNum), false},
    {"void SetHealth(float afX)", G(PropSetHealth), false},
    {"float GetHealth()", G(PropGetHealth), false},
    {"bool GetStaticPhysics()", G(PropGetStaticPhysics), false},
    {"void SetStaticPhysics(bool abX)", G(PropSetStaticPhysics), false},
};
#undef G

} // namespace

void RegisterEntityFunctions(asIScriptEngine *) {
  hpl::script::RegFunc("iLuxEntity@ cLux_ID_Entity(tID a_idEntity)", &hpl::script::Gen<&IdEntity>);
  hpl::script::RegFunc("bool Entity_AttachToSocket(const tString &in asName, const tString &in asParentName, "
                       "const tString &in asParentSocketName, bool abUseRotation, bool abSnapToParent=true)",
                       &hpl::script::Gen<&EntityAttachToSocketByName>);
  hpl::script::RegFunc("iPhysicsBody@ cLux_ID_Body(tID a_idBody)", &hpl::script::Gen<&IdBody>);
  hpl::script::RegMethod("iPhysicsBody", "tID GetID()", &hpl::script::GenObj<&BodyGetID>);
  hpl::script::RegFunc("iPhysicsJoint@ cLux_ID_Joint(tID a_idJoint)", &hpl::script::Gen<&IdJoint>);
  hpl::script::RegFunc("iLuxEntity@ cLux_GetBodyEntity(iPhysicsBody@ apBody)", &hpl::script::Gen<&GetBodyEntity>);
  hpl::script::RegFunc("cSoundEntity@ cLux_ID_SoundEntity(tID a_idSoundEntity)", &hpl::script::Gen<&IdSoundEntity>);
  hpl::script::RegMethod("cSoundEntity", "tID GetID()", &hpl::script::GenObj<&SoundEntityGetID>);
  hpl::script::RegFunc("cBillboard@ cLux_ID_Billboard(tID aID)", &hpl::script::Gen<&IdBillboard>);
  hpl::script::RegMethod("cBillboard", "tID GetID()", &hpl::script::GenObj<&BillboardGetID>);
  hpl::script::RegFunc("iLight@ cLux_ID_Light(tID aID)", &hpl::script::Gen<&IdLight>);
  for (const char *t : {"iLight", "cLightSpot", "cLightPoint", "cLightDirectional"})
    hpl::script::RegMethod(t, "tID GetID()", &hpl::script::GenObj<&LightGetID>);
  hpl::script::RegMethod("cWorld", "cLightSpot@ CreateLightSpot(const tString &in asName, const tString &in asGobo, bool abStatic)",
                         &hpl::script::GenObj<&WorldCreateLightSpot>);
  hpl::script::RegMethod("cWorld", "cLightPoint@ CreateLightPoint(const tString &in asName, const tString &in asGobo, bool abStatic)",
                         &hpl::script::GenObj<&WorldCreateLightPoint>);
  hpl::script::RegMethod("cWorld", "tID CreateLightSpotID(const tString &in asName, const tString &in asGobo, bool abStatic)",
                         &hpl::script::GenObj<&WorldCreateLightSpotID>);
  hpl::script::RegMethod("cWorld", "tID CreateLightPointID(const tString &in asName, const tString &in asGobo, bool abStatic)",
                         &hpl::script::GenObj<&WorldCreateLightPointID>);
  hpl::script::RegFunc("void Body_AddForce(const tString &in asBodyName, const cVector3f &in avForce, bool abLocalSpace)", &hpl::script::Gen<&BodyAddForceByName>);
  hpl::script::RegFunc("void Body_AddImpulse(const tString &in asBodyName, const cVector3f &in avImpulse, bool abLocalSpace)", &hpl::script::Gen<&BodyAddImpulseByName>);
  hpl::script::RegFunc("void Body_SetCollides(const tString &in asBodyName, bool abCollides)", &hpl::script::Gen<&BodySetCollidesByName>);
  hpl::script::RegFunc("tString Body_GetEntityName(const tString &in asBodyName)", &hpl::script::Gen<&BodyGetEntityName>);
  hpl::script::RegFunc("void Joint_Break(const tString &in asJointName)", &hpl::script::Gen<&JointBreakByName>);
  hpl::script::RegFunc("bool Joint_IsBroken(const tString &in asJointName)", &hpl::script::Gen<&JointIsBrokenByName>);
  hpl::script::RegFunc("void Joint_SetBreakable(const tString &in asJointName, bool abBreakable)", &hpl::script::Gen<&JointSetBreakableByName>);
  hpl::script::RegFunc("float Joint_GetForceSize(const tString &in asJointName)", &hpl::script::Gen<&JointGetForceSizeByName>);
  hpl::script::RegFunc("bool Entity_GetCollide(const tString&in asEntityA, const tString&in asEntityB)", &hpl::script::Gen<&EntityGetCollide>);
  hpl::script::RegMethod("iPhysicsBody", "cVector3f GetMassCenter() const", &hpl::script::GenObj<&BodyGetMassCenter>);
  hpl::script::RegMethod("iPhysicsBody", "bool GetFrozen()", &hpl::script::GenObj<&BodyGetFrozen>);
  hpl::script::RegMethod("iPhysicsBody", "void AddForce(const cVector3f &in avForce)", &hpl::script::GenObj<&TempBodyAddForce>); // TEMP_DRAWER
  hpl::script::RegMethod("iPhysicsBody", "void AddImpulse(const cVector3f &in avImpulse)", &hpl::script::GenObj<&PDbgBodyAddImpulse>); // [pdbg]
  hpl::script::RegMethod("iPhysicsWorld", "void GetBodiesInAABB(const cVector3f&in avMin, const cVector3f&in avMax, array<iPhysicsBody@> &inout apBodyVec)", &WorldGetBodiesInAABB);
  hpl::script::RegMethod("cLuxProp", "cEntityBodyExtraData@ GetBodyExtraData(int alIdx)", &PropGetBodyExtraDataGeneric);
  hpl::script::RegMethod("iPhysicsBody", "cEntity3DIterator@ GetChildIterator()", &hpl::script::GenObj<&EntityGetChildIterator<iPhysicsBody>>);
  hpl::script::RegMethod("iEntity3D", "cEntity3DIterator@ GetChildIterator()", &hpl::script::GenObj<&EntityGetChildIterator<iEntity3D>>);
  hpl::script::RegMethod("cMeshEntity", "cEntity3DIterator@ GetChildIterator()", &hpl::script::GenObj<&EntityGetChildIterator<cMeshEntity>>);
  hpl::script::RegMethod("cSubMeshEntity", "cEntity3DIterator@ GetChildIterator()", &hpl::script::GenObj<&EntityGetChildIterator<cSubMeshEntity>>);
  hpl::script::RegMethod("cEntity3DIterator", "bool HasNext()", &hpl::script::GenObj<&ChildItHasNext>);
  hpl::script::RegMethod("cEntity3DIterator", "iEntity3D@ Next()", &hpl::script::GenObj<&ChildItNext>);
  hpl::script::RegMethod("cEntity3DIterator", "iEntity3D@ PeekNext()", &hpl::script::GenObj<&ChildItPeekNext>);
  hpl::script::RegFunc("cMesh@ cResources_CreateMesh(const tString&in asName)", &hpl::script::Gen<&ResourcesCreateMesh>);
  hpl::script::RegMethod("cLuxProp", "iPhysicsBody@ GetBodyFromID(int alID)", &hpl::script::GenObj<&PropGetBodyFromID>);
  hpl::script::RegMethod("cMesh", "cSubMesh@ GetSubMesh(uint alIdx)", &hpl::script::GenObj<&MeshGetSubMesh>);
  hpl::script::RegMethod("cLuxMap", "void PreloadParticleSystem(const tString&in asFile)", &hpl::script::GenObj<&MapPreloadParticleSystem>);
  hpl::script::RegFunc("void cLux_PreloadParticleSystem(const tString &in asFile)", &hpl::script::Gen<&PreloadParticleSystem>);
  hpl::script::RegFunc("void cLux_PreloadEntity(const tString &in asFile)", &hpl::script::Gen<&PreloadEntity>);
  RegisterJointMethods<iPhysicsJoint>("iPhysicsJoint");
  RegisterJointMethods<iPhysicsJointHinge>("iPhysicsJointHinge");
  RegisterJointMethods<iPhysicsJointBall>("iPhysicsJointBall");
  RegisterJointMethods<iPhysicsJointSlider>("iPhysicsJointSlider");
  for (const char *t : {"iLuxEntity", "cLuxProp"})
    hpl::script::RegMethod(t, "void SetMeshScaleMul(const cVector3f&in avScale)", &hpl::script::GenObj<&PropSetMeshScaleMul>);
  hpl::script::RegMethod("cLuxProp", "void FadeInMeshEntity(float afTime)", &hpl::script::GenObj<&PropFadeInMeshEntity>);
  hpl::script::RegMethod("cLuxProp", "void SetDisableCollisionUntilOutSidePlayer(bool abX)",
                         &hpl::script::GenObj<&PropSetDisableCollisionUntilOutSidePlayer>);
  hpl::script::RegMethod("cLuxMap", "bool DestroyEntity(iLuxEntity @apEntity)", &hpl::script::GenObj<&MapDestroyEntity>);
  hpl::script::RegFunc("float cLux_GetLightLevelAtPos(const cVector3f&in avPos, iLight @apSkipLight, float afRadiusAdd)",
                       &hpl::script::Gen<&LightLevelAtPos>);
  hpl::script::RegMethod("iLuxEntity", "cMeshEntity@ GetMeshEntity()", &hpl::script::GenObj<&PropGetMeshEntity>);
  for (const char *t : {"cLuxProp", "cLuxCritter", "cLuxAgent"})
    hpl::script::RegMethod(t, "void SetAllowMapTransfer(bool abX)", &hpl::script::GenObj<&PropSetAllowMapTransfer>);
  hpl::script::RegMethod("cViewport", "cPostEffectComposite@ GetPostEffectComposite()", &hpl::script::GenObj<&ViewportGetPostEffectComposite>);
  hpl::script::RegMethod("cPostEffectComposite", "void AddPostEffect(iPostEffect@ apPostEffect, int alPrio)", &hpl::script::GenObj<&CompositeAddPostEffect>);
  hpl::script::RegMethod("cLuxEffect", "void SetActive(bool abX)", &hpl::script::GenObj<&EffectSetActive>);
  hpl::script::RegMethod("cLuxEffect", "bool IsActive()", &hpl::script::GenObj<&EffectIsActive>);
  hpl::script::RegMethod("cLuxEffectHandler", "iScrEffect_Interface@ GetEffect(int alId)", &hpl::script::GenObj<&EffectHandlerGetEffect>);
  hpl::script::RegMethod("cCamera", "cMatrixf GetMatrix()", &hpl::script::GenObj<&CameraGetMatrix>);
  hpl::script::RegMethod("cCamera", "cMatrixf GetRotationMatrix()", &hpl::script::GenObj<&CameraGetRotationMatrix>);
  hpl::script::RegMethod("cCamera", "void SetVelocity(const cVector3f&in avVel)", &hpl::script::GenObj<&CameraSetVelocity>);
  hpl::script::RegMethod("cCamera", "void SetRotateMode(eCameraRotateMode aMode)", &hpl::script::GenObj<&CameraSetRotateMode>);
  hpl::script::RegMethod("cCamera", "eCameraRotateMode GetRotateMode()", &hpl::script::GenObj<&CameraGetRotateMode>);
  hpl::script::RegMethod("cCamera", "void SetRotationMatrix(const cMatrixf&in a_mtxRot)", &hpl::script::GenObj<&CameraSetRotationMatrix>);
  for (const char *jt : {"iPhysicsJoint", "iPhysicsJointBall", "iPhysicsJointHinge", "iPhysicsJointSlider"})
    hpl::script::RegMethod(jt, "ePhysicsJointType GetType()", &hpl::script::GenObj<&JointGetType>);
  hpl::script::RegFunc("iPhysicsJointBall@ cPhysics_ToJointBall(iPhysicsJoint@ apJoint)", &hpl::script::Gen<&ToJointBall>);
  hpl::script::RegFunc("iPhysicsJointHinge@ cPhysics_ToJointHinge(iPhysicsJoint@ apJoint)", &hpl::script::Gen<&ToJointHinge>);
  hpl::script::RegFunc("iPhysicsJointSlider@ cPhysics_ToJointSlider(iPhysicsJoint@ apJoint)", &hpl::script::Gen<&ToJointSlider>);
  hpl::script::RegFunc("cLuxProp@ cLux_ID_Prop(tID aID)", &hpl::script::Gen<&IdProp>);
  hpl::script::RegFunc("cLuxArea@ cLux_ID_Area(tID aID)", &hpl::script::Gen<&IdArea>);
  hpl::script::RegFunc("cLuxProp@ cLux_ToProp(iLuxEntity @apEntity)", &hpl::script::Gen<&ToProp>);
  hpl::script::RegFunc("cLuxArea@ cLux_ToArea(iLuxEntity @apEntity)", &hpl::script::Gen<&ToArea>);
  hpl::script::RegFunc("void Entity_CallEntityInteract(const tString&in asEntityName, const tString&in asBodyName=\"\", const cVector3f&in avFocusBodyOffset=cVector3f_Zero, const tString&in asData=\"\")",
                       &hpl::script::Gen<&CallEntityInteract>);
  using hpl::script::GenObj;
  const char *t = "iCharacterBody";
  hpl::script::RegMethod(t, "void Move(eCharDir aDir, float afMul)", &GenObj<&CharMove>);
  hpl::script::RegMethod(t, "const cVector3f& GetSize()", &GenObj<&CharGetSize>);
  hpl::script::RegMethod(t, "bool CheckCharacterFits(const cVector3f &in avPosition, bool abFeetPosition, int alSizeIdx, cVector3f &out avOutPushBackVec)", &GenObj<&CharCheckCharacterFits>);
  hpl::script::RegMethod(t, "bool CheckRayIntersection(const cVector3f &in avStart, const cVector3f &in avEnd, float &out afOutDistance, cVector3f &out avOutNormalVec)", &GenObj<&CharCheckRayIntersection>);
  hpl::script::RegMethod(t, "const cMatrixf& GetMoveMatrix()", &GenObj<&CharGetMoveMatrix>);
#define CHAR_DIR_REG(Name) \
    hpl::script::RegMethod(t, "void Set" #Name "(eCharDir aDir, float afX)", &GenObj<&CharSet##Name>); \
    hpl::script::RegMethod(t, "float Get" #Name "(eCharDir aDir)", &GenObj<&CharGet##Name>);
    CHAR_DIR_REG(MaxPositiveMoveSpeed)
    CHAR_DIR_REG(MaxNegativeMoveSpeed)
    CHAR_DIR_REG(MoveSpeed)
    CHAR_DIR_REG(MoveAcc)
    CHAR_DIR_REG(MoveDeacc)
    CHAR_DIR_REG(MoveOppositeDirAccMul)
#undef CHAR_DIR_REG
  
  for (const char *type : {"iLuxEntity", "cLuxProp"}) {
    hpl::script::RegMethod(type, "void CreateAndSetupGui(tString asSubmesh, const cColor&in aColorMul, const cColor&in aClearColor, const cColor&in aOfflineClearColor, const cVector2f&in avScreenSize)", &hpl::script::GenObj<&PropCreateAndSetupGui>);
    hpl::script::RegMethod(type, "void SetOnGuiFunction(const tString&in asFunction)", &hpl::script::GenObj<&PropSetOnGuiFunction>);
    hpl::script::RegMethod(type, "void SetGuiActive(bool abX, float afFadeTime=0.0f)", &hpl::script::GenObj<&PropSetGuiActive>);
    hpl::script::RegMethod(type, "bool IsGuiActive()", &hpl::script::GenObj<&PropIsGuiActive>);
    hpl::script::RegMethod(type, "bool HasActiveGui()", &hpl::script::GenObj<&PropHasActiveGui>);
    hpl::script::RegMethod(type, "bool SetGuiIsFocused(bool abX, bool abShowMouse=true)", &hpl::script::GenObj<&PropSetGuiIsFocused>);
    hpl::script::RegMethod(type, "bool IsGuiFocused()", &hpl::script::GenObj<&PropIsGuiFocused>);
    hpl::script::RegMethod(type, "void SetGuiUpdateWhenOutOfView(bool abX)", &hpl::script::GenObj<&PropSetGuiUpdateWhenOutOfView>);
    hpl::script::RegMethod(type, "void SetGuiVariableFPS(float afX)", &hpl::script::GenObj<&PropSetGuiVariableFPS>);
    hpl::script::RegMethod(type, "void SetGuiSetUseInput(bool abX)", &hpl::script::GenObj<&PropSetGuiSetUseInput>);
    hpl::script::RegMethod(type, "void ForceGuiCacheUpdate()", &hpl::script::GenObj<&PropForceGuiCacheUpdate>);
    hpl::script::RegMethod(type, "void SetGuiCacheAtScreenSize(float afX)", &hpl::script::GenObj<&PropSetGuiCacheAtScreenSize>);
  }
  hpl::script::RegMethod("cLuxAgent", "iCharacterBody@ GetCharBody()", &hpl::script::GenObj<&AgentGetCharBody>);
  hpl::script::RegMethod("cLuxAgent", "bool GetStaticCollider()", &hpl::script::GenObj<&AgentGetStaticCollider>);
  hpl::script::RegMethod("cLuxAgent", "void SetStaticCollider(bool abX)", &hpl::script::GenObj<&AgentSetStaticCollider>);
  // iLuxEntity handles to props (e.g. the player hands) use the prop animation methods.
  for (const char *type : {"iLuxEntity", "cLuxProp", "cLuxCritter", "cLuxAgent"})
    for (const M &m : kPropMethods) hpl::script::RegMethod(type, m.decl, m.func);
  for (const char *type : kScriptEntityTypes) {
    hpl::script::RegMethod(type, "bool CheckEntityCollision(iLuxEntity@ apEntity)", &hpl::script::GenObj<&EntityCheckEntityCollision>);
    hpl::script::RegMethod(type, "bool CheckShapeCollision(iCollideShape @apShape, const cMatrixf &in a_mtxTransform, cLuxMap @apMap)",
                           &hpl::script::GenObj<&EntityCheckShapeCollision>);
  }
  hpl::script::RegMethod("iPhysicsWorld", "iCollideShape@ CreateSphereShape(const cVector3f &in avRadii, cMatrixf&in a_mtxOffsetMtx)",
                         &hpl::script::GenObj<&WorldCreateSphereShape>);
  hpl::script::RegMethod("iPhysicsWorld", "iCollideShape@ CreateCylinderShape(float afRadius, float afHeight, cMatrixf&in a_mtxOffsetMtx)",
                         &hpl::script::GenObj<&WorldCreateCylinderShape>);
  for (const char *type : kScriptEntityTypes) {
    const bool isArea = std::string(type) == "cLuxArea";
    for (const M &m : kEntityMethods) {
      if (m.areaOnly && !isArea) continue;
      hpl::script::RegMethod(type, m.decl, m.func);
    }
  }
}

} // namespace hpl3script
