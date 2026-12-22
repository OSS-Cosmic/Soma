#include "Hpl3ScriptApi.h"
#include "engine/Engine.h"
#include "LuxBase.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "scene/ForceField.h"
#include "scene/World.h"
namespace hpl3script {
using namespace hpl;
namespace {
// Needs the game's current map, so it cannot live in cForceField::Reflect.
cForceField *GlobalID(uint64_t id) {
  auto map = Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler
                 ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()
                 : nullptr;
  return map && map->GetWorld() ? map->GetWorld()->GetForceFieldFromID(id)
                                : nullptr;
}
} // namespace
// Engine-side bindings live in cForceField/cForceFieldIterator/cWorld::Reflect.
void RegisterForceFieldFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("cForceField@ cLux_ID_ForceField(tID aID)", &Gen<&GlobalID>);
}
} // namespace hpl3script
