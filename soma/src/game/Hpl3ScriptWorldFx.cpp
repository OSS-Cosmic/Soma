// HPL3 script API: map-object globals the retail game implements natively in
// cGlobalScriptFuncs (Soma.bin.x86_64):
//   Light_FadeTo 0x94cea0, Billboard_SetVisible 0x94dc60, Billboard_SetBrightness,
//   ParticleSystem_SetVisible 0x94c4e0.
//
// Names take '*' wildcards, see Hpl3ScriptEntity.cpp.

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptHelpers.h"
#include "engine/Engine.h"
#include "impl/ScriptBind.h"
#include "system/Trace.h"

#include <string>
#include <vector>

#include "LuxEntity.h"
#include "LuxPlayer.h"
#include "LuxProp.h"
#include "scene/BillBoard.h"
#include "scene/FogArea.h"
#include "scene/LensFlare.h"
#include "scene/Light.h"
#include "scene/ParticleEmitter.h"
#include "scene/ParticleSystem.h"
#include "scene/World.h"
#include "scriptarray.h"

using namespace hpl;

namespace hpl3script {

namespace {

cWorld *CurrentWorld() {
  cLuxMap *m = CurrentMap();
  return m ? m->GetWorld() : nullptr;
}

// Collects every object of a world list whose name matches asName.
template <class T> std::vector<T *> Collect(const tString &asName, const std::vector<T *> &objects, T *(*apExact)(cWorld *, const tString &),
                                                     const char *asWhat, const char *asFunc) {
  std::vector<T *> out;
  cWorld *w = CurrentWorld();
  if (!w) return out;
  if (asName.find('*') != tString::npos) {
    tStringVec parts;
    tString sSep = "*";
    cString::GetStringVec(asName, parts, &sSep);
    bool anchor = asName[0] != '*';
    for (T *p : objects) {
      if (WildcardMatch(p->GetName(), parts, anchor)) out.push_back(p);
    }
  } else if (T *p = apExact(w, asName)) {
    out.push_back(p);
  }
  if (out.empty()) HPL_Error("Game", false, "Could not find %s '%s' for function '%s'", asWhat, asName.c_str(), asFunc);
  return out;
}

iLight *ExactLight(cWorld *w, const tString &n) { return w->GetLight(n); }
cBillboard *ExactBillboard(cWorld *w, const tString &n) { return w->GetBillboard(n); }
cLensFlare *ExactLensFlare(cWorld *w, const tString &n) { return w->GetLensFlare(n); }
cParticleSystem *ExactParticle(cWorld *w, const tString &n) { return w->GetParticleSystem(n); }

std::vector<iLight *> Lights(const tString &n, const char *f) {
  cWorld *w = CurrentWorld();
  return w ? Collect<iLight>(n, w->GetLights(), &ExactLight, "lights", f) : std::vector<iLight *>();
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
  for (cBillboard *b : Collect<cBillboard>(asName, w->GetBillboards(), &ExactBillboard, "billboards",
                                           "Billboard_SetVisible"))
    b->SetVisible(abX);
}

void LensFlareSetVisible(const std::string &asName, bool abX) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cLensFlare *f : Collect<cLensFlare>(asName, w->GetLensFlares(), &ExactLensFlare, "lens flares", "LensFlare_SetVisible"))
    f->SetVisible(abX);
}

void BillboardSetBrightness(const std::string &asName, float afX) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cBillboard *b : Collect<cBillboard>(asName, w->GetBillboards(), &ExactBillboard, "billboards",
                                           "Billboard_SetBrightness"))
    b->SetBrightness(afX);
}

void BillboardSetRangeMin(const std::string &asName, float afStart, float afEnd) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cBillboard *b : Collect<cBillboard>(asName, w->GetBillboards(), &ExactBillboard, "billboards",
                                           "Billboard_SetRangeMin"))
    b->SetRangeMin(afStart, afEnd);
}

