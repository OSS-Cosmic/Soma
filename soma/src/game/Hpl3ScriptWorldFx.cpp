// HPL3 script API: map-object globals the retail game implements natively in
// cGlobalScriptFuncs (Soma.bin.x86_64):
//   Light_FadeTo 0x94cea0, Billboard_SetVisible 0x94dc60, Billboard_SetBrightness,
//   ParticleSystem_SetVisible 0x94c4e0, Entity_SetEffectsActive 0x936310,
//   Entity_SetMaxInteractionDistance 0x9333d0.
// Prop state queries (MovingButton_IsSwitchedOn, MovingButton_GetStateAmount,
// Lamp_GetLit) run the prop script's _Global_ function through
// cScript::RunGlobalFunc(name, class, func) and read the global return, like retail.
//
// Names take '*' wildcards like retail _Map_Get*Array: the parts must occur in
// order, the first at position 0 unless the name starts with '*', and the end
// is not anchored. Every match is processed.

#include "Hpl3ScriptApi.h"
#include "impl/ScriptBind.h"

#include <string>
#include <vector>

#include "LuxBase.h"
#include "LuxEntity.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxProp.h"
#include "LuxEntityScript.h"
#include "LuxScriptObject.h"
#include "LuxPlayer.h"
#include "gui/ImGui.h"
#include "LuxGuiHandler.h"
#include "scene/BillBoard.h"
#include "scene/ParticleSystem.h"
#include "scene/ParticleEmitter.h"
#include "scene/Light.h"
#include "scene/World.h"

using namespace hpl;

namespace hpl3script {

namespace {

cLuxMap *CurrentMap() { return gpBase && gpBase->mpMapHandler ? gpBase->mpMapHandler->GetCurrentMap() : nullptr; }
cWorld *CurrentWorld() {
  cLuxMap *m = CurrentMap();
  return m ? m->GetWorld() : nullptr;
}

bool WildcardMatch(const tString &asName, const tStringVec &avParts, bool abAnchorStart) {
  size_t pos = 0;
  bool first = true;
  for (const tString &part : avParts) {
    if (part.empty()) continue;
    size_t found = asName.find(part, pos);
    if (found == tString::npos) return false;
    if (first && abAnchorStart && found != 0) return false;
    first = false;
    pos = found + part.size();
  }
  return true;
}

// Collects every object of a world list whose name matches asName.
template <class T, class It> std::vector<T *> Collect(const tString &asName, It it, T *(*apExact)(cWorld *, const tString &),
                                                     const char *asWhat, const char *asFunc) {
  std::vector<T *> out;
  cWorld *w = CurrentWorld();
  if (!w) return out;
  if (asName.find('*') != tString::npos) {
    tStringVec parts;
    tString sSep = "*";
    cString::GetStringVec(asName, parts, &sSep);
    bool anchor = asName[0] != '*';
    while (it.HasNext()) {
      T *p = it.Next();
      if (WildcardMatch(p->GetName(), parts, anchor)) out.push_back(p);
    }
  } else if (T *p = apExact(w, asName)) {
    out.push_back(p);
  }
  if (out.empty()) Error("Could not find %s '%s' for function '%s'\n", asWhat, asName.c_str(), asFunc);
  return out;
}

iLight *ExactLight(cWorld *w, const tString &n) { return w->GetLight(n); }
cBillboard *ExactBillboard(cWorld *w, const tString &n) { return w->GetBillboard(n); }
cParticleSystem *ExactParticle(cWorld *w, const tString &n) { return w->GetParticleSystem(n); }

std::vector<iLight *> Lights(const tString &n, const char *f) {
  cWorld *w = CurrentWorld();
  return w ? Collect<iLight>(n, w->GetLightIterator(), &ExactLight, "lights", f) : std::vector<iLight *>();
}

// Retail: flicker off, negative colour components / radius keep the light's
// current value, the light is made visible, then iLight::FadeTo(col, radius, t).
// The port's FadeTo animates intensity, not reach, so the colour is faded at
// the current intensity and a new positive radius is applied directly (a fade
// to black already darkens the light; radius 0 there is left alone).
void LightSetVisible(const std::string &asName, bool abVisible) {
  for (iLight *L : Lights(asName, "Light_SetVisible")) L->SetVisible(abVisible);
}
void LightSetFlickerActive(const std::string &asName, bool abX) {
  for (iLight *L : Lights(asName, "Light_SetFlickerActive")) L->SetFlickerActive(abX);
}

void LightFadeTo(const std::string &asName, const cColor &aCol, float afRadius, float afTime) {
  for (iLight *L : Lights(asName, "Light_FadeTo")) {
    L->SetFlickerActive(false);
    cColor cur = L->GetDiffuseColor();
    cColor c(aCol.r < 0 ? cur.r : aCol.r, aCol.g < 0 ? cur.g : aCol.g, aCol.b < 0 ? cur.b : aCol.b,
             aCol.a < 0 ? cur.a : aCol.a);
    if (afRadius > 0 && afRadius != L->GetRadius()) L->SetRadius(afRadius);
    L->SetVisible(true);
    L->FadeTo(c, L->GetAnimatedValue(), afTime);
  }
}

void BillboardSetVisible(const std::string &asName, bool abX) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cBillboard *b : Collect<cBillboard>(asName, w->GetBillboardIterator(), &ExactBillboard, "billboards",
                                           "Billboard_SetVisible"))
    b->SetVisible(abX);
}

void BillboardSetBrightness(const std::string &asName, float afX) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cBillboard *b : Collect<cBillboard>(asName, w->GetBillboardIterator(), &ExactBillboard, "billboards",
                                           "Billboard_SetBrightness"))
    b->SetBrightness(afX);
}

void ParticleSystemSetVisible(const std::string &asName, bool abX) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystemIterator(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_SetVisible"))
    p->SetVisible(abX);
}

void ParticleSystemSetBrightness(const std::string &asName, float afX) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystemIterator(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_SetBrightness"))
    p->SetBrightness(afX);
}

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
  if (out.empty()) Error("Could not find any entities with name '%s' for %s\n", asName.c_str(), asFunc);
  return out;
}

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

// ------------------------------------------------------------ prop state queries

bool RunPropGlobal(const std::string &asName, const char *asClass, const char *asFunc, const char *asCaller) {
  if (cLuxScriptObject::RunGlobalFunc(asName, asClass, asFunc)) return true;
  Error("Could not find prop with name '%s' for %s\n", asName.c_str(), asCaller);
  return false;
}

bool MovingButtonIsSwitchedOn(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropMovingButton", "_Global_IsSwitchedOn", "MovingButton_IsSwitchedOn") &&
         GetGlobalReturnBool();
}
float MovingButtonGetStateAmount(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropMovingButton", "_Global_GetStateAmount", "MovingButton_GetStateAmount")
             ? GetGlobalReturnFloat()
             : 0.0f;
}
bool LampGetLit(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropLamp", "_Global_GetLit", "Lamp_GetLit") && GetGlobalReturnBool();
}

// Prop actions (Lamp_SetLit, Lever_SetStuckState, ...): retail sets the global
// args, then runs the prop script's _Global_ function on every match.
// Call after setting the args (cScript_SetGlobalArg*).
bool RunPropGlobalAll(const std::string &asName, const char *asClass, const char *asFunc, const char *asCaller) {
  bool bAny = false;
  for (iLuxEntity *e : Entities(asName, asCaller))
    if (cLuxScriptObject::RunGlobalFunc(e->GetName(), asClass, asFunc)) bAny = true;
  if (!bAny) Error("Could not find prop with name '%s' for %s\n", asName.c_str(), asCaller);
  return bAny;
}

