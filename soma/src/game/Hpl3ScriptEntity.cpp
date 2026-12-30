// HPL3 script API: Entity_ globals and entity variables.
//
// Names take '*' wildcards like retail _Map_Get*Array: the parts must occur in
// order, the first at position 0 unless the name starts with '*', and the end
// is not anchored. Every match is processed.

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptHelpers.h"
#include "engine/Engine.h"
#include "impl/ScriptBind.h"
#include "system/Trace.h"

#include <map>
#include <string>
#include <vector>

#include "LuxEntity.h"
#include "LuxEntityScript.h"
#include "LuxArea.h"
#include "LuxPlayer.h"
#include "LuxProp.h"
#include "LuxScriptHandler.h"
#include "scene/World.h"

using namespace hpl;

// Friend of cLuxScriptHandler: reuse the Amnesia script function bodies.
struct Hpl3ScriptAccess {
  static iLuxEntity *GetEntity(const tString &asName) {
    return cLuxScriptHandler::GetEntity(asName, eLuxEntityType_LastEnum, -1);
  }
  static void SetEntityActive(std::string s, bool b) { cLuxScriptHandler::SetEntityActive(s, b); }
  static void SetEntityInteractionDisabled(std::string s, bool b) { cLuxScriptHandler::SetEntityInteractionDisabled(s, b); }
  static void SetEntityPlayerInteractCallback(std::string s, std::string cb, bool r) {
    cLuxScriptHandler::SetEntityPlayerInteractCallback(s, cb, r);
  }
  static void SetEntityPlayerLookAtCallback(std::string s, std::string cb, bool r) {
    cLuxScriptHandler::SetEntityPlayerLookAtCallback(s, cb, r);
  }
  static void AddEntityCollideCallback(std::string a, std::string b, std::string f) {
    cLuxScriptHandler::AddEntityCollideCallback(a, b, f, false, 0);
  }
  static void PlaySoundAtEntity(std::string n, std::string f, std::string e, float t, bool s) {
    cLuxScriptHandler::PlaySoundAtEntity(n, f, e, t, s);
  }
  static void StopSound(std::string n, float t) { cLuxScriptHandler::StopSound(n, t); }
  static void CreateParticleSystemAtEntity(std::string n, std::string f, std::string e, bool s) {
    cLuxScriptHandler::CreateParticleSystemAtEntity(n, f, e, s);
  }
  static void ChangeMap(std::string m, std::string p, std::string a, std::string b) {
    cLuxScriptHandler::ChangeMap(m, p, a, b);
  }
};

