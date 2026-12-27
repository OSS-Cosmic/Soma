#include <optional>
#include <cstring>
#include "system/Trace.h"
#include <cstdlib>
// HPL3 script API: entity base-object methods (iLuxEntity / cLuxArea /
// cLuxProp / cLuxCritter / cLuxAgent).
//
// Every script entity type is a raw iLuxEntity* (the casts between them keep
// the pointer), so each method has one implementation registered on all the
// entity types. Entity scripts reach these through mBaseObj; map scripts
// through the iLuxEntity@ that Map_GetEntity returns.

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptHelpers.h"
#include "LuxEntityComponent.h"
#include "Hpl3ScriptApi_Structs.h"
#include "impl/ScriptBind.h"
#include "impl/Reflection.h"
#include <string_view>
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
#include "scene/LensFlare.h"
#include "LuxProp_Script.h"
#include "LuxCritter.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxMapHelper.h"
#include "graphics/LightProbeQuery.h"
#include <cmath>
#include "LuxPlayer.h"
#include "scene/World.h"
#include "scene/LightSpot.h"
#include "scene/LightPoint.h"
#include "scene/SoundEntity.h"
#include "physics/PhysicsWorld.h"
#include "physics/PhysicsBody.h"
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

// ------------------------------------------------------------------ entity variables

