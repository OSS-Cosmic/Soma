// HPL3 script API: hand-written game bindings onto the Amnesia Lux game.
//
// SOMA's scripts reach the game in two ways: global functions (cLux_*,
// cScript_*, Entity_*, ...) and methods on engine objects (cLuxMap, cWorld,
// cSoundEntity, ...). Methods whose C++ class and signature match are bound
// through class reflection. This file handles translations such as
// entity lookup by HPL3 enum / tID, script globals, entity variables,
// callbacks, and the '#include' resolver.

#include "Hpl3ScriptApi.h"
#include "system/Trace.h"
#include "impl/ScriptBind.h"

#include <scriptarray.h>

#include <map>
#include <string>
#include <vector>

#include "LuxBase.h"
#include "LuxConfigHandler.h"
#include "LuxDebugHandler.h"
#include "LuxEffectHandler.h"
#include "resources/ConfigFile.h"
#include "LuxHelpFuncs.h"
#include "LuxMusicHandler.h"
#include "LuxEntity.h"
#include "LuxEntityScript.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxPlayer.h"
#include "LuxProp_Script.h"
#include "LuxScriptHandler.h"
#include "LuxScriptInput.h"
#include "LuxScriptObject.h"
#include "LuxScriptPlayerState.h"
#include "LuxUserModule.h"

#include "impl/SqScript.h"
#include "graphics/GraphicsTypes.h"
#include "graphics/TemporalUpscaler.h"
#include "graphics/Window.h"
#include "resources/Resources.h"
#include "system/Platform.h"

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

namespace {

cLuxMap *CurrentMap() { return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : nullptr; }
iLuxEntity *EntityByName(const std::string &s) { return CurrentMap() ? Hpl3ScriptAccess::GetEntity(s) : nullptr; }

// HPL3 eLuxEntityType: Prop, Area, LiquidArea, ReverbArea, Critter, Agent, Player, LastEnum.
// '*' matches any run of characters, '?' one character.
bool WildcardMatch(const char *p, const char *s) { return cLuxMap::NameMatches(p, s); }

eLuxEntityType ToAmnesiaType(int alHpl3Type) {
  switch (alHpl3Type) {
  case 0: return eLuxEntityType_Prop;
  case 1: return eLuxEntityType_Area;
  case 5: return eLuxEntityType_Enemy;
  default: return eLuxEntityType_LastEnum;
  }
}
int ToHpl3Type(eLuxEntityType aType) {
  switch (aType) {
  case eLuxEntityType_Prop: return 0;
  case eLuxEntityType_Area: return 1;
  case eLuxEntityType_Enemy: return 5;
  default: return 7;
  }
}

// ------------------------------------------------------------------ cLux_

void AddDebugMessage(const std::string &s, bool abCheck) {
  HPL_Info("Game", "[script] %s", s.c_str());
  if (Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpDebugHandler) Interface<cLuxBase>::Get()->mpDebugHandler->AddMessage(cString::To16Char(s), abCheck);
}
void AddDebugMessage1(const std::string &s) { AddDebugMessage(s, false); }
void AddTodoMessage(const std::string &s, bool abCheck) { AddDebugMessage("TODO: " + s, abCheck); }
void AddTodoMessage1(const std::string &s) { AddTodoMessage(s, false); }
bool ScriptDebugOn() { return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpDebugHandler && Interface<cLuxBase>::Get()->mpDebugHandler->GetScriptDebugOn(); }
cLuxMap *GetCurrentMap() {
  // On a direct start, Setup queries the world before SetCurrentMap runs.
  if (auto *map = CurrentMap()) return map;
  return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpCurrentMapLoading : nullptr;
}
// No background map streaming: Map_ChangeMap loads synchronously, so a "preload"
// is always complete. Returning false stalls retail scripts that poll it (the
// subway end waits 15s for 00_03_laboratory).
bool IsReadyToChangeMap() { return true; }
void SetMapPreloadPriority(int) {}
cLuxPlayer *GetPlayer() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpPlayer : nullptr; }
// Retail cGlobalScriptFuncs::GetMainMenuFile returns <MainMenu File> from
// main_init.cfg; StartMap is a scripted map change to it (MenuHandler's
// "exit to main menu").
const std::string &GetMainMenuFile() {
  static const std::string sEmpty;
  return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->GetMainMenuFile() : sEmpty;
}
// Script user modules (config/Modules.cfg). SetReturnObject AddRefs the handle.
asIScriptObject *GetUserModuleFromID(int alId) {
  cLuxUserModule *pModule = cLuxUserModule::GetFromID(alId);
  return pModule ? pModule->GetScriptInstance() : nullptr;
}
asIScriptObject *GetUserModuleFromName(const std::string &asName) {
  cLuxUserModule *pModule = cLuxUserModule::GetFromName(asName);
  return pModule ? pModule->GetScriptInstance() : nullptr;
}
void StartMap(const std::string &asFile) {
  if (Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler && asFile.empty() == false)
    Interface<cLuxBase>::Get()->mpMapHandler->ChangeMap(asFile, "", "", "");
}
bool IsChangingMap() {
  return Interface<cLuxBase>::Get() && (Interface<cLuxBase>::Get()->IsStartNewGamePending() || (Interface<cLuxBase>::Get()->mpMapHandler && Interface<cLuxBase>::Get()->mpMapHandler->IsChangingMap()));
}
void StartNewGame() {
  if (Interface<cLuxBase>::Get()) Interface<cLuxBase>::Get()->RequestStartNewGame();
}
bool explorationMode = false;
bool GetExplorationMode() { return explorationMode; }
void SetExplorationMode(bool enabled) { explorationMode = enabled; }
// Retail cGlobalScriptFuncs::GetSupportExplorationMode reads game.cfg.
bool GetSupportExplorationMode() {
  return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpGameCfg && Interface<cLuxBase>::Get()->mpGameCfg->GetBool("General", "SupportExplorationMode", false);
}

// Retail cGlobalScriptFuncs config getters return the Interface<cLuxBase>::Get() config files.
// Before a profile is chosen (menu start) there is no user config yet, but
// player and module scripts read it in Init: hand out the default settings,
// read only and never saved.
cConfigFile *GetUserConfig() {
  if (Interface<cLuxBase>::Get() == nullptr) return nullptr;
  if (Interface<cLuxBase>::Get()->mpUserConfig) return Interface<cLuxBase>::Get()->mpUserConfig;
  static cConfigFile *pDefault = nullptr;
  if (pDefault == nullptr) pDefault = Interface<cLuxBase>::Get()->LoadConfigFile(Interface<cLuxBase>::Get()->msDefaultUserConfigPath, _W(""), true);
  return pDefault;
}
cConfigFile *GetKeyConfig() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpUserKeyConfig : nullptr; }
cConfigFile *GetGameConfig() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpGameCfg : nullptr; }
// Retail cGlobalScriptFuncs::ApplyUserConfig: push the user config to the
// engine, then let every module (player FOV, input, script modules) reload
// it. Returns true when a restart is needed. Saving is the script's job
// (MenuHandler::ApplySettings saves when cLux_GetSaveConfigAtExit()).
bool ApplyUserConfig() {
  if (Interface<cLuxBase>::Get() == nullptr || Interface<cLuxBase>::Get()->mpUserConfig == nullptr || Interface<cLuxBase>::Get()->mpConfigHandler == nullptr) return false;
  const bool bRestart = Interface<cLuxBase>::Get()->mpConfigHandler->ApplyUserConfig();
  Interface<cLuxBase>::Get()->RunModuleMessage(eLuxUpdateableMessage_LoadUserConfig);
  return bRestart;
}
// Redux addition: lets the options menu list only the temporal upscalers this
// build and device can run. asProvider is a Graphics/SuperSamplingProvider
// value ("off", "fsr", "xess"); "off" is always available.
bool IsSuperSamplingProviderAvailable(const std::string &asProvider) {
  const hpl::TemporalUpscalerProvider provider = cLuxConfigHandler::SuperSamplingProviderFromString(asProvider);
  if (provider == hpl::TemporalUpscalerProvider::Off) return true;
  return hpl::TemporalUpscalerAvailable(provider);
}
// Retail returns a cLuxBase flag that is set unless saving is disabled; the
// port always saves.
bool GetSaveConfigAtExit() { return true; }
// Config files that fail to load are replaced by defaults in LoadConfigFile.
bool HasConfigLoadError(std::string &asError) {
  asError.clear();
  return false;
}