namespace hpl3script {

// _Entity_GetArrayByName with any entity type: wildcards or a case-insensitive name.
std::vector<iLuxEntity *> Entities(const tString &asName, const char *asFunc) {
  std::vector<iLuxEntity *> out;
  cLuxMap *m = CurrentMap();
  if (!m) return out;
  if (asName.find('*') != tString::npos) {
    tStringVec parts;
    tString sSep = "*";
    cString::GetStringVec(cString::ToLowerCase(asName), parts, &sSep);
    bool anchor = asName[0] != '*';
    for (iLuxEntity *e : m->GetEntityList())
      if (WildcardMatch(cString::ToLowerCase(e->GetName()), parts, anchor)) out.push_back(e);
  } else if (iLuxEntity *e = m->GetEntityByName(asName)) {
    out.push_back(e);
  }
  if (out.empty()) HPL_Error("Game", false, "Could not find any entities with name '%s' for %s", asName.c_str(), asFunc);
  return out;
}

std::vector<iLuxProp *> Props(const tString &asName, const char *asFunc) {
  std::vector<iLuxProp *> out;
  for (iLuxEntity *e : Entities(asName, asFunc))
    if (e->GetEntityType() == eLuxEntityType_Prop) out.push_back(static_cast<iLuxProp *>(e));
  return out;
}

iLuxEntity *FindEntity(const tString &asName, const char *asFunc) {
  cLuxMap *m = CurrentMap();
  if (!m) return nullptr;
  if (cString::ToLowerCase(asName) == "player") {
    cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
    return pPlayer ? pPlayer->GetEntityProxy() : nullptr;
  }
  iLuxEntity *e = m->GetEntityByName(asName);
  if (!e) HPL_Error("Game", false, "Could not find entity with name '%s' for %s", asName.c_str(), asFunc);
  return e;
}

namespace {

iLuxEntity *EntityByName(const std::string &s) { return CurrentMap() ? Hpl3ScriptAccess::GetEntity(s) : nullptr; }

// ------------------------------------------------------------------ entity variables

std::map<std::string, std::map<std::string, ScriptValue>> gEntityVars;
ScriptValue &EVar(const std::string &e, const std::string &v) { return gEntityVars[e][v]; }
// Variables are kept under the entity's own name, so by-name and by-object calls agree.
ScriptValue &NamedVar(const std::string &e, const std::string &v) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *pEntity = m ? m->GetEntityByName(e) : nullptr;
  return EVar(pEntity ? pEntity->GetName() : e, v);
}
// Retail Entity_SetVar* and Entity_IncVar*: every match of a '*' name.
template <class F> void ForEachVar(const std::string &e, const std::string &v, const char *asFunc, F aFunc) {
  if (e.find('*') == std::string::npos) {
    aFunc(NamedVar(e, v));
    return;
  }
  for (iLuxEntity *pEntity : Entities(e, asFunc)) aFunc(EVar(pEntity->GetName(), v));
}
void ESetVarString(const std::string &e, const std::string &v, const std::string &x) {
  ForEachVar(e, v, "Entity_SetVarString", [&](ScriptValue &a) { a.s = x; });
}
void ESetVarBool(const std::string &e, const std::string &v, bool x) {
  ForEachVar(e, v, "Entity_SetVarBool", [&](ScriptValue &a) { a.b = x; });
}
void ESetVarInt(const std::string &e, const std::string &v, int x) {
  ForEachVar(e, v, "Entity_SetVarInt", [&](ScriptValue &a) { a.i = x; });
}
void ESetVarFloat(const std::string &e, const std::string &v, float x) {
  ForEachVar(e, v, "Entity_SetVarFloat", [&](ScriptValue &a) { a.f = x; });
}
void ESetVarColor(const std::string &e, const std::string &v, const cColor &x) {
  ForEachVar(e, v, "Entity_SetVarColor", [&](ScriptValue &a) { a.c = x; });
}
void ESetVarVector3f(const std::string &e, const std::string &v, const cVector3f &x) {
  ForEachVar(e, v, "Entity_SetVarVector3f", [&](ScriptValue &a) { a.v3 = x; });
}
void EIncVarInt(const std::string &e, const std::string &v, int x) {
  ForEachVar(e, v, "Entity_IncVarInt", [&](ScriptValue &a) { a.i += x; });
}
void EIncVarFloat(const std::string &e, const std::string &v, float x) {
  ForEachVar(e, v, "Entity_IncVarFloat", [&](ScriptValue &a) { a.f += x; });
}
std::string EGetVarString(const std::string &e, const std::string &v) { return NamedVar(e, v).s; }
bool EGetVarBool(const std::string &e, const std::string &v) { return NamedVar(e, v).b; }
int EGetVarInt(const std::string &e, const std::string &v) { return NamedVar(e, v).i; }
float EGetVarFloat(const std::string &e, const std::string &v) { return NamedVar(e, v).f; }
cColor EGetVarColor(const std::string &e, const std::string &v) { return NamedVar(e, v).c; }
cVector3f EGetVarVector3f(const std::string &e, const std::string &v) { return NamedVar(e, v).v3; }
void EnergySourceSetEnergy(const std::string &e, float x) { EVar(e, "Energy").f = x; }

// ------------------------------------------------------------------ Entity_ by name

bool EntityExists(const std::string &s) { return EntityByName(s) != nullptr; }
bool EntityExistsID(tID id) {
  cLuxMap *m = CurrentMap();
  return m && id.IsValid() && m->GetEntityByID((int)id.mlValue) != nullptr;
}
void EntitySetActive(const std::string &s, bool b) { if (CurrentMap()) Hpl3ScriptAccess::SetEntityActive(s, b); }
bool EntityIsActive(const std::string &s) {
  iLuxEntity *e = EntityByName(s);
  return e && e->IsActive();
}
// HPL3 applies this to any entity type (InteractAux areas included); Amnesia's
// SetEntityInteractionDisabled only looked at props.
void EntitySetInteractionDisabled(const std::string &s, bool b) {
  cLuxMap *pMap = CurrentMap();
  if (!pMap) return;
  std::vector<iLuxEntity *> vEntities;
  pMap->GetEntityArray(s, vEntities);
  if (vEntities.empty()) HPL_Error("Game", false, "Could not find entity '%s' for Entity_SetInteractionDisabled", s.c_str());
  for (iLuxEntity *e : vEntities) e->SetInteractionDisabled(b);
}
void EntitySetPlayerInteractCallback(const std::string &s, const std::string &cb, bool r) {
  if (CurrentMap()) Hpl3ScriptAccess::SetEntityPlayerInteractCallback(s, cb, r);
}
void EntitySetPlayerLookAtCallback(const std::string &s, const std::string &cb, bool r, bool center, bool ray, float maxDistance, float delay) {
  cLuxMap *pMap = CurrentMap();
  if (!pMap) return;
  Hpl3ScriptAccess::SetEntityPlayerLookAtCallback(s, cb, r);
  std::vector<iLuxEntity *> vEntities;
  pMap->GetEntityArray(s, vEntities);
  for (iLuxEntity *e : vEntities) e->SetPlayerLookAtChecks(center, ray, maxDistance, delay);
}
bool EntityAddCollideCallback(const std::string &a, const std::string &b, const std::string &f) {
  if (!CurrentMap()) return false;
  Hpl3ScriptAccess::AddEntityCollideCallback(a, b, f);
  return true;
}
void EntityDestroy(const std::string &s) {
  cLuxMap *m = CurrentMap();
  if (iLuxEntity *e = EntityByName(s)) m->DestroyEntity(e);
}
void EntityPreload(const std::string &) {}

// ------------------------------------------------------------------ Entity_ by pattern

// Retail has this on iLuxEntity; in the port only props carry effects.
void EntitySetEffectsActive(const std::string &asName, bool abActive, bool abFadeAndPlaySounds) {
  for (iLuxEntity *e : Entities(asName, "Entity_SetEffectsActive"))
    if (e->GetEntityType() == eLuxEntityType_Prop) static_cast<iLuxProp *>(e)->SetEffectsActive(abActive, abFadeAndPlaySounds);
}

// Retail has these on iLuxEntity; in the port only props carry effects.
void EntitySetEffectBaseColor(const std::string &asName, const cColor &aColor) {
  for (iLuxEntity *e : Entities(asName, "Entity_SetEffectBaseColor"))
    if (e->GetEntityType() == eLuxEntityType_Prop) static_cast<iLuxProp *>(e)->SetEffectBaseColor(aColor);
}
void EntityFadeEffectBaseColor(const std::string &asName, const cColor &aColor, float afTime) {
  for (iLuxEntity *e : Entities(asName, "Entity_FadeEffectBaseColor"))
    if (e->GetEntityType() == eLuxEntityType_Prop) static_cast<iLuxProp *>(e)->FadeEffectBaseColor(aColor, afTime);
}

// Retail iLuxEntity::SetMaxInteractDistance for every match.
void EntitySetMaxInteractionDistance(const std::string &asName, float afDist) {
  for (iLuxEntity *e : Entities(asName, "Entity_SetMaxInteractionDistance")) e->SetMaxFocusDistance(afDist);
}

bool EntityIsInteractedWith(const std::string &asName) {
  for (iLuxEntity *e : Entities(asName, "Entity_IsInteractedWith")) {
    if (cLuxEntityScript *c = e->GetScriptComponent()) {
      if (c->IsInteractedWith()) return true;
    } else if (e->GetEntityType() == eLuxEntityType_Prop && static_cast<iLuxProp *>(e)->IsInteractedWith()) {
      return true;
    }
  }
  return false;
}

void EntityPlayAnimation(const std::string &asName, const std::string &asAnim, float afFadeTime, bool abLoop,
                         bool /*abPlayTransition*/, const std::string &asCallback) {
  for (iLuxProp *p : Props(asName, "Entity_PlayAnimation")) p->PlayAnimation(asAnim, afFadeTime, abLoop, asCallback);
}

void EntityAddForce(const std::string &asName, const cVector3f &avForce, bool abLocalSpace, bool abOnlyMainBody) {
  for (iLuxEntity *e : Entities(asName, "Entity_AddForce")) {
    if (e->GetEntityType() != eLuxEntityType_Prop) continue;
    iLuxProp *p = static_cast<iLuxProp *>(e);
    for (int i = 0; i < p->GetBodyNum(); ++i) {
      iPhysicsBody *b = p->GetBody(i);
      if (abOnlyMainBody && b != p->GetMainBody()) continue;
      b->AddForce(abLocalSpace ? cMath::MatrixMul(b->GetLocalMatrix().GetRotation(), avForce) : avForce);
    }
  }
}

void EntityAddImpulse(const std::string &asName, const cVector3f &avImpulse, bool abLocalSpace, bool abOnlyMainBody) {
  for (iLuxEntity *e : Entities(asName, "Entity_AddImpulse")) {
    if (e->GetEntityType() != eLuxEntityType_Prop) continue;
    iLuxProp *p = static_cast<iLuxProp *>(e);
    for (int i = 0; i < p->GetBodyNum(); ++i) {
      iPhysicsBody *b = p->GetBody(i);
      if (abOnlyMainBody && b != p->GetMainBody()) continue;
      b->Enable();
      b->AddImpulse(abLocalSpace ? cMath::MatrixMul(b->GetLocalMatrix().GetRotation(), avImpulse) : avImpulse);
    }
  }
}

// Runs aFunc on every body of the matching entities, or only on a prop's main body.
template <class F> void ForEachBody(const std::string &asName, const char *asFunc, bool abOnlyMainBody, F aFunc) {
  for (iLuxEntity *e : Entities(asName, asFunc)) {
    iPhysicsBody *pMain = e->GetEntityType() == eLuxEntityType_Prop && e->GetBodyNum() > 0
                              ? static_cast<iLuxProp *>(e)->GetMainBody() : nullptr;
    for (int i = 0; i < e->GetBodyNum(); ++i) {
      iPhysicsBody *b = e->GetBody(i);
      if (b && (!abOnlyMainBody || !pMain || b == pMain)) aFunc(e, b);
    }
  }
}

void EntityAddTorque(const std::string &asName, const cVector3f &avTorque, bool abLocalSpace, bool abOnlyMainBody) {
  ForEachBody(asName, "Entity_AddTorque", abOnlyMainBody, [&](iLuxEntity *e, iPhysicsBody *b) {
    b->AddTorque(abLocalSpace ? cMath::MatrixMul(EntityMatrix(e).GetRotation(), avTorque) : avTorque);
  });
}

// Push the matching entities away from asSource (towards it if negative), the same strength at any distance.
void EntityPushFrom(const std::string &asName, const std::string &asSource, float afAmount, bool abOnlyMainBody,
                    const char *asFunc, void (*apPush)(const std::string &, const cVector3f &, bool, bool)) {
  iLuxEntity *pSource = FindEntity(asSource, asFunc);
  if (!pSource) return;
  const cVector3f vSource = EntityPosition(pSource);
  for (iLuxEntity *e : Entities(asName, asFunc)) {
    cVector3f vDir = EntityPosition(e) - vSource;
    if (vDir.SqrLength() > 0) vDir = cMath::Vector3Normalize(vDir);
    apPush(e->GetName(), vDir * afAmount, false, abOnlyMainBody);
  }
}
void EntityAddForceFromEntity(const std::string &asName, const std::string &asSource, float afForce, bool abOnlyMainBody) {
  EntityPushFrom(asName, asSource, afForce, abOnlyMainBody, "Entity_AddForceFromEntity", &EntityAddForce);
}
void EntityAddImpulseFromEntity(const std::string &asName, const std::string &asSource, float afImpulse, bool abOnlyMainBody) {
  EntityPushFrom(asName, asSource, afImpulse, abOnlyMainBody, "Entity_AddImpulseFromEntity", &EntityAddImpulse);
}

void EntitySetCollide(const std::string &asName, bool abX) {
  ForEachBody(asName, "Entity_SetCollide", false, [&](iLuxEntity *, iPhysicsBody *b) { b->SetCollide(abX); });
}
void EntitySetCollideCharacter(const std::string &asName, bool abX) {
  ForEachBody(asName, "Entity_SetCollideCharacter", false, [&](iLuxEntity *, iPhysicsBody *b) { b->SetCollideCharacter(abX); });
}
void EntityWakeUp(const std::string &asName) {
  ForEachBody(asName, "Entity_WakeUp", false, [](iLuxEntity *, iPhysicsBody *b) { b->Enable(); });
}
void EntitySetAutoSleep(const std::string &asName, bool abX) {
  ForEachBody(asName, "Entity_SetAutoSleep", false, [&](iLuxEntity *, iPhysicsBody *b) { b->SetAutoDisable(abX); });
}

// Like Entity_AddCollideCallback, callbacks of the player are kept by cLuxPlayer.
bool EntityRemoveCollideCallback(const std::string &asParent, const std::string &asChild) {
  if (cString::ToLowerCase(asParent) == "player") {
    cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
    if (!pPlayer) return false;
    pPlayer->RemoveCollideCallback(asChild);
    return true;
  }
  std::vector<iLuxEntity *> vParents = Entities(asParent, "Entity_RemoveCollideCallback");
  for (iLuxEntity *e : vParents) e->RemoveCollideCallback(asChild);
  return !vParents.empty();
}

// Retail: position of A minus position of B; zero if either is missing.
cVector3f EntityGetDeltaToEntity(const std::string &asA, const std::string &asB) {
  iLuxEntity *a = FindEntity(asA, "Entity_GetDeltaToEntity");
  if (!a) return cVector3f(0);
  const cVector3f vA = EntityPosition(a);
  iLuxEntity *b = FindEntity(asB, "Entity_GetDeltaToEntity");
  return b ? vA - EntityPosition(b) : cVector3f(0);
}

// Is the player on the side the entity's local z axis points to.
bool EntityPlayerIsInFront(const std::string &asName) {
  iLuxEntity *e = FindEntity(asName, "Entity_PlayerIsInFront");
  cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
  if (!e || !pPlayer || !pPlayer->GetCharacterBody()) return false;
  const cVector3f vDir = pPlayer->GetCharacterBody()->GetPosition() - EntityPosition(e);
  return cMath::Vector3Dot(vDir, cMath::MatrixInverse(EntityMatrix(e)).GetForward()) > 0;
}

// From the entity's origin to its first body, in world space.
cVector3f EntityGetBodyOffset(const std::string &asName) {
  iLuxEntity *e = FindEntity(asName, "Entity_GetBodyOffset");
  if (!e || e->GetEntityType() != eLuxEntityType_Prop || e->GetBodyNum() <= 0) return cVector3f(0);
  iLuxProp *p = static_cast<iLuxProp *>(e);
  if (p->GetBodyExtraDataNum() <= 0) return cVector3f(0);
  return cMath::MatrixMul(p->GetBody(0)->GetLocalMatrix().GetRotation(),
                          p->GetBodyExtraData(0).m_mtxLocalTransform.GetTranslation());
}

void EntityConnect(const std::string &asName, const std::string &asMain, const std::string &asConnect, bool abInvert,
                   int alStatesUsed) {
  iLuxEntity *pConnect = FindEntity(asConnect, "Entity_Connect");
  if (!pConnect) return;
  for (iLuxEntity *e : Entities(asMain, "Entity_Connect")) e->AddConnection(asName, pConnect, abInvert, alStatesUsed, "");
}

iLuxEntity *EntityCreateAtEntity(const std::string &asName, const std::string &asFile, const std::string &asTarget,
                                 bool abFullGameSave) {
  iLuxEntity *pTarget = FindEntity(asTarget, "Entity_CreateAtEntity");
  if (!pTarget) return nullptr;
  cLuxMap *m = CurrentMap();
  m->ResetLatestEntity();
  m->CreateEntity(asName, asFile, EntityMatrix(pTarget), cVector3f(1));
  iLuxEntity *e = m->GetLatestEntity();
  if (e) e->SetFullGameSave(abFullGameSave);
  else HPL_Error("Game", false, "Could not create entity '%s' from '%s'", asName.c_str(), asFile.c_str());
  return e;
}

void EntitySetAnimationRelativeTimePosition(const std::string &asName, const std::string &asAnim, float afTime) {
  for (iLuxEntity *e : Entities(asName, "Entity_SetAnimationRelativeTimePosition")) {
    cMeshEntity *pMesh = e->GetMeshEntity();
    if (cAnimationState *pState = pMesh ? pMesh->GetAnimationStateFromName(asAnim) : nullptr)
      pState->SetRelativeTimePosition(afTime);
    else
      HPL_Error("Game", false, "Could not find animation '%s' for entity '%s'", asAnim.c_str(), e->GetName().c_str());
  }
}

// afLength is in seconds, negative plays backwards. The animation starts at full speed
// unless afSpeedFadeTime is positive.
void EntityPlayProcAnimation(const std::string &asName, const std::string &asAnim, float afLength, bool abLoop,
                             float afAmountFadeTime, float afSpeedFadeTime) {
  for (iLuxEntity *e : Entities(asName, "Entity_PlayProcAnimation")) {
    cMeshEntity *pMesh = e->GetMeshEntity();
    cProcAnimation *pAnim = pMesh ? pMesh->GetProcAnimationFromName(asAnim) : nullptr;
    if (!pAnim) {
      HPL_Error("Game", false, "Could not find procedural animation '%s' for entity '%s'", asAnim.c_str(), e->GetName().c_str());
      continue;
    }
    pMesh->ProcPlayFadeToName(asAnim, afLength, abLoop, afAmountFadeTime);
    if (afSpeedFadeTime > 0) {
      const float fSpeed = pAnim->GetSpeed();
      pAnim->SetSpeed(0);
      pAnim->FadeSpeed(fSpeed, afSpeedFadeTime);
    }
  }
}

void EntitySetReflectionVisibility(const std::string &asName, bool abInReflection, bool abInWorld) {
  for (iLuxEntity *e : Entities(asName, "Entity_SetReflectionVisibility")) {
    cMeshEntity *pMesh = e->GetMeshEntity();
    if (!pMesh) continue;
    pMesh->SetRenderFlagBit(eRenderableFlag_VisibleInReflection, abInReflection);
    pMesh->SetRenderFlagBit(eRenderableFlag_VisibleInNonReflection, abInWorld);
  }
}

// The renderer finds its occluders itself; the flag has no equivalent here.
void EntitySetIsOccluder(const std::string &, bool) {}

void EntitySetConnectionStateChangeCallback(const std::string &asName, const std::string &asCallback) {
  for (iLuxEntity *e : Entities(asName, "Entity_SetConnectionStateChangeCallback"))
    e->SetConnectionStateChangeCallback(asCallback);
}

void EntityStopAnimation(const std::string &asName) {
  for (iLuxEntity *e : Entities(asName, "Entity_StopAnimation")) {
    if (cMeshEntity *pMesh = e->GetMeshEntity()) pMesh->Stop();
    if (e->GetEntityType() == eLuxEntityType_Prop) {
      static_cast<iLuxProp *>(e)->ClearCurrentAnim();
      static_cast<iLuxProp *>(e)->StopLoopAnimationSound();
    }
  }
}

void EntitySetAnimationPaused(const std::string &asName, const std::string &asAnim, bool abPaused) {
  for (iLuxEntity *e : Entities(asName, "Entity_SetAnimationPaused")) {
    cMeshEntity *pMesh = e->GetMeshEntity();
    if (!pMesh) continue;
    if (cAnimationState *pState = pMesh->GetAnimationStateFromName(asAnim)) pState->SetPaused(abPaused);
  }
}

bool EntityIsInPlayerFOV(const std::string &asName) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *e = m ? m->GetEntityByName(asName) : nullptr;
  cCamera *pCam = Interface<cLuxBase>::Get()->mpPlayer ? Interface<cLuxBase>::Get()->mpPlayer->GetCamera() : nullptr;
  if (!e || !pCam) return false;
  iEntity3D *pEnt = e->GetMeshEntity() ? static_cast<iEntity3D *>(e->GetMeshEntity()) : e->GetAttachEntity();
  if (!pEnt) return false;
  return pCam->GetFrustum()->CollideBoundingVolume(pEnt->GetBoundingVolume()) != eCollision_Outside;
}

