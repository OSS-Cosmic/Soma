// HPL3 script API: hand-written game bindings onto the Amnesia Lux game.
//
// SOMA's scripts reach the game in two ways: global functions (cLux_*,
// cScript_*, Entity_*, ...) and methods on engine objects (cLuxMap, cWorld,
// cSoundEntity, ...). Methods whose C++ class and signature match are bound
// automatically (kAutoBindings); this file covers what needs translation:
// entity lookup by HPL3 enum / tID, script globals, entity variables,
// callbacks, and the '#include' resolver.

#include "Hpl3ScriptApi.h"
#include "impl/ScriptBind.h"

#include <scriptarray.h>

#include <map>
#include <string>
#include <vector>

#include "LuxBase.h"
#include "LuxDebugHandler.h"
#include "LuxEntity.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxPlayer.h"
#include "LuxScriptHandler.h"
#include "LuxScriptInput.h"
#include "LuxScriptObject.h"
#include "LuxScriptPlayerState.h"
#include "LuxUserModule.h"

#include "impl/SqScript.h"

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

cLuxMap *CurrentMap() { return gpBase && gpBase->mpMapHandler ? gpBase->mpMapHandler->GetCurrentMap() : nullptr; }
iLuxEntity *EntityByName(const std::string &s) { return CurrentMap() ? Hpl3ScriptAccess::GetEntity(s) : nullptr; }

// HPL3 eLuxEntityType: Prop, Area, LiquidArea, ReverbArea, Critter, Agent, Player, LastEnum.
// '*' matches any run of characters, '?' one character.
bool WildcardMatch(const char *p, const char *s) {
  if (*p == 0) return *s == 0;
  if (*p == '*') return WildcardMatch(p + 1, s) || (*s && WildcardMatch(p, s + 1));
  return *s && (*p == '?' || *p == *s) && WildcardMatch(p + 1, s + 1);
}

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
  Log("[script] %s\n", s.c_str());
  if (gpBase && gpBase->mpDebugHandler) gpBase->mpDebugHandler->AddMessage(cString::To16Char(s), abCheck);
}
void AddDebugMessage1(const std::string &s) { AddDebugMessage(s, false); }
void AddTodoMessage(const std::string &s, bool abCheck) { AddDebugMessage("TODO: " + s, abCheck); }
void AddTodoMessage1(const std::string &s) { AddTodoMessage(s, false); }
bool ScriptDebugOn() { return gpBase && gpBase->mpDebugHandler && gpBase->mpDebugHandler->GetScriptDebugOn(); }
cLuxMap *GetCurrentMap() { return CurrentMap(); }
cLuxPlayer *GetPlayer() { return gpBase ? gpBase->mpPlayer : nullptr; }
// Retail cGlobalScriptFuncs::GetMainMenuFile returns <MainMenu File> from
// main_init.cfg; StartMap is a scripted map change to it (MenuHandler's
// "exit to main menu").
const std::string &GetMainMenuFile() {
  static const std::string sEmpty;
  return gpBase ? gpBase->GetMainMenuFile() : sEmpty;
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
  if (gpBase && gpBase->mpMapHandler && asFile.empty() == false)
    gpBase->mpMapHandler->ChangeMap(asFile, "", "", "");
}
bool IsChangingMap() { return false; }
void ScriptError(const std::string &s) { Error("[script] %s\n", s.c_str()); }
void ScriptWarning(const std::string &s) { Warning("[script] %s\n", s.c_str()); }
void ScriptLog(const std::string &s) { Log("[script] %s\n", s.c_str()); }

// ------------------------------------------------------------------ cScript_ globals

