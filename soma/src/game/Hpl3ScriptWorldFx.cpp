// HPL3 script API: map-object globals the retail game implements natively in
// cGlobalScriptFuncs (Soma.bin.x86_64):
//   Light_FadeTo 0x94cea0, Billboard_SetVisible 0x94dc60,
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
#include "scene/BillBoard.h"
#include "scene/ParticleSystem.h"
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

void ParticleSystemSetVisible(const std::string &asName, bool abX) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystemIterator(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_SetVisible"))
    p->SetVisible(abX);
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

void ParticleSystemDestroy(const std::string &asName) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystemIterator(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_Destroy"))
    p->Kill();
}

// Retail streams areas of the level in and out; the port keeps one map loaded.
void SetAreaOffline(int) {}

} // namespace

void RegisterWorldFxFunctions(asIScriptEngine *) {
  RegFunc("void Light_FadeTo(const tString&in asLightName, const cColor&in aColor, float afRadius, float afTime)",
          &Gen<&LightFadeTo>);
  RegFunc("void Billboard_SetVisible(const tString&in asBillboardName, bool abVisible)", &Gen<&BillboardSetVisible>);
  RegFunc("void ParticleSystem_SetVisible(const tString&in asParticleSystemName, bool abVisible)",
          &Gen<&ParticleSystemSetVisible>);
  RegFunc("void Entity_SetEffectsActive(const tString&in asEntityName, bool abActive, bool abFadeAndPlaySounds)",
          &Gen<&EntitySetEffectsActive>);
  RegFunc("void Entity_SetMaxInteractionDistance(const tString&in asEntityName, float afDistance)",
          &Gen<&EntitySetMaxInteractionDistance>);
  RegFunc("bool MovingButton_IsSwitchedOn(const tString& in asName)", &Gen<&MovingButtonIsSwitchedOn>);
  RegFunc("float MovingButton_GetStateAmount(const tString& in asName)", &Gen<&MovingButtonGetStateAmount>);
  RegFunc("bool Lamp_GetLit(const tString& in asName)", &Gen<&LampGetLit>);
  RegFunc("bool Entity_IsInteractedWith(const tString &in asName)", &Gen<&EntityIsInteractedWith>);
  RegFunc("void Entity_PlayAnimation(const tString &in asEntityName, const tString &in asAnimation, float afFadeTime=0.1f, "
          "bool abLoop=false, bool abPlayTransition=true, const tString &in asCallback = \"\")",
          &Gen<&EntityPlayAnimation>);
  RegFunc("void Entity_AddForce(const tString &in asEntityName, const cVector3f &in avForce, bool abLocalSpace, bool abOnlyMainBody)",
          &Gen<&EntityAddForce>);
  RegFunc("void Entity_PlaceAtEntity(const tString &in asEntityName, const tString &in asTargetEntity, "
          "const cVector3f &in avOffset = cVector3f_Zero, bool abAlignRotation = false, bool abUseEntFileCenter=false)",
          &Gen<&EntityPlaceAtEntity>);
  RegFunc("void Prop_SetActiveAndFade(const tString &in asPropName, bool abActive, float afFadeTime)", &Gen<&PropSetActiveAndFade>);
  RegFunc("void Prop_MoveLinearTo(const tString &in asName, const tString &in asTargetEntity, float afAcceleration, "
          "float afMaxSpeed, float afSlowDownDist, bool abResetSpeed, const tString&in asCallback=\"\")",
          &Gen<&PropMoveLinearTo>);
  RegFunc("cParticleSystem@ ParticleSystem_CreateAtEntity(const tString &in asPSName, const tString &in asPSFile, "
          "const tString &in asEntity, bool abAttach)",
          &Gen<&ParticleSystemCreateAtEntity>);
  RegFunc("void ParticleSystem_Destroy(const tString &in asPSName)", &Gen<&ParticleSystemDestroy>);
  RegFunc("void cLux_SetAreaOffline(int alX)", &Gen<&SetAreaOffline>);
}

} // namespace hpl3script