void VarSetString(iLuxEntity *e, const std::string &n, const std::string &x) { if (Ent(e)) EntityVar(e->GetName(), n).s = x; }
const std::string &VarGetString(iLuxEntity *e, const std::string &n) { return EntityVar(GetName(e), n).s; }
void VarSetBool(iLuxEntity *e, const std::string &n, bool x) { if (Ent(e)) EntityVar(e->GetName(), n).b = x; }
bool VarGetBool(iLuxEntity *e, const std::string &n) { return EntityVar(GetName(e), n).b; }
void VarSetInt(iLuxEntity *e, const std::string &n, int x) { if (Ent(e)) EntityVar(e->GetName(), n).i = x; }
int VarGetInt(iLuxEntity *e, const std::string &n) { return EntityVar(GetName(e), n).i; }
void VarIncInt(iLuxEntity *e, const std::string &n, int x) { if (Ent(e)) EntityVar(e->GetName(), n).i += x; }
void VarSetFloat(iLuxEntity *e, const std::string &n, float x) { if (Ent(e)) EntityVar(e->GetName(), n).f = x; }
float VarGetFloat(iLuxEntity *e, const std::string &n) { return EntityVar(GetName(e), n).f; }
void VarIncFloat(iLuxEntity *e, const std::string &n, float x) { if (Ent(e)) EntityVar(e->GetName(), n).f += x; }
void VarSetVector2f(iLuxEntity *e, const std::string &n, const cVector2f &x) { if (Ent(e)) EntityVar(e->GetName(), n).v2 = x; }
cVector2f VarGetVector2f(iLuxEntity *e, const std::string &n) { return EntityVar(GetName(e), n).v2; }
void VarIncVector2f(iLuxEntity *e, const std::string &n, const cVector2f &x) { if (Ent(e)) EntityVar(e->GetName(), n).v2 += x; }
void VarSetVector3f(iLuxEntity *e, const std::string &n, const cVector3f &x) { if (Ent(e)) EntityVar(e->GetName(), n).v3 = x; }
cVector3f VarGetVector3f(iLuxEntity *e, const std::string &n) { return EntityVar(GetName(e), n).v3; }
void VarIncVector3f(iLuxEntity *e, const std::string &n, const cVector3f &x) { if (Ent(e)) EntityVar(e->GetName(), n).v3 += x; }
void VarSetColor(iLuxEntity *e, const std::string &n, const cColor &x) { if (Ent(e)) EntityVar(e->GetName(), n).c = x; }
cColor VarGetColor(iLuxEntity *e, const std::string &n) { return EntityVar(GetName(e), n).c; }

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
// Script view (retail cLuxAgent::GetBodyNum/GetBody/GetMainBody): an agent's body is its
// character body's. The functions above stay without it, since moving that body alone
// (SetPosition, SetMatrix) would not move the agent.
iPhysicsBody *AgentBodyOf(iLuxEntity *e) {
  cLuxProp_Script *p = dynamic_cast<cLuxProp_Script *>(AsProp(e));
  return p && p->GetBodyNum() == 0 && p->GetAgentCharBody() ? p->GetAgentCharBody()->GetCurrentBody() : nullptr;
}
int ScriptGetBodyNum(iLuxEntity *e) { return AgentBodyOf(e) ? 1 : GetBodyNum(e); }
iPhysicsBody *ScriptGetBody(iLuxEntity *e, int i) {
  iPhysicsBody *b = AgentBodyOf(e);
  return b ? (i == 0 ? b : nullptr) : GetBody(e, i);
}
iPhysicsBody *ScriptGetMainBody(iLuxEntity *e) {
  iPhysicsBody *b = AgentBodyOf(e);
  return b ? b : GetMainBody(e);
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
// Retail cLuxAgent::GetMatrix, GetPosition, OnSetMatrix and OnSetPosition: an agent is where its
// character body is, position only. Until it navigates the body does not carry the mesh (NULL here),
// so there the mesh is read and moved instead.
iCharacterBody *AgentMovedBodyOf(iLuxEntity *e) {
  cLuxProp_Script *p = dynamic_cast<cLuxProp_Script *>(AsProp(e));
  iCharacterBody *c = p ? p->GetAgentCharBody() : nullptr;
  return c && c->GetEntity() ? c : nullptr;
}
ScriptMatrix GetMatrix(iLuxEntity *e) {
  if (iCharacterBody *c = AgentMovedBodyOf(e)) return ScriptMatrix(cMath::MatrixTranslate(c->GetPosition()));
  iEntity3D *a = GetAttachEntity(e);
  if (!a) return ScriptMatrix(cMatrixf::Identity);
  const cVector3f s = MeshScaleMulOf(e);
  if (s == cVector3f(1) || s.x == 0 || s.y == 0 || s.z == 0) return ScriptMatrix(a->GetWorldMatrix());
  return ScriptMatrix(cMath::MatrixMul(a->GetWorldMatrix(), cMath::MatrixScale(cVector3f(1.0f / s.x, 1.0f / s.y, 1.0f / s.z))));
}
cVector3f GetPosition(iLuxEntity *e) {
  if (iCharacterBody *c = AgentMovedBodyOf(e)) return c->GetPosition();
  iEntity3D *a = GetAttachEntity(e);
  return a ? a->GetWorldPosition() : cVector3f(0);
}
// Retail cLuxPlayerEntity::OnSetPosition / OnSetMatrix move the character body.
iCharacterBody *PlayerBodyOf(iLuxEntity *e) {
  return dynamic_cast<cLuxPlayerEntityProxy *>(e) ? Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody() : nullptr;
}
iCharacterBody *MovedBodyOf(iLuxEntity *e) {
  iCharacterBody *c = PlayerBodyOf(e);
  return c ? c : AgentMovedBodyOf(e);
}
// Retail cLuxProp::OnSetMatrix and OnSetPosition: all of a prop's bodies move along with the
// main one (Omicron's climber has the cage around its rope on a second body, with no joint).
void SetMatrix(iLuxEntity *e, const ScriptMatrix &m) {
  cMatrixf mtx = m;
  if (iCharacterBody *c = MovedBodyOf(e)) { c->SetPosition(mtx.GetTranslation()); return; }
  if (iPhysicsBody *b = GetMainBody(e)) {
    const cMatrixf mtxAdd = cMath::MatrixMul(mtx, cMath::MatrixInverse(b->GetLocalMatrix()));
    for (int i = 0; i < GetBodyNum(e); ++i) {
      iPhysicsBody *o = GetBody(e, i);
      if (o != b) o->SetMatrix(cMath::MatrixMul(mtxAdd, o->GetLocalMatrix()));
    }
    b->SetMatrix(mtx);
    return;
  }
  if (iEntity3D *a = GetAttachEntity(e)) {
    const cVector3f s = MeshScaleMulOf(e);
    a->SetMatrix(s == cVector3f(1) ? mtx : cMath::MatrixMul(mtx, cMath::MatrixScale(s)));
  }
}
void SetPosition(iLuxEntity *e, const cVector3f &v) {
  if (iCharacterBody *c = MovedBodyOf(e)) { c->SetPosition(v); return; }
  if (iPhysicsBody *b = GetMainBody(e)) {
    const cVector3f vAdd = v - b->GetLocalPosition();
    for (int i = 0; i < GetBodyNum(e); ++i) {
      iPhysicsBody *o = GetBody(e, i);
      if (o != b) o->SetPosition(o->GetLocalPosition() + vAdd);
    }
    b->SetPosition(v);
    return;
  }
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
void SetMaxInteractDistance(iLuxEntity *e, float f) { if (Ent(e)) e->SetMaxFocusDistance(f); }
// Retail iLuxEntity +0x2b0, default 2.0 (the port's max focus distance).
float GetMaxInteractDistance(iLuxEntity *e) { return Ent(e) ? e->GetMaxFocusDistance() : 0.0f; }
void SetInteractionDisabled(iLuxEntity *e, bool b) { if (Ent(e)) e->SetInteractionDisabled(b); }
void SetPlayerInteractCallback(iLuxEntity *e, const std::string &f, bool remove) {
  if (Ent(e)) e->SetPlayerInteractCallback(f, remove);
}
void SetPlayerLookAtCallback(iLuxEntity *e, const std::string &f, bool remove, bool center, bool ray, float maxDistance, float delay) {
  if (!Ent(e)) return;
  e->SetPlayerLookAtCallback(f, remove);
  e->SetPlayerLookAtChecks(center, ray, maxDistance, delay);
}
bool HasPlayerInteractCallback(iLuxEntity *e) { return Ent(e) && e->HasPlayerInteractCallback(); }

void ChangeConnectionState(iLuxEntity *e, int s) { if (Ent(e)) e->SendConnectionStateChange(s); }

// ------------------------------------------------------------------ sleep / update

void SetSaveDataIsUpdated(iLuxEntity *, bool) {}

// ------------------------------------------------------------------ cLuxArea

iPhysicsBody *GetAreaBody(iLuxEntity *e) { return AsArea(e) ? AsArea(e)->GetBody() : nullptr; }
const cVector3f &GetSize(iLuxEntity *e) {
  static const cVector3f kZero(0);
  return AsArea(e) ? AsArea(e)->GetSize() : kZero;
}
void AreaMoveLinearTo(iLuxEntity *e, const cVector3f &avGoal, float afAcc, float afMaxSpeed, float afSlowdownDist,
                      bool abResetSpeed, const std::string &asCallback) {
  if (iLuxArea *a = AsArea(e)) a->MoveLinearTo(avGoal, afAcc, afMaxSpeed, afSlowdownDist, abResetSpeed, asCallback);
}

void AreaStopMove(iLuxEntity *e) { if (iLuxArea *a = AsArea(e)) a->StopMove(); }
bool AreaIsMoving(iLuxEntity *e) { return AsArea(e) && AsArea(e)->IsMovingLinear(); }
bool GetInteractionDisabled(iLuxEntity *e) { return Ent(e) && e->GetInteractionDisabled(); }

// ------------------------------------------------------------------ cLuxProp

void PropMoveLinearTo(iLuxEntity *e, const cVector3f &avGoal, float afAcc, float afMaxSpeed, float afSlowdownDist,
                      bool abResetSpeed, const std::string &asCallback) {
  if (iLuxProp *p = AsProp(e)) p->MoveLinearTo(avGoal, afAcc, afMaxSpeed, afSlowdownDist, abResetSpeed, asCallback);
}
void PropMoveAngularTo(iLuxEntity *e, const ScriptMatrix &a_mtxGoal, float afAcc, float afMaxSpeed, float afSlowdownDist,
                       bool abResetSpeed, bool abUseOffset, const cVector3f &avWorldOffset, const cVector3f &avLocalOffset,
                       const std::string &asCallback) {
  if (iLuxProp *p = AsProp(e))
    p->MoveAngularTo(a_mtxGoal, afAcc, afMaxSpeed, afSlowdownDist, abResetSpeed, abUseOffset, avWorldOffset, avLocalOffset,
                     asCallback);
}
void PropRotateAtSpeed(iLuxEntity *e, float afAcc, float afGoalSpeed, const cVector3f &avAxis, bool abResetSpeed,
                       bool abUseOffset, const cVector3f &avWorldOffset, const cVector3f &avLocalOffset) {
  if (iLuxProp *p = AsProp(e))
    p->RotateAtSpeed(afAcc, afGoalSpeed, avAxis, abResetSpeed, abUseOffset, avWorldOffset, avLocalOffset);
}
void PropStopMove(iLuxEntity *e) { if (iLuxProp *p = AsProp(e)) p->StopMove(); }
bool PropIsMoving(iLuxEntity *e) { return AsProp(e) && AsProp(e)->IsMoving(); }
float PropGetEffectsAlpha(iLuxEntity *e) { return AsProp(e) ? AsProp(e)->GetEffectsAlpha() : 0.0f; }
cAnimationState *PropGetCurrentAnimationState(iLuxEntity *e) {
  iLuxProp *p = AsProp(e);
  if (!p || !p->GetMeshEntity() || p->GetCurrentAnimIndex() < 0) return nullptr;
  return p->GetMeshEntity()->GetAnimationState(p->GetCurrentAnimIndex());
}
// Entity lights and billboards are named "<entity>_<name in the .ent file>".
template <class T> T *FindPart(const std::vector<T *> &avParts, const tString &asEntity, const tString &asName) {
  for (T *p : avParts)
    if (p && (p->GetName() == asName || p->GetName() == asEntity + "_" + asName)) return p;
  return nullptr;
}
iLight *PropGetLightFromName(iLuxEntity *e, const std::string &asName) {
  return AsProp(e) ? FindPart(AsProp(e)->GetLights(), e->GetName(), asName) : nullptr;
}
cBillboard *PropGetBillboardFromName(iLuxEntity *e, const std::string &asName) {
  return AsProp(e) ? FindPart(AsProp(e)->GetBillboards(), e->GetName(), asName) : nullptr;
}
cLensFlare *PropGetLensFlareFromName(iLuxEntity *e, const std::string &asName) {
  return AsProp(e) ? FindPart(AsProp(e)->GetLensFlares(), e->GetName(), asName) : nullptr;
}

// Retail iLuxEntity::CheckIsOnScreen (0xb39d40): in the view frustum and, with
// abUseRayCast, nothing between the camera and the entity.
bool CheckIsOnScreen(iLuxEntity *e, bool abUseRayCast) {
  cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
  if (!Ent(e) || !pPlayer || !pPlayer->GetCamera()) return false;
  iEntity3D *pEnt = e->GetMeshEntity() ? static_cast<iEntity3D *>(e->GetMeshEntity()) : e->GetAttachEntity();
  if (!pEnt) return false;
  cCamera *pCam = pPlayer->GetCamera();
  if (pCam->GetFrustum()->CollideBoundingVolume(pEnt->GetBoundingVolume()) == eCollision_Outside) return false;
  return !abUseRayCast || Interface<cLuxBase>::Get()->mpMapHelper->CheckLineOfSight(
                              pCam->GetPosition(), pEnt->GetBoundingVolume()->GetWorldCenter(), false, false, e);
}

bool CheckLineOfSight(const cVector3f &avStart, const cVector3f &avEnd, bool abOnlyShadowCasters, bool abOnlyStatic,
                      iLuxEntity *apSkip) {
  return Interface<cLuxBase>::Get()->mpMapHelper->CheckLineOfSight(avStart, avEnd, abOnlyShadowCasters, abOnlyStatic, Ent(apSkip));
}

// abGlobalSpace: the animation's root bones are in world space (see iLuxProp::PlayAnimation).
int PropPlayAnimation(iLuxEntity *e, const std::string &n, float fade, bool loop, bool transition, const std::string &cb, bool globalSpace) {
  iLuxProp *p = AsProp(e);
  if (!p || !p->GetMeshEntity()) return -1;
  if (p->GetMeshEntity()->GetAnimationStateIndex(n) < 0) return -1;
  return p->PlayAnimation(n, fade, loop, transition, cb, globalSpace);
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
void PropStopAnimationIdx(iLuxEntity *e, int idx, float fade) {
  iLuxProp *p = AsProp(e);
  cMeshEntity *m = p ? p->GetMeshEntity() : nullptr;
  if (!m || idx < 0 || idx >= m->GetAnimationStateNum()) return;
  m->GetAnimationState(idx)->FadeOut(fade);
  if (idx == p->GetCurrentAnimIndex()) p->StopLoopAnimationSound();
}
void PropSetNormalizeAnimationWeights(iLuxEntity *e, bool x) {
  iLuxProp *p = AsProp(e);
  if (cMeshEntity *m = p ? p->GetMeshEntity() : nullptr) m->SetNormalizeAnimationWeights(x);
}
void PropStopAllAnimations(iLuxEntity *e, float fade) {
  iLuxProp *p = AsProp(e);
  cMeshEntity *m = p ? p->GetMeshEntity() : nullptr;
  if (!m) return;
  for (int i = 0; i < m->GetAnimationStateNum(); ++i) PropStopAnimationIdx(e, i, fade);
  p->ClearCurrentAnim(); // retail StopAllAnimations resets the current animation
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
void PropSetIsDoor(iLuxEntity *e, bool b) { if (iLuxProp *p = AsProp(e)) p->SetIsDoor(b); }
bool PropGetIsDoor(iLuxEntity *e) { return AsProp(e) && AsProp(e)->GetIsDoor(); }
void PropSetIsClosedDoor(iLuxEntity *e, bool b) { if (iLuxProp *p = AsProp(e)) p->SetIsClosedDoor(b); }
bool PropGetIsClosedDoor(iLuxEntity *e) { return AsProp(e) && AsProp(e)->GetIsClosedDoor(); }
iPhysicsJoint *PropGetJoint(iLuxEntity *e, int i) { return AsProp(e) ? AsProp(e)->GetJointAt(i) : nullptr; }
int PropGetJointNum(iLuxEntity *e) { return AsProp(e) ? AsProp(e)->GetJointNum() : 0; }
void PropSetHealth(iLuxEntity *e, float f) { if (iLuxProp *p = AsProp(e)) p->SetHealth(f); }
float PropGetHealth(iLuxEntity *e) { return AsProp(e) ? AsProp(e)->GetHealth() : 0.0f; }
bool PropGetStaticPhysics(iLuxEntity *e) { return AsProp(e) && AsProp(e)->IsStaticPhysics(); }
void PropSetStaticPhysics(iLuxEntity *e, bool b) { if (iLuxProp *p = AsProp(e)) p->SetStaticPhysics(b); }

// ------------------------------------------------------------------ id lookups
// HPL3 tID for entities is the entity id; bodies use their unique id.

// tID is an app-primitive value type: by value it sits inline in the argument
// slot, so read it as its uint64.
iLuxEntity *IdEntity(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = CurrentMap();
  if (!m || !id.IsValid()) return nullptr;
  if (id.mlValue == (uint64_t)cLuxPlayerEntityProxy::kID)
    return Interface<cLuxBase>::Get()->mpPlayer ? Interface<cLuxBase>::Get()->mpPlayer->GetEntityProxy() : nullptr;
  return m->GetEntityByID((int)id.mlValue);
}
iPhysicsBody *IdBody(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = CurrentMap();
  if (!m || !id.IsValid() || !m->GetPhysicsWorld()) return nullptr;
  for (iPhysicsBody *b : m->GetPhysicsWorld()->GetBodies()) {
    if ((uint64_t)(uintptr_t)b == id.mlValue) return b;
  }
  return nullptr;
}

iLuxEntity *IdProp(uint64_t alId) { return AsProp(IdEntity(alId)); }

// Joint script ids are addresses (iPhysicsJoint::GetID); only joints that still
// exist in the world are returned.
iPhysicsJoint *IdJoint(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = CurrentMap();
  if (!m || !id.IsValid() || !m->GetPhysicsWorld()) return nullptr;
  for (iPhysicsJoint *j : m->GetPhysicsWorld()->GetJoints()) {
    if ((uint64_t)(uintptr_t)j == id.mlValue) return j;
  }
  return nullptr;
}
iLuxEntity *IdCritter(uint64_t alId) { return LuxToCritter(IdEntity(alId)); }
iLuxEntity *IdArea(uint64_t alId) { return AsArea(IdEntity(alId)); }
iLuxEntity *IdAgent(uint64_t alId) { return ScriptAgent(IdEntity(alId)); }
iLuxEntity *ToProp(iLuxEntity *e) { return AsProp(e); }
iLuxEntity *ToArea(iLuxEntity *e) { return AsArea(e); }
iLuxEntity *ToLiquidArea(iLuxEntity *e) {
  return AsArea(e) && AsArea(e)->GetAreaType() == eLuxAreaType_Liquid ? e : nullptr;
}

// Retail cGlobalScriptFuncs::Entity_CallEntityInteract (0x93ad60): the named body
// (or the main body), focus at the body's position plus the offset, then the
// entity's OnInteract.
void CallEntityInteract(const std::string &asEntity, const std::string &asBody, const cVector3f &avPos,
                        const std::string &asData) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *e = m ? m->GetEntityByName(asEntity) : nullptr;
  if (!e) {
    HPL_Error("Game", false, "Entity_CallEntityInteract: could not find entity '%s'", asEntity.c_str());
    return;
  }
  iPhysicsBody *b = asBody.empty() ? GetMainBody(e) : GetBodyFromName(e, asBody);
  if (!asBody.empty() && !b) {
    HPL_Error("Game", false, "Entity_CallEntityInteract: entity '%s' has no body '%s'", asEntity.c_str(), asBody.c_str());
    return;
  }
  const cVector3f vPos = (b ? b->GetWorldPosition() : GetPosition(e)) + avPos;
  cLuxEntityScript::EntityOnInteract(e, 0, b, vPos, asData);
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
bool PropIsGuiActive(iLuxEntity *e) {
  bool b = AsProp(e) && gpGuiHandler && gpGuiHandler->IsPropGuiActive(e);
  return b;
}
bool PropHasActiveGui(iLuxEntity *e) { return PropIsGuiActive(e); }
bool PropSetGuiIsFocused(iLuxEntity *e, bool abX, bool abShowMouse) {
  bool b = AsProp(e) && gpGuiHandler && gpGuiHandler->SetPropGuiFocused(e, abX, abShowMouse);
  return b;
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
// (retail 0xb36590 / 0xb3a880 / 0xb26390). A socket is a node of the .ent
// or a bone named "Socket_<name>"; the attached entity follows its world
// matrix (plus the offset it had when attached, unless snapped). Unless locked,
// moving the entity itself changes its offset: Omicron slides the cortex chip into
// the diving suit's corpse with Prop_MoveLinearTo.
// The child owns its attachment. Every child follows the socket, including props with
// no script to call UpdateEntityAttachment explicitly, and inactive ones (cLuxMap::Update).
struct Attachment final : iLuxEntityComponent {
  explicit Attachment(iLuxEntity *child) : iLuxEntityComponent(child, 0) {}
  int mlParentId = -1;
  tString msSocket;
  bool mbUseRotation = true;
  bool mbLocked = false;
  cMatrixf m_mtxOffset = cMatrixf::Identity;
  std::optional<cMatrixf> m_mtxPrevSocket; // at the last update; not saved, the offset is enough
  cMatrixf PlaceOn(const cMatrixf &a_mtxSocket);
  void Update(float) override;
  void SerializeState(cLuxStateArchive &ar) override {
    ar.Var("Parent", mlParentId);
    ar.Var("Socket", msSocket);
    ar.Var("UseRotation", mbUseRotation);
    ar.Var("Offset", m_mtxOffset);
    ar.Var("Locked", mbLocked);
    if (ar.IsLoading()) m_mtxPrevSocket.reset();
  }
};

Attachment *FindAttachment(iLuxEntity *child) {
  if (Ent(child))
    for (auto *component : child->GetComponents())
      if (auto *attachment = dynamic_cast<Attachment *>(component)) return attachment;
  return nullptr;
}

cNode3D *FindSocket(iLuxEntity *apParent, const tString &asSocket) {
  cMeshEntity *pMesh = Ent(apParent) ? apParent->GetMeshEntity() : nullptr;
  return pMesh ? pMesh->GetSocket(asSocket) : nullptr;
}
void AttachToSocket(iLuxEntity *e, iLuxEntity *apParent, const std::string &asSocket, bool abUseRotation,
                    bool abSnapToParent, bool abLocked) {
  if (!Ent(e) || !Ent(apParent)) return;
  cNode3D *pSocket = FindSocket(apParent, asSocket);
  if (!pSocket) {
    HPL_Error("Game", false, "AttachToSocket: '%s' has no socket '%s'", apParent->GetName().c_str(), asSocket.c_str());
    return;
  }
  auto *att = FindAttachment(e);
  if (!att) {
    att = new Attachment(e);
    e->AddComponent(att);
  }
  att->mlParentId = apParent->GetID();
  att->msSocket = asSocket;
  att->mbUseRotation = abUseRotation;
  att->mbLocked = abLocked;
  att->m_mtxPrevSocket.reset();
  att->m_mtxOffset = abSnapToParent ? cMatrixf::Identity
      : cMath::MatrixMul(cMath::MatrixInverse(pSocket->GetWorldMatrix()), static_cast<cMatrixf>(GetMatrix(e)));
  att->Update(0);
}
// Retail global Entity_AttachToSocket(name, parent, socket, useRotation, snap).
bool EntityAttachToSocketByName(const std::string &asName, const std::string &asParent, const std::string &asSocket,
                                bool abUseRotation, bool abSnapToParent) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *e = m ? m->GetEntityByName(asName) : nullptr;
  iLuxEntity *pParent = m ? m->GetEntityByName(asParent) : nullptr;
  if (!e || !pParent || !FindSocket(pParent, asSocket)) {
    HPL_Error("Game", false, "Entity_AttachToSocket: could not attach '%s' to socket '%s' of '%s'", asName.c_str(), asSocket.c_str(),
          asParent.c_str());
    return false;
  }
  AttachToSocket(e, pParent, asSocket, abUseRotation, abSnapToParent, false);
  return true;
}
void RemoveEntityAttachment(iLuxEntity *e) {
  if (auto *att = FindAttachment(e)) att->mlParentId = -1;
}
void UpdateEntityAttachment(iLuxEntity *e) {
  if (auto *att = FindAttachment(e)) att->Update(0);
}
cMatrixf Attachment::PlaceOn(const cMatrixf &a_mtxSocket) {
  const cMatrixf mtx = cMath::MatrixMul(a_mtxSocket, m_mtxOffset);
  if (mbUseRotation) return mtx;
  cMatrixf own = GetMatrix(mpEntity);
  own.SetTranslation(mtx.GetTranslation());
  return own;
}
void Attachment::Update(float) {
  if (mlParentId == -1) return;
  cLuxMap *map = mpEntity->GetMap();
  auto *parent = map ? map->GetEntityByID(mlParentId) : nullptr;
  auto *socket = parent ? FindSocket(parent, msSocket) : nullptr;
  if (!socket) {
    mlParentId = -1;
    return;
  }
  const cMatrixf mtxSocket = socket->GetWorldMatrix();
  const cMatrixf mtxPrev = m_mtxPrevSocket.value_or(mtxSocket);
  // Something else moved the entity since the last update: continue from there. Not for
  // dynamic bodies, whose fall would end up in the offset.
  iPhysicsBody *body = GetMainBody(mpEntity);
  if (m_mtxPrevSocket && !mbLocked && body && body->GetMass() == 0) {
    const cMatrixf own = GetMatrix(mpEntity);
    if (!(own == PlaceOn(mtxPrev))) m_mtxOffset = cMath::MatrixMul(cMath::MatrixInverse(mtxPrev), own);
  }
  SetMatrix(mpEntity, ScriptMatrix(PlaceOn(mtxSocket)));
  m_mtxPrevSocket = mtxSocket;
  if (mtxSocket == mtxPrev) return;

  // The goal of a movement under way rides along too. Last, as it can reach a script.
  const cMatrixf mtxAdd = mbUseRotation ? iLuxEntity::GetAttachmentMovement(mtxSocket, mtxPrev)
      : cMath::MatrixTranslate(mtxSocket.GetTranslation() - mtxPrev.GetTranslation());
  if (iLuxProp *p = AsProp(mpEntity)) p->OnAttachmentUpdate(mtxAdd);
  else if (auto *script = mpEntity->GetScriptComponent()) script->OnAttachmentUpdate(mtxAdd);
}
void PropSetAllowMapTransfer(iLuxEntity *e, bool abX) { if (iLuxProp *p = AsProp(e)) p->SetAllowMapTransfer(abX); }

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

// Plays the animation on top of the current ones (no fade-out of the others).
void AppendAnimation(iLuxEntity *e, const std::string &asName, bool abLoop) {
  iLuxProp *p = AsProp(e);
  cMeshEntity *pMesh = p ? p->GetMeshEntity() : nullptr;
  if (!pMesh) return;
  const int lIdx = pMesh->GetAnimationStateIndex(asName);
  if (lIdx < 0) {
    HPL_Error("Game", false, "Could not find animation '%s' for entity '%s'", asName.c_str(), p->GetName().c_str());
    return;
  }
  pMesh->Play(lIdx, abLoop, false);
}

// By the body's .ent id (what iPhysicsBody::GetUniqueID returns).
iPhysicsBody *PropGetBodyFromID(iLuxEntity *e, int alID) {
  iLuxProp *p = AsProp(e);
  return p ? p->GetBodyFromID(alID) : nullptr;
}
cMesh *ResourcesCreateMesh(const std::string &asName) {
  return Interface<cEngine>::Get()->GetResources()->GetMeshManager()->CreateMesh(asName);
}
void PreloadParticleSystem(const std::string &asFile) { Interface<cLuxBase>::Get()->PreloadParticleSystem(asFile); }
void PreloadEntity(const std::string &asFile) {
  cLuxMap *m = Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : nullptr;
  if (!m) m = Interface<cLuxBase>::Get()->mpCurrentMapLoading;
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
// Scripts ask about a point, not through a sensor of their own, so the sensor
// is named after the point: positions within the same 25 cm cell (and the same
// skipped light) share one, and a script polling a place gets its answer a few
// frames after the first call. Until then it reads as lit, the player's own
// startup default. afRadiusAdd widened the base game's authored light radii;
// measured light has no radius to widen.
float LightLevelAtPos(const cVector3f &avPos, iLight *apSkip, float /*afRadiusAdd*/) {
  iLight *pSkip = apSkip && !IsNullObject(apSkip) ? apSkip : nullptr;
  uint64_t lKey = 1469598103934665603ull;
  for (float c : {avPos.x, avPos.y, avPos.z})
    lKey = (lKey ^ (uint64_t)(int64_t)std::floor(c * 4.0f)) * 1099511628211ull;
  lKey ^= cLightProbeQuery::Key(pSkip, 0);
  float fLevel = 1.0f;
  Interface<cLuxBase>::Get()->mpMapHelper->SenseLightLevel(lKey, avPos, pSkip, fLevel);
  return fLevel;
}

// ------------------------------------------------------------------ bodies / joints by name
// Retail cGlobalScriptFuncs Body_* / Joint_*: names are the world names
// ("<entity>_<body>"); a missing name is ignored, as maps break joints that
// are not always there (e.g. 01_02 "<tentacle>_connection_joint").

iPhysicsBody *BodyByName(const std::string &asName) {
  cLuxMap *m = CurrentMap();
  return m && m->GetPhysicsWorld() ? m->GetPhysicsWorld()->GetBody(asName) : nullptr;
}
iPhysicsJoint *JointByName(const std::string &asName) {
  cLuxMap *m = CurrentMap();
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

// Sound entities, billboards and lights have no HPL2 id: the script id is the
// address (GetID in the engine Reflect). cLux_ID_* return a real null for gone ones.
cSoundEntity *IdSoundEntity(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = CurrentMap();
  if (!m || !id.IsValid() || !m->GetWorld()) return nullptr;
  for (cSoundEntity *s : m->GetWorld()->GetSoundEntities()) {
    if ((uint64_t)(uintptr_t)s == id.mlValue) return s;
  }
  return nullptr;
}
cParticleSystem *IdParticleSystem(uint64_t alId) {
  cLuxMap *m = CurrentMap();
  if (!m || !m->GetWorld()) return nullptr;
  for (cParticleSystem *p : m->GetWorld()->GetParticleSystems()) {
    if ((uint64_t)(uintptr_t)p == alId) return p;
  }
  return nullptr;
}
cBillboard *IdBillboard(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = CurrentMap();
  if (!m || !id.IsValid() || !m->GetWorld()) return nullptr;
  for (cBillboard *b : m->GetWorld()->GetBillboards()) {
    if ((uint64_t)(uintptr_t)b == id.mlValue) return b;
  }
  return nullptr;
}

cLensFlare *IdLensFlare(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = CurrentMap();
  if (!m || !id.IsValid() || !m->GetWorld()) return nullptr;
  for (cLensFlare *f : m->GetWorld()->GetLensFlares()) {
    if ((uint64_t)(uintptr_t)f == id.mlValue) return f;
  }
  return nullptr;
}

iLight *IdLight(uint64_t alId) {
  const hpl::script::tID id(alId);
  cLuxMap *m = CurrentMap();
  if (!m || !id.IsValid() || !m->GetWorld()) return nullptr;
  for (iLight *l : m->GetWorld()->GetLights()) {
    if ((uint64_t)(uintptr_t)l == id.mlValue) return l;
  }
  return nullptr;
}
// Retail Entity_GetCollide: do the bodies of the two entities touch. "Player"
// is the player's character body.
bool EntityGetCollide(const std::string &a, const std::string &b) {
  cLuxMap *m = CurrentMap();
  if (!m) return false;
  const std::string &sContainer = b == "Player" ? b : a;
  const std::string &sEntity = b == "Player" ? a : b;
  iLuxEntity *pEntity = m->GetEntityByName(sEntity);
  if (!pEntity) return false;
  iLuxCollideCallbackContainer *pContainer = nullptr;
  if (sContainer == "Player") pContainer = Interface<cLuxBase>::Get()->mpPlayer;
  else pContainer = m->GetEntityByName(sContainer);
  return pContainer && pContainer->CheckEntityCollision(pEntity, m);
}

// HPL3 eLuxEntityType: Prop, Area, LiquidArea, ReverbArea, Critter, Agent, Player, LastEnum.
int ToHpl3Type(eLuxEntityType aType) {
  switch (aType) {
  case eLuxEntityType_Prop: return 0;
  case eLuxEntityType_Area: return 1;
  case eLuxEntityType_Enemy: return 5;
  default: return 7;
  }
}

const tID &EntityGetID(iLuxEntity *e) {
  static thread_local tID id;
  id = tID((uint64_t)e->GetID());
  return id;
}
int EntityGetType(iLuxEntity *e) {
  if (dynamic_cast<cLuxPlayerEntityProxy *>(e)) return 6;
  if (LuxToCritter(e)) return 4;
  if (ToLiquidArea(e)) return 2;
  return ScriptAgent(e) ? 5 : ToHpl3Type(e->GetEntityType());
}
// The entity's own map: during map load it is not the current map yet.
cLuxMap *EntityGetMap(iLuxEntity *e) { return e->GetMap() ? e->GetMap() : CurrentMap(); }

// ------------------------------------------------------------------ collision checks

bool ShapeCollision(iLuxEntity *e,iCollideShape *shape,const ScriptMatrix &matrix,cLuxMap *map) {
  if(!shape) return false;
  if(!map) map=e->GetMap();
  if(!map) return false;
  cCollideData data; data.SetMaxSize(1);
  for(int i=0;i<e->GetBodyNum();++i) {
    auto *b=e->GetBody(i);
    if(b && map->GetPhysicsWorld()->CheckShapeCollision(shape,matrix,b->GetShape(),b->GetWorldMatrix(),data,1,false)) return true;
  }
  return false;
}
bool BodyCollision(iLuxEntity *e,iPhysicsBody *b,cLuxMap *m) {
  return b && ShapeCollision(e,b->GetShape(),ScriptMatrix(b->GetWorldMatrix()),m);
}
bool CharacterCollision(iLuxEntity *e,iCharacterBody *b,cLuxMap *m) { return b && BodyCollision(e,b->GetCurrentBody(),m); }
bool PlayerCollision(iLuxEntity *e) { return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpPlayer && CharacterCollision(e,Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody(),nullptr); }

// ------------------------------------------------------------------ registration

const char *const kScriptEntityTypes[] = {"iLuxEntity", "cLuxArea", "cLuxLiquidArea", "cLuxProp", "cLuxCritter", "cLuxAgent"};

// Retail iLuxEntity::CheckEntityCollision(iLuxEntity*): do the bodies of the two
// entities touch, in the current map. The engine's version also takes the map,
// so the generated binding never matched (Area_DoorwayTrigger saw no player).
bool EntityCheckEntityCollision(iLuxEntity *e, iLuxEntity *other) {
  cLuxMap *m = CurrentMap();
  if (!m || IsNullObject(e) || !e || IsNullObject(other) || !other) return false;
  return e->CheckEntityCollision(other, m);
}

// Retail iLuxEntity::CheckShapeCollision: does the shape at a_mtx touch any of
// the entity's bodies.
bool EntityCheckShapeCollision(iLuxEntity *e, iCollideShape *apShape, const ScriptMatrix &a_mtx, cLuxMap *apMap) {
  if (IsNullObject(e) || !e || !apShape) return false;
  cLuxMap *m = apMap ? apMap : CurrentMap();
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

} // namespace

bool AttachEntityToSocket(iLuxEntity *e, iLuxEntity *apParent, const tString &asSocket, bool abUseRotation, bool abSnapToParent,
                          bool abLocked) {
  if (!FindSocket(apParent, asSocket)) return false;
  AttachToSocket(e, apParent, asSocket, abUseRotation, abSnapToParent, abLocked);
  return true;
}
void RemoveSocketAttachment(iLuxEntity *e) { RemoveEntityAttachment(e); }
void UpdateSocketAttachment(iLuxEntity *e) { UpdateEntityAttachment(e); }
void AddSocketAttachment(iLuxEntity *e) {
  if (!FindAttachment(e)) e->AddComponent(new Attachment(e));
}

cMatrixf EntityMatrix(iLuxEntity *e) { return GetMatrix(e); }
cVector3f EntityPosition(iLuxEntity *e) { return GetPosition(e); }

} // namespace hpl3script

using namespace hpl3script;

void iLuxEntity::Reflect(IReflection &context) {
  auto binding = context.Class<iLuxEntity>("iLuxEntity");
  binding.Method<&iLuxEntity::SetFullGameSave>("void SetFullGameSave(bool abX)");
  binding.Method<&iLuxEntity::GetInteractionDisabled>("bool GetInteractionDisabled()");
  binding.Method<&iLuxEntity::SetConnectionStateChangeCallback>("void SetConnectionStateChangeCallback(const tString &in asCallbackFunc)");
  binding.Method<&iLuxEntity::HasCollideCallbacks>("bool HasCollideCallbacks()");
  binding.Adapter<[](iLuxEntity *self, const std::string &a0) -> void { self->RemoveCollideCallback(a0); }>("void RemoveCollideCallback(const tString&in asEntityName)");

  // Script entity types share the iLuxEntity API; the C++ object is an iLuxEntity.
  for (const char *type : hpl3script::kScriptEntityTypes) {
    const std::string_view name(type);
    auto b = context.Existing<iLuxEntity>(type);
    b.Adapter<&hpl3script::EntityGetID>("const tID& GetID()");
    b.Adapter<&hpl3script::EntityGetType>("eLuxEntityType GetEntityType()");
    b.Adapter<&hpl3script::EntityGetMap>("cLuxMap@ GetMap()");
    b.Adapter<&hpl3script::GetName>("const tString& GetName()");
    b.Adapter<&hpl3script::GetClassName>("const tString& GetClassName()");
    b.Adapter<&hpl3script::GetEventTag>("const tString& GetEventTag()");
    b.Adapter<&hpl3script::GetFileName>("const tString& GetFileName()");
    b.Adapter<&hpl3script::AppendAnimation>("void AppendAnimation(const tString&in asName, bool abLoop)");
    b.Adapter<&hpl3script::GetParentType>("int GetParentType()");
    b.Adapter<&hpl3script::SetupParent>("void SetupParent(int alTypeId, tID alId, const tString &in asName)");
    b.Adapter<&hpl3script::GetParentId>("tID GetParentId()");
    b.Adapter<&hpl3script::GetParentName>("const tString& GetParentName()");
    b.Adapter<&hpl3script::SetActive>("void SetActive(bool abX)");
    b.Adapter<&hpl3script::IsActive>("bool IsActive()");
    b.Adapter<&hpl3script::ScriptGetBodyNum>("int GetBodyNum()");
    b.Adapter<&hpl3script::ScriptGetBody>("iPhysicsBody@ GetBody(int alIdx)");
    b.Adapter<&hpl3script::ScriptGetMainBody>("iPhysicsBody@ GetMainBody()");
    b.Adapter<&hpl3script::GetBodyIndexFromName>("int GetBodyIndexFromName(const tString&in asName)");
    b.Adapter<&hpl3script::GetBodyFromName>("iPhysicsBody@ GetBodyFromName(const tString&in asName)");
    b.Adapter<&hpl3script::GetAttachEntity>("iEntity3D@ GetAttachEntity()");
    b.Adapter<&hpl3script::GetMatrix>("cMatrixf GetMatrix()");
    b.Adapter<&hpl3script::GetPosition>("cVector3f GetPosition()");
    b.Adapter<&hpl3script::SetMatrix>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
    b.Adapter<&hpl3script::SetPosition>("void SetPosition(const cVector3f&in avPos)");
    b.Adapter<&hpl3script::GetOnLoadScale>("const cVector3f& GetOnLoadScale()");
    b.Adapter<&hpl3script::GetOnLoadTransform>("cMatrixf GetOnLoadTransform()");
    b.Adapter<&hpl3script::PlaySound>("cSoundEntity@ PlaySound(const tString&in asName, const tString&in asFile, bool abRemoveWhenDone, bool abAttach)");
    b.Adapter<&hpl3script::CreateParticleSystem>("cParticleSystem@ CreateParticleSystem(const tString&in asName, const tString&in asFile, bool abRemoveWhenDone, bool abAttach)");
    b.Adapter<&hpl3script::IsLookedAtByPlayer>("bool IsLookedAtByPlayer()");
    b.Adapter<[](iLuxEntity* e, bool x) { e->SetForceLookAtCheck(x); }>("void SetForceLookAtCheck(bool abX)");
    b.Adapter<&hpl3script::SetMaxInteractDistance>("void SetMaxInteractDistance(float afX)");
    b.Adapter<&hpl3script::GetMaxInteractDistance>("float GetMaxInteractDistance()");
    b.Adapter<&hpl3script::SetInteractionDisabled>("void SetInteractionDisabled(bool abX)");
    b.Adapter<&hpl3script::SetPlayerInteractCallback>("void SetPlayerInteractCallback(const tString &in asCallbackFunc, bool abRemoveWhenInteracted)");
    b.Adapter<&hpl3script::SetPlayerLookAtCallback>("void SetPlayerLookAtCallback(const tString &in asCallbackFunc, bool abRemoveWhenLookedAt, bool abCheckCenterOfScreen, bool abCheckRayIntersection, float afMaxDistance, float afCallbackDelay)");
    b.Adapter<&hpl3script::HasPlayerInteractCallback>("bool HasPlayerInteractCallback()");
    b.Adapter<&hpl3script::AttachToSocket>("void AttachToSocket(iLuxEntity@ apEntity, const tString&in asSocket, bool abUseRotation, bool abSnapToParent, bool abLocked=false)");
    b.Adapter<&hpl3script::RemoveEntityAttachment>("void RemoveEntityAttachment()");
    b.Adapter<&hpl3script::UpdateEntityAttachment>("void UpdateEntityAttachment()");
    b.Adapter<&hpl3script::ChangeConnectionState>("void ChangeConnectionState(int alState)");
    b.Adapter<&hpl3script::VarSetString>("void SetVarString(const tString&in asName, const tString&in asX)");
    b.Adapter<&hpl3script::VarGetString>("const tString& GetVarString(const tString&in asName)");
    b.Adapter<&hpl3script::VarSetBool>("void SetVarBool(const tString&in asName, bool abX)");
    b.Adapter<&hpl3script::VarGetBool>("bool GetVarBool(const tString&in asName)");
    b.Adapter<&hpl3script::VarSetInt>("void SetVarInt(const tString&in asName, int alX)");
    b.Adapter<&hpl3script::VarGetInt>("int GetVarInt(const tString&in asName)");
    b.Adapter<&hpl3script::VarIncInt>("void IncVarInt(const tString&in asName, int alX)");
    b.Adapter<&hpl3script::VarSetFloat>("void SetVarFloat(const tString&in asName, float afX)");
    b.Adapter<&hpl3script::VarGetFloat>("float GetVarFloat(const tString&in asName)");
    b.Adapter<&hpl3script::VarIncFloat>("void IncVarFloat(const tString&in asName, float afX)");
    b.Adapter<&hpl3script::VarSetVector2f>("void SetVarVector2f(const tString&in asName, const cVector2f&in avX)");
    b.Adapter<&hpl3script::VarGetVector2f>("cVector2f GetVarVector2f(const tString&in asName)");
    b.Adapter<&hpl3script::VarIncVector2f>("void IncVarVector2f(const tString&in asName, const cVector2f&in avX)");
    b.Adapter<&hpl3script::VarSetVector3f>("void SetVarVector3f(const tString&in asName, const cVector3f&in avX)");
    b.Adapter<&hpl3script::VarGetVector3f>("cVector3f GetVarVector3f(const tString&in asName)");
    b.Adapter<&hpl3script::VarIncVector3f>("void IncVarVector3f(const tString&in asName, const cVector3f&in avX)");
    b.Adapter<&hpl3script::VarSetColor>("void SetVarColor(const tString&in asName, const cColor&in aX)");
    b.Adapter<&hpl3script::VarGetColor>("cColor GetVarColor(const tString&in asName)");
    b.Adapter<&hpl3script::SetSaveDataIsUpdated>("void SetSaveDataIsUpdated(bool abX)");
    b.Adapter<&hpl3script::EntityCheckEntityCollision>("bool CheckEntityCollision(iLuxEntity@ apEntity)");
    b.Adapter<&hpl3script::EntityCheckShapeCollision>("bool CheckShapeCollision(iCollideShape @apShape, const cMatrixf &in a_mtxTransform, cLuxMap @apMap)");
    b.Adapter<&hpl3script::GetInteractionDisabled>("bool GetInteractionDisabled()");
    b.Adapter<&hpl3script::CheckIsOnScreen>("bool CheckIsOnScreen(bool abUseRayCast)");
    const bool bArea = name == "cLuxArea" || name == "cLuxLiquidArea";
    if (bArea) {
      b.Adapter<&hpl3script::AreaStopMove>("void StopMove()");
      b.Adapter<&hpl3script::AreaIsMoving>("bool IsMoving()");
      b.Adapter<&hpl3script::GetAreaBody>("iPhysicsBody@ GetAreaBody()");
      b.Adapter<&hpl3script::GetSize>("const cVector3f& GetSize()");
      b.Adapter<&hpl3script::AreaMoveLinearTo>("void MoveLinearTo(const cVector3f&in avGoal, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed, const tString&in asCallback=\"\")");
    }
    // iLuxEntity handles to props (e.g. the player hands) use the prop methods too.
    if (bArea) continue;
    b.Adapter<&hpl3script::PropPlayAnimation>("int PlayAnimation(const tString&in asName, float afFadeTime=0.3f, bool abLoop=false, bool abPlayTransition=true, const tString&in asCallback=\"\", bool abGlobalSpace=false)");
    b.Adapter<&hpl3script::PropGetAnimationIsPlaying>("bool GetAnimationIsPlaying()");
    b.Adapter<&hpl3script::PropSetNormalizeAnimationWeights>("void SetNormalizeAnimationWeights(bool abX)");
    b.Adapter<&hpl3script::PropStopAllAnimations>("void StopAllAnimations(float afFadeTime)");
    b.Adapter<&hpl3script::PropStopAnimationName>("void StopAnimation(const tString&in asName, float afFadeTime)");
    b.Adapter<&hpl3script::PropStopAnimationIdx>("void StopAnimation(int alIdx, float afFadeTime)");
    b.Adapter<&hpl3script::PropGetMeshEntity>("cMeshEntity@ GetMeshEntity()");
    b.Adapter<&hpl3script::PropSetEffectBaseColor>("void SetEffectBaseColor(const cColor&in aColor)");
    b.Adapter<&hpl3script::PropFadeEffectBaseColor>("void FadeEffectBaseColor(const cColor &in aDestColor, float afTime)");
    b.Adapter<&hpl3script::PropGetEffectBaseColor>("const cColor& GetEffectBaseColor()");
    b.Adapter<&hpl3script::PropSetEffectsActive>("void SetEffectsActive(bool abActive, bool abFadeAndPlaySounds)");
    b.Adapter<&hpl3script::PropGetEffectsActive>("bool GetEffectsActive()");
    b.Adapter<&hpl3script::PropGetEffectsOnTime>("float GetEffectsOnTime()");
    b.Adapter<&hpl3script::PropGetEffectsOffTime>("float GetEffectsOffTime()");
    b.Adapter<&hpl3script::PropSetIsDoor>("void SetIsDoor(bool abX)");
    b.Adapter<&hpl3script::PropSetIsClosedDoor>("void SetIsClosedDoor(bool abX)");
    b.Adapter<&hpl3script::PropGetIsDoor>("bool GetIsDoor()");
    b.Adapter<&hpl3script::PropGetIsClosedDoor>("bool GetIsClosedDoor()");
    b.Adapter<&hpl3script::PropGetEffectsAlpha>("float GetEffectsAlpha()");
    b.Adapter<&hpl3script::PropGetCurrentAnimationState>("cAnimationState@ GetCurrentAnimationState()");
    b.Adapter<&hpl3script::PropGetLightFromName>("iLight@ GetLightFromName(const tString&in asName)");
    b.Adapter<&hpl3script::PropGetLensFlareFromName>("cLensFlare@ GetLensFlareFromName(const tString&in asName)");
    b.Adapter<&hpl3script::PropGetBillboardFromName>("cBillboard@ GetBillboardFromName(const tString&in asName)");
    if (name == "cLuxProp") {
      b.Adapter<&hpl3script::PropMoveLinearTo>("void MoveLinearTo(const cVector3f&in avGoal, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed, const tString&in asCallback=\"\")");
      b.Adapter<&hpl3script::PropMoveAngularTo>("void MoveAngularTo(const cMatrixf&in a_mtxGoal, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed, bool abUseOffset, const cVector3f &in avWorldOffset, const cVector3f &in avLocalOffset, const tString&in asCallback=\"\")");
      b.Adapter<&hpl3script::PropRotateAtSpeed>("void RotateAtSpeed( float afAcc, float afGoalSpeed, const cVector3f&in avAxis, bool abResetSpeed, bool abUseOffset, const cVector3f &in avWorldOffset, const cVector3f &in avLocalOffset)");
      b.Adapter<&hpl3script::PropStopMove>("void StopMove()");
      b.Adapter<&hpl3script::PropIsMoving>("bool IsMoving()");
    }
    b.Adapter<&hpl3script::PropGetJoint>("iPhysicsJoint@ GetJoint(int alIdx)");
    b.Adapter<&hpl3script::PropGetJointNum>("int GetJointNum()");
    b.Adapter<&hpl3script::PropSetHealth>("void SetHealth(float afX)");
    b.Adapter<&hpl3script::PropGetHealth>("float GetHealth()");
    b.Adapter<&hpl3script::PropGetStaticPhysics>("bool GetStaticPhysics()");
    b.Adapter<&hpl3script::PropSetStaticPhysics>("void SetStaticPhysics(bool abX)");
    if (name != "iLuxEntity") b.Adapter<&hpl3script::PropSetAllowMapTransfer>("void SetAllowMapTransfer(bool abX)");
    if (name == "iLuxEntity" || name == "cLuxProp") {
      b.Adapter<&hpl3script::PropSetMeshScaleMul>("void SetMeshScaleMul(const cVector3f&in avScale)");
      b.Adapter<&hpl3script::PropCreateAndSetupGui>("void CreateAndSetupGui(tString asSubmesh, const cColor&in aColorMul, const cColor&in aClearColor, const cColor&in aOfflineClearColor, const cVector2f&in avScreenSize)");
      b.Adapter<&hpl3script::PropSetOnGuiFunction>("void SetOnGuiFunction(const tString&in asFunction)");
      b.Adapter<&hpl3script::PropSetGuiActive>("void SetGuiActive(bool abX, float afFadeTime=0.0f)");
      b.Adapter<&hpl3script::PropIsGuiActive>("bool IsGuiActive()");
      b.Adapter<&hpl3script::PropHasActiveGui>("bool HasActiveGui()");
      b.Adapter<&hpl3script::PropSetGuiIsFocused>("bool SetGuiIsFocused(bool abX, bool abShowMouse=true)");
      b.Adapter<&hpl3script::PropIsGuiFocused>("bool IsGuiFocused()");
      b.Adapter<&hpl3script::PropSetGuiUpdateWhenOutOfView>("void SetGuiUpdateWhenOutOfView(bool abX)");
      b.Adapter<&hpl3script::PropSetGuiVariableFPS>("void SetGuiVariableFPS(float afX)");
      b.Adapter<&hpl3script::PropSetGuiSetUseInput>("void SetGuiSetUseInput(bool abX)");
      b.Adapter<&hpl3script::PropForceGuiCacheUpdate>("void ForceGuiCacheUpdate()");
      b.Adapter<&hpl3script::PropSetGuiCacheAtScreenSize>("void SetGuiCacheAtScreenSize(float afX)");
    }
    if (name == "cLuxProp") {
      b.Generic("cEntityBodyExtraData@ GetBodyExtraData(int alIdx)", &hpl3script::PropGetBodyExtraDataGeneric);
      b.Adapter<&hpl3script::PropGetBodyFromID>("iPhysicsBody@ GetBodyFromID(int alID)");
      b.Adapter<&hpl3script::PropFadeInMeshEntity>("void FadeInMeshEntity(float afTime)");
      b.Adapter<&hpl3script::PropSetDisableCollisionUntilOutSidePlayer>("void SetDisableCollisionUntilOutSidePlayer(bool abX)");
    }
  }

  for (const char *type : {"iLuxEntity", "cLuxArea", "cLuxProp", "cLuxCritter", "cLuxAgent", "cLuxLiquidArea",
                           "cLuxSoundscapeArea", "cLuxVisibilityArea", "cLuxVisibilityPortal"}) {
    auto b = context.Existing<iLuxEntity>(type);
    b.Adapter<[](iLuxEntity *e, int id, iLuxEntityComponent *, const cVector3f &data, int x) {
      cLuxEntityMessage message(id, x);
      message.mvX = data;
      e->BroadcastMessage(message);
    }>("void BroadcastMessage(int alMessageId, iLuxEntityComponent@ apSource, const cVector3f &in avData, int alData)");
    b.Adapter<&hpl3script::QueueClosestCharCollider>("void GetClosestCharCollider(const tString&in asCallbackFunc, const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength, bool abCheckDynamic)");
    b.Adapter<&hpl3script::QueueClosestBody>("void GetClosestBody(const tString&in asCallbackFunc, const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength)");
    b.Adapter<&hpl3script::BodyCollision>("bool CheckBodyCollision(iPhysicsBody @apBody, cLuxMap @apMap)");
    b.Adapter<&hpl3script::CharacterCollision>("bool CheckCharacterCollision(iCharacterBody @apBody, cLuxMap @apMap)");
    b.Adapter<&hpl3script::PlayerCollision>("bool CollidesWithPlayer()");
  }

  ReflectPropScriptCalls(context);

  auto prop = context.Existing<iLuxProp>("cLuxProp");
  prop.Method<&iLuxProp::SetScriptCollisionCallbackActive>("void SetScriptCollisionCallbackActive(bool abX)");
  prop.Method<&iLuxProp::GetScriptCollisionCallbackActive>("bool GetScriptCollisionCallbackActive()");
  prop.Method<&iLuxProp::EnableBodyCollisionCallback>("void EnableBodyCollisionCallback()");
  prop.Method<&iLuxProp::EnableCharCollisionUntilStopped>("void EnableCharCollisionUntilStopped()");

  // Lookups by script id / name in the current map.
  context.Function<&hpl3script::IdEntity>("iLuxEntity@ cLux_ID_Entity(tID a_idEntity)");
  context.Function<&hpl3script::IdProp>("cLuxProp@ cLux_ID_Prop(tID aID)");
  context.Function<&hpl3script::IdArea>("cLuxArea@ cLux_ID_Area(tID aID)");
  context.Function<&hpl3script::IdCritter>("cLuxCritter@ cLux_ID_Critter(tID aID)");
  context.Function<&hpl3script::IdAgent>("cLuxAgent@ cLux_ID_Agent(tID aID)");
  context.Function<&hpl3script::IdBody>("iPhysicsBody@ cLux_ID_Body(tID a_idBody)");
  context.Function<&hpl3script::IdJoint>("iPhysicsJoint@ cLux_ID_Joint(tID a_idJoint)");
  context.Function<&hpl3script::IdSoundEntity>("cSoundEntity@ cLux_ID_SoundEntity(tID a_idSoundEntity)");
  context.Function<&hpl3script::IdBillboard>("cBillboard@ cLux_ID_Billboard(tID aID)");
  context.Function<&hpl3script::IdParticleSystem>("cParticleSystem@ cLux_ID_ParticleSystem(tID aID)");
  context.Function<&hpl3script::IdLensFlare>("cLensFlare@ cLux_ID_LensFlare(tID aID)");
  context.Function<&hpl3script::IdLight>("iLight@ cLux_ID_Light(tID aID)");
  context.Function<&hpl3script::ToProp>("cLuxProp@ cLux_ToProp(iLuxEntity @apEntity)");
  context.Function<&hpl3script::ToArea>("cLuxArea@ cLux_ToArea(iLuxEntity @apEntity)");
  context.Function<&hpl3script::ToLiquidArea>("cLuxLiquidArea@ cLux_ToLiquidArea(iLuxEntity @apEntity)");
  context.Function<&hpl3script::CheckLineOfSight>("bool cLux_CheckLineOfSight(const cVector3f&in avStart, const cVector3f&in avEnd, bool abCheckOnlyShadowCasters, bool abCheckOnlyStatic, iLuxEntity@ apSkipEntity=null)");
  context.Function<&hpl3script::GetBodyEntity>("iLuxEntity@ cLux_GetBodyEntity(iPhysicsBody@ apBody)");
  context.Function<&hpl3script::EntityAttachToSocketByName>("bool Entity_AttachToSocket(const tString &in asName, const tString &in asParentName, "
                                                "const tString &in asParentSocketName, bool abUseRotation, bool abSnapToParent=true)");
  context.Function<&hpl3script::EntityGetCollide>("bool Entity_GetCollide(const tString&in asEntityA, const tString&in asEntityB)");
  context.Function<&hpl3script::CallEntityInteract>("void Entity_CallEntityInteract(const tString&in asEntityName, const tString&in asBodyName=\"\", const cVector3f&in avFocusBodyOffset=cVector3f_Zero, const tString&in asData=\"\")");
  context.Function<&hpl3script::BodyAddForceByName>("void Body_AddForce(const tString &in asBodyName, const cVector3f &in avForce, bool abLocalSpace)");
  context.Function<&hpl3script::BodyAddImpulseByName>("void Body_AddImpulse(const tString &in asBodyName, const cVector3f &in avImpulse, bool abLocalSpace)");
  context.Function<&hpl3script::BodySetCollidesByName>("void Body_SetCollides(const tString &in asBodyName, bool abCollides)");
  context.Function<&hpl3script::BodyGetEntityName>("tString Body_GetEntityName(const tString &in asBodyName)");
  context.Function<&hpl3script::JointBreakByName>("void Joint_Break(const tString &in asJointName)");
  context.Function<&hpl3script::JointIsBrokenByName>("bool Joint_IsBroken(const tString &in asJointName)");
  context.Function<&hpl3script::JointSetBreakableByName>("void Joint_SetBreakable(const tString &in asJointName, bool abBreakable)");
  context.Function<&hpl3script::JointGetForceSizeByName>("float Joint_GetForceSize(const tString &in asJointName)");
  context.Function<&hpl3script::LightLevelAtPos>("float cLux_GetLightLevelAtPos(const cVector3f&in avPos, iLight @apSkipLight, float afRadiusAdd)");
  context.Function<&hpl3script::PreloadParticleSystem>("void cLux_PreloadParticleSystem(const tString &in asFile)");
  context.Function<&hpl3script::PreloadEntity>("void cLux_PreloadEntity(const tString &in asFile)");
  context.Function<&hpl3script::ResourcesCreateMesh>("cMesh@ cResources_CreateMesh(const tString&in asName)");
}