// The entity's main body (or the entity itself) goes to the target's transform
// plus avOffset in the target's space; abAlignRotation also takes its rotation.
void EntityPlaceAtEntity(const std::string &asName, const std::string &asTarget, const cVector3f &avOffset,
                         bool abAlignRotation, bool /*abUseEntFileCenter*/) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *pTarget = m ? m->GetEntityByName(asTarget) : nullptr;
  if (!pTarget || !pTarget->GetAttachEntity()) {
    HPL_Error("Game", false, "Could not find target entity '%s' for Entity_PlaceAtEntity", asTarget.c_str());
    return;
  }
  const cMatrixf mtxTarget = pTarget->GetAttachEntity()->GetWorldMatrix();
  const cVector3f vPos = cMath::MatrixMul(mtxTarget, avOffset);
  for (iLuxEntity *e : Entities(asName, "Entity_PlaceAtEntity")) {
    iPhysicsBody *pBody = nullptr;
    if (e->GetEntityType() == eLuxEntityType_Prop && e->GetBodyNum() > 0) pBody = static_cast<iLuxProp *>(e)->GetMainBody();
    iEntity3D *pObj = pBody ? static_cast<iEntity3D *>(pBody) : e->GetAttachEntity();
    if (!pObj) continue;
    cMatrixf mtx = abAlignRotation ? mtxTarget.GetRotation() : pObj->GetWorldMatrix().GetRotation();
    mtx.SetTranslation(vPos);
    if (pBody) {
      pBody->SetWorldMatrix(mtx);
      pBody->SetLinearVelocity(0);
      pBody->SetAngularVelocity(0);
    } else {
      pObj->SetMatrix(mtx);
    }
  }
}