void BillboardSetRangeMax(const std::string &asName, float afStart, float afEnd) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cBillboard *b : Collect<cBillboard>(asName, w->GetBillboards(), &ExactBillboard, "billboards",
                                           "Billboard_SetRangeMax"))
    b->SetRangeMax(afStart, afEnd);
}

void ParticleSystemSetVisible(const std::string &asName, bool abX) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystems(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_SetVisible"))
    p->SetVisible(abX);
}

void ParticleSystemSetBrightness(const std::string &asName, float afX) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystems(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_SetBrightness"))
    p->SetBrightness(afX);
}

void LightSetCastShadows(const std::string &asName, bool abX) {
  for (iLight *L : Lights(asName, "Light_SetCastShadows")) L->SetCastShadows(abX);
}

void LightSetBrightness(const std::string &asName, float afX) {
  for (iLight *L : Lights(asName, "Light_SetBrightness")) L->SetBrightness(afX);
}

// Keeps the system where it is in the world and makes it follow the entity.
void ParticleSystemAttachToEntity(const std::string &asPSName, const std::string &asEntity) {
  cLuxMap *m = CurrentMap();
  cWorld *w = CurrentWorld();
  if (!m || !w) return;
  iLuxEntity *e = m->GetEntityByName(asEntity);
  iEntity3D *pParent = e ? e->GetAttachEntity() : nullptr;
  if (!pParent) {
    HPL_Error("Game", false, "Could not find entity '%s' for ParticleSystem_AttachToEntity", asEntity.c_str());
    return;
  }
  const cMatrixf mtxInvParent = cMath::MatrixInverse(pParent->GetWorldMatrix());
  for (cParticleSystem *p : Collect<cParticleSystem>(asPSName, w->GetParticleSystems(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_AttachToEntity")) {
    if (p->GetEntityParent()) continue;
    p->SetMatrix(cMath::MatrixMul(mtxInvParent, p->GetWorldMatrix()));
    pParent->AddChild(p);
  }
}

float LightGetBrightness(const std::string &asName) {
  const std::vector<iLight *> vLights = Lights(asName, "Light_GetBrightness");
  return vLights.empty() ? 0.0f : vLights.front()->GetBrightness();
}

cFogArea *ExactFogArea(cWorld *w, const tString &n) { return w->GetFogArea(n); }
std::vector<cFogArea *> FogAreas(const tString &n, const char *f) {
  cWorld *w = CurrentWorld();
  if (!w) return {};
  const tFogAreaList &areas = w->GetFogAreas();
  return Collect<cFogArea>(n, std::vector<cFogArea *>(areas.begin(), areas.end()), &ExactFogArea, "fog areas", f);
}
void FogAreaSetVisible(const std::string &asName, bool abX) {
  for (cFogArea *f : FogAreas(asName, "FogArea_SetVisible")) f->SetVisible(abX);
}
void FogAreaSetVisibleInReflection(const std::string &asName, bool abX) {
  for (cFogArea *f : FogAreas(asName, "FogArea_SetVisibleInReflection"))
    f->SetRenderFlagBit(eRenderableFlag_VisibleInReflection, abX);
}

void BillboardSetReflectionVisibility(const std::string &asName, bool abInReflection, bool abInWorld) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cBillboard *b : Collect<cBillboard>(asName, w->GetBillboards(), &ExactBillboard, "billboards",
                                           "Billboard_SetReflectionVisibility")) {
    b->SetRenderFlagBit(eRenderableFlag_VisibleInReflection, abInReflection);
    b->SetRenderFlagBit(eRenderableFlag_VisibleInNonReflection, abInWorld);
  }
}

void ParticleSystemSetColor(const std::string &asName, const cColor &aColor) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystems(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_SetColor"))
    p->SetColor(aColor);
}

bool ParticleSystemExists(const std::string &asName) {
  cWorld *w = CurrentWorld();
  return w && w->GetParticleSystem(asName) != nullptr;
}

