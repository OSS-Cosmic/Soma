// HPL3 script API: cLuxMap methods.

#include "LuxMap.h"

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptHelpers.h"
#include "LuxArea.h"
#include "LuxCritter.h"
#include "LuxEntityComponent.h"
#include "LuxEntityScript.h"
#include "LuxPlayer.h"
#include "LuxVoiceHandler.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "impl/SqScript.h"
#include "scene/World.h"
#include "scriptarray.h"
#include "system/Trace.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace hpl;

namespace hpl3script {
namespace {

// ------------------------------------------------------------------ entity lookup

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

bool MatchesEntityType(iLuxEntity *entity, int type) {
  if (!entity) return false;
  if (type == 7) return true;
  // Critters are props natively, but their own type to scripts.
  if (type == 0 || type == 4) { if (LuxToCritter(entity)) return type == 4; if (type == 4) return false; }
  if ((type == 0 || type == 5) && ScriptAgent(entity)) return type == 5;
  if (type == 1 || type == 2) {
    if (entity->GetEntityType() != eLuxEntityType_Area) return false;
    return (static_cast<iLuxArea *>(entity)->GetAreaType() == eLuxAreaType_Liquid) == (type == 2);
  }
  return entity->GetEntityType() == ToAmnesiaType(type);
}

iLuxEntity *FilterLookup(iLuxEntity *entity, int type, const std::string &cls) {
  // Keep the previous unrestricted lookup for types with no native mapping.
  if ((type == 4 || ToAmnesiaType(type) != eLuxEntityType_LastEnum) && !MatchesEntityType(entity, type)) return nullptr;
  return FilterClass(entity, cls);
}

iLuxEntity *MapGetEntityByName(cLuxMap *m, const std::string &n, int type, const std::string &cls) {
  if (IsPlayerName(n) && PlayerTypeOk(type) && cls.empty()) return PlayerProxy();
  auto *entity = m->GetEntityByName(n);
  return FilterLookup(entity, type, cls);
}
iLuxEntity *MapGetEntityByID(cLuxMap *m, tID id, int type, const std::string &cls) {
  if (!id.IsValid()) return nullptr;
  if (id.mlValue == (uint64_t)cLuxPlayerEntityProxy::kID) return PlayerTypeOk(type) ? PlayerProxy() : nullptr;
  auto *entity = m->GetEntityByID((int)id.mlValue);
  return FilterLookup(entity, type, cls);
}
tID MapGetEntityIDByName(cLuxMap *m, const std::string &n, int type, const std::string &) {
  if (IsPlayerName(n) && PlayerTypeOk(type)) return tID((uint64_t)cLuxPlayerEntityProxy::kID);
  iLuxEntity *e = MapGetEntityByName(m, n, type, "");
  return e ? tID((uint64_t)e->GetID()) : tID();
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

// Timers whose name fits a '*' pattern.
void MapGetTimersNamed(asIScriptGeneric *g) {
  auto *m = static_cast<cLuxMap *>(g->GetObject());
  const std::string &pattern = **static_cast<std::string **>(g->GetAddressOfArg(0));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  bool found = false;
  if (!IsNullObject(m) && out) {
    out->Resize(0);
    for (const cLuxEventTimer *timer : m->GetTimers()) {
      if (timer->mbDestroyMe || !WildcardMatch(pattern.c_str(), timer->msName.c_str())) continue;
      std::string name = timer->msName;
      out->InsertLast(&name);
      found = true;
    }
  }
  g->SetReturnByte(found ? 1 : 0);
}

// Every component of one type in the map.
cLuxEntityComponentIterator *MapGetEntityComponentIterator(cLuxMap *m, int type) {
  std::vector<iLuxEntityComponent *> found;
  for (iLuxEntity *e : m->GetEntityList())
    for (iLuxEntityComponent *c : e->GetComponents())
      if (c->GetType() == type) found.push_back(c);
  return hplNew(cLuxEntityComponentIterator, (std::move(found)));
}

// ------------------------------------------------------------------ script calls
// ScriptPrepare / SetArg* / ScriptExecute / GetReturn*. Scripts use them to run
// callbacks named in level data, e.g. the camera animation node CallbackFunc in
// PlayerState_InteractiveCameraAnimation.hps.
//
// Retail ScriptPrepare(decl): a '$' in decl is removed and decl is looked up
// as a global function of the map module; otherwise it is a method of the map
// class instance. The call runs in its own context so it can be made from
// inside a running script.

asIScriptContext *gpPrepared = nullptr; // context of the last ScriptPrepare

void ReleasePrepared() {
  if (gpPrepared) gpPrepared->Release();
  gpPrepared = nullptr;
}

asIScriptFunction *FindMapFunction(cLuxMap *m, const std::string &asDecl, asIScriptObject **apObject) {
  *apObject = nullptr;
  if (m == nullptr) return nullptr;
  cSqScript *pScript = dynamic_cast<cSqScript *>(m->GetScript());
  if (pScript == nullptr || pScript->GetModule() == nullptr) return nullptr;

  std::string sDecl = asDecl;
  bool bGlobal = sDecl.find('$') != std::string::npos;
  sDecl.erase(std::remove(sDecl.begin(), sDecl.end(), '$'), sDecl.end());

  if (!bGlobal) {
    if (asIScriptObject *pObj = pScript->GetScriptObject()) {
      if (asIScriptFunction *f = pObj->GetObjectType()->GetMethodByDecl(sDecl.c_str())) {
        *apObject = pObj;
        return f;
      }
    }
  }
  return pScript->GetModule()->GetFunctionByDecl(sDecl.c_str());
}

bool PrepareCall(asIScriptFunction *f, asIScriptObject *pObj) {
  asIScriptContext *ctx = f->GetEngine()->CreateContext();
  if (ctx == nullptr) return false;
  if (ctx->Prepare(f) < 0) {
    ctx->Release();
    return false;
  }
  if (pObj) ctx->SetObject(pObj);
  gpPrepared = ctx;
  return true;
}
bool MapScriptPrepare(cLuxMap *m, const std::string &asDecl) {
  ReleasePrepared();
  asIScriptObject *pObj = nullptr;
  asIScriptFunction *f = FindMapFunction(m, asDecl, &pObj);
  if (f == nullptr) {
    HPL_Info("Game", "Map script callback not found: '%s'", asDecl.c_str());
    return false;
  }
  return PrepareCall(f, pObj);
}
bool MapScriptPrepareFast(cLuxMap *m, const std::string &asDecl, int) { return MapScriptPrepare(m, asDecl); }

bool MapScriptMethodExists(cLuxMap *m, const std::string &asDecl) {
  asIScriptObject *pObj = nullptr;
  return FindMapFunction(m, asDecl, &pObj) != nullptr;
}
bool MapScriptMethodExistsFast(cLuxMap *m, const std::string &asDecl, int) { return MapScriptMethodExists(m, asDecl); }

// The same calls on a prop's own script class (tools in the player's hand).
asIScriptFunction *FindPropMethod(iLuxProp *p, const std::string &asDecl, asIScriptObject **apObject) {
  cLuxEntityScript *pScript = p ? p->GetScriptComponent() : nullptr;
  *apObject = pScript ? pScript->GetObject()->GetObject() : nullptr;
  return *apObject ? (*apObject)->GetObjectType()->GetMethodByDecl(asDecl.c_str()) : nullptr;
}
bool PropScriptPrepare(iLuxProp *p, const std::string &asDecl) {
  ReleasePrepared();
  asIScriptObject *pObj = nullptr;
  asIScriptFunction *f = FindPropMethod(p, asDecl, &pObj);
  return f && PrepareCall(f, pObj);
}
bool PropScriptPrepareFast(iLuxProp *p, const std::string &asDecl, int) { return PropScriptPrepare(p, asDecl); }
bool PropScriptMethodExists(iLuxProp *p, const std::string &asDecl) {
  asIScriptObject *pObj = nullptr;
  return FindPropMethod(p, asDecl, &pObj) != nullptr;
}
bool PropScriptMethodExistsFast(iLuxProp *p, const std::string &asDecl, int) { return PropScriptMethodExists(p, asDecl); }

bool MapScriptExecute(cLuxMap *m) {
  asIScriptContext *ctx = gpPrepared;
  if (ctx == nullptr) return false;
  int r = ctx->Execute();
  // A callback may have prepared calls of its own; the outer call's context
  // stays current so GetReturn* reads its result.
  if (gpPrepared != ctx) {
    ReleasePrepared();
    gpPrepared = ctx;
  }
  if (r == asEXECUTION_EXCEPTION) {
    asIScriptFunction *f = ctx->GetExceptionFunction();
    HPL_Error("Game", false, "Script exception in callback '%s' (map %s): %s", f ? f->GetDeclaration() : "",
          m ? m->GetName().c_str() : "", ctx->GetExceptionString() ? ctx->GetExceptionString() : "");
  }
  return r == asEXECUTION_FINISHED;
}

void MapSetArgBool(cLuxMap *, int i, bool x) { if (gpPrepared) gpPrepared->SetArgByte((asUINT)i, x ? 1 : 0); }
void MapSetArgInt(cLuxMap *, int i, int x) { if (gpPrepared) gpPrepared->SetArgDWord((asUINT)i, (asDWORD)x); }
void MapSetArgFloat(cLuxMap *, int i, float x) { if (gpPrepared) gpPrepared->SetArgFloat((asUINT)i, x); }
// SetArgObject copies the object into the context.
void MapSetArgString(cLuxMap *, int i, const std::string &x) { if (gpPrepared) gpPrepared->SetArgObject((asUINT)i, (void *)&x); }
void MapSetArgVec2f(cLuxMap *, int i, const cVector2f &x) { if (gpPrepared) gpPrepared->SetArgObject((asUINT)i, (void *)&x); }
void MapSetArgVec3f(cLuxMap *, int i, const cVector3f &x) { if (gpPrepared) gpPrepared->SetArgObject((asUINT)i, (void *)&x); }
void MapSetArgVec2l(cLuxMap *, int i, const cVector2l &x) { if (gpPrepared) gpPrepared->SetArgObject((asUINT)i, (void *)&x); }
void MapSetArgVec3l(cLuxMap *, int i, const cVector3l &x) { if (gpPrepared) gpPrepared->SetArgObject((asUINT)i, (void *)&x); }

bool MapGetReturnBool(cLuxMap *) { return gpPrepared && gpPrepared->GetReturnByte() != 0; }
int MapGetReturnInt(cLuxMap *) { return gpPrepared ? (int)gpPrepared->GetReturnDWord() : 0; }
float MapGetReturnFloat(cLuxMap *) { return gpPrepared ? gpPrepared->GetReturnFloat() : 0.0f; }
std::string MapGetReturnString(cLuxMap *) {
  if (gpPrepared == nullptr) return std::string();
  void *p = gpPrepared->GetReturnObject();
  return p ? *static_cast<std::string *>(p) : std::string();
}

} // namespace
} // namespace hpl3script

using namespace hpl3script;

void hpl3script::ReflectPropScriptCalls(IReflection& context) {
  auto prop = context.Existing<iLuxProp>("cLuxProp");
  prop.Adapter<&PropScriptPrepare>("bool ScriptPrepare(const tString&in asMethod)");
  prop.Adapter<&PropScriptPrepareFast>("bool ScriptPrepareFast(const tString&in asMethod, int alId)");
  prop.Adapter<&PropScriptMethodExists>("bool ScriptMethodExists(const tString&in asMethod)");
  prop.Adapter<&PropScriptMethodExistsFast>("bool ScriptMethodExistsFast(const tString&in asMethod, int alId)");
  prop.Adapter<[](iLuxProp *) { return MapScriptExecute(CurrentMap()); }>("bool ScriptExecute()");
  prop.Adapter<[](iLuxProp *, int i, bool x) { MapSetArgBool(nullptr, i, x); }>("void SetArgBool(int alArgNum, bool abVal)");
  prop.Adapter<[](iLuxProp *, int i, int x) { MapSetArgInt(nullptr, i, x); }>("void SetArgInt(int alArg, int alX)");
  prop.Adapter<[](iLuxProp *, int i, float x) { MapSetArgFloat(nullptr, i, x); }>("void SetArgFloat(int alArg, float afX)");
  prop.Adapter<[](iLuxProp *, int i, const std::string &x) { MapSetArgString(nullptr, i, x); }>("void SetArgString(int alArg, const tString &in asStr)");
  prop.Adapter<[](iLuxProp *) { return MapGetReturnBool(nullptr); }>("bool GetReturnBool()");
  prop.Adapter<[](iLuxProp *) { return MapGetReturnInt(nullptr); }>("int GetReturnInt()");
  prop.Adapter<[](iLuxProp *) { return MapGetReturnFloat(nullptr); }>("float GetReturnFloat()");
  prop.Adapter<[](iLuxProp *) { return MapGetReturnString(nullptr); }>("tString GetReturnString()");
}

void cLuxMap::Reflect(IReflection& context) {
  auto binding = context.Class<cLuxMap>("cLuxMap");
  binding.Method<&cLuxMap::BroadcastSoundHeardEvent>("void BroadcastSoundHeardEvent(const tString& in asName, const cVector3f&in avPosition, float afRadius, int alPrio, bool abPhysicsObject=false)");
  binding.Adapter<[](cLuxMap*, const tString& character, const tString& entity, float minDist, float maxDist, bool use3D,
                     float maxListen, float minFreq, float maxFreq, unsigned int flag) {
    if (Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpVoiceHandler)
      Interface<cLuxBase>::Get()->mpVoiceHandler->SetVoiceSource(character, entity, minDist, maxDist, use3D, maxListen, minFreq, maxFreq, (int)flag);
  }>("void SetVoiceSource(const tString &in asCharacter, const tString &in asEntityName, float afMinDistance, float afMaxDistance, bool abUse3D, float afMaxPlayerListeningRange, float afMinFreq = 22000, float afMaxFreq = 22000, uint aFrequencyFlag = 0)");
  binding.Adapter<[](cLuxMap* m){ return Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()==m && m->GetWorld() && m->GetWorld()->IsActive(); }>("bool IsActive()");
  binding.Adapter<[](cLuxMap *map, int type, const tString &name) -> iLuxEntityComponent* {
    if (auto *entity = map->GetEntityByName(name)) {
      for (auto *component : entity->GetComponents())
        if (component->GetType() == type) return component;
    }
    return nullptr;
  }>("iLuxEntityComponent@ GetEntityComponent(eLuxEntityComponentType aType, const tString&in asName)");
  binding.Method<&cLuxMap::GetWorld>("cWorld@ GetWorld()");
  binding.Method<&cLuxMap::GetPhysicsWorld>("iPhysicsWorld@ GetPhysicsWorld()");
  binding.Method<&cLuxMap::GetName>("const tString& GetName()");
  binding.Method<&cLuxMap::GetFileName>("const tString& GetFileName()");
  binding.Adapter<&hpl3script::QueueMapClosestBody>("void GetClosestBody(const tString&in asCallbackFunc, const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength)");
  binding.Method<&cLuxMap::Update>("void Update(float afTimeStep)");
  binding.Method<&cLuxMap::SetDisplayNameEntry>("void SetDisplayNameEntry(const tString&in asEntry)");
  binding.Method<&cLuxMap::GetDisplayNameEntry>("const tString& GetDisplayNameEntry()");
  binding.Method<&cLuxMap::GetMaxInteractDistance>("float GetMaxInteractDistance()");
  binding.Method<&cLuxMap::SetMaxInteractDistance>("void SetMaxInteractDistance(float afX)");
  binding.Adapter<[](cLuxMap* self, const std::string& a0, const std::string& a1, const script::ScriptMatrix& a2, const cVector3f& a3) -> void { self->CreateEntity(a0, a1, a2, a3); }>("void CreateEntity(const tString&in asName, const tString&in asFile, const cMatrixf&in a_mtxTransform, const cVector3f&in avScale)");
  binding.Method<&cLuxMap::GetTimeStamp>("int GetTimeStamp()");
  binding.Method<&cLuxMap::GetElapsedTime>("float GetElapsedTime(int alTimeStamp)");
  binding.Method<&cLuxMap::EntityWasDestroyed>("bool EntityWasDestroyed()");
  binding.Method<&cLuxMap::GetLatestEntity>("iLuxEntity@ GetLatestEntity()");
  binding.Method<&cLuxMap::GetIsUnderwater>("bool GetIsUnderwater()");
  binding.Method<&cLuxMap::GetCollideFlag>("uint GetCollideFlag(const tString&in asGroupName)");
  binding.Method<&cLuxMap::SetPlayerTerrainCollision>("void SetPlayerTerrainCollision(bool abX)");
  binding.Method<&cLuxMap::GetPlayerTerrainCollision>("bool GetPlayerTerrainCollision()");
  binding.Method<&cLuxMap::SetIsUnderwater>("void SetIsUnderwater(bool abX)");
  binding.Method<&cLuxMap::ResetLatestEntity>("void ResetLatestEntity()");
  binding.Method<&cLuxMap::AddTimer>("void AddTimer(const tString&in asName, float afTime, const tString&in asFunction)");
  binding.Generic("bool GetTimersNamed(const tString&in asPattern, array<tString> &inout avOutNames)", &MapGetTimersNamed);
  binding.Adapter<&MapGetEntityComponentIterator>("cLuxEntityComponentIterator@ GetEntityComponentIterator(eLuxEntityComponentType aType)");
  // The map runs its soundscape areas: it stands in for retail's handler.
  context.Function<[]() -> cLuxMap * { return CurrentMap(); }>("cLuxSoundscapeHandler@ cLux_GetSoundscapeHandler()");
  context.Existing<cLuxMap>("cLuxSoundscapeHandler").Method<&cLuxMap::GetCurrentSoundPrefix>("const tString& GetCurrentSoundPrefix()");
  binding.Method<&cLuxMap::RemoveTimer>("void RemoveTimer(const tString&in asName)");
  binding.Method<&cLuxMap::PlacePlayerAtStartPos>("void PlacePlayerAtStartPos(const tString&in asName)");
  binding.Method<&cLuxMap::AddDissolveEntity>("void AddDissolveEntity(cMeshEntity @apMeshEntity, float afTime)");
  binding.Method<&cLuxMap::IsDeletingAllWorldEntities>("bool IsDeletingAllWorldEntities()");
  binding.Method<&cLuxMap::PreloadEntity>("void PreloadEntity(const tString&in asFile)");
  binding.Adapter<[](cLuxMap*, const tString& asFile) { Interface<cLuxBase>::Get()->PreloadParticleSystem(asFile); }>("void PreloadParticleSystem(const tString&in asFile)");
  // Deferred: cLuxMap destroys queued entities after the update.
  binding.Adapter<[](cLuxMap* m, iLuxEntity* e) {
    if (!e) return false;
    m->DestroyEntity(e);
    return true;
  }>("bool DestroyEntity(iLuxEntity @apEntity)");

  // Entity lookup by HPL3 type and script class.
  binding.Adapter<&MapGetEntityByName>("iLuxEntity@ GetEntityByName(const tString&in asName, eLuxEntityType aType=eLuxEntityType_LastEnum, const tString&in asClassName=\"\")");
  binding.Adapter<&MapGetEntityByID>("iLuxEntity@ GetEntityByID(tID alID, eLuxEntityType aType=eLuxEntityType_LastEnum, const tString&in asClassName=\"\")");
  binding.Adapter<&MapGetEntityIDByName>("tID GetEntityIDByName(const tString&in asName, eLuxEntityType aType=eLuxEntityType_LastEnum, const tString&in asClassName=\"\")");
  binding.Adapter<[](cLuxMap* m, iLuxEntity* e) { return e && m->EntityExists(e); }>("bool EntityExists(iLuxEntity @apEntity)");
  binding.Generic("bool GetEntityArray(const tString&in asName, eLuxEntityType aType, const tString&in asClassName, array<iLuxEntity@> &inout avOutEntities)", &MapGetEntityArray);
  binding.Generic("bool GetEntityArrayID(const tString&in asName, eLuxEntityType aType, const tString&in asClassName, array<tID> &inout avOutEntities)", &MapGetEntityArrayID);

  binding.Adapter<[](cLuxMap* m, const tString& name) {
    cLuxEventTimer* timer = m->GetTimer(name);
    return timer ? timer->mfCount : 0.0f;
  }>("float GetTimerTime(const tString&in asName)");
  binding.Adapter<[](cLuxMap* m, const std::string& name, const std::string& x) {
    if (cLuxEventTimer* timer = m->GetTimerForUserVar(name)) timer->msUserVar = x;
  }>("void SetTimerUserVarString(const tString&in asName, const tString&in asX)");
  binding.Adapter<[](cLuxMap* m, const std::string& name, float x) {
    if (cLuxEventTimer* timer = m->GetTimerForUserVar(name)) timer->mfUserVar = x;
  }>("void SetTimerUserVarFloat(const tString&in asName, float afX)");
  binding.Adapter<[](cLuxMap* m, const std::string& name, int x) {
    if (cLuxEventTimer* timer = m->GetTimerForUserVar(name)) timer->mlUserVar = x;
  }>("void SetTimerUserVarInt(const tString&in asName, int alX)");
  binding.Adapter<[](cLuxMap* m, const std::string& name) -> const std::string& {
    static const std::string kNone;
    cLuxEventTimer* timer = m->GetTimerForUserVar(name);
    return timer ? timer->msUserVar : kNone;
  }>("const tString& GetTimerUserVarString(const tString&in asName)");
  binding.Adapter<[](cLuxMap* m, const std::string& name) {
    cLuxEventTimer* timer = m->GetTimerForUserVar(name);
    return timer ? timer->mfUserVar : 0.0f;
  }>("float GetTimerUserVarFloat(const tString&in asName)");
  binding.Adapter<[](cLuxMap* m, const std::string& name) {
    cLuxEventTimer* timer = m->GetTimerForUserVar(name);
    return timer ? timer->mlUserVar : 0;
  }>("int GetTimerUserVarInt(const tString&in asName)");
  binding.Adapter<[](cLuxMap* m, const std::string& name, float x) {
    cLuxEventTimer* timer = m->GetTimerForUserVar(name);
    return timer ? timer->mfUserVar += x : 0.0f;
  }>("float IncTimerUserVarFloat(const tString&in asName, float afX)");
  binding.Adapter<[](cLuxMap* m, const std::string& name, int x) {
    cLuxEventTimer* timer = m->GetTimerForUserVar(name);
    return timer ? timer->mlUserVar += x : 0;
  }>("int IncTimerUserVarInt(const tString&in asName, int alX)");
  binding.Method<&cLuxMap::RestartCurrentTimer>("void RestartCurrentTimer(float afNewTime=-1)");
  binding.Method<&cLuxMap::SetTimerPaused>("void SetTimerPaused(const tString&in asName, bool abX)");

  // iScriptUserClassInterface.
  binding.Adapter<&MapScriptPrepare>("bool ScriptPrepare(const tString&in asMethod)");
  binding.Adapter<&MapScriptPrepareFast>("bool ScriptPrepareFast(const tString&in asMethod, int alId)");
  binding.Adapter<&MapScriptExecute>("bool ScriptExecute()");
  binding.Adapter<&MapScriptMethodExists>("bool ScriptMethodExists(const tString&in asMethod)");
  binding.Adapter<&MapScriptMethodExistsFast>("bool ScriptMethodExistsFast(const tString&in asMethod, int alId)");
  binding.Adapter<&MapSetArgBool>("void SetArgBool(int alArgNum, bool abVal)");
  binding.Adapter<&MapSetArgInt>("void SetArgInt(int alArg, int alX)");
  binding.Adapter<&MapSetArgFloat>("void SetArgFloat(int alArg, float afX)");
  binding.Adapter<&MapSetArgString>("void SetArgString(int alArg, const tString &in asStr)");
  binding.Adapter<&MapSetArgVec2f>("void SetArgVector2f(int alArg, const cVector2f &in avX)");
  binding.Adapter<&MapSetArgVec3f>("void SetArgVector3f(int alArg, const cVector3f &in avX)");
  binding.Adapter<&MapSetArgVec2l>("void SetArgVector2l(int alArg, const cVector2l &in avX)");
  binding.Adapter<&MapSetArgVec3l>("void SetArgVector3l(int alArg, const cVector3l &in avX)");
  binding.Adapter<&MapGetReturnBool>("bool GetReturnBool()");
  binding.Adapter<&MapGetReturnInt>("int GetReturnInt()");
  binding.Adapter<&MapGetReturnFloat>("float GetReturnFloat()");
  binding.Adapter<&MapGetReturnString>("tString GetReturnString()");
}