void LampSetLit(const std::string &asName, bool abLit, bool abEffects) {
  SetGlobalFuncArgBool(0, abLit);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropLamp", "_Global_SetLit", "Lamp_SetLit");
}
void LampSetFlickerActive(const std::string &asName, bool abActive) {
  SetGlobalFuncArgBool(0, abActive);
  RunPropGlobalAll(asName, "cScrPropLamp", "_Global_SetFlickerActive", "Lamp_SetFlickerActive");
}
void LampSetupFlicker(const std::string &asName, float afMinOnTime, float afMaxOnTime, float afMinOffTime,
                      float afMaxOffTime, bool abFade, const std::string &asOnSound, const std::string &asOffSound,
                      const std::string &asOnPS, const std::string &asOffPS) {
  SetGlobalFuncArgFloat(0, afMinOnTime);
  SetGlobalFuncArgFloat(1, afMaxOnTime);
  SetGlobalFuncArgFloat(2, afMinOffTime);
  SetGlobalFuncArgFloat(3, afMaxOffTime);
  SetGlobalFuncArgBool(4, abFade);
  SetGlobalFuncArgString(5, asOnSound);
  SetGlobalFuncArgString(6, asOffSound);
  SetGlobalFuncArgString(7, asOnPS);
  SetGlobalFuncArgString(8, asOffPS);
  RunPropGlobalAll(asName, "cScrPropLamp", "_Global_SetupFlicker", "Lamp_SetupFlicker");
}

int LeverGetState(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropLever", "_Global_GetState", "Lever_GetState") ? GetGlobalReturnInt() : 0;
}
void LeverSetStuckState(const std::string &asName, int alState, bool abEffects) {
  SetGlobalFuncArgInt(0, alState);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropLever", "_Global_SetStuckState", "Lever_SetStuckState");
}
void LeverSetInteractionDisablesStuck(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropLever", "_Global_SetInteractionDisablesStuck", "Lever_SetInteractionDisablesStuck");
}
void LeverSetAutoMoveEnabled(const std::string &asName, bool abAutoMove) {
  SetGlobalFuncArgBool(0, abAutoMove);
  RunPropGlobalAll(asName, "cScrPropLever", "_Global_SetAutoMoveEnabled", "Lever_SetAutoMoveEnabled");
}
void LeverSetAutoMoveTarget(const std::string &asName, int alTarget) {
  SetGlobalFuncArgInt(0, alTarget);
  RunPropGlobalAll(asName, "cScrPropLever", "_Global_SetAutoMoveTarget", "Lever_SetAutoMoveTarget");
}

// ------------------------------------------------------------ entity / prop actions

std::vector<iLuxProp *> Props(const tString &asName, const char *asFunc) {
  std::vector<iLuxProp *> out;
  for (iLuxEntity *e : Entities(asName, asFunc))
    if (e->GetEntityType() == eLuxEntityType_Prop) out.push_back(static_cast<iLuxProp *>(e));
  return out;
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

void PropSetStaticPhysics(const std::string &asName, bool abX) {
  for (iLuxProp *p : Props(asName, "Prop_SetStaticPhysics")) {
    p->SetStaticPhysics(abX);
    if (!abX)
      for (int i = 0; i < p->GetBodyNum(); ++i) p->GetBody(i)->Enable();
  }
}

void PropSetHealth(const std::string &asName, float afHealth) {
  for (iLuxProp *p : Props(asName, "Prop_SetHealth")) p->SetHealth(afHealth);
}

void EntitySetConnectionStateChangeCallback(const std::string &asName, const std::string &asCallback) {
  for (iLuxEntity *e : Entities(asName, "Entity_SetConnectionStateChangeCallback"))
    e->SetConnectionStateChangeCallback(asCallback);
}

void EntityStopAnimation(const std::string &asName) {
  for (iLuxEntity *e : Entities(asName, "Entity_StopAnimation")) {
    if (cMeshEntity *pMesh = e->GetMeshEntity()) pMesh->Stop();
    if (e->GetEntityType() == eLuxEntityType_Prop) static_cast<iLuxProp *>(e)->ClearCurrentAnim();
  }
}

void EntitySetAnimationPaused(const std::string &asName, const std::string &asAnim, bool abPaused) {
  for (iLuxEntity *e : Entities(asName, "Entity_SetAnimationPaused")) {
    cMeshEntity *pMesh = e->GetMeshEntity();
    if (!pMesh) continue;
    if (cAnimationState *pState = pMesh->GetAnimationStateFromName(asAnim)) pState->SetPaused(abPaused);
  }
}

void LightSetCastShadows(const std::string &asName, bool abX) {
  for (iLight *L : Lights(asName, "Light_SetCastShadows")) L->SetCastShadows(abX);
}

// Keeps the system where it is in the world and makes it follow the entity.
void ParticleSystemAttachToEntity(const std::string &asPSName, const std::string &asEntity) {
  cLuxMap *m = CurrentMap();
  cWorld *w = CurrentWorld();
  if (!m || !w) return;
  iLuxEntity *e = m->GetEntityByName(asEntity);
  iEntity3D *pParent = e ? e->GetAttachEntity() : nullptr;
  if (!pParent) {
    Error("Could not find entity '%s' for ParticleSystem_AttachToEntity\n", asEntity.c_str());
    return;
  }
  const cMatrixf mtxInvParent = cMath::MatrixInverse(pParent->GetWorldMatrix());
  for (cParticleSystem *p : Collect<cParticleSystem>(asPSName, w->GetParticleSystemIterator(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_AttachToEntity")) {
    if (p->GetEntityParent()) continue;
    p->SetMatrix(cMath::MatrixMul(mtxInvParent, p->GetWorldMatrix()));
    pParent->AddChild(p);
  }
}

// No rotation mover here: the prop takes the target's rotation at once.
void PropAlignRotation(const std::string &asName, const std::string &asTarget, float, float, float, bool,
                       const std::string &) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *pTarget = m ? m->GetEntityByName(asTarget) : nullptr;
  if (!pTarget || !pTarget->GetAttachEntity()) {
    Error("Could not find target entity '%s' for Prop_AlignRotation\n", asTarget.c_str());
    return;
  }
  const cMatrixf mtxRot = pTarget->GetAttachEntity()->GetWorldMatrix().GetRotation();
  for (iLuxProp *p : Props(asName, "Prop_AlignRotation")) {
    iEntity3D *pEnt = p->GetAttachEntity();
    if (!pEnt) continue;
    cMatrixf mtx = mtxRot;
    mtx.SetTranslation(pEnt->GetWorldPosition());
    if (iPhysicsBody *pBody = p->GetMainBody()) pBody->SetMatrix(mtx);
    else pEnt->SetMatrix(mtx);
  }
}

bool EntityIsInPlayerFOV(const std::string &asName) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *e = m ? m->GetEntityByName(asName) : nullptr;
  cCamera *pCam = gpBase->mpPlayer ? gpBase->mpPlayer->GetCamera() : nullptr;
  if (!e || !pCam) return false;
  iEntity3D *pEnt = e->GetMeshEntity() ? static_cast<iEntity3D *>(e->GetMeshEntity()) : e->GetAttachEntity();
  if (!pEnt) return false;
  return pCam->GetFrustum()->CollideBoundingVolume(pEnt->GetBoundingVolume()) != eCollision_Outside;
}

void IgnoreStringBool(const std::string &, bool) {}
void IgnoreString(const std::string &) {}

// The entity's main body (or the entity itself) goes to the target's transform
// plus avOffset in the target's space; abAlignRotation also takes its rotation.
void EntityPlaceAtEntity(const std::string &asName, const std::string &asTarget, const cVector3f &avOffset,
                         bool abAlignRotation, bool /*abUseEntFileCenter*/) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *pTarget = m ? m->GetEntityByName(asTarget) : nullptr;
  if (!pTarget || !pTarget->GetAttachEntity()) {
    Error("Could not find target entity '%s' for Entity_PlaceAtEntity\n", asTarget.c_str());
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

void PropSetActiveAndFade(const std::string &asName, bool abActive, float afFadeTime) {
  for (iLuxProp *p : Props(asName, "Prop_SetActiveAndFade")) {
    p->SetActive(abActive);
    if (abActive) p->FadeInMeshEntity(afFadeTime);
    else if (p->GetMeshEntity() && afFadeTime > 0) CurrentMap()->AddDissolveEntity(p->GetMeshEntity(), afFadeTime);
  }
}

void PropMoveLinearTo(const std::string &asName, const std::string &asTarget, float afAcc, float afMaxSpeed,
                      float afSlowDownDist, bool abResetSpeed, const std::string &asCallback) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *pTarget = m ? m->GetEntityByName(asTarget) : nullptr;
  if (!pTarget || !pTarget->GetAttachEntity()) {
    Error("Could not find target entity '%s' for Prop_MoveLinearTo\n", asTarget.c_str());
    return;
  }
  if (!asCallback.empty()) Warning("Prop_MoveLinearTo: callback '%s' is not supported yet\n", asCallback.c_str());
  const cVector3f vGoal = pTarget->GetAttachEntity()->GetWorldPosition();
  for (iLuxProp *p : Props(asName, "Prop_MoveLinearTo")) p->MoveLinearTo(vGoal, afAcc, afMaxSpeed, afSlowDownDist, abResetSpeed);
}

// Props named asName (wildcards allowed) follow the parent's body: a prop's
// main body or an area's body. The subway slides its tunnel walls this way
// (attached to TrainMoveArea, which cLuxArea::MoveLinearTo moves).
// abLocked is ignored: attached bodies are placed every update anyway.
bool EntityAttachToEntity(const std::string &asName, const std::string &asParentName, const std::string &asParentBodyName,
                          bool abUseRotation, bool abSnapToParent, bool) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *pParent = m ? m->GetEntityByName(asParentName) : nullptr;
  iPhysicsBody *pParentBody = iLuxProp::GetParentAttachBodyOf(pParent);
  if (pParent && !asParentBodyName.empty()) {
    pParentBody = nullptr;
    for (int i = 0; i < pParent->GetBodyNum(); ++i) {
      iPhysicsBody *b = pParent->GetBody(i);
      if (!b) continue;
      const tString &sName = b->GetName();
      if (sName == asParentBodyName ||
          (sName.size() > asParentBodyName.size() &&
           sName.compare(sName.size() - asParentBodyName.size(), asParentBodyName.size(), asParentBodyName) == 0 &&
           sName[sName.size() - asParentBodyName.size() - 1] == '_')) {
        pParentBody = b;
        break;
      }
    }
  }
  if (!pParentBody) {
    Error("Could not find parent entity '%s' (body '%s') for Entity_AttachToEntity\n", asParentName.c_str(),
          asParentBodyName.c_str());
    return false;
  }
  bool bAny = false;
  for (iLuxProp *p : Props(asName, "Entity_AttachToEntity")) {
    if (p == pParent) continue;
    p->AttachToParentBody(pParent, pParentBody, abUseRotation, abSnapToParent);
    bAny = true;
  }
  return bAny;
}