bool MapGetParticleSystemArray(const std::string &asName, CScriptArray &avOut) {
  cWorld *w = CurrentWorld();
  if (!w) return false;
  const std::vector<cParticleSystem *> vFound = Collect<cParticleSystem>(
      asName, w->GetParticleSystems(), &ExactParticle, "particle systems", "Map_GetParticleSystemArray");
  for (cParticleSystem *p : vFound) avOut.InsertLast(&p);
  return !vFound.empty();
}

void IgnoreStringBool(const std::string &, bool) {}
void IgnoreString(const std::string &) {}
void IgnoreStringFloat(const std::string &, float) {}
void IgnoreStringsFloat(const std::string &, const std::string &, float) {}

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
      HPL_Error("Game", false, "Could not find entity '%s' for ParticleSystem_CreateAtEntity", asEntity.c_str());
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
    pPS->SetPosition(Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody()->GetPosition());
  }
  return pPS;
}

cParticleSystem *ParticleSystemCreateAtEntityExt(const std::string &asPSName, const std::string &asPSFile,
                                                 const std::string &asEntity, bool abAttach, const cColor &aColor,
                                                 float afBrightness, bool abFadeAtDistance, float afFadeMinEnd,
                                                 float afFadeMinStart, float afFadeMaxStart, float afFadeMaxEnd) {
  cParticleSystem *pPS = ParticleSystemCreateAtEntity(asPSName, asPSFile, asEntity, abAttach);
  if (!pPS) return nullptr;
  pPS->SetColor(aColor);
  pPS->SetBrightness(afBrightness);
  pPS->SetFadeAtDistance(abFadeAtDistance);
  pPS->SetMinFadeDistanceEnd(afFadeMinEnd);
  pPS->SetMinFadeDistanceStart(afFadeMinStart);
  pPS->SetMaxFadeDistanceStart(afFadeMaxStart);
  pPS->SetMaxFadeDistanceEnd(afFadeMaxEnd);
  return pPS;
}

// Retail only pauses the system; scripts hide it with ParticleSystem_SetVisible.
void ParticleSystemSetActive(const std::string &asName, bool abActive) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystems(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_SetActive"))
    p->SetActive(abActive);
}

void ParticleSystemDestroy(const std::string &asName) {
  cWorld *w = CurrentWorld();
  if (!w) return;
  for (cParticleSystem *p : Collect<cParticleSystem>(asName, w->GetParticleSystems(), &ExactParticle,
                                                     "particle systems", "ParticleSystem_Destroy"))
    p->Kill();
}

// Retail streams areas of the level in and out; the port keeps one map loaded.
void SetAreaOffline(int) {}

} // namespace

void RegisterWorldFxFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("void Light_FadeTo(const tString&in asLightName, const cColor&in aColor, float afRadius, float afTime)",
          &Gen<&LightFadeTo>);
  // Baked bounce light is not used here: the renderer computes it from the lights
  // that are on, so there are no sets to fade between.
  reflection.RegFunc("void IrradianceSet_FadeIn(const tString &in asSet, float afTime)", &Gen<&IgnoreStringFloat>);
  reflection.RegFunc("void IrradianceSet_FadeInSingleProbe(const tString &in asProbe, const tString &in asSet, float afTime)",
                     &Gen<&IgnoreStringsFloat>);
  // Only picks a cheaper way to draw the same gobo.
  reflection.RegFunc("void Light_SetCheapGobo(const tString &in asLightName, bool abX)", &Gen<&IgnoreStringBool>);
  reflection.RegFunc("void Billboard_SetVisible(const tString&in asBillboardName, bool abVisible)", &Gen<&BillboardSetVisible>);
  reflection.RegFunc("void Billboard_SetBrightness(const tString&in asBillboardName, float afBrightness)",
          &Gen<&BillboardSetBrightness>);
  reflection.RegFunc("void Billboard_SetRangeMin(const tString &in asBillboardName, float afRangeStart, float afRangeEnd)",
          &Gen<&BillboardSetRangeMin>);
  reflection.RegFunc("void Billboard_SetRangeMax(const tString &in asBillboardName, float afRangeStart, float afRangeEnd)",
          &Gen<&BillboardSetRangeMax>);
  reflection.RegFunc("void ParticleSystem_SetVisible(const tString&in asParticleSystemName, bool abVisible)",
          &Gen<&ParticleSystemSetVisible>);
  reflection.RegFunc("void ParticleSystem_SetBrightness(const tString&in asPSName, float afBrightness)",
          &Gen<&ParticleSystemSetBrightness>);
  reflection.RegFunc("void Light_SetVisible(const tString &in asLightName, bool abVisible)", &Gen<&LightSetVisible>);
  reflection.RegFunc("void Light_SetFlickerActive(const tString &in asLightName, bool abX)", &Gen<&LightSetFlickerActive>);
  reflection.RegFunc("cParticleSystem@ ParticleSystem_CreateAtEntity(const tString &in asPSName, const tString &in asPSFile, "
          "const tString &in asEntity, bool abAttach)",
          &Gen<&ParticleSystemCreateAtEntity>);
  reflection.RegFunc("cParticleSystem@ ParticleSystem_CreateAtEntityExt(const tString &in asPSName, const tString &in asPSFile, "
          "const tString &in asEntity, bool abAttach, const cColor &in acColor, float afBrightness = 1.0f, "
          "bool abFadeAtDistance = false, float afFadeMinEnd = 1.0f, float afFadeMinStart = 2.0f, "
          "float afFadeMaxStart = 100.0f, float afFadeMaxEnd = 110.0f)",
          &Gen<&ParticleSystemCreateAtEntityExt>);
  reflection.RegFunc("void ParticleSystem_SetActive(const tString &in asPSName, bool abActive)", &Gen<&ParticleSystemSetActive>);
  reflection.RegFunc("void ParticleSystem_Destroy(const tString &in asPSName)", &Gen<&ParticleSystemDestroy>);
  reflection.RegFunc("void Light_SetCastShadows(const tString &in asLightName, bool abX)", &Gen<&LightSetCastShadows>);
  reflection.RegFunc("void Light_SetBrightness(const tString &in asLightName, float afBrightness)", &Gen<&LightSetBrightness>);
  reflection.RegFunc("void ParticleSystem_AttachToEntity(const tString &in asPSName, const tString &in asEntityName)",
          &Gen<&ParticleSystemAttachToEntity>);
  reflection.RegFunc("void LensFlare_SetVisible(const tString &in asLensFlareName, bool abVisible)", &Gen<&LensFlareSetVisible>);
  // Preloading has no equivalent here.
  reflection.RegFunc("void Material_Preload(const tString &in asFile)", &Gen<&IgnoreString>);
  reflection.RegFunc("void ParticleSystem_Preload(const tString &in asFile)", &Gen<&IgnoreString>);
  reflection.RegFunc("void cLux_SetAreaOffline(int alX)", &Gen<&SetAreaOffline>);
  reflection.RegFunc("float Light_GetBrightness(const tString &in asLightName)", &Gen<&LightGetBrightness>);
  reflection.RegFunc("void FogArea_SetVisible(const tString &in asFogAreaName, bool abActive)", &Gen<&FogAreaSetVisible>);
  reflection.RegFunc("void FogArea_SetVisibleInReflection(const tString &in asFogAreaName, bool abActive)",
          &Gen<&FogAreaSetVisibleInReflection>);
  reflection.RegFunc("void Billboard_SetReflectionVisibility(const tString &in asBillboardName, bool abVisibleInReflection, bool abVisibleInWorld)",
          &Gen<&BillboardSetReflectionVisibility>);
  reflection.RegFunc("void ParticleSystem_SetColor(const tString &in asPSName, const cColor &in acColor)", &Gen<&ParticleSystemSetColor>);
  reflection.RegFunc("bool ParticleSystem_Exists(const tString &in asPSName)", &Gen<&ParticleSystemExists>);
  reflection.RegFunc("bool Map_GetParticleSystemArray(const tString &in asName, array<cParticleSystem@> &inout avOutParticles)",
          &Gen<&MapGetParticleSystemArray>);
}

} // namespace hpl3script
