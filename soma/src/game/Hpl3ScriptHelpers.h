#pragma once

// Shared by the script binding files; not part of the engine-facing
// Hpl3ScriptApi.h.

#include "LuxBase.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxProp_Script.h"
#include "impl/ScriptMathTypes.h"

#include <string>
#include <vector>

namespace hpl3script {

inline cLuxMap *CurrentMap() {
  cLuxBase *base = hpl::Interface<cLuxBase>::Get();
  return base && base->mpMapHandler ? base->mpMapHandler->GetCurrentMap() : nullptr;
}

// Scripted agents have prop storage but expose the HPL3 agent type.
inline cLuxProp_Script *ScriptAgent(iLuxEntity *entity) {
  auto *prop = dynamic_cast<cLuxProp_Script *>(entity);
  return prop && prop->GetAgentCharBody() ? prop : nullptr;
}

// Does the name contain the parts of a '*' pattern in order (see Hpl3ScriptEntity.cpp)?
inline bool WildcardMatch(const hpl::tString &asName, const hpl::tStringVec &avParts, bool abAnchorStart) {
  size_t pos = 0;
  bool first = true;
  for (const hpl::tString &part : avParts) {
    if (part.empty()) continue;
    size_t found = asName.find(part, pos);
    if (found == tString::npos) return false;
    if (first && abAnchorStart && found != 0) return false;
    first = false;
    pos = found + part.size();
  }
  return true;
}

// _Entity_GetArrayByName with any entity type: wildcards or a case-insensitive name.
std::vector<iLuxEntity *> Entities(const hpl::tString &asName, const char *asFunc);
// The props among them.
std::vector<iLuxProp *> Props(const hpl::tString &asName, const char *asFunc);

// One entity by name; "player" gives the player's entity. Logs an error if there is none.
iLuxEntity *FindEntity(const hpl::tString &asName, const char *asFunc);

// Transform and position of an entity as scripts see them (LuxEntityReflect.cpp).
hpl::cMatrixf EntityMatrix(iLuxEntity *e);
hpl::cVector3f EntityPosition(iLuxEntity *e);

// Run a prop script's _Global_ function on one prop, or on every match (Hpl3ScriptProps.cpp).
bool RunPropGlobal(const std::string &asName, const char *asClass, const char *asFunc, const char *asCaller);
bool RunPropGlobalAll(const std::string &asName, const char *asClass, const char *asFunc, const char *asCaller);

// One cScript_ global or entity variable; every type has its own slot.
struct ScriptValue {
  std::string s;
  float f = 0;
  int i = 0;
  bool b = false;
  hpl::script::tID id;
  hpl::script::ScriptMatrix m;
  hpl::cColor c;
  hpl::cVector2f v2 = hpl::cVector2f(0);
  hpl::cVector3f v3 = hpl::cVector3f(0);
};

// Variable asVar of the entity named asEntity; shared by the Entity_*Var* globals
// and the iLuxEntity methods (Hpl3ScriptEntity.cpp). The reference stays valid.
ScriptValue &EntityVar(const std::string &asEntity, const std::string &asVar);

// Stores an entity's UserVar from the map file. As in retail, scripts read it as
// the variable named "", as a string or converted to another type.
void SetEntityUserVar(const std::string &asEntity, const std::string &asValue);

// Everything in the entity and cScript_ variable stores, for save files.
using tScriptValueMap = std::map<std::string, ScriptValue>;
std::map<std::string, tScriptValueMap> &AllEntityVars();
tScriptValueMap &AllGlobalVars();
// The socket attachment component of an entity, created if it has none.
void AddSocketAttachment(iLuxEntity *e);
void ReflectPropScriptCalls(hpl::IReflection& context); // LuxMapReflect.cpp
// Same as iLuxEntity::AttachToSocket in scripts; false when the parent has no such socket.
bool AttachEntityToSocket(iLuxEntity *e, iLuxEntity *apParent, const tString &asSocket, bool abUseRotation, bool abSnapToParent,
                          bool abLocked);
// These do nothing for an entity without a socket attachment.
void RemoveSocketAttachment(iLuxEntity *e);
void UpdateSocketAttachment(iLuxEntity *e);

// Ray queries whose result reaches the entity's script callback after the map
// update (Hpl3ScriptGameplayPhysics.cpp).
void QueueMapClosestBody(cLuxMap *map, const std::string &callback, const hpl::cVector3f &start, const hpl::cVector3f &dir,
                         float length);
void QueueClosestBody(iLuxEntity *e, const std::string &callback, const hpl::cVector3f &start, const hpl::cVector3f &dir,
                      float length);
// Distance straight down from start to what characters collide with.
bool GroundRay(const hpl::cVector3f &start, float length, bool dynamic, float &distance);
void QueueClosestCharCollider(iLuxEntity *e, const std::string &callback, const hpl::cVector3f &start,
                              const hpl::cVector3f &dir, float length, bool dynamic);

} // namespace hpl3script