// Pause: the map logic stops while the in-game menu is up.
void SetGamePaused(bool abX) {
  if (Interface<cLuxBase>::Get()) Interface<cLuxBase>::Get()->mbGamePaused = abX;
}
bool GetGamePaused() { return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mbGamePaused; }

// Music: HPL3 adds frequency and its fade time; the port's handler has neither.
cLuxMusicHandler *GetMusicHandler() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpMusicHandler : nullptr; }
void MusicPlay(cLuxMusicHandler *h, const std::string &asFile, bool abLoop, float afVolume, float, float afVolumeFadeTime,
               float, int alPrio, bool abResume, bool abSpecialEffect) {
  if (h) h->Play(asFile, abLoop, afVolume, afVolumeFadeTime, alPrio, abResume, abSpecialEffect);
}
void MusicStop(cLuxMusicHandler *h, float afFadeTime, int alPrio) {
  if (h) h->Stop(afFadeTime, alPrio);
}

// HPL3 sound entry types are finer-grained flags (World=1, WorldClean=2,
// Gui=4, GuiWorld=8); HPL2 has World and Gui.
hpl::eSoundEntryType ToHplSoundEntryType(int alType) {
  if (alType == 0x7fffffff) return hpl::eSoundEntryType_All;
  return (alType & 0xc) ? hpl::eSoundEntryType_Gui : hpl::eSoundEntryType_World;
}
bool PlayGuiSoundData(const std::string &asName, int alType, float afVolMul, bool abSkipPreviousRandom) {
  if (!Interface<cLuxBase>::Get() || !Interface<cLuxBase>::Get()->mpHelpFuncs) return false;
  return Interface<cLuxBase>::Get()->mpHelpFuncs->PlayGuiSoundData(asName, ToHplSoundEntryType(alType), afVolMul, eSoundEntityType_Main,
                                               abSkipPreviousRandom);
}
// cLux_ChangeMap: the transfer area (SOMA seamless transfers) is not supported;
// the change goes through the regular fade-out / load path.
void ChangeMap(const std::string &asMap, const std::string &asStartPos, const std::string &,
               const std::string &asStartSound, const std::string &asEndSound) {
  if (Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler && asMap.empty() == false)
    Interface<cLuxBase>::Get()->mpMapHandler->ChangeMap(asMap, asStartPos, asStartSound, asEndSound);
}

// cLuxEffectHandler: the full-screen fade. Effects SOMA implements in script
// (GetEffect) stay stubs.
cLuxEffectHandler *GetEffectHandler() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpEffectHandler : nullptr; }
cLuxEffect_Fade *Fade(cLuxEffectHandler *h) { return h ? h->GetFade() : nullptr; }
// TEMP_BLACK_TRACE: who fades the screen (the "screen goes black" hunt).
void EffectFadeIn(cLuxEffectHandler *h, float afTime) {
  HPL_Info("Game", "TEMP_BLACK_TRACE: FadeIn(%g) from %s", afTime, ScriptCallerInfo().c_str());
  if (cLuxEffect_Fade *f = Fade(h)) f->FadeIn(afTime);
}
void EffectFadeOut(cLuxEffectHandler *h, float afTime) {
  HPL_Info("Game", "TEMP_BLACK_TRACE: FadeOut(%g) from %s", afTime, ScriptCallerInfo().c_str());
  if (cLuxEffect_Fade *f = Fade(h)) f->FadeOut(afTime);
}
bool EffectIsFading(cLuxEffectHandler *h) {
  cLuxEffect_Fade *f = Fade(h);
  return f && f->IsFading();
}
float EffectGetFadeAlpha(cLuxEffectHandler *h) {
  cLuxEffect_Fade *f = Fade(h);
  return f ? f->GetAlpha() : 0.0f;
}
void ScriptError(const std::string &s) { HPL_Error("Game", false, "[script] %s", s.c_str()); }
void ScriptWarning(const std::string &s) { HPL_Warning("Game", false, "[script] %s", s.c_str()); }
void ScriptLog(const std::string &s) { HPL_Info("Game", "[script] %s", s.c_str()); }

// ------------------------------------------------------------------ cScript_ globals

struct Value {
  std::string s;
  float f = 0;
  int i = 0;
  bool b = false;
  tID id;
  ScriptMatrix m;
  cColor c;
  cVector2f v2 = cVector2f(0);
  cVector3f v3 = cVector3f(0);
};
std::map<std::string, Value> gGlobalVars;
std::map<int, Value> gGlobalArgs;
Value gGlobalReturn;

void SetVarString(const std::string &n, const std::string &x) { gGlobalVars[n].s = x; }
void SetVarBool(const std::string &n, bool x) { gGlobalVars[n].b = x; }
void SetVarInt(const std::string &n, int x) { gGlobalVars[n].i = x; }
void SetVarID(const std::string &n, tID x) { gGlobalVars[n].id = x; }
void SetVarFloat(const std::string &n, float x) { gGlobalVars[n].f = x; }
void SetVarMatrix(const std::string &n, const ScriptMatrix &x) { gGlobalVars[n].m = x; }
void SetVarColor(const std::string &n, const cColor &x) { gGlobalVars[n].c = x; }
std::string GetVarString(const std::string &n) { return gGlobalVars[n].s; }
bool GetVarBool(const std::string &n) { return gGlobalVars[n].b; }
int GetVarInt(const std::string &n) { return gGlobalVars[n].i; }
tID GetVarID(const std::string &n) { return gGlobalVars[n].id; }
float GetVarFloat(const std::string &n) { return gGlobalVars[n].f; }
ScriptMatrix GetVarMatrix(const std::string &n) { return gGlobalVars[n].m; }
cColor GetVarColor(const std::string &n) { return gGlobalVars[n].c; }

void SetArgString(int i, const std::string &x) { gGlobalArgs[i].s = x; }
void SetArgBool(int i, bool x) { gGlobalArgs[i].b = x; }
void SetArgInt(int i, int x) { gGlobalArgs[i].i = x; }
void SetArgID(int i, tID x) { gGlobalArgs[i].id = x; }
void SetArgFloat(int i, float x) { gGlobalArgs[i].f = x; }
void SetArgMatrix(int i, const ScriptMatrix &x) { gGlobalArgs[i].m = x; }
void SetArgColor(int i, const cColor &x) { gGlobalArgs[i].c = x; }
std::string GetArgString(int i) { return gGlobalArgs[i].s; }
bool GetArgBool(int i) { return gGlobalArgs[i].b; }
int GetArgInt(int i) { return gGlobalArgs[i].i; }
tID GetArgID(int i) { return gGlobalArgs[i].id; }
float GetArgFloat(int i) { return gGlobalArgs[i].f; }
ScriptMatrix GetArgMatrix(int i) { return gGlobalArgs[i].m; }
cColor GetArgColor(int i) { return gGlobalArgs[i].c; }