cLuxPlayer *PlayerByName(const std::string &asName) {
  return cString::ToLowerCase(asName) == "player" ? Interface<cLuxBase>::Get()->mpPlayer : nullptr;
}

// Props and areas named asName (wildcards allowed), or the player, follow the
// parent's body: a prop's main body or an area's body. The subway slides its tunnel walls this way
// (attached to TrainMoveArea, which cLuxArea::MoveLinearTo moves).
// The parent can also be "Player" or "Camera". Unless abLocked, moving the entity
// itself changes its offset.
bool EntityAttachToEntity(const std::string &asName, const std::string &asParentName, const std::string &asParentBodyName,
                          bool abUseRotation, bool abSnapToParent, bool abLocked) {
  cLuxMap *m = CurrentMap();
  cMatrixf mtxPlayer, mtxParent;
  // Before the entities: the map has a stand-in named "Camera" that nothing can attach to.
  const bool bToPlayer = iLuxProp::GetPlayerAttachMatrix(asParentName, mtxPlayer);
  iLuxEntity *pParent = m && !bToPlayer ? m->GetEntityByName(asParentName) : nullptr;
  iPhysicsBody *pParentBody = iLuxProp::FindParentAttachBody(pParent, asParentBodyName);
  if (!iLuxProp::GetParentAttachMatrixOf(pParent, asParentBodyName, mtxParent) && !bToPlayer) {
    HPL_Error("Game", false, "Could not find parent entity '%s' (body '%s') for Entity_AttachToEntity", asParentName.c_str(),
          asParentBodyName.c_str());
    return false;
  }
  if (cLuxPlayer *pPlayer = PlayerByName(asName))
    return !bToPlayer && pPlayer->AttachToParent(pParent, asParentBodyName, abUseRotation, abSnapToParent);

  bool bAny = false;
  for (iLuxEntity *e : Entities(asName, "Entity_AttachToEntity")) {
    if (e == pParent) continue;
    if (e->GetEntityType() == eLuxEntityType_Prop) {
      iLuxProp *p = static_cast<iLuxProp *>(e);
      if (bToPlayer) p->AttachToPlayer(asParentName, abUseRotation, abSnapToParent, abLocked);
      else p->AttachToParentBody(pParent, pParentBody, abUseRotation, abSnapToParent, abLocked);
    } else if (e->GetEntityType() == eLuxEntityType_Area) {
      iLuxArea *a = static_cast<iLuxArea *>(e);
      if (bToPlayer) a->AttachToPlayer(asParentName, abUseRotation, abSnapToParent, abLocked);
      else a->AttachToParentBody(pParent, asParentBodyName, abUseRotation, abSnapToParent, abLocked);
    } else {
      HPL_Error("Game", false, "Entity_AttachToEntity: entity '%s' is not a prop, area or the player", e->GetName().c_str());
      continue;
    }
    bAny = true;
  }
  return bAny;
}