bool EntityRemoveEntityAttachment(const std::string &asName) {
  bool bAny = false;
  for (iLuxProp *p : Props(asName, "Entity_RemoveEntityAttachment")) {
    p->DetachFromParent();
    bAny = true;
  }
  return bAny;
}

// ------------------------------------------------------------ particle systems

cParticleSystem *ParticleSystemCreateAtEntity(const std::string &asPSName, const std::string &asPSFile,
                                              const std::string &asEntity, bool abAttach) {
  cLuxMap *m = CurrentMap();
  if (!m) return nullptr;
  iEntity3D *pAttach = nullptr;
  if (asEntity == "Player") {
    // handled below with the character position
  } else {
    iLuxEntity *e = m->GetEntityByName(asEntity);
    if (!e || !e->GetAttachEntity()) {
      Error("Could not find entity '%s' for ParticleSystem_CreateAtEntity\n", asEntity.c_str());
      return nullptr;
    }
    pAttach = e->GetAttachEntity();
  }
  cParticleSystem *pPS = m->GetWorld()->CreateParticleSystem(asPSName, asPSFile, 1.0f);
  if (!pPS) return nullptr;
  if (pAttach) {
    if (abAttach) pAttach->AddChild(pPS);
    else pPS->SetMatrix(pAttach->GetWorldMatrix());
  } else {
    pPS->SetPosition(gpBase->mpPlayer->GetCharacterBody()->GetPosition());
  }
  return pPS;
}

cParticleSystem *ParticleSystemCreateAtEntityExt(const std::string &asPSName, const std::string &asPSFile,
                                                 const std::string &asEntity, bool abAttach, const cColor &aColor,
                                                 float afBrightness, bool abFadeAtDistance, float afFadeMinEnd,
                                                 float afFadeMinStart, float afFadeMaxStart, float afFadeMaxEnd) {
  cParticleSystem *pPS = ParticleSystemCreateAtEntity(asPSName, asPSFile, asEntity, abAttach);
  if (!pPS) return nullptr;
  pPS->SetColor(cColor(aColor.r * afBrightness, aColor.g * afBrightness, aColor.b * afBrightness, aColor.a));
  pPS->SetFadeAtDistance(abFadeAtDistance);
  pPS->SetMinFadeDistanceEnd(afFadeMinEnd);
  pPS->SetMinFadeDistanceStart(afFadeMinStart);
  pPS->SetMaxFadeDistanceStart(afFadeMaxStart);
  pPS->SetMaxFadeDistanceEnd(afFadeMaxEnd);
  return pPS;
}

// Inactive: emitters stop spawning, live particles finish, system is kept. Active: emitters resume.
void ParticleSystemSetActive(const std::string &asName, bool abActive) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystemIterator(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_SetActive")) {
    if (!abActive) p->SetRemoveWhenDead(false);
    else p->SetVisible(true);
    for (int i = 0; i < p->GetEmitterNum(); ++i) {
      iParticleEmitter *pEm = p->GetEmitter(i);
      if (!pEm) continue;
      if (abActive) pEm->Revive();
      else pEm->Kill();
    }
  }
}

void ParticleSystemDestroy(const std::string &asName) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystemIterator(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_Destroy"))
    p->Kill();
}

// Retail streams areas of the level in and out; the port keeps one map loaded.
void SetAreaOffline(int) {}


// ------------------------------------------------------------ prop helpers (retail cGlobalScriptFuncs)
// Each runs the prop script's _Global_ handler (args/handler names from the
// retail binary), or works on the prop GUI directly for the Terminal natives.