void SetReturnString(const std::string &x) { gGlobalReturn.s = x; }
void SetReturnBool(bool x) { gGlobalReturn.b = x; }
void SetReturnInt(int x) { gGlobalReturn.i = x; }
void SetReturnID(tID x) { gGlobalReturn.id = x; }
void SetReturnFloat(float x) { gGlobalReturn.f = x; }
void SetReturnMatrix(const ScriptMatrix &x) { gGlobalReturn.m = x; }
void SetReturnColor(const cColor &x) { gGlobalReturn.c = x; }
const std::string &GetReturnString() { return gGlobalReturn.s; }
bool GetReturnBool() { return gGlobalReturn.b; }
int GetReturnInt() { return gGlobalReturn.i; }
tID GetReturnID() { return gGlobalReturn.id; }
float GetReturnFloat() { return gGlobalReturn.f; }
ScriptMatrix GetReturnMatrix() { return gGlobalReturn.m; }
cColor GetReturnColor() { return gGlobalReturn.c; }
void SetVarVec2(const std::string &n, const cVector2f &x) { gGlobalVars[n].v2 = x; }
void SetVarVec3(const std::string &n, const cVector3f &x) { gGlobalVars[n].v3 = x; }
cVector2f GetVarVec2(const std::string &n) { return gGlobalVars[n].v2; }
cVector3f GetVarVec3(const std::string &n) { return gGlobalVars[n].v3; }
void SetArgVec2(int i, const cVector2f &x) { gGlobalArgs[i].v2 = x; }
void SetArgVec3(int i, const cVector3f &x) { gGlobalArgs[i].v3 = x; }
cVector2f GetArgVec2(int i) { return gGlobalArgs[i].v2; }
cVector3f GetArgVec3(int i) { return gGlobalArgs[i].v3; }
void SetReturnVec2(const cVector2f &x) { gGlobalReturn.v2 = x; }
void SetReturnVec3(const cVector3f &x) { gGlobalReturn.v3 = x; }
cVector2f GetReturnVec2() { return gGlobalReturn.v2; }
cVector3f GetReturnVec3() { return gGlobalReturn.v3; }

// ------------------------------------------------------------------ entity variables

std::map<std::string, std::map<std::string, Value>> gEntityVars;
Value &EVar(const std::string &e, const std::string &v) { return gEntityVars[e][v]; }
void ESetVarString(const std::string &e, const std::string &v, const std::string &x) { EVar(e, v).s = x; }
void ESetVarBool(const std::string &e, const std::string &v, bool x) { EVar(e, v).b = x; }
void ESetVarInt(const std::string &e, const std::string &v, int x) { EVar(e, v).i = x; }
void ESetVarFloat(const std::string &e, const std::string &v, float x) { EVar(e, v).f = x; }
void ESetVarColor(const std::string &e, const std::string &v, const cColor &x) { EVar(e, v).c = x; }
void EIncVarInt(const std::string &e, const std::string &v, int x) { EVar(e, v).i += x; }
void EIncVarFloat(const std::string &e, const std::string &v, float x) { EVar(e, v).f += x; }
std::string EGetVarString(const std::string &e, const std::string &v) { return EVar(e, v).s; }
bool EGetVarBool(const std::string &e, const std::string &v) { return EVar(e, v).b; }
int EGetVarInt(const std::string &e, const std::string &v) { return EVar(e, v).i; }
float EGetVarFloat(const std::string &e, const std::string &v) { return EVar(e, v).f; }
void EnergySourceSetEnergy(const std::string &e, float x) { EVar(e, "Energy").f = x; }
cColor EGetVarColor(const std::string &e, const std::string &v) { return EVar(e, v).c; }

