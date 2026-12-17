#include "Hpl3ScriptApi.h"
#include "LuxBase.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "scene/ForceField.h"
#include "scene/World.h"
namespace hpl3script {
using namespace hpl;
namespace {
cForceField *Create(cWorld *w, const std::string &n, bool r, bool s) {
  return w ? w->CreateForceField(n, r, s) : nullptr;
}
// The script tID is a value type; native uint64_t methods do not satisfy
// the generated binding's convertible_to<tID> check (its constructor is
// explicit).
tID FieldID(cForceField *field) { return field ? tID(field->GetID()) : tID(); }
tID CreateID(cWorld *w, const std::string &n, bool r, bool s) {
  return w ? tID(w->CreateForceFieldID(n, r, s)) : tID();
}
cForceField *Find(cWorld *w, const std::string &n) {
  return w ? w->GetForceField(n) : nullptr;
}
cForceField *FindID(cWorld *w, tID id) {
  return w ? w->GetForceFieldFromID(id.mlValue) : nullptr;
}
cForceField *GlobalID(uint64_t id) {
  auto map = gpBase && gpBase->mpMapHandler
                 ? gpBase->mpMapHandler->GetCurrentMap()
                 : nullptr;
  return map && map->GetWorld() ? map->GetWorld()->GetForceFieldFromID(id)
                                : nullptr;
}
cForceFieldIterator *Iterator(cWorld *w) {
  return w ? w->GetForceFieldIteratorScript() : nullptr;
}
void IteratorAddRef(cForceFieldIterator *i) { i->AddRef(); }
void IteratorRelease(cForceFieldIterator *i) { i->Release(); }
iEntity3D *EntityID(cWorld *w, tID id) {
  return w ? w->GetEntityFromID(id.mlValue) : nullptr;
}
tID SetID(cWorld *w, iEntity3D *e, tID id) {
  return tID(w ? w->SetEntityID(e, id.mlValue) : UINT64_MAX);
}
tID SetIDParts(cWorld *w, iEntity3D *e, int space, unsigned location,
               unsigned inner) {
  return tID(w ? w->SetEntityID(e, space, location, inner) : UINT64_MAX);
}
int GetSpace(cWorld *w) { return w ? w->GetCurrentIDSpace() : 0; }
void SetSpace(cWorld *w, int space) {
  if (w)
    w->SetCurrentIDSpace(space);
}
cForceField *ToField(iEntity3D *e) {
  return IsNullObject(e) ? nullptr : dynamic_cast<cForceField *>(e);
}
int FieldEntityType(cForceField *) { return 11; }
int FieldRenderType(cForceField *) { return 9; }
void Destroy(cWorld *w, cForceField *f) {
  if (w)
    w->DestroyForceField(f);
}
} // namespace
void RegisterForceFieldFunctions(asIScriptEngine *) {
  RegMethod("cForceField", "tID GetID()", &GenObj<&FieldID>);
  RegMethod("cWorld",
            "tID CreateForceFieldID(const tString&in asName, bool "
            "abAutoRemove, bool abStatic)",
            &GenObj<&CreateID>);
  RegMethod("cForceField", "eEntityType GetEntityType()",
            &GenObj<&FieldEntityType>);
  RegMethod("cForceField", "eRenderableType GetRenderType()",
            &GenObj<&FieldRenderType>);
  RegBehave("cForceFieldIterator", asBEHAVE_ADDREF, "void f()",
            &GenObj<&IteratorAddRef>);
  RegBehave("cForceFieldIterator", asBEHAVE_RELEASE, "void f()",
            &GenObj<&IteratorRelease>);
  RegMethod("cWorld", "iEntity3D@ GetEntityFromID(tID aID)",
            &GenObj<&EntityID>);
  RegMethod("cWorld", "tID SetEntityID(iEntity3D@ apEntity, tID alID)",
            &GenObj<&SetID>);
  RegMethod("cWorld",
            "tID SetEntityID(iEntity3D@ apEntity, eIDSpace aSpace, uint "
            "alLocation, uint alInner)",
            &GenObj<&SetIDParts>);
  RegMethod("cWorld", "eIDSpace GetCurrentIDSpace()", &GenObj<&GetSpace>);
  RegMethod("cWorld", "void SetCurrentIDSpace(eIDSpace aSpace)",
            &GenObj<&SetSpace>);
  RegFunc("cForceField@ cScene_ToForceField(iEntity3D@ apEntity)",
          &Gen<&ToField>);
  RegFunc("cForceField@ cLux_ID_ForceField(tID aID)", &Gen<&GlobalID>);
  RegMethod("cWorld", "cForceFieldIterator@ GetForceFieldIterator()",
            &GenObj<&Iterator>);
  RegMethod("cWorld",
            "cForceField@ CreateForceField(const tString&in asName, bool "
            "abAutoRemove, bool abStatic)",
            &GenObj<&Create>);
  RegMethod("cWorld", "cForceField@ GetForceField(const tString&in asName)",
            &GenObj<&Find>);
  RegMethod("cWorld", "cForceField@ GetForceFieldFromID(tID alID)",
            &GenObj<&FindID>);
  RegMethod("cWorld", "void DestroyForceField(cForceField@ apForce)",
            &GenObj<&Destroy>);
}
} // namespace hpl3script