void SwingDoorSetOpenAmount(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_SetOpenAmount", "SwingDoor_SetOpenAmount");
}
void SwingDoorSetLocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_SetLocked", "SwingDoor_SetLocked");
}
void SwingDoorSetBlocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_SetBlocked", "SwingDoor_SetBlocked");
}
void SwingDoorSetClosed(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_SetClosed", "SwingDoor_SetClosed");
}
void SwingDoorSetDisableAutoClose(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_SetDisableAutoClose", "SwingDoor_SetDisableAutoClose");
}
bool SwingDoorGetLocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSwingDoor", "_Global_GetLocked", "SwingDoor_GetLocked") ? GetGlobalReturnBool() : false;
}
bool SwingDoorGetBlocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSwingDoor", "_Global_GetBlocked", "SwingDoor_GetBlocked") ? GetGlobalReturnBool() : false;
}
bool SwingDoorGetClosed(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSwingDoor", "_Global_GetClosed", "SwingDoor_GetClosed") ? GetGlobalReturnBool() : false;
}
int SwingDoorGetState(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSwingDoor", "_Global_GetDoorState", "SwingDoor_GetState") ? GetGlobalReturnInt() : 0;
}
float SwingDoorGetOpenAmount(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSwingDoor", "_Global_GetOpenAmount", "SwingDoor_GetOpenAmount") ? GetGlobalReturnFloat() : 0.0f;
}
void SwingDoorAddDoorBodyImpulse(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_AddDoorBodyImpulse", "SwingDoor_AddDoorBodyImpulse");
}
bool PhysicsSlideDoorGetClosed(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropPhysicsSlideDoor", "_Global_GetClosed", "PhysicsSlideDoor_GetClosed") ? GetGlobalReturnBool() : false;
}
float PhysicsSlideDoorGetOpenAmount(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropPhysicsSlideDoor", "_Global_GetSlideAmount", "PhysicsSlideDoor_GetOpenAmount") ? GetGlobalReturnFloat() : 0.0f;
}
void PhysicsSlideDoorAutoMoveToState(const std::string &asName, int alState) {
  SetGlobalFuncArgInt(0, alState);
  RunPropGlobalAll(asName, "cScrPropPhysicsSlideDoor", "_Global_AutoMoveToState", "PhysicsSlideDoor_AutoMoveToState");
}
void PhysicsSlideDoorSetLocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropPhysicsSlideDoor", "_Global_SetLocked", "PhysicsSlideDoor_SetLocked");
}
void SlideDoorSetOpenAmount(const std::string &asName, float afX, bool abInstant) {
  SetGlobalFuncArgFloat(0, afX);
  SetGlobalFuncArgBool(1, abInstant);
  RunPropGlobalAll(asName, "cScrPropSlideDoor", "_Global_SetOpenAmount", "SlideDoor_SetOpenAmount");
}
// Retail SlideDoor_SetClosed ignores abInstant.
void SlideDoorSetClosed(const std::string &asName, bool abClosed, bool) {
  SlideDoorSetOpenAmount(asName, abClosed ? 0.0f : 1.0f, false);
}
float SlideDoorGetOpenAmount(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSlideDoor", "_Global_GetOpenAmount", "SlideDoor_GetOpenAmount") ? GetGlobalReturnFloat() : 0.0f;
}
void SlideDoorSetOpenableByAgent(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropSlideDoor", "_Global_SetOpenableByAgent", "SlideDoor_SetOpenableByAgent");
}
void SlideSetSlideAmount(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropSlide", "_Global_SetSlideAmount", "Slide_SetSlideAmount");
}
float SlideGetSlideAmount(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSlide", "_Global_GetSlideAmount", "Slide_GetSlideAmount") ? GetGlobalReturnFloat() : 0.0f;
}
cVector3f SlideGetSlideVel(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSlide", "_Global_GetSlideVel", "Slide_GetSlideVel") ? GetGlobalReturnVector3f() : cVector3f(0);
}
void SlideAutoMoveTo(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropSlide", "_Global_AutoMoveTo", "Slide_AutoMoveTo");
}
void SlideSetLocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropSlide", "_Global_SetLocked", "Slide_SetLocked");
}
bool SlideGetLocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSlide", "_Global_GetLocked", "Slide_GetLocked") ? GetGlobalReturnBool() : false;
}
int WheelGetState(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropWheel", "_Global_GetState", "Wheel_GetState") ? GetGlobalReturnInt() : 0;
}
void WheelSetAngle(const std::string &asName, float afAngle, bool abAutoMove) {
  SetGlobalFuncArgFloat(0, afAngle);
  SetGlobalFuncArgBool(1, abAutoMove);
  RunPropGlobalAll(asName, "cScrPropWheel", "_Global_SetAngle", "Wheel_SetAngle");
}
float WheelGetCurrentAngle(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropWheel", "_Global_GetCurrentAngle", "Wheel_GetCurrentAngle") ? cMath::ToDeg(GetGlobalReturnFloat()) : 0.0f;
}
void WheelSetStuckState(const std::string &asName, int alState, bool abEffects) {
  SetGlobalFuncArgInt(0, alState);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropWheel", "_Global_SetStuckState", "Wheel_SetStuckState");
}
void WheelSetInteractionDisablesStuck(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropWheel", "_Global_SetInteractionDisablesStuck", "Wheel_SetInteractionDisablesStuck");
}
void ButtonSetSwitchedOn(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "", "_Global_SetSwitchedOn", "Button_SetSwitchedOn");
}
bool ButtonIsSwitchedOn(const std::string &asName) {
  return RunPropGlobal(asName, "", "_Global_IsSwitchedOn", "Button_IsSwitchedOn") ? GetGlobalReturnBool() : false;
}
void ButtonSetCanBeSwitchedOn(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropButton", "_Global_SetCanBeSwitchedOn", "Button_SetCanBeSwitchedOn");
}
void ButtonSetCanBeSwitchedOff(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropButton", "_Global_SetCanBeSwitchedOff", "Button_SetCanBeSwitchedOff");
}
void ButtonSetLocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropButton", "_Global_SetLocked", "Button_SetLocked");
}
void ButtonSetDisabled(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropButton", "_Global_SetDisabled", "Button_SetDisabled");
}
bool ButtonIsLocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropButton", "_Global_GetLocked", "Button_IsLocked") ? GetGlobalReturnBool() : false;
}
bool ButtonIsDisabled(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropButton", "_Global_GetDisabled", "Button_IsDisabled") ? GetGlobalReturnBool() : false;
}
void ButtonBlink(const std::string &asName) {
  RunPropGlobalAll(asName, "cScrPropButton", "_Global_Blink", "Button_Blink");
}
void MovingButtonSetSwitchedOn(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetSwitchedOn", "MovingButton_SetSwitchedOn");
}
void MovingButtonSetCanBeSwitchedOn(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetCanBeSwitchedOn", "MovingButton_SetCanBeSwitchedOn");
}
void MovingButtonSetCanBeSwitchedOff(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetCanBeSwitchedOff", "MovingButton_SetCanBeSwitchedOff");
}
void MovingButtonSetLocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetLocked", "MovingButton_SetLocked");
}
void MovingButtonSetDisabled(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetDisabled", "MovingButton_SetDisabled");
}
bool MovingButtonIsLocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropMovingButton", "_Global_GetLocked", "MovingButton_IsLocked") ? GetGlobalReturnBool() : false;
}
bool MovingButtonIsDisabled(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropMovingButton", "_Global_GetDisabled", "MovingButton_IsDisabled") ? GetGlobalReturnBool() : false;
}
void MovingButtonBlink(const std::string &asName) {
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_Blink", "MovingButton_Blink");
}
void MovingButtonSetReturnToOffTime(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetReturnToOffTime", "MovingButton_SetReturnToOffTime");
}
void LevelDoorSetLocked(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropLevelDoor", "_Global_SetLocked", "LevelDoor_SetLocked");
}
bool LevelDoorGetLocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropLevelDoor", "_Global_GetLocked", "LevelDoor_GetLocked") ? GetGlobalReturnBool() : false;
}
void MoveObjectSetState(const std::string &asName, float afState) {
  SetGlobalFuncArgFloat(0, afState);
  RunPropGlobalAll(asName, "cScrPropMoveObject", "_Global_MoveToState", "MoveObject_SetState");
}
void MoveObjectSetStateExt(const std::string &asName, float afState, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed) {
  SetGlobalFuncArgFloat(0, afState);
  SetGlobalFuncArgFloat(1, afAcc);
  SetGlobalFuncArgFloat(2, afMaxSpeed);
  SetGlobalFuncArgFloat(3, afSlowdownDist);
  SetGlobalFuncArgBool(4, abResetSpeed);
  RunPropGlobalAll(asName, "cScrPropMoveObject", "_Global_MoveToStateExt", "MoveObject_SetStateExt");
}
void MeterSetState(const std::string &asName, float afState, bool abFade) {
  SetGlobalFuncArgFloat(0, afState);
  SetGlobalFuncArgBool(1, abFade);
  RunPropGlobalAll(asName, "cScrPropMeter", "_Global_SetState", "Meter_SetState");
}
void MeterSetShakeMul(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropMeter", "_Global_SetShakeMul", "Meter_SetShakeMul");
}
void MeterSetSpeedMul(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropMeter", "_Global_SetSpeedMul", "Meter_SetSpeedMul");
}
void TerminalSetAllowInteraction(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropTerminal", "_Global_SetAllowInteraction", "Terminal_SetAllowInteraction");
}
void TerminalSetOnGuiFunction(const std::string &asName, const std::string &asX) {
  SetGlobalFuncArgString(0, asX);
  RunPropGlobalAll(asName, "cScrPropTerminal", "_Global_SetOnGuiFunction", "Terminal_SetOnGuiFunction");
}
void TerminalSetEnterCallback(const std::string &asName, const std::string &asX) {
  SetGlobalFuncArgString(0, asX);
  RunPropGlobalAll(asName, "cScrPropTerminal", "_Global_SetEnterCallback", "Terminal_SetEnterCallback");
}
void TerminalSetLeaveCallback(const std::string &asName, const std::string &asX) {
  SetGlobalFuncArgString(0, asX);
  RunPropGlobalAll(asName, "cScrPropTerminal", "_Global_SetLeaveCallback", "Terminal_SetLeaveCallback");
}