// ------------------------------------------------------------------ Entity_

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
void EntitySetPlayerLookAtCallback(const std::string &s, const std::string &cb, bool r, bool, bool, float, float) {
  if (CurrentMap()) Hpl3ScriptAccess::SetEntityPlayerLookAtCallback(s, cb, r);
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

// ------------------------------------------------------------------ cLuxMap

// asClassName filters on the entity's HPL3 script class (e.g. "cScrAreaCameraAnimationNode").
iLuxEntity *FilterClass(iLuxEntity *e, const std::string &cls) {
  if (e && !cls.empty() && cLuxEntityScript::GetEntityClassName(e) != cls) return nullptr;
  return e;
}
// The player entity (HPL3 eLuxEntityType_Player = 6), named "Player"; map files
// also spell it "player".
bool IsPlayerName(const std::string &n) { return cString::ToLowerCase(n) == "player"; }
bool PlayerTypeOk(int type) { return type == 6 || type == 7; }
iLuxEntity *PlayerProxy() { return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpPlayer ? Interface<cLuxBase>::Get()->mpPlayer->GetEntityProxy() : nullptr; }

// Scripted agents have prop storage but expose the HPL3 agent type.
cLuxProp_Script *ScriptAgent(iLuxEntity *entity) {
  auto *prop = dynamic_cast<cLuxProp_Script *>(entity);
  return prop && prop->GetAgentCharBody() ? prop : nullptr;
}
iLuxEntity *ToAgent(iLuxEntity *entity) { return ScriptAgent(entity); }
void SetAgentSenses(iLuxEntity *entity, bool active) {
  if (auto *agent = ScriptAgent(entity)) agent->SetSensesActive(active);
}
bool GetAgentSenses(iLuxEntity *entity) {
  auto *agent = ScriptAgent(entity);
  return agent && agent->GetSensesActive();
}
bool MatchesEntityType(iLuxEntity *entity, int type) {
  if (!entity) return false;
  if (type == 7) return true;
  if ((type == 0 || type == 5) && ScriptAgent(entity)) return type == 5;
  return entity->GetEntityType() == ToAmnesiaType(type);
}

iLuxEntity *FilterLookup(iLuxEntity *entity, int type, const std::string &cls) {
  // Keep the previous unrestricted lookup for types with no native mapping.
  if (ToAmnesiaType(type) != eLuxEntityType_LastEnum && !MatchesEntityType(entity, type)) return nullptr;
  return FilterClass(entity, cls);
}

iLuxEntity *MapGetEntityByName(cLuxMap *m, const std::string &n, int type, const std::string &cls) {
  if (IsPlayerName(n) && PlayerTypeOk(type) && cls.empty()) return PlayerProxy();
  auto *entity = IsNullObject(m) ? nullptr : m->GetEntityByName(n);
  return FilterLookup(entity, type, cls);
}
iLuxEntity *MapGetEntityByID(cLuxMap *m, tID id, int type, const std::string &cls) {
  if (IsNullObject(m) || !id.IsValid()) return nullptr;
  if (id.mlValue == (uint64_t)cLuxPlayerEntityProxy::kID) return PlayerTypeOk(type) ? PlayerProxy() : nullptr;
  auto *entity = m->GetEntityByID((int)id.mlValue);
  return FilterLookup(entity, type, cls);
}
tID MapGetEntityIDByName(cLuxMap *m, const std::string &n, int type, const std::string &) {
  if (IsPlayerName(n) && PlayerTypeOk(type)) return tID((uint64_t)cLuxPlayerEntityProxy::kID);
  iLuxEntity *e = MapGetEntityByName(m, n, type, "");
  return e ? tID((uint64_t)e->GetID()) : tID();
}
bool MapEntityExists(cLuxMap *m, iLuxEntity *e) { return !IsNullObject(m) && e && m->EntityExists(e); }
float MapGetTimerTime(cLuxMap *m, const std::string &n) {
  cLuxEventTimer *t = IsNullObject(m) ? nullptr : m->GetTimer(n);
  return t ? t->mfCount : 0.0f;
}
// Entities of the map matching asName (HPL3 '*' wildcards), type and script class.
std::vector<iLuxEntity *> MapMatchEntities(cLuxMap *m, const std::string &name, int type, const std::string &cls) {
  std::vector<iLuxEntity *> v;
  if (IsPlayerName(name)) {
    if (PlayerTypeOk(type) && cls.empty() && PlayerProxy()) v.push_back(PlayerProxy());
    return v;
  }
  if (IsNullObject(m)) return v;
  for (iLuxEntity *e : m->GetEntityList()) {
    if (!WildcardMatch(name.c_str(), e->GetName().c_str())) continue;
    if (!MatchesEntityType(e, type)) continue;
    if (!FilterClass(e, cls)) continue;
    v.push_back(e);
  }
  return v;
}
void MapGetEntityArrayID(asIScriptGeneric *g) {
  auto *m = static_cast<cLuxMap *>(g->GetObject());
  const std::string &name = **static_cast<std::string **>(g->GetAddressOfArg(0));
  int type = *static_cast<int *>(g->GetAddressOfArg(1));
  const std::string &cls = **static_cast<std::string **>(g->GetAddressOfArg(2));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(3));
  bool found = false;
  if (out)
    for (iLuxEntity *e : MapMatchEntities(m, name, type, cls)) {
      tID id((uint64_t)e->GetID());
      out->InsertLast(&id);
      found = true;
    }
  g->SetReturnByte(found ? 1 : 0);
}
void MapGetEntityArray(asIScriptGeneric *g) {
  auto *m = static_cast<cLuxMap *>(g->GetObject());
  const std::string &name = **static_cast<std::string **>(g->GetAddressOfArg(0));
  int type = *static_cast<int *>(g->GetAddressOfArg(1));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(3));
  bool found = false;
  if (out && IsPlayerName(name)) {
    for (iLuxEntity *e : MapMatchEntities(m, name, type, "")) { out->InsertLast(&e); found = true; }
  } else if (!IsNullObject(m) && out) {
    // HPL3 matches names with wildcards ('*'); Amnesia entity names are exact.
    tLuxEntityList &lst = m->GetEntityList();
    for (iLuxEntity *e : lst) {
      if (!WildcardMatch(name.c_str(), e->GetName().c_str())) continue;
      if (!MatchesEntityType(e, type)) continue;
      out->InsertLast(&e);
      found = true;
    }
  }
  g->SetReturnByte(found ? 1 : 0);
}

// ------------------------------------------------------------------ iLuxEntity

const tID &EntityGetID(iLuxEntity *e) {
  static thread_local tID id;
  id = IsNullObject(e) ? tID() : tID((uint64_t)e->GetID());
  return id;
}
int EntityGetType(iLuxEntity *e) {
  if (IsNullObject(e)) return 7;
  if (dynamic_cast<cLuxPlayerEntityProxy *>(e)) return 6;
  return ScriptAgent(e) ? 5 : ToHpl3Type(e->GetEntityType());
}
// The entity's own map: during map load it is not the current map yet.
cLuxMap *EntityGetMap(iLuxEntity *e) { return !IsNullObject(e) && e->GetMap() ? e->GetMap() : CurrentMap(); }

// ------------------------------------------------------------------ cString_ helpers with arrays

void StringGetStringVec(asIScriptGeneric *g) {
  const std::string &s = **static_cast<std::string **>(g->GetAddressOfArg(0));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  const std::string *sep = *static_cast<std::string **>(g->GetAddressOfArg(2));
  tStringVec v;
  // An empty separator means the engine defaults (space, tab, comma ...), as in retail.
  tString sSep = sep ? *sep : tString();
  cString::GetStringVec(s, v, sSep.empty() ? nullptr : &sSep);
  if (out)
    for (auto &x : v) out->InsertLast(&x);
}

// cString_GetNumericSuffix*: trailing digits of a name ("Knob_12" -> 12).
std::string StringGetNumericSuffix(const std::string &s) { return cString::GetNumericSuffix(s, nullptr); }
int StringGetNumericSuffixInt(const std::string &s, int alDefault) {
  tString sSuffix = cString::GetNumericSuffix(s, nullptr);
  return sSuffix.empty() ? alDefault : cString::ToInt(sSuffix.c_str(), alDefault);
}
float StringGetNumericSuffixFloat(const std::string &s, float afDefault) {
  tString sSuffix = cString::GetNumericSuffix(s, nullptr);
  return sSuffix.empty() ? afDefault : cString::ToFloat(sSuffix.c_str(), afDefault);
}

void StringGetFloatVec(asIScriptGeneric *g) {
  const std::string &s = **static_cast<std::string **>(g->GetAddressOfArg(0));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  const std::string *sep = *static_cast<std::string **>(g->GetAddressOfArg(2));
  tStringVec v;
  // An empty separator means the engine defaults (space, tab, comma ...), as in retail.
  tString sSep = sep ? *sep : tString();
  cString::GetStringVec(s, v, sSep.empty() ? nullptr : &sSep);
  if (out)
    for (auto &x : v) {
      float f = cString::ToFloat(x.c_str(), 0);
      out->InsertLast(&f);
    }
}

// "h:mm:ss.hh" style clock text (retail native; the E3 demo's helper_general.hps
// carries a script copy).
std::string SecondsToClockDisplay(float afSeconds, bool abHours, bool abMinutes, bool abSeconds, bool abHundredths) {
  if (afSeconds < 0) afSeconds = 0;
  int lTotal = (int)afSeconds;
  int lHours = lTotal / 3600, lMinutes = (lTotal / 60) % 60, lSecs = lTotal % 60;
  int lHundredths = (int)((afSeconds - (float)lTotal) * 100.0f);
  char buf[64];
  std::string s;
  auto add = [&](const char *sep, int v, bool pad) {
    snprintf(buf, sizeof(buf), pad ? "%s%02d" : "%s%d", s.empty() ? "" : sep, v);
    s += buf;
  };
  if (abHours) add(":", lHours, false);
  if (abMinutes) add(":", abHours ? lMinutes : lMinutes + lHours * 60, abHours);
  if (abSeconds) add(":", (abMinutes || abHours) ? lSecs : lTotal, abMinutes || abHours);
  if (abHundredths) add(".", lHundredths, true);
  return s;
}

// ------------------------------------------------------------------ script player

bool RunGlobalFunc(const std::string &asObj, const std::string &asClass, const std::string &asFunc) {
  return cLuxScriptObject::RunGlobalFunc(asObj, asClass, asFunc);
}