bool EntityRemoveEntityAttachment(const std::string &asName) {
  if (cLuxPlayer *pPlayer = PlayerByName(asName)) {
    pPlayer->DetachFromParent();
    return true;
  }
  bool bAny = false;
  for (iLuxEntity *e : Entities(asName, "Entity_RemoveEntityAttachment")) {
    RemoveSocketAttachment(e);
    if (e->GetEntityType() == eLuxEntityType_Prop) static_cast<iLuxProp *>(e)->DetachFromParent();
    else if (e->GetEntityType() == eLuxEntityType_Area) static_cast<iLuxArea *>(e)->DetachFromParent();
    else continue;
    bAny = true;
  }
  return bAny;
}

} // namespace

std::map<std::string, tScriptValueMap> &AllEntityVars() { return gEntityVars; }

ScriptValue &EntityVar(const std::string &asEntity, const std::string &asVar) { return EVar(asEntity, asVar); }

void SetEntityUserVar(const std::string &asEntity, const std::string &asValue) {
  // The store outlives the map: drop what an entity with this name had before.
  auto it = gEntityVars.find(asEntity);
  if (it != gEntityVars.end()) it->second.erase("");
  if (asValue.empty()) return;

  ScriptValue &var = EVar(asEntity, "");
  var.s = asValue;
  var.i = cString::ToInt(asValue.c_str(), 0);
  var.f = cString::ToFloat(asValue.c_str(), 0);
  var.b = cString::ToBool(asValue.c_str(), false);
}

void RegisterEntityFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("bool Entity_Exists(const tString &in asName)", &Gen<&EntityExists>);
  reflection.RegFunc("bool Entity_Exists(tID aID)", &Gen<&EntityExistsID>);
  reflection.RegFunc("void Entity_SetActive(const tString &in asName, bool abActive)", &Gen<&EntitySetActive>);
  reflection.RegFunc("bool Entity_IsActive(const tString &in asName)", &Gen<&EntityIsActive>);
  reflection.RegFunc("void Entity_SetInteractionDisabled(const tString &in asEntityName, bool abX)", &Gen<&EntitySetInteractionDisabled>);
  reflection.RegFunc("void Entity_SetPlayerInteractCallback(const tString &in asEntityName, const tString &in asCallback, bool abRemoveWhenInteracted)",
          &Gen<&EntitySetPlayerInteractCallback>);
  reflection.RegFunc("void Entity_SetPlayerLookAtCallback(const tString &in asEntityName, const tString &in asCallback, bool abRemoveWhenLookedAt = true, "
          "bool abCheckCenterOfScreen = true, bool abCheckRayIntersection = true, float afMaxDistance = -1, float afCallbackDelay = 0)",
          &Gen<&EntitySetPlayerLookAtCallback>);
  reflection.RegFunc("bool Entity_AddCollideCallback(const tString &in asParentName, const tString &in asChildName, const tString &in asFunction)",
          &Gen<&EntityAddCollideCallback>);
  reflection.RegFunc("void Entity_Destroy(const tString &in asName)", &Gen<&EntityDestroy>);
  reflection.RegFunc("void Entity_Preload(const tString &in asEntityFile)", &Gen<&EntityPreload>);
  reflection.RegFunc("void Entity_SetVarString(const tString&in asEntityName, const tString&in asVarName, const tString&in asX)", &Gen<&ESetVarString>);
  reflection.RegFunc("void Entity_SetVarBool(const tString&in asEntityName, const tString&in asVarName, bool abX)", &Gen<&ESetVarBool>);
  reflection.RegFunc("void Entity_SetVarInt(const tString&in asEntityName, const tString&in asVarName, int alX)", &Gen<&ESetVarInt>);
  reflection.RegFunc("void Entity_SetVarFloat(const tString&in asEntityName, const tString&in asVarName, float afX)", &Gen<&ESetVarFloat>);
  reflection.RegFunc("void Entity_SetVarColor(const tString&in asEntityName, const tString&in asVarName, const cColor&in aX)", &Gen<&ESetVarColor>);
  reflection.RegFunc("void Entity_IncVarInt(const tString&in asEntityName, const tString&in asVarName, int alX)", &Gen<&EIncVarInt>);
  reflection.RegFunc("void Entity_IncVarFloat(const tString&in asEntityName, const tString&in asVarName, float afX)", &Gen<&EIncVarFloat>);
  reflection.RegFunc("tString Entity_GetVarString(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarString>);
  reflection.RegFunc("bool Entity_GetVarBool(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarBool>);
  reflection.RegFunc("int Entity_GetVarInt(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarInt>);
  reflection.RegFunc("float Entity_GetVarFloat(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarFloat>);
  // Energy sources (WAU flowers) have no native type here: the value is kept as an entity var.
  reflection.RegFunc("void EnergySource_SetEnergy(const tString &in asName, float afX)", &Gen<&EnergySourceSetEnergy>);
  reflection.RegFunc("cColor Entity_GetVarColor(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarColor>);
  reflection.RegFunc("void Entity_SetEffectsActive(const tString&in asEntityName, bool abActive, bool abFadeAndPlaySounds)",
          &Gen<&EntitySetEffectsActive>);
  reflection.RegFunc("void Entity_SetEffectBaseColor(const tString &in asEntityName, const cColor&in aColor)",
          &Gen<&EntitySetEffectBaseColor>);
  reflection.RegFunc("void Entity_FadeEffectBaseColor(const tString &in asEntityName, const cColor&in aColor, float afTime)",
          &Gen<&EntityFadeEffectBaseColor>);
  reflection.RegFunc("void Entity_SetMaxInteractionDistance(const tString&in asEntityName, float afDistance)",
          &Gen<&EntitySetMaxInteractionDistance>);
  reflection.RegFunc("bool Entity_IsInteractedWith(const tString &in asName)", &Gen<&EntityIsInteractedWith>);
  reflection.RegFunc("void Entity_PlayAnimation(const tString &in asEntityName, const tString &in asAnimation, float afFadeTime=0.1f, "
          "bool abLoop=false, bool abPlayTransition=true, const tString &in asCallback = \"\")",
          &Gen<&EntityPlayAnimation>);
  reflection.RegFunc("void Entity_AddForce(const tString &in asEntityName, const cVector3f &in avForce, bool abLocalSpace, bool abOnlyMainBody)",
          &Gen<&EntityAddForce>);
  reflection.RegFunc("void Entity_PlaceAtEntity(const tString &in asEntityName, const tString &in asTargetEntity, "
          "const cVector3f &in avOffset = cVector3f_Zero, bool abAlignRotation = false, bool abUseEntFileCenter=false)",
          &Gen<&EntityPlaceAtEntity>);
  reflection.RegFunc("bool Entity_AttachToEntity(const tString &in asName, const tString &in asParentName, "
          "const tString &in asParentBodyName, bool abUseRotation, bool abSnapToParent=false, bool abLocked=false)",
          &Gen<&EntityAttachToEntity>);
  reflection.RegFunc("bool Entity_RemoveEntityAttachment(const tString &in asName)", &Gen<&EntityRemoveEntityAttachment>);
  reflection.RegFunc("void Entity_AddImpulse(const tString &in asEntityName, const cVector3f &in avImpulse, bool abLocalSpace, bool abOnlyMainBody)",
          &Gen<&EntityAddImpulse>);
  reflection.RegFunc("void Entity_StopAnimation(const tString &in asEntityName)", &Gen<&EntityStopAnimation>);
  reflection.RegFunc("void Entity_SetAnimationPaused(const tString &in asEntityName, const tString &in asAnimationName, bool abPaused = true)",
          &Gen<&EntitySetAnimationPaused>);
  reflection.RegFunc("bool Entity_IsInPlayerFOV(const tString &in asEntity)", &Gen<&EntityIsInPlayerFOV>);
  reflection.RegFunc("void Entity_SetConnectionStateChangeCallback(const tString &in asEntityName, const tString &in asCallback)",
          &Gen<&EntitySetConnectionStateChangeCallback>);
  reflection.RegFunc("void Entity_AddTorque(const tString &in asEntityName, const cVector3f &in avTorque, bool abLocalSpace, bool abOnlyMainBody)",
          &Gen<&EntityAddTorque>);
  reflection.RegFunc("void Entity_AddForceFromEntity(const tString &in asEntityName, const tString &in asForceEntityName, float afForce, bool abOnlyMainBody)",
          &Gen<&EntityAddForceFromEntity>);
  reflection.RegFunc("void Entity_AddImpulseFromEntity(const tString &in asEntityName, const tString &in asImpulseEntityName, float afImpulse, bool abOnlyMainBody)",
          &Gen<&EntityAddImpulseFromEntity>);
  reflection.RegFunc("void Entity_SetCollide(const tString &in asEntityName, bool abActive)", &Gen<&EntitySetCollide>);
  reflection.RegFunc("void Entity_SetCollideCharacter(const tString &in asEntityName, bool abActive)", &Gen<&EntitySetCollideCharacter>);
  reflection.RegFunc("void Entity_WakeUp(const tString &in asName)", &Gen<&EntityWakeUp>);
  reflection.RegFunc("void Entity_SetAutoSleep(const tString &in asName, bool abX)", &Gen<&EntitySetAutoSleep>);
  reflection.RegFunc("bool Entity_RemoveCollideCallback(const tString &in asParentName, const tString &in asChildName)",
          &Gen<&EntityRemoveCollideCallback>);
  reflection.RegFunc("cVector3f Entity_GetDeltaToEntity(const tString &in asEntityA, const tString &in asEntityB)",
          &Gen<&EntityGetDeltaToEntity>);
  reflection.RegFunc("bool Entity_PlayerIsInFront(const tString &in asName)", &Gen<&EntityPlayerIsInFront>);
  reflection.RegFunc("cVector3f Entity_GetBodyOffset(const tString &in asEntityName)", &Gen<&EntityGetBodyOffset>);
  reflection.RegFunc("void Entity_SetVarVector3f(const tString&in asEntityName, const tString&in asVarName, const cVector3f&in avX)",
          &Gen<&ESetVarVector3f>);
  reflection.RegFunc("cVector3f Entity_GetVarVector3f(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarVector3f>);
  reflection.RegFunc("void Entity_Connect(const tString &in asName, const tString &in asMainEntity, const tString &in asConnectEntity, "
          "bool abInvertStateSent, int alStatesUsed)",
          &Gen<&EntityConnect>);
  reflection.RegFunc("iLuxEntity@ Entity_CreateAtEntity(const tString &in asNewEntityName, const tString &in asEntityFile, "
          "const tString &in asTargetEntityName, bool abFullGameSave)",
          &Gen<&EntityCreateAtEntity>);
  reflection.RegFunc("void Entity_SetAnimationRelativeTimePosition(const tString &in asEntityName, const tString &in asAnimationName, float afTimePos)",
          &Gen<&EntitySetAnimationRelativeTimePosition>);
  reflection.RegFunc("void Entity_PlayProcAnimation(const tString &in asEntityName, const tString &in asAnimation, float afLength, "
          "bool abLoop=false, float afAmountFadeTime=0.1, float afSpeedFadeTime = -1.0f)",
          &Gen<&EntityPlayProcAnimation>);
  reflection.RegFunc("void Entity_SetReflectionVisibility(const tString &in asEntityName, bool abVisibleInReflection, bool abVisibleInWorld)",
          &Gen<&EntitySetReflectionVisibility>);
  reflection.RegFunc("void Entity_SetIsOccluder(const tString &in asName, bool abOccluder)", &Gen<&EntitySetIsOccluder>);
}

} // namespace hpl3script