// Terminal natives (retail works on the cLuxProp and its GUI directly).
void TerminalSetGuiActive(const std::string &asName, bool abX, float afFadeTime) {
  if (gpGuiHandler) for (iLuxProp *p : Props(asName, "Terminal_SetGuiActive")) gpGuiHandler->SetPropGuiActive(p, abX, afFadeTime);
}
bool TerminalIsGuiActive(const std::string &asName) {
  std::vector<iLuxProp *> v = Props(asName, "Terminal_IsGuiActive");
  return gpGuiHandler && !v.empty() && gpGuiHandler->IsPropGuiActive(v[0]);
}
void TerminalSetUpdateWhenOutOfView(const std::string &asName, bool abX) {
  if (gpGuiHandler) for (iLuxProp *p : Props(asName, "Terminal_SetUpdateWhenOutOfView")) gpGuiHandler->SetPropGuiUpdateWhenOutOfView(p, abX);
}
void TerminalForceCacheUpdate(const std::string &asName) {
  if (gpGuiHandler) for (iLuxProp *p : Props(asName, "Terminal_ForceCacheUpdate")) gpGuiHandler->ForcePropGuiUpdate(p);
}
void TerminalSetFPSWhenIdle(const std::string &asName, float afFPS) {
  if (gpGuiHandler) for (iLuxProp *p : Props(asName, "Terminal_SetFPSWhenIdle")) gpGuiHandler->SetPropGuiVariableFPS(p, afFPS);
}

// The prop GUIs matching asName (props without a GUI are skipped).
std::vector<cImGui *> TerminalImGuis(const std::string &asName, const char *asCaller) {
  std::vector<cImGui *> out;
  if (!gpGuiHandler) return out;
  for (iLuxProp *p : Props(asName, asCaller))
    if (cImGui *g = gpGuiHandler->GetPropImGui(p)) out.push_back(g);
  return out;
}
cImGui *TerminalImGui(const std::string &asName, const char *asCaller) {
  std::vector<cImGui *> v = TerminalImGuis(asName, asCaller);
  return v.empty() ? nullptr : v[0];
}

void TerminalSetShowMouse(const std::string &asName, bool abX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetShowMouse")) g->SetShowMouse(abX);
}

int TerminalGetImGuiStateInt(const std::string &asName, const std::string &asVar, int alDef) {
  cImGui *g = TerminalImGui(asName, "Terminal_GetImGuiStateInt");
  return g ? g->GetStateInt(asVar, alDef) : alDef;
}
bool TerminalGetImGuiStateBool(const std::string &asName, const std::string &asVar, bool abDef) {
  cImGui *g = TerminalImGui(asName, "Terminal_GetImGuiStateBool");
  return g ? g->GetStateInt(asVar, abDef ? 1 : 0) != 0 : abDef;
}
float TerminalGetImGuiStateFloat(const std::string &asName, const std::string &asVar, float afDef) {
  cImGui *g = TerminalImGui(asName, "Terminal_GetImGuiStateFloat");
  return g ? g->GetStateFloat(asVar, afDef) : afDef;
}
cVector3f TerminalGetImGuiStateVector3f(const std::string &asName, const std::string &asVar, const cVector3f &avDef) {
  cImGui *g = TerminalImGui(asName, "Terminal_GetImGuiStateVector3f");
  return g ? g->GetStateVector3f(asVar, avDef) : avDef;
}
cColor TerminalGetImGuiStateColor(const std::string &asName, const std::string &asVar, const cColor &aDef) {
  cImGui *g = TerminalImGui(asName, "Terminal_GetImGuiStateColor");
  return g ? g->GetStateColor(asVar, aDef) : aDef;
}
void TerminalSetImGuiStateInt(const std::string &asName, const std::string &asVar, int alX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetImGuiStateInt")) g->SetStateInt(asVar, alX);
}
void TerminalSetImGuiStateBool(const std::string &asName, const std::string &asVar, bool abX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetImGuiStateBool")) g->SetStateInt(asVar, abX ? 1 : 0);
}
void TerminalSetImGuiStateFloat(const std::string &asName, const std::string &asVar, float afX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetImGuiStateFloat")) g->SetStateFloat(asVar, afX);
}
void TerminalSetImGuiStateVector3f(const std::string &asName, const std::string &asVar, const cVector3f &avX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetImGuiStateVector3f")) g->SetStateVector3f(asVar, avX);
}
void TerminalSetImGuiStateColor(const std::string &asName, const std::string &asVar, const cColor &aX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetImGuiStateColor")) g->SetStateColor(asVar, aX);
}
void TerminalIncImGuiStateInt(const std::string &asName, const std::string &asVar, int alX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_IncImGuiStateInt")) g->IncStateInt(asVar, alX);
}
void TerminalIncImGuiStateFloat(const std::string &asName, const std::string &asVar, float afX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_IncImGuiStateFloat")) g->IncStateFloat(asVar, afX);
}
void TerminalIncImGuiStateVector3f(const std::string &asName, const std::string &asVar, const cVector3f &avX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_IncImGuiStateVector3f")) g->IncStateVector3f(asVar, avX);
}
void TerminalIncImGuiStateColor(const std::string &asName, const std::string &asVar, const cColor &aX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_IncImGuiStateColor")) g->IncStateColor(asVar, aX);
}
// The script declarations take the fade goal by value.
void TerminalFadeImGuiStateFloat(const std::string &asName, const std::string &asVar, float afGoal, float afTime,
                                 eEasing aType, bool abReplace) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_FadeImGuiStateFloat")) g->FadeStateFloat(asVar, afGoal, afTime, aType, abReplace);
}
void TerminalFadeImGuiStateVector3f(const std::string &asName, const std::string &asVar, cVector3f avGoal, float afTime,
                                    eEasing aType, bool abReplace) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_FadeImGuiStateVector3f")) g->FadeStateVector3f(asVar, avGoal, afTime, aType, abReplace);
}
void TerminalFadeImGuiStateColor(const std::string &asName, const std::string &asVar, cColor aGoal, float afTime,
                                 eEasing aType, bool abReplace) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_FadeImGuiStateColor")) g->FadeStateColor(asVar, aGoal, afTime, aType, abReplace);
}
void TerminalStopImGuiFade(const std::string &asName, const std::string &asVar) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_StopImGuiFade")) g->StopFade(asVar);
}


} // namespace