cLuxScriptMoveStateData *PlayerGetCurrentMoveState(cLuxPlayer *p) {
  if (IsNullObject(p) || p->GetCurrentScriptMoveState() == nullptr) return nullptr;
  return p->GetCurrentScriptMoveState()->GetScriptHandle();
}

const std::string &PlayerStateGetName(cLuxScriptPlayerStateData *d) {
  static const std::string sEmpty;
  return IsNullObject(d) || !d->mpOwner ? sEmpty : d->mpOwner->GetName();
}
int PlayerStateGetId(cLuxScriptPlayerStateData *d) { return IsNullObject(d) ? -1 : d->mlId; }

const std::string &MoveStateGetName(cLuxScriptMoveStateData *d) {
  static const std::string sEmpty;
  return IsNullObject(d) || !d->mpOwner ? sEmpty : d->mpOwner->GetName();
}
int MoveStateGetId(cLuxScriptMoveStateData *d) { return IsNullObject(d) ? -1 : d->mlId; }
void MoveStateSetAutoUpdateSpeedSettings(cLuxScriptMoveStateData *d, bool b) {
  if (!IsNullObject(d) && d->mpOwner) d->mpOwner->SetAutoUpdateSpeedSettings(b);
}

// cInput_* by SOMA eAction id, mapped onto the Amnesia actions.
bool InputIsTriggered(int id) {
  int l = hpl3input::ScriptActionToLuxAction(id);
  return l >= 0 && Interface<cLuxBase>::Get() && Interface<cEngine>::Get()->GetInput()->IsTriggerd(l);
}
bool InputWasTriggered(int id) {
  int l = hpl3input::ScriptActionToLuxAction(id);
  return l >= 0 && Interface<cLuxBase>::Get() && Interface<cEngine>::Get()->GetInput()->WasTriggerd(l);
}
bool InputBecameTriggered(int id) {
  int l = hpl3input::ScriptActionToLuxAction(id);
  return l >= 0 && Interface<cLuxBase>::Get() && Interface<cEngine>::Get()->GetInput()->BecameTriggerd(l);
}

// ------------------------------------------------------------------ save handler

// bool cLuxSaveHandler::GetSaveFiles(array<tWString>&inout, array<tString>&inout, array<tWString>&inout)
// Retail lists the profile's saves (asynchronously: false = not ready yet).
// SOMA saves are not supported, so the list is always ready and empty.
void SaveHandlerGetSaveFiles(asIScriptGeneric *g) { g->SetReturnByte(1); }

// ------------------------------------------------------------------ hud / language

const cVector2f &HudVirtualSize() { return Interface<cLuxBase>::Get()->mvHudVirtualSize; }
const cVector2f &HudVirtualCenterSize() { return Interface<cLuxBase>::Get()->mvHudVirtualCenterSize; }
const cVector2f &HudVirtualOffset() { return Interface<cLuxBase>::Get()->mvHudVirtualOffset; }
const cVector3f &HudVirtualStartPos() { return Interface<cLuxBase>::Get()->mvHudVirtualStartPos; }
// The visible screen in hud coordinates: the whole virtual size, starting at
// the (negative) letterbox offset.
const cVector2f &HudVirtualCenterScreenSize() { return Interface<cLuxBase>::Get()->mvHudVirtualSize; }
const cVector3f &HudVirtualCenterScreenStartPos() { return Interface<cLuxBase>::Get()->mvHudVirtualStartPos; }

const tWString &ResourcesTranslate(const tString &asCat, const tString &asName) {
  return Interface<cEngine>::Get()->GetResources()->Translate(asCat, asName);
}
const tString &GetCurrentLanguage() {
  static thread_local tString sLang;
  sLang = Interface<cLuxBase>::Get()->GetCurrentLanguage();
  return sLang;
}
tString GetDefaultGameLanguage() { return Interface<cLuxBase>::Get()->msDefaultGameLanguage; }

// void cSystem_GetAvailableVideoModes(array<cVector2l>&, array<int>&, array<int>&, int, int, bool)
void SystemGetAvailableVideoModes(asIScriptGeneric *g) {
  auto *sizes = *static_cast<CScriptArray **>(g->GetAddressOfArg(0));
  auto *bpps = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  auto *rates = *static_cast<CScriptArray **>(g->GetAddressOfArg(2));
  int lMinBpp = *static_cast<int *>(g->GetAddressOfArg(3));
  int lMinRate = *static_cast<int *>(g->GetAddressOfArg(4));
  bool bRemoveDuplicates = *static_cast<bool *>(g->GetAddressOfArg(5));

  tVideoModeVec vModes;
  cPlatform::GetAvailableVideoModes(vModes, lMinBpp, lMinRate);
  std::vector<cVector2l> vSizes;
  std::vector<int> vBpps, vRates;
  auto add = [&](const cVector2l &avSize, int alBpp, int alRate) {
    if (avSize.x <= 0 || avSize.y <= 0) return;
    if (bRemoveDuplicates)
      for (const cVector2l &v : vSizes)
        if (v == avSize) return;
    vSizes.push_back(avSize);
    vBpps.push_back(alBpp);
    vRates.push_back(alRate);
  };
  for (const cVideoMode &mode : vModes) add(mode.mvScreenSize, mode.mlBitsPerPixel, mode.mlRefreshRate);
  // Never hand scripts an empty list: the options menu indexes into it.
  if (vSizes.empty()) {
    cVector2f vWin = Interface<cWindow>::Get()->GetSizeF();
    add(cVector2l((int)vWin.x, (int)vWin.y), 32, 60);
  }
  for (size_t i = 0; i < vSizes.size(); ++i) {
    if (sizes) sizes->InsertLast(&vSizes[i]);
    if (bpps) bpps->InsertLast(&vBpps[i]);
    if (rates) rates->InsertLast(&vRates[i]);
  }
}

// ------------------------------------------------------------------ includes

tString GameIncludeResolver(const tString &asInclude, const tString &) {
  if (!Interface<cLuxBase>::Get() || !Interface<cEngine>::Get()) return "";
  // HPL3 finds includes by file name anywhere in the resource directories.
  tWString sPath = Interface<cEngine>::Get()->GetResources()->GetFileSearcher()->GetFilePath(cString::GetFileName(asInclude));
  return cString::To8Char(sPath);
}

} // namespace

// The cScript_SetGlobalReturn* value, for native callers of cScript_RunGlobalFunc.
bool GetGlobalReturnBool() { return gGlobalReturn.b; }
float GetGlobalReturnFloat() { return gGlobalReturn.f; }
cVector3f GetGlobalReturnVector3f() { return gGlobalReturn.v3; }
int GetGlobalReturnInt() { return gGlobalReturn.i; }

void SetGlobalFuncArgString(int i, const std::string &x) { SetArgString(i, x); }
void SetGlobalFuncArgBool(int i, bool x) { SetArgBool(i, x); }
void SetGlobalFuncArgInt(int i, int x) { SetArgInt(i, x); }
void SetGlobalFuncArgFloat(int i, float x) { SetArgFloat(i, x); }

void InstallGameIncludeResolver() { cSqScript::SetIncludeResolver(GameIncludeResolver); }