struct Value {
  std::string s;
  float f = 0;
  int i = 0;
  bool b = false;
  tID id;
  ScriptMatrix m;
  cColor c;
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
void EntitySetInteractionDisabled(const std::string &s, bool b) {
  if (CurrentMap()) Hpl3ScriptAccess::SetEntityInteractionDisabled(s, b);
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

iLuxEntity *MapGetEntityByName(cLuxMap *m, const std::string &n, int type, const std::string &) {
  return IsNullObject(m) ? nullptr : m->GetEntityByName(n, ToAmnesiaType(type));
}
iLuxEntity *MapGetEntityByID(cLuxMap *m, tID id, int type, const std::string &) {
  if (IsNullObject(m) || !id.IsValid()) return nullptr;
  return m->GetEntityByID((int)id.mlValue, ToAmnesiaType(type));
}
tID MapGetEntityIDByName(cLuxMap *m, const std::string &n, int type, const std::string &) {
  iLuxEntity *e = IsNullObject(m) ? nullptr : m->GetEntityByName(n, ToAmnesiaType(type));
  return e ? tID((uint64_t)e->GetID()) : tID();
}
bool MapEntityExists(cLuxMap *m, iLuxEntity *e) { return !IsNullObject(m) && e && m->EntityExists(e); }
float MapGetTimerTime(cLuxMap *m, const std::string &n) {
  cLuxEventTimer *t = IsNullObject(m) ? nullptr : m->GetTimer(n);
  return t ? t->mfCount : 0.0f;
}
void MapGetEntityArray(asIScriptGeneric *g) {
  auto *m = static_cast<cLuxMap *>(g->GetObject());
  const std::string &name = **static_cast<std::string **>(g->GetAddressOfArg(0));
  int type = *static_cast<int *>(g->GetAddressOfArg(1));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(3));
  bool found = false;
  if (!IsNullObject(m) && out) {
    // HPL3 matches names with wildcards ('*'); Amnesia entity names are exact.
    tLuxEntityList &lst = m->GetEntityList();
    for (iLuxEntity *e : lst) {
      if (type != 7 && e->GetEntityType() != ToAmnesiaType(type)) continue;
      if (!WildcardMatch(name.c_str(), e->GetName().c_str())) continue;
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
int EntityGetType(iLuxEntity *e) { return IsNullObject(e) ? 7 : ToHpl3Type(e->GetEntityType()); }
cLuxMap *EntityGetMap(iLuxEntity *) { return CurrentMap(); }

// ------------------------------------------------------------------ cString_ helpers with arrays

void StringGetStringVec(asIScriptGeneric *g) {
  const std::string &s = **static_cast<std::string **>(g->GetAddressOfArg(0));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  const std::string *sep = *static_cast<std::string **>(g->GetAddressOfArg(2));
  tStringVec v;
  tString sSep = sep ? *sep : tString(" ");
  cString::GetStringVec(s, v, &sSep);
  if (out)
    for (auto &x : v) out->InsertLast(&x);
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
  return l >= 0 && gpBase && gpBase->mpEngine->GetInput()->IsTriggerd(l);
}
bool InputWasTriggered(int id) {
  int l = hpl3input::ScriptActionToLuxAction(id);
  return l >= 0 && gpBase && gpBase->mpEngine->GetInput()->WasTriggerd(l);
}
bool InputBecameTriggered(int id) {
  int l = hpl3input::ScriptActionToLuxAction(id);
  return l >= 0 && gpBase && gpBase->mpEngine->GetInput()->BecameTriggerd(l);
}

// ------------------------------------------------------------------ includes

tString GameIncludeResolver(const tString &asInclude, const tString &) {
  if (!gpBase || !gpBase->mpEngine) return "";
  // HPL3 finds includes by file name anywhere in the resource directories.
  tWString sPath = gpBase->mpEngine->GetResources()->GetFileSearcher()->GetFilePath(cString::GetFileName(asInclude));
  return cString::To8Char(sPath);
}

} // namespace

void InstallGameIncludeResolver() { cSqScript::SetIncludeResolver(GameIncludeResolver); }

void RegisterMathFunctions(asIScriptEngine *) {
  RegFunc("void cString_GetStringVec(const tString&in asData, array<tString>&inout avVec, const tString&in asSeparator)",
          &StringGetStringVec);
}

void RegisterGameFunctions(asIScriptEngine *engine) {
  RegisterImGuiFunctions(engine);
  RegFunc("void cLux_AddDebugMessage(const tString&in asText, bool abCheckForDuplicates)", &Gen<&AddDebugMessage>);
  RegFunc("void cLux_AddDebugMessage(const tString&in asText)", &Gen<&AddDebugMessage1>);
  RegFunc("void cLux_AddTodoMessage(const tString&in asText, bool abCheckForDuplicates)", &Gen<&AddTodoMessage>);
  RegFunc("void cLux_AddTodoMessage(const tString&in asText)", &Gen<&AddTodoMessage1>);
  RegFunc("bool cLux_ScriptDebugOn()", &Gen<&ScriptDebugOn>);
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

  RegFunc("const tString& cLux_GetMainMenuFile()", &Gen<&GetMainMenuFile>);
  RegFunc("void cLux_StartMap(const tString&in asFile)", &Gen<&StartMap>);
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
  RegFunc("cColor Entity_GetVarColor(const tString&in asEntityName, const tString&in asVarName)", &Gen<&EGetVarColor>);

  RegMethod("cLuxMap", "iLuxEntity@ GetEntityByName(const tString&in asName, eLuxEntityType aType=eLuxEntityType_LastEnum, const tString&in asClassName=\"\")",
            &GenObj<&MapGetEntityByName>);
  RegMethod("cLuxMap", "iLuxEntity@ GetEntityByID(tID alID, eLuxEntityType aType=eLuxEntityType_LastEnum, const tString&in asClassName=\"\")",
            &GenObj<&MapGetEntityByID>);
  RegMethod("cLuxMap", "tID GetEntityIDByName(const tString&in asName, eLuxEntityType aType=eLuxEntityType_LastEnum, const tString&in asClassName=\"\")",
            &GenObj<&MapGetEntityIDByName>);
  RegMethod("cLuxMap", "bool EntityExists(iLuxEntity @apEntity)", &GenObj<&MapEntityExists>);
  RegMethod("cLuxMap", "float GetTimerTime(const tString&in asName)", &GenObj<&MapGetTimerTime>);
  RegMethod("cLuxMap", "bool GetEntityArray(const tString&in asName, eLuxEntityType aType, const tString&in asClassName, array<iLuxEntity@> &inout avOutEntities)",
            &MapGetEntityArray);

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
}

} // namespace hpl3script