void RegisterWorldFxFunctions(asIScriptEngine *) {
  RegFunc("void Light_FadeTo(const tString&in asLightName, const cColor&in aColor, float afRadius, float afTime)",
          &Gen<&LightFadeTo>);
  RegFunc("void Billboard_SetVisible(const tString&in asBillboardName, bool abVisible)", &Gen<&BillboardSetVisible>);
  RegFunc("void Billboard_SetBrightness(const tString&in asBillboardName, float afBrightness)",
          &Gen<&BillboardSetBrightness>);
  RegFunc("void ParticleSystem_SetVisible(const tString&in asParticleSystemName, bool abVisible)",
          &Gen<&ParticleSystemSetVisible>);
  RegFunc("void ParticleSystem_SetBrightness(const tString&in asPSName, float afBrightness)",
          &Gen<&ParticleSystemSetBrightness>);
  RegFunc("void Entity_SetEffectsActive(const tString&in asEntityName, bool abActive, bool abFadeAndPlaySounds)",
          &Gen<&EntitySetEffectsActive>);
  RegFunc("void Entity_SetEffectBaseColor(const tString &in asEntityName, const cColor&in aColor)",
          &Gen<&EntitySetEffectBaseColor>);
  RegFunc("void Entity_FadeEffectBaseColor(const tString &in asEntityName, const cColor&in aColor, float afTime)",
          &Gen<&EntityFadeEffectBaseColor>);
  RegFunc("void Entity_SetMaxInteractionDistance(const tString&in asEntityName, float afDistance)",
          &Gen<&EntitySetMaxInteractionDistance>);
  RegFunc("bool MovingButton_IsSwitchedOn(const tString& in asName)", &Gen<&MovingButtonIsSwitchedOn>);
  RegFunc("float MovingButton_GetStateAmount(const tString& in asName)", &Gen<&MovingButtonGetStateAmount>);
  RegFunc("bool Lamp_GetLit(const tString& in asName)", &Gen<&LampGetLit>);
  RegFunc("void Lamp_SetLit(const tString& in asName, bool abLit, bool abEffects)", &Gen<&LampSetLit>);
  RegFunc("void Lamp_SetFlickerActive(const tString& in asName, bool abActive)", &Gen<&LampSetFlickerActive>);
  RegFunc("void Lamp_SetupFlicker(const tString& in asName, float afMinOnTime, float afMaxOnTime, float afMinOffTime, "
          "float afMaxOffTime, bool abFade = false, const tString &in asOnSound = \"\", const tString &in asOffSound = \"\", "
          "const tString &in asOnPS = \"\", const tString &in asOffPS = \"\")",
          &Gen<&LampSetupFlicker>);
  RegFunc("int Lever_GetState(const tString& in asName)", &Gen<&LeverGetState>);
  RegFunc("void Lever_SetInteractionDisablesStuck(const tString& in asName, bool abX)", &Gen<&LeverSetInteractionDisablesStuck>);
  RegFunc("void Lever_SetStuckState(const tString& in asName, int alState, bool abEffects)", &Gen<&LeverSetStuckState>);
  RegFunc("void Lever_SetAutoMoveEnabled(const tString& in asName, bool abAutoMove)", &Gen<&LeverSetAutoMoveEnabled>);
  RegFunc("void Lever_SetAutoMoveTarget(const tString& in asName, int alTarget)", &Gen<&LeverSetAutoMoveTarget>);
  RegFunc("void Light_SetVisible(const tString &in asLightName, bool abVisible)", &Gen<&LightSetVisible>);
  RegFunc("void Light_SetFlickerActive(const tString &in asLightName, bool abX)", &Gen<&LightSetFlickerActive>);
  RegFunc("bool Entity_IsInteractedWith(const tString &in asName)", &Gen<&EntityIsInteractedWith>);
  RegFunc("void Entity_PlayAnimation(const tString &in asEntityName, const tString &in asAnimation, float afFadeTime=0.1f, "
          "bool abLoop=false, bool abPlayTransition=true, const tString &in asCallback = \"\")",
          &Gen<&EntityPlayAnimation>);
  RegFunc("void Entity_AddForce(const tString &in asEntityName, const cVector3f &in avForce, bool abLocalSpace, bool abOnlyMainBody)",
          &Gen<&EntityAddForce>);
  RegFunc("void Entity_PlaceAtEntity(const tString &in asEntityName, const tString &in asTargetEntity, "
          "const cVector3f &in avOffset = cVector3f_Zero, bool abAlignRotation = false, bool abUseEntFileCenter=false)",
          &Gen<&EntityPlaceAtEntity>);
  RegFunc("bool Entity_AttachToEntity(const tString &in asName, const tString &in asParentName, "
          "const tString &in asParentBodyName, bool abUseRotation, bool abSnapToParent=false, bool abLocked=false)",
          &Gen<&EntityAttachToEntity>);
  RegFunc("bool Entity_RemoveEntityAttachment(const tString &in asName)", &Gen<&EntityRemoveEntityAttachment>);
  RegFunc("void Prop_SetActiveAndFade(const tString &in asPropName, bool abActive, float afFadeTime)", &Gen<&PropSetActiveAndFade>);
  RegFunc("void Prop_MoveLinearTo(const tString &in asName, const tString &in asTargetEntity, float afAcceleration, "
          "float afMaxSpeed, float afSlowDownDist, bool abResetSpeed, const tString&in asCallback=\"\")",
          &Gen<&PropMoveLinearTo>);
  RegFunc("cParticleSystem@ ParticleSystem_CreateAtEntity(const tString &in asPSName, const tString &in asPSFile, "
          "const tString &in asEntity, bool abAttach)",
          &Gen<&ParticleSystemCreateAtEntity>);
  RegFunc("cParticleSystem@ ParticleSystem_CreateAtEntityExt(const tString &in asPSName, const tString &in asPSFile, "
          "const tString &in asEntity, bool abAttach, const cColor &in acColor, float afBrightness = 1.0f, "
          "bool abFadeAtDistance = false, float afFadeMinEnd = 1.0f, float afFadeMinStart = 2.0f, "
          "float afFadeMaxStart = 100.0f, float afFadeMaxEnd = 110.0f)",
          &Gen<&ParticleSystemCreateAtEntityExt>);
  RegFunc("void ParticleSystem_SetActive(const tString &in asPSName, bool abActive)", &Gen<&ParticleSystemSetActive>);
  RegFunc("void ParticleSystem_Destroy(const tString &in asPSName)", &Gen<&ParticleSystemDestroy>);
  RegFunc("void Entity_AddImpulse(const tString &in asEntityName, const cVector3f &in avImpulse, bool abLocalSpace, bool abOnlyMainBody)",
          &Gen<&EntityAddImpulse>);
  RegFunc("void Prop_SetStaticPhysics(const tString &in asPropName, bool abX)", &Gen<&PropSetStaticPhysics>);
  RegFunc("void Prop_SetHealth(const tString &in asPropName, float afHealth)", &Gen<&PropSetHealth>);
  RegFunc("void Entity_StopAnimation(const tString &in asEntityName)", &Gen<&EntityStopAnimation>);
  RegFunc("void Entity_SetAnimationPaused(const tString &in asEntityName, const tString &in asAnimationName, bool abPaused = true)",
          &Gen<&EntitySetAnimationPaused>);
  RegFunc("void Light_SetCastShadows(const tString &in asLightName, bool abX)", &Gen<&LightSetCastShadows>);
  RegFunc("void ParticleSystem_AttachToEntity(const tString &in asPSName, const tString &in asEntityName)",
          &Gen<&ParticleSystemAttachToEntity>);
  RegFunc("void Prop_AlignRotation(const tString &in asName, const tString &in asTargetEntity, float afAcceleration, "
          "float afMaxSpeed, float afSlowDownDist, bool abResetSpeed, const tString&in asCallback=\"\")",
          &Gen<&PropAlignRotation>);
  RegFunc("bool Entity_IsInPlayerFOV(const tString &in asEntity)", &Gen<&EntityIsInPlayerFOV>);
  // The engine has no lens flares.
  RegFunc("void LensFlare_SetVisible(const tString &in asLensFlareName, bool abVisible)", &Gen<&IgnoreStringBool>);
  RegFunc("void Entity_SetConnectionStateChangeCallback(const tString &in asEntityName, const tString &in asCallback)",
          &Gen<&EntitySetConnectionStateChangeCallback>);
  // Map transfer and preloading have no equivalent here.
  RegFunc("void Prop_SetAllowMapTransfer(const tString &in asPropName, bool abX)", &Gen<&IgnoreStringBool>);
  RegFunc("void Material_Preload(const tString &in asFile)", &Gen<&IgnoreString>);
  RegFunc("void ParticleSystem_Preload(const tString &in asFile)", &Gen<&IgnoreString>);
  RegFunc("void cLux_SetAreaOffline(int alX)", &Gen<&SetAreaOffline>);

  // Prop helpers (were stubs).
  RegFunc("void SwingDoor_SetOpenAmount(const tString& in asName, float afOpenAmount)", &Gen<&SwingDoorSetOpenAmount>);
  RegFunc("void SwingDoor_SetLocked(const tString& in asName, bool abLocked, bool abEffects)", &Gen<&SwingDoorSetLocked>);
  RegFunc("void SwingDoor_SetBlocked(const tString& in asName, bool abBlocked, bool abEffects)", &Gen<&SwingDoorSetBlocked>);
  RegFunc("void SwingDoor_SetClosed(const tString& in asName, bool abClosed, bool abEffects)", &Gen<&SwingDoorSetClosed>);
  RegFunc("void SwingDoor_SetDisableAutoClose(const tString& in asName, bool abDisableAutoClose)", &Gen<&SwingDoorSetDisableAutoClose>);
  RegFunc("bool SwingDoor_GetLocked(const tString& in asName)", &Gen<&SwingDoorGetLocked>);
  RegFunc("bool SwingDoor_GetBlocked(const tString& in asName)", &Gen<&SwingDoorGetBlocked>);
  RegFunc("bool SwingDoor_GetClosed(const tString& in asName)", &Gen<&SwingDoorGetClosed>);
  RegFunc("int SwingDoor_GetState(const tString& in asName)", &Gen<&SwingDoorGetState>);
  RegFunc("float SwingDoor_GetOpenAmount(const tString& in asName)", &Gen<&SwingDoorGetOpenAmount>);
  RegFunc("void SwingDoor_AddDoorBodyImpulse(const tString& in asName, float afImpulseAmount)", &Gen<&SwingDoorAddDoorBodyImpulse>);
  RegFunc("bool PhysicsSlideDoor_GetClosed(const tString& in asName)", &Gen<&PhysicsSlideDoorGetClosed>);
  RegFunc("float PhysicsSlideDoor_GetOpenAmount(const tString& in asName)", &Gen<&PhysicsSlideDoorGetOpenAmount>);
  RegFunc("void PhysicsSlideDoor_AutoMoveToState(const tString& in asName, int alState)", &Gen<&PhysicsSlideDoorAutoMoveToState>);
  RegFunc("void PhysicsSlideDoor_SetLocked(const tString& in asName, bool abLocked, bool abEffects)", &Gen<&PhysicsSlideDoorSetLocked>);
  RegFunc("void SlideDoor_SetOpenAmount(const tString& in asName, float afOpenAmount, bool abInstant = false)", &Gen<&SlideDoorSetOpenAmount>);
  RegFunc("void SlideDoor_SetClosed(const tString& in asName, bool abClosed, bool abInstant = false)", &Gen<&SlideDoorSetClosed>);
  RegFunc("float SlideDoor_GetOpenAmount(const tString& in asName)", &Gen<&SlideDoorGetOpenAmount>);
  RegFunc("void SlideDoor_SetOpenableByAgent(const tString& in asName, bool abX)", &Gen<&SlideDoorSetOpenableByAgent>);
  RegFunc("void Slide_SetSlideAmount(const tString& in asName, float afAmount)", &Gen<&SlideSetSlideAmount>);
  RegFunc("float Slide_GetSlideAmount(const tString& in asName)", &Gen<&SlideGetSlideAmount>);
  RegFunc("cVector3f Slide_GetSlideVel(const tString& in asName)", &Gen<&SlideGetSlideVel>);
  RegFunc("void Slide_AutoMoveTo(const tString& in asName, float afAmount)", &Gen<&SlideAutoMoveTo>);
  RegFunc("void Slide_SetLocked(const tString& in asName, bool abLocked, bool abEffects)", &Gen<&SlideSetLocked>);
  RegFunc("bool Slide_GetLocked(const tString& in asName)", &Gen<&SlideGetLocked>);
  RegFunc("int Wheel_GetState(const tString& in asName)", &Gen<&WheelGetState>);
  RegFunc("void Wheel_SetAngle(const tString& in asName, float afAngle, bool abAutoMove)", &Gen<&WheelSetAngle>);
  RegFunc("float Wheel_GetCurrentAngle(const tString& in asName)", &Gen<&WheelGetCurrentAngle>);
  RegFunc("void Wheel_SetStuckState(const tString& in asName, int alState, bool abEffects)", &Gen<&WheelSetStuckState>);
  RegFunc("void Wheel_SetInteractionDisablesStuck(const tString& in asName, bool abX)", &Gen<&WheelSetInteractionDisablesStuck>);
  RegFunc("void Button_SetSwitchedOn(const tString& in asName, bool abState, bool abEffects)", &Gen<&ButtonSetSwitchedOn>);
  RegFunc("bool Button_IsSwitchedOn(const tString& in asName)", &Gen<&ButtonIsSwitchedOn>);
  RegFunc("void Button_SetCanBeSwitchedOn(const tString& in asName, bool abState)", &Gen<&ButtonSetCanBeSwitchedOn>);
  RegFunc("void Button_SetCanBeSwitchedOff(const tString& in asName, bool abState)", &Gen<&ButtonSetCanBeSwitchedOff>);
  RegFunc("void Button_SetLocked(const tString& in asName, bool abState, bool abUseEffects = true)", &Gen<&ButtonSetLocked>);
  RegFunc("void Button_SetDisabled(const tString& in asName, bool abState, bool abUseEffects = true)", &Gen<&ButtonSetDisabled>);
  RegFunc("bool Button_IsLocked(const tString& in asName)", &Gen<&ButtonIsLocked>);
  RegFunc("bool Button_IsDisabled(const tString& in asName)", &Gen<&ButtonIsDisabled>);
  RegFunc("void Button_Blink(const tString& in asName)", &Gen<&ButtonBlink>);
  RegFunc("void MovingButton_SetSwitchedOn(const tString& in asName, bool abState, bool abEffects)", &Gen<&MovingButtonSetSwitchedOn>);
  RegFunc("void MovingButton_SetCanBeSwitchedOn(const tString& in asName, bool abState)", &Gen<&MovingButtonSetCanBeSwitchedOn>);
  RegFunc("void MovingButton_SetCanBeSwitchedOff(const tString& in asName, bool abState)", &Gen<&MovingButtonSetCanBeSwitchedOff>);
  RegFunc("void MovingButton_SetLocked(const tString& in asName, bool abState, bool abUseEffects = true)", &Gen<&MovingButtonSetLocked>);
  RegFunc("void MovingButton_SetDisabled(const tString& in asName, bool abState, bool abUseEffects = true)", &Gen<&MovingButtonSetDisabled>);
  RegFunc("bool MovingButton_IsLocked(const tString& in asName)", &Gen<&MovingButtonIsLocked>);
  RegFunc("bool MovingButton_IsDisabled(const tString& in asName)", &Gen<&MovingButtonIsDisabled>);
  RegFunc("void MovingButton_Blink(const tString& in asName)", &Gen<&MovingButtonBlink>);
  RegFunc("void MovingButton_SetReturnToOffTime(const tString& in asName, float afTime)", &Gen<&MovingButtonSetReturnToOffTime>);
  RegFunc("void LevelDoor_SetLocked(const tString& in asName, bool abState)", &Gen<&LevelDoorSetLocked>);
  RegFunc("bool LevelDoor_GetLocked(const tString& in asName)", &Gen<&LevelDoorGetLocked>);
  RegFunc("void MoveObject_SetState(const tString& in asName, float afState)", &Gen<&MoveObjectSetState>);
  RegFunc("void MoveObject_SetStateExt(const tString& in asName, float afState, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed)", &Gen<&MoveObjectSetStateExt>);
  RegFunc("void Meter_SetState(const tString& in asName, float afState, bool abFadeToState = true)", &Gen<&MeterSetState>);
  RegFunc("void Meter_SetShakeMul(const tString& in asName, float afShakeMul)", &Gen<&MeterSetShakeMul>);
  RegFunc("void Meter_SetSpeedMul(const tString& in asName, float afSpeedMul)", &Gen<&MeterSetSpeedMul>);
  RegFunc("void Terminal_SetAllowInteraction(const tString& in asName, bool abX)", &Gen<&TerminalSetAllowInteraction>);
  RegFunc("void Terminal_SetOnGuiFunction(const tString& in asName, const tString& in asCallback)", &Gen<&TerminalSetOnGuiFunction>);
  RegFunc("void Terminal_SetEnterCallback(const tString& in asName, const tString& in asCallback)", &Gen<&TerminalSetEnterCallback>);
  RegFunc("void Terminal_SetLeaveCallback(const tString& in asName, const tString& in asCallback)", &Gen<&TerminalSetLeaveCallback>);
  RegFunc("void Terminal_SetGuiActive(const tString& in asName, bool abX, float afFadeTime=0.0f)", &Gen<&TerminalSetGuiActive>);
  RegFunc("bool Terminal_IsGuiActive(const tString& in asName)", &Gen<&TerminalIsGuiActive>);
  RegFunc("void Terminal_SetUpdateWhenOutOfView(const tString& in asName, bool abX)", &Gen<&TerminalSetUpdateWhenOutOfView>);
  RegFunc("void Terminal_ForceCacheUpdate(const tString& in asName)", &Gen<&TerminalForceCacheUpdate>);
  RegFunc("void Terminal_SetFPSWhenIdle(const tString& in asName, float afFPS)", &Gen<&TerminalSetFPSWhenIdle>);
  RegFunc("void Terminal_SetShowMouse(const tString& in asPropName, bool abShow)", &Gen<&TerminalSetShowMouse>);
  RegFunc("int Terminal_GetImGuiStateInt(const tString&in asPropName, const tString&in asVarName, int alDefault=0)", &Gen<&TerminalGetImGuiStateInt>);
  RegFunc("bool Terminal_GetImGuiStateBool(const tString&in asPropName, const tString&in asVarName, bool alDefault=false)", &Gen<&TerminalGetImGuiStateBool>);
  RegFunc("float Terminal_GetImGuiStateFloat(const tString&in asPropName, const tString&in asVarName, float afDefault=0.0f)", &Gen<&TerminalGetImGuiStateFloat>);
  RegFunc("cVector3f Terminal_GetImGuiStateVector3f(const tString&in asPropName, const tString&in asVarName, const cVector3f&in avDefault)", &Gen<&TerminalGetImGuiStateVector3f>);
  RegFunc("cColor Terminal_GetImGuiStateColor(const tString&in asPropName, const tString&in asVarName, const cColor&in aDefault)", &Gen<&TerminalGetImGuiStateColor>);
  RegFunc("void Terminal_SetImGuiStateInt(const tString&in asPropName, const tString&in asVarName, int alVal)", &Gen<&TerminalSetImGuiStateInt>);
  RegFunc("void Terminal_SetImGuiStateBool(const tString&in asPropName, const tString&in asVarName, bool abVal)", &Gen<&TerminalSetImGuiStateBool>);
  RegFunc("void Terminal_SetImGuiStateFloat(const tString&in asPropName, const tString&in asVarName, float afVal)", &Gen<&TerminalSetImGuiStateFloat>);
  RegFunc("void Terminal_SetImGuiStateVector3f(const tString&in asPropName, const tString&in asVarName, const cVector3f&in avVal)", &Gen<&TerminalSetImGuiStateVector3f>);
  RegFunc("void Terminal_SetImGuiStateColor(const tString&in asPropName, const tString&in asVarName, const cColor&in aVal)", &Gen<&TerminalSetImGuiStateColor>);
  RegFunc("void Terminal_IncImGuiStateInt(const tString&in asPropName, const tString&in asVarName, int alVal)", &Gen<&TerminalIncImGuiStateInt>);
  RegFunc("void Terminal_IncImGuiStateFloat(const tString&in asPropName, const tString&in asVarName, float afVal)", &Gen<&TerminalIncImGuiStateFloat>);
  RegFunc("void Terminal_IncImGuiStateVector3f(const tString&in asPropName, const tString&in asVarName, const cVector3f&in avVal)", &Gen<&TerminalIncImGuiStateVector3f>);
  RegFunc("void Terminal_IncImGuiStateColor(const tString&in asPropName, const tString&in asVarName, const cColor&in aVal)", &Gen<&TerminalIncImGuiStateColor>);
  RegFunc("void Terminal_FadeImGuiStateFloat(const tString&in asPropName, const tString&in asVarName, float afGoalVal, float afTime, eEasing aType=eEasing_QuadInOut, bool abReplaceIfExist=true)", &Gen<&TerminalFadeImGuiStateFloat>);
  RegFunc("void Terminal_FadeImGuiStateVector3f(const tString&in asPropName, const tString&in asVarName, cVector3f avGoalVal, float afTime, eEasing aType=eEasing_QuadInOut, bool abReplaceIfExist=true)", &Gen<&TerminalFadeImGuiStateVector3f>);
  RegFunc("void Terminal_FadeImGuiStateColor(const tString&in asPropName, const tString&in asVarName, cColor aGoalVal, float afTime, eEasing aType=eEasing_QuadInOut, bool abReplaceIfExist=true)", &Gen<&TerminalFadeImGuiStateColor>);
  RegFunc("void Terminal_StopImGuiFade(const tString&in asPropName, const tString&in asVarName)", &Gen<&TerminalStopImGuiFade>);
}

} // namespace hpl3script