void RegisterMathFunctions(asIScriptEngine *engine) {
  RegisterMathExtraFunctions(engine);
  RegFunc("void cString_GetStringVec(const tString&in asData, array<tString>&inout avVec, const tString&in asSeparator)",
          &StringGetStringVec);
  RegFunc("void cString_GetFloatVec(const tString&in asData, array<float> &inout avOutFloats, const tString&in asSepp)",
          &StringGetFloatVec);
  RegFunc("tString cString_GetNumericSuffix(const tString&in asStr)", &Gen<&StringGetNumericSuffix>);
  RegFunc("int cString_GetNumericSuffixInt(const tString&in aString, int alDefault=0)", &Gen<&StringGetNumericSuffixInt>);
  RegFunc("float cString_GetNumericSuffixFloat(const tString&in aString, float afDefault=0)",
          &Gen<&StringGetNumericSuffixFloat>);
}

void RegisterGameFunctions(asIScriptEngine *engine) {
  RegisterImGuiFunctions(engine);
  RegisterScreenTextFunctions(engine);
  RegFunc("const cVector2f& cLux_GetHudVirtualSize()", &Gen<&HudVirtualSize>);
  RegFunc("const cVector2f& cLux_GetHudVirtualCenterSize()", &Gen<&HudVirtualCenterSize>);
  RegFunc("const cVector2f& cLux_GetHudVirtualOffset()", &Gen<&HudVirtualOffset>);
  RegFunc("const cVector3f& cLux_GetHudVirtualStartPos()", &Gen<&HudVirtualStartPos>);
  RegFunc("const cVector2f& cLux_GetHudVirtualCenterScreenSize()", &Gen<&HudVirtualCenterScreenSize>);
  RegFunc("const cVector3f& cLux_GetHudVirtualCenterScreenStartPos()", &Gen<&HudVirtualCenterScreenStartPos>);
  RegFunc("const tWString& cResources_Translate(const tString&in asCat, const tString&in asName)",
          &Gen<&ResourcesTranslate>);
  RegFunc("const tWString& cLux_Translate(const tString &in asCat, const tString &in asEntry)",
          &Gen<&ResourcesTranslate>);
  RegFunc("const tString& cLux_GetCurrentLanguage()", &Gen<&GetCurrentLanguage>);
  RegFunc("tString cLux_GetDefaultGameLanguage()", &Gen<&GetDefaultGameLanguage>);
  RegFunc("void cSystem_GetAvailableVideoModes(array<cVector2l> &inout avScreenSizes, array<int> &inout avBpps, "
          "array<int> &inout avMinRefreshRates, int alMinBpp, int alMinRefreshRate, bool abRemoveDuplicates)",
          &SystemGetAvailableVideoModes);
  RegMethod("cLuxSaveHandler",
            "bool GetSaveFiles(array<tWString> &inout avNames, array<tString> &inout avDates, array<tWString> &inout avFiles)",
            &SaveHandlerGetSaveFiles);
  RegFunc("void cLux_AddDebugMessage(const tString&in asText, bool abCheckForDuplicates)", &Gen<&AddDebugMessage>);
  RegFunc("void cLux_AddDebugMessage(const tString&in asText)", &Gen<&AddDebugMessage1>);
  RegFunc("void cLux_AddTodoMessage(const tString&in asText, bool abCheckForDuplicates)", &Gen<&AddTodoMessage>);
  RegFunc("void cLux_AddTodoMessage(const tString&in asText)", &Gen<&AddTodoMessage1>);
  RegFunc("bool cLux_ScriptDebugOn()", &Gen<&ScriptDebugOn>);
  RegFunc("bool cLux_IsReadyToChangeMap()", &Gen<&IsReadyToChangeMap>);
  RegFunc("void cLux_SetMapPreloadPriority(eWorldStreamPriority aPrio)", &Gen<&SetMapPreloadPriority>);
  RegFunc("cLuxMap@ cLux_GetCurrentMap()", &Gen<&GetCurrentMap>);
  RegFunc("cLuxPlayer@ cLux_GetPlayer()", &Gen<&GetPlayer>);
  RegFunc("bool cLux_IsChangingMap()", &Gen<&IsChangingMap>);
  RegFunc("void Error(const tString&in asText)", &Gen<&ScriptError>);
  RegFunc("void Warning(const tString&in asText)", &Gen<&ScriptWarning>);
  RegFunc("void Log(const tString&in asText)", &Gen<&ScriptLog>);
  RegFunc("tString String_SecondsToClockDisplay(float afSeconds, bool abShowHours, bool abShowMinutes, bool abShowSeconds, bool abShowHundredths)",
          &Gen<&SecondsToClockDisplay>);

  RegFunc("void cScript_SetGlobalVarString(const tString &in asName, const tString &in asVar)", &Gen<&SetVarString>);
  RegFunc("void cScript_SetGlobalVarBool(const tString &in asName, bool abX)", &Gen<&SetVarBool>);
  RegFunc("void cScript_SetGlobalVarInt(const tString &in asName, int alX)", &Gen<&SetVarInt>);
  RegFunc("void cScript_SetGlobalVarID(const tString &in asName, tID alX)", &Gen<&SetVarID>);
  RegFunc("void cScript_SetGlobalVarFloat(const tString &in asName, float afX)", &Gen<&SetVarFloat>);
  RegFunc("void cScript_SetGlobalVarMatrix(const tString &in asName, const cMatrixf&in a_mtxX)", &Gen<&SetVarMatrix>);
  RegFunc("void cScript_SetGlobalVarColor(const tString &in asName, const cColor&in aX)", &Gen<&SetVarColor>);
  RegFunc("tString cScript_GetGlobalVarString(const tString &in asName)", &Gen<&GetVarString>);
  RegFunc("bool cScript_GetGlobalVarBool(const tString &in asName)", &Gen<&GetVarBool>);
  RegFunc("int cScript_GetGlobalVarInt(const tString &in asName)", &Gen<&GetVarInt>);
  RegFunc("tID cScript_GetGlobalVarID(const tString &in asName)", &Gen<&GetVarID>);
  RegFunc("float cScript_GetGlobalVarFloat(const tString &in asName)", &Gen<&GetVarFloat>);
  RegFunc("cMatrixf cScript_GetGlobalVarMatrix(const tString &in asName)", &Gen<&GetVarMatrix>);
  RegFunc("cColor cScript_GetGlobalVarColor(const tString &in asName)", &Gen<&GetVarColor>);
  RegFunc("void cScript_SetGlobalArgString(int alIdx, const tString &in asVar)", &Gen<&SetArgString>);
  RegFunc("void cScript_SetGlobalArgBool(int alIdx, bool abX)", &Gen<&SetArgBool>);
  RegFunc("void cScript_SetGlobalArgInt(int alIdx, int alX)", &Gen<&SetArgInt>);
  RegFunc("void cScript_SetGlobalArgID(int alIdx, tID alX)", &Gen<&SetArgID>);
  RegFunc("void cScript_SetGlobalArgFloat(int alIdx, float afX)", &Gen<&SetArgFloat>);
  RegFunc("void cScript_SetGlobalArgMatrix(int alIdx, const cMatrixf&in a_mtxX)", &Gen<&SetArgMatrix>);
  RegFunc("void cScript_SetGlobalArgColor(int alIdx, const cColor&in aX)", &Gen<&SetArgColor>);
  RegFunc("tString cScript_GetGlobalArgString(int alIdx)", &Gen<&GetArgString>);
  RegFunc("bool cScript_GetGlobalArgBool(int alIdx)", &Gen<&GetArgBool>);
  RegFunc("int cScript_GetGlobalArgInt(int alIdx)", &Gen<&GetArgInt>);
  RegFunc("tID cScript_GetGlobalArgID(int alIdx)", &Gen<&GetArgID>);
  RegFunc("float cScript_GetGlobalArgFloat(int alIdx)", &Gen<&GetArgFloat>);
  RegFunc("cMatrixf cScript_GetGlobalArgMatrix(int alIdx)", &Gen<&GetArgMatrix>);
  RegFunc("cColor cScript_GetGlobalArgColor(int alIdx)", &Gen<&GetArgColor>);
  RegFunc("void cScript_SetGlobalReturnString(const tString &in asVar)", &Gen<&SetReturnString>);
  RegFunc("void cScript_SetGlobalReturnBool(bool abX)", &Gen<&SetReturnBool>);
  RegFunc("void cScript_SetGlobalReturnInt(int alX)", &Gen<&SetReturnInt>);
  RegFunc("void cScript_SetGlobalReturnID(tID alX)", &Gen<&SetReturnID>);
  RegFunc("void cScript_SetGlobalReturnFloat(float afX)", &Gen<&SetReturnFloat>);
  RegFunc("void cScript_SetGlobalReturnMatrix(const cMatrixf&in a_mtxX)", &Gen<&SetReturnMatrix>);
  RegFunc("void cScript_SetGlobalReturnColor(const cColor&in aX)", &Gen<&SetReturnColor>);
  RegFunc("const tString& cScript_GetGlobalReturnString()", &Gen<&GetReturnString>);
  RegFunc("bool cScript_GetGlobalReturnBool()", &Gen<&GetReturnBool>);
  RegFunc("int cScript_GetGlobalReturnInt()", &Gen<&GetReturnInt>);
  RegFunc("tID cScript_GetGlobalReturnID()", &Gen<&GetReturnID>);
  RegFunc("float cScript_GetGlobalReturnFloat()", &Gen<&GetReturnFloat>);
  RegFunc("cMatrixf cScript_GetGlobalReturnMatrix()", &Gen<&GetReturnMatrix>);
  RegFunc("cColor cScript_GetGlobalReturnColor()", &Gen<&GetReturnColor>);
  RegFunc("void cScript_SetGlobalVarVector2f(const tString &in asName, const cVector2f&in avX)", &Gen<&SetVarVec2>);
  RegFunc("void cScript_SetGlobalVarVector3f(const tString &in asName, const cVector3f&in avX)", &Gen<&SetVarVec3>);
  RegFunc("cVector2f cScript_GetGlobalVarVector2f(const tString &in asName)", &Gen<&GetVarVec2>);
  RegFunc("cVector3f cScript_GetGlobalVarVector3f(const tString &in asName)", &Gen<&GetVarVec3>);
  RegFunc("void cScript_SetGlobalArgVector2f(int alIdx, const cVector2f&in avX)", &Gen<&SetArgVec2>);
  RegFunc("void cScript_SetGlobalArgVector3f(int alIdx, const cVector3f&in avX)", &Gen<&SetArgVec3>);
  RegFunc("cVector2f cScript_GetGlobalArgVector2f(int alIdx)", &Gen<&GetArgVec2>);
  RegFunc("cVector3f cScript_GetGlobalArgVector3f(int alIdx)", &Gen<&GetArgVec3>);
  RegFunc("void cScript_SetGlobalReturnVector2f(const cVector2f&in avX)", &Gen<&SetReturnVec2>);
  RegFunc("void cScript_SetGlobalReturnVector3f(const cVector3f&in avX)", &Gen<&SetReturnVec3>);
  RegFunc("cVector2f cScript_GetGlobalReturnVector2f()", &Gen<&GetReturnVec2>);
  RegFunc("cVector3f cScript_GetGlobalReturnVector3f()", &Gen<&GetReturnVec3>);

  RegFunc("const tString& cLux_GetMainMenuFile()", &Gen<&GetMainMenuFile>);
  RegFunc("void cLux_StartMap(const tString&in asFile)", &Gen<&StartMap>);
  RegFunc("void cLux_StartNewGame()", &Gen<&StartNewGame>);
  RegFunc("bool cLux_GetSupportExplorationMode()", &Gen<&GetSupportExplorationMode>);
  RegFunc("bool cLux_GetExplorationModeActive()", &Gen<&GetExplorationMode>);
  RegFunc("void cLux_SetExplorationModeActive(bool abX)", &Gen<&SetExplorationMode>);
  RegFunc("cConfigFile@ cLux_GetUserConfig()", &Gen<&GetUserConfig>);
  RegFunc("cConfigFile@ cLux_GetKeyConfig()", &Gen<&GetKeyConfig>);
  RegFunc("cConfigFile@ cLux_GetGameConfig()", &Gen<&GetGameConfig>);
  RegFunc("bool cLux_ApplyUserConfig()", &Gen<&ApplyUserConfig>);
  RegFunc("bool cLux_IsSuperSamplingProviderAvailable(const tString &in asProvider)", &Gen<&IsSuperSamplingProviderAvailable>);
  RegFunc("bool cLux_GetSaveConfigAtExit()", &Gen<&GetSaveConfigAtExit>);
  RegFunc("bool cLux_HasConfigLoadError(tString&out asError)", &Gen<&HasConfigLoadError>);
  RegFunc("void cLux_SetGamePaused(bool abX)", &Gen<&SetGamePaused>);
  RegFunc("bool cLux_GetGamePaused()", &Gen<&GetGamePaused>);
  RegFunc("cLuxMusicHandler@ cLux_GetMusicHandler()", &Gen<&GetMusicHandler>);
  RegMethod("cLuxMusicHandler",
            "void Play(const tString &in asFile, bool abLoop, float afVolume, float afFreq, float afVolumeFadeTime, "
            "float afFreqFadeTime, int alPrio, bool abResume, bool abSpecialEffect)",
            &GenObj<&MusicPlay>);
  RegMethod("cLuxMusicHandler", "void Stop(float afFadeTime, int alPrio)", &GenObj<&MusicStop>);
  RegFunc("bool cLux_PlayGuiSoundData( const tString&in asName, eSoundEntryType aDestType, float afVolMul, bool "
          "abSkipPreviousRandom)",
          &Gen<&PlayGuiSoundData>);
  RegFunc("void cLux_ChangeMap(const tString&in asMapName, const tString&in asStartPos, const tString&in "
          "asTransferArea, const tString&in asStartSound, const tString&in asEndSound)",
          &Gen<&ChangeMap>);
  RegFunc("cLuxEffectHandler@ cLux_GetEffectHandler()", &Gen<&GetEffectHandler>);
  RegMethod("cLuxEffectHandler", "void FadeIn(float afTime)", &GenObj<&EffectFadeIn>);
  RegMethod("cLuxEffectHandler", "void FadeOut(float afTime)", &GenObj<&EffectFadeOut>);
  RegMethod("cLuxEffectHandler", "bool IsFading()", &GenObj<&EffectIsFading>);
  RegMethod("cLuxEffectHandler", "float GetFadeAlpha()", &GenObj<&EffectGetFadeAlpha>);
  RegFunc("iScrUserModule_Interface@ cLux_GetUserModuleFromID(int alID)", &Gen<&GetUserModuleFromID>);
  RegFunc("iScrUserModule_Interface@ cLux_GetUserModuleFromName(const tString&in asName)", &Gen<&GetUserModuleFromName>);

  RegFunc("bool Entity_Exists(const tString &in asName)", &Gen<&EntityExists>);
  RegFunc("bool Entity_Exists(tID aID)", &Gen<&EntityExistsID>);
  RegFunc("void Entity_SetActive(const tString &in asName, bool abActive)", &Gen<&EntitySetActive>);
  RegFunc("bool Entity_IsActive(const tString &in asName)", &Gen<&EntityIsActive>);
  RegFunc("void Entity_SetInteractionDisabled(const tString &in asEntityName, bool abX)", &Gen<&EntitySetInteractionDisabled>);
  RegFunc("void Entity_SetPlayerInteractCallback(const tString &in asEntityName, const tString &in asCallback, bool abRemoveWhenInteracted)",
          &Gen<&EntitySetPlayerInteractCallback>);
  RegFunc("void Entity_SetPlayerLookAtCallback(const tString &in asEntityName, const tString &in asCallback, bool abRemoveWhenLookedAt = true, "
          "bool abCheckCenterOfScreen = true, bool abCheckRayIntersection = true, float afMaxDistance = -1, float afCallbackDelay = 0)",
          &Gen<&EntitySetPlayerLookAtCallback>);
  RegFunc("bool Entity_AddCollideCallback(const tString &in asParentName, const tString &in asChildName, const tString &in asFunction)",
          &Gen<&EntityAddCollideCallback>);
  RegFunc("void Entity_Destroy(const tString &in asName)", &Gen<&EntityDestroy>);
  RegFunc("void Entity_Preload(const tString &in asEntityFile)", &Gen<&EntityPreload>);
  RegFunc("void Entity_SetVarString(const tString&in asEntityName, const tString&in asVarName, const tString&in asX)", &Gen<&ESetVarString>);
  RegFunc("void Entity_SetVarBool(const tString&in asEntityName, const tString&in asVarName, bool abX)", &Gen<&ESetVarBool>);
  RegFunc("void Entity_SetVarInt(const tString&in asEntityName, const tString&in asVarName, int alX)", &Gen<&ESetVarInt>);
  RegFunc("void Entity_SetVarFloat(const tString&in asEntityName, const tString&in asVarName, float afX)", &Gen<&ESetVarFloat>);
  RegFunc("void Entity_SetVarColor(const tString&in asEntityName, const tString&in asVarName, const cColor&in aX)", &Gen<&ESetVarColor>);
  RegFunc("void Entity_IncVarInt(const tString&in asEntityName, const tString&in asVarName, int alX)", &Gen<&EIncVarInt>);
  RegFunc("void Entity_IncVarFloat(const tString&in asEntityName, const tString&in asVarName, float afX)", &Gen<&EIncVarFloat>);
  RegFunc("tString Entity_GetVarString(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarString>);
  RegFunc("bool Entity_GetVarBool(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarBool>);
  RegFunc("int Entity_GetVarInt(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarInt>);
  RegFunc("float Entity_GetVarFloat(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarFloat>);
  // Energy sources (WAU flowers) have no native type here: the value is kept as an entity var.
  RegFunc("void EnergySource_SetEnergy(const tString &in asName, float afX)", &Gen<&EnergySourceSetEnergy>);
  RegFunc("cColor Entity_GetVarColor(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarColor>);

  RegMethod("cLuxMap", "iLuxEntity@ GetEntityByName(const tString&in asName, eLuxEntityType aType=eLuxEntityType_LastEnum, const tString&in asClassName=\"\")",
            &GenObj<&MapGetEntityByName>);
  RegMethod("cLuxMap", "iLuxEntity@ GetEntityByID(tID alID, eLuxEntityType aType=eLuxEntityType_LastEnum, const tString&in asClassName=\"\")",
            &GenObj<&MapGetEntityByID>);
  RegMethod("cLuxMap", "tID GetEntityIDByName(const tString&in asName, eLuxEntityType aType=eLuxEntityType_LastEnum, const tString&in asClassName=\"\")",
            &GenObj<&MapGetEntityIDByName>);
  RegMethod("cLuxMap", "bool EntityExists(iLuxEntity @apEntity)", &GenObj<&MapEntityExists>);
  RegMethod("cLuxMap", "float GetTimerTime(const tString&in asName)", &GenObj<&MapGetTimerTime>);
  RegFunc("cLuxAgent@ cLux_ToAgent(iLuxEntity @apEntity)", &Gen<&ToAgent>);
  RegMethod("cLuxAgent", "void SetSensesActive(bool abX)", &GenObj<&SetAgentSenses>);
  RegMethod("cLuxAgent", "bool GetSensesActive()", &GenObj<&GetAgentSenses>);
  RegMethod("cLuxMap", "bool GetEntityArray(const tString&in asName, eLuxEntityType aType, const tString&in asClassName, array<iLuxEntity@> &inout avOutEntities)",
            &MapGetEntityArray);
  RegMethod("cLuxMap", "bool GetEntityArrayID(const tString&in asName, eLuxEntityType aType, const tString&in asClassName, array<tID> &inout avOutEntities)",
            &MapGetEntityArrayID);

  RegFunc("bool cScript_RunGlobalFunc(const tString&in asObjName, const tString&in asClassName, const tString&in asFuncName)",
          &Gen<&RunGlobalFunc>);
  RegMethod("cLuxPlayer", "cLuxMoveState@ GetCurrentMoveState()", &GenObj<&PlayerGetCurrentMoveState>);
  RegMethod("cLuxPlayerState", "const tString& GetName()", &GenObj<&PlayerStateGetName>);
  RegMethod("cLuxPlayerState", "int GetId()", &GenObj<&PlayerStateGetId>);
  RegMethod("cLuxMoveState", "const tString& GetName()", &GenObj<&MoveStateGetName>);
  RegMethod("cLuxMoveState", "int GetId()", &GenObj<&MoveStateGetId>);
  RegMethod("cLuxMoveState", "void SetAutoUpdateSpeedSettings(bool abX)", &GenObj<&MoveStateSetAutoUpdateSpeedSettings>);
  RegFunc("bool cInput_IsTriggered(int alId)", &Gen<&InputIsTriggered>);
  RegFunc("bool cInput_WasTriggered(int alId)", &Gen<&InputWasTriggered>);
  RegFunc("bool cInput_BecameTriggered(int alId)", &Gen<&InputBecameTriggered>);

  RegMethod("iLuxEntity", "const tID& GetID()", &GenObj<&EntityGetID>);
  RegMethod("iLuxEntity", "eLuxEntityType GetEntityType()", &GenObj<&EntityGetType>);
  RegMethod("iLuxEntity", "cLuxMap@ GetMap()", &GenObj<&EntityGetMap>);
  for (const char *type : {"cLuxArea", "cLuxProp", "cLuxCritter", "cLuxAgent"}) {
    RegMethod(type, "const tID& GetID()", &GenObj<&EntityGetID>);
    RegMethod(type, "eLuxEntityType GetEntityType()", &GenObj<&EntityGetType>);
    RegMethod(type, "cLuxMap@ GetMap()", &GenObj<&EntityGetMap>);
  }
  RegisterGameplayPhysicsFunctions(engine);
  RegisterTimers();
  RegisterForceFieldFunctions(engine);
  RegisterPostEffectFunctions(engine);
  RegisterSoundFunctions(engine);
  RegisterWorldFxFunctions(engine);
  RegisterMapCallFunctions(engine);
}

} // namespace hpl3script
