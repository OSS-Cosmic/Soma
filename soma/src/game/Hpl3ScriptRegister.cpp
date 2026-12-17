#include <cstdlib>
// HPL3 script API registration driver.
//
// Order: types, enums, interfaces, constants, hand-written implementations,
// auto bindings (hpl::cMath / hpl::cString / math members), then a logging
// stub for every remaining declaration from hps_api.hps. Runs through
// hpl::script::RegisterWithProbe, which skips registrations AngelScript
// rejects.

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptApi_Structs.h"
#include "impl/ScriptBind.h"

#include <scriptarray.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "system/LowLevelSystem.h"
#include "impl/ScriptTString.h"

#include "LuxEntity.h"

using namespace hpl;

namespace hpl3script {

// --------------------------------------------------------------------------
// Stubs

namespace {

std::mutex gStubMutex;
std::unordered_map<int, int> gStubCalls; // function id -> calls
std::unordered_map<int, void *> gStubRefResults; // type id -> static default object

void *DefaultRefResult(asIScriptEngine *engine, int typeId) {
  auto it = gStubRefResults.find(typeId);
  if (it != gStubRefResults.end()) return it->second;
  void *mem = nullptr;
  asITypeInfo *ot = engine->GetTypeInfoById(typeId);
  if (ot && (ot->GetFlags() & asOBJ_VALUE)) {
    mem = engine->CreateScriptObject(ot);
  } else if (ot) {
    mem = NullObject();
  } else {
    mem = new unsigned long long(0);
  }
  gStubRefResults[typeId] = mem;
  return mem;
}

const TypeDecl *FindType(const char *name);
void *NewRefStruct(const TypeDecl *t);

void StubCall(asIScriptGeneric *g) {
  asIScriptFunction *f = g->GetFunction();
  asIScriptEngine *engine = g->GetEngine();
  {
    std::lock_guard<std::mutex> lock(gStubMutex);
    if (gStubCalls[f->GetId()]++ == 0) {
      Log("[hpl3 script] unimplemented: %s\n", f->GetDeclaration(true, true));
    }
  }
  asDWORD flags = 0;
  int typeId = f->GetReturnTypeId(&flags);
  if (typeId == asTYPEID_VOID) return;

  if (flags != asTM_NONE && !(typeId & asTYPEID_OBJHANDLE)) {
    // Returned by reference.
    std::lock_guard<std::mutex> lock(gStubMutex);
    g->SetReturnAddress(DefaultRefResult(engine, typeId & ~asTYPEID_OBJHANDLE));
    return;
  }
  if (typeId & asTYPEID_OBJHANDLE) {
    asITypeInfo *ot = engine->GetTypeInfoById(typeId);
    // Engine object handles get a shared inert object so call chains on a
    // stubbed system keep running (its methods are stubs too); script types,
    // interfaces and arrays get null.
    if (ot && !(ot->GetFlags() & asOBJ_NOCOUNT)) {
      // Refcounted data type: hand out a fresh default object (ref already 1).
      const TypeDecl *t = FindType(ot->GetName());
      *static_cast<void **>(g->GetAddressOfReturnLocation()) =
          (t && t->kind == TypeKind::RefStruct) ? NewRefStruct(t) : nullptr;
      return;
    }
    const bool engineRef = ot && !(ot->GetFlags() & (asOBJ_SCRIPT_OBJECT | asOBJ_TEMPLATE)) &&
                           (ot->GetFlags() & asOBJ_REF);
    g->SetReturnObject(engineRef ? NullObject() : nullptr);
    return;
  }
  if (typeId & asTYPEID_MASK_OBJECT) {
    asITypeInfo *ot = engine->GetTypeInfoById(typeId);
    if (ot && (ot->GetFlags() & asOBJ_VALUE)) {
      if (!ConstructDefaultValue(engine, typeId, g->GetAddressOfReturnLocation()))
        std::memset(g->GetAddressOfReturnLocation(), 0, ot->GetSize());
    } else {
      g->SetReturnObject(nullptr);
    }
    return;
  }
  std::memset(g->GetAddressOfReturnLocation(), 0, sizeof(asQWORD));
}

// Struct value types: construct / copy / destruct through the generated ops.
const TypeDecl *FindType(const char *name) {
  for (size_t i = 0; i < kTypeCount; ++i)
    if (std::strcmp(kTypes[i].name, name) == 0) return &kTypes[i];
  return nullptr;
}
const TypeDecl *TypeOfObject(asIScriptGeneric *g) {
  asITypeInfo *ot = g->GetFunction()->GetObjectType();
  return ot ? FindType(ot->GetName()) : nullptr;
}
void StructConstruct(asIScriptGeneric *g) {
  if (auto *t = TypeOfObject(g)) t->construct(g->GetObject());
}
void StructDestruct(asIScriptGeneric *g) {
  if (auto *t = TypeOfObject(g)) t->destruct(g->GetObject());
}
void StructCopyConstruct(asIScriptGeneric *g) {
  if (auto *t = TypeOfObject(g)) t->copy(g->GetObject(), *static_cast<void **>(g->GetAddressOfArg(0)));
}
void StructAssign(asIScriptGeneric *g) {
  if (auto *t = TypeOfObject(g)) t->assign(g->GetObject(), *static_cast<void **>(g->GetAddressOfArg(0)));
  g->SetReturnAddress(g->GetObject());
}

// RefStruct objects: the struct at offset 0 (fields keep their offsets),
// reference count after it.
struct RefHeader { int refs; };
size_t RefHeaderOffset(const TypeDecl *t) { return (t->size + alignof(std::max_align_t) - 1) & ~(alignof(std::max_align_t) - 1); }
RefHeader *HeaderOf(const TypeDecl *t, void *obj) { return reinterpret_cast<RefHeader *>(static_cast<char *>(obj) + RefHeaderOffset(t)); }
void *NewRefStruct(const TypeDecl *t) {
  void *mem = ::operator new(RefHeaderOffset(t) + sizeof(RefHeader), std::align_val_t(alignof(std::max_align_t)));
  t->construct(mem);
  HeaderOf(t, mem)->refs = 1;
  return mem;
}
void RefStructFactory(asIScriptGeneric *g) {
  asITypeInfo *ot = g->GetEngine()->GetTypeInfoById(g->GetFunction()->GetReturnTypeId());
  const TypeDecl *t = ot ? FindType(ot->GetName()) : nullptr;
  *static_cast<void **>(g->GetAddressOfReturnLocation()) = t ? NewRefStruct(t) : nullptr;
}
void RefStructAddRef(asIScriptGeneric *g) {
  if (auto *t = TypeOfObject(g)) HeaderOf(t, g->GetObject())->refs++;
}
void RefStructRelease(asIScriptGeneric *g) {
  const TypeDecl *t = TypeOfObject(g);
  void *obj = g->GetObject();
  if (t && --HeaderOf(t, obj)->refs == 0) {
    t->destruct(obj);
    ::operator delete(obj, std::align_val_t(alignof(std::max_align_t)));
  }
}

// Handle casts between engine classes. The object pointer is unchanged; a
// per-type check (SetCastCheck) can veto downcasts of real objects.
// Generic casts involve a script type with no C++ class, whose objects can
// only be the inert object. A real engine object never becomes one of those
// (their fields live in the inert object's memory): upcasts give the inert
// object instead, downcasts give null.
std::map<std::string, bool (*)(void *)> gCastChecks;
void CastUp(asIScriptGeneric *g) {
  void *obj = g->GetObject();
  g->SetReturnObject(IsNullObject(obj) ? obj : NullObject());
}
void CastDown(asIScriptGeneric *g) {
  void *obj = g->GetObject();
  g->SetReturnObject(obj == NullObject() ? obj : nullptr);
}

// Script entity types (iLuxEntity, cLuxProp, cLuxArea, cLuxCritter, cLuxAgent)
// are all a raw iLuxEntity*: casts keep the pointer; downcasts check the type.
bool IsEntityCast(const char *derived, const char *base) {
  if (std::strcmp(base, "iLuxEntity") != 0) return false;
  for (const char *t : {"cLuxProp", "cLuxArea", "cLuxCritter", "cLuxAgent"})
    if (std::strcmp(derived, t) == 0) return true;
  return false;
}
void CastUpEntity(asIScriptGeneric *g) { g->SetReturnObject(g->GetObject()); }
template <eLuxEntityType Type> void CastDownEntity(asIScriptGeneric *g) {
  void *obj = g->GetObject();
  if (IsNullObject(obj)) { g->SetReturnObject(obj); return; }
  iLuxEntity *e = static_cast<iLuxEntity *>(obj);
  g->SetReturnObject(e && e->GetEntityType() == Type ? obj : nullptr);
}
asGENFUNC_t EntityDownCast(const char *derived) {
  if (std::strcmp(derived, "cLuxProp") == 0) return &CastDownEntity<eLuxEntityType_Prop>;
  if (std::strcmp(derived, "cLuxArea") == 0) return &CastDownEntity<eLuxEntityType_Area>;
  return &CastDownEntity<eLuxEntityType_Enemy>; // critters / agents
}

// array<T> methods SOMA's scripts use beyond the add-on.
void ArrayInsertBack(asIScriptGeneric *g) {
  auto *a = static_cast<CScriptArray *>(g->GetObject());
  a->InsertLast(*static_cast<void **>(g->GetAddressOfArg(0)));
}
void ArrayPushFront(asIScriptGeneric *g) {
  auto *a = static_cast<CScriptArray *>(g->GetObject());
  a->InsertAt(0, *static_cast<void **>(g->GetAddressOfArg(0)));
}
void ArrayPushBack(asIScriptGeneric *g) {
  auto *a = static_cast<CScriptArray *>(g->GetObject());
  a->InsertLast(*static_cast<void **>(g->GetAddressOfArg(0)));
}
void ArrayPopBack(asIScriptGeneric *g) {
  auto *a = static_cast<CScriptArray *>(g->GetObject());
  if (a->GetSize() > 0) a->RemoveAt(a->GetSize() - 1);
}
void ArraySize(asIScriptGeneric *g) { g->SetReturnDWord(static_cast<CScriptArray *>(g->GetObject())->GetSize()); }
void ArrayEmpty(asIScriptGeneric *g) { g->SetReturnByte(static_cast<CScriptArray *>(g->GetObject())->GetSize() == 0); }
void ArrayRemoveFirst(asIScriptGeneric *g) {
  auto *a = static_cast<CScriptArray *>(g->GetObject());
  if (a->GetSize() > 0) a->RemoveAt(0);
}

// "const tString msName" -> type "tString", name "msName", readonly.
bool SplitProp(const std::string &decl, std::string &type, std::string &name, bool &readonly) {
  std::string d = decl;
  readonly = d.compare(0, 6, "const ") == 0;
  if (readonly) d = d.substr(6);
  size_t sp = d.find_last_of(" @");
  if (sp == std::string::npos) return false;
  name = d.substr(sp + 1);
  type = d.substr(0, sp + 1);
  while (!type.empty() && type.back() == ' ') type.pop_back();
  return !name.empty() && !type.empty();
}

void RegisterAll(asIScriptEngine *engine) {
  // 1. Types. Engine classes are no-refcount references: scripts only ever
  // get handles to objects the engine owns.
  RegisterMathTypes(engine);
  for (size_t i = 0; i < kTypeCount; ++i) {
    const TypeDecl &t = kTypes[i];
    if (t.kind == TypeKind::Ref) RegType(t.name, 0, asOBJ_REF | (std::string(t.name)=="cForceFieldIterator"?0:asOBJ_NOCOUNT));
    else if (t.kind == TypeKind::Struct) RegType(t.name, (int)t.size, asOBJ_VALUE | asOBJ_APP_CLASS_CDAK);
    else if (t.kind == TypeKind::RefStruct) RegType(t.name, 0, asOBJ_REF);
    else RegInterface(t.name);
  }
  // 2. Enums.
  for (size_t i = 0; i < kEnumCount; ++i) RegEnum(kEnumNames[i]);
  for (size_t i = 0; i < kEnumValueCount; ++i)
    RegEnumValue(kEnumValues[i].enumName, kEnumValues[i].name, kEnumValues[i].value);

  // 3. Struct behaviours and fields.
  for (size_t i = 0; i < kTypeCount; ++i) {
    const TypeDecl &t = kTypes[i];
    if (t.kind != TypeKind::RefStruct) continue;
    std::string factory = std::string(t.name) + "@ f()";
    std::string assign = std::string(t.name) + " &opAssign(const " + t.name + " &in)";
    RegBehave(t.name, asBEHAVE_FACTORY, factory.c_str(), &RefStructFactory);
    RegBehave(t.name, asBEHAVE_ADDREF, "void f()", &RefStructAddRef);
    RegBehave(t.name, asBEHAVE_RELEASE, "void f()", &RefStructRelease);
    RegMethod(t.name, assign.c_str(), &StructAssign);
  }
  for (size_t i = 0; i < kTypeCount; ++i) {
    const TypeDecl &t = kTypes[i];
    if (t.kind != TypeKind::Struct) continue;
    std::string copy = std::string("void f(const ") + t.name + " &in)";
    std::string assign = std::string(t.name) + " &opAssign(const " + t.name + " &in)";
    RegBehave(t.name, asBEHAVE_CONSTRUCT, "void f()", &StructConstruct);
    RegBehave(t.name, asBEHAVE_CONSTRUCT, copy.c_str(), &StructCopyConstruct);
    RegBehave(t.name, asBEHAVE_DESTRUCT, "void f()", &StructDestruct);
    RegMethod(t.name, assign.c_str(), &StructAssign);
  }
  for (size_t i = 0; i < kStructPropCount; ++i)
    RegProp(kStructProps[i].type, kStructProps[i].decl, (int)kStructProps[i].offset);
  for (size_t i = 0; i < kRefFieldPropCount; ++i)
    RegProp(kRefFieldProps[i].type, kRefFieldProps[i].decl, (int)kRefFieldProps[i].offset);

  // 4. Constants, string extras, interfaces.
  RegisterMathConstants();
  RegisterStringExtras();
  for (size_t i = 0; i < kInterfaceMethodCount; ++i)
    RegInterfaceMethod(kInterfaceMethods[i].type, kInterfaceMethods[i].decl);

  // 5. Casts (native C++ ones first; generic pointer-preserving otherwise).
  // AngelScript 2.31+ has no cast behaviours: an upcast is an opImplCast method
  // on the derived type, a downcast an opCast method on the base type. The
  // const forms keep casts working on const handles.
  auto regCast = [](const char *derived, const char *base, asGENFUNC_t up, asGENFUNC_t down) {
    std::string sUp = std::string(base) + "@ opImplCast()";
    std::string sUpConst = std::string("const ") + base + "@ opImplCast() const";
    std::string sDown = std::string(derived) + "@ opCast()";
    std::string sDownConst = std::string("const ") + derived + "@ opCast() const";
    RegMethod(derived, sUp.c_str(), up);
    RegMethod(derived, sUpConst.c_str(), up);
    RegMethod(base, sDown.c_str(), down);
    RegMethod(base, sDownConst.c_str(), down);
  };
  std::set<std::string> nativeCasts;
  for (size_t i = 0; i < kNativeCastCount; ++i) {
    const NativeCast &c = kNativeCasts[i];
    if (!c.ok) continue;
    regCast(c.derived, c.base, c.up, c.down);
    nativeCasts.insert(std::string(c.derived) + ">" + c.base);
  }
  for (size_t i = 0; i < kCastCount; ++i) {
    const char *derived = kCasts[i].type, *base = kCasts[i].decl;
    if (nativeCasts.count(std::string(derived) + ">" + base)) continue;
    if (IsEntityCast(derived, base)) regCast(derived, base, &CastUpEntity, EntityDownCast(derived));
    else regCast(derived, base, &CastUp, &CastDown);
  }
  RegMethod("array<T>", "void insertBack(const T&in)", &ArrayInsertBack);
  RegMethod("array<T>", "void push_back(const T&in)", &ArrayPushBack);
  RegMethod("array<T>", "void pop_back()", &ArrayPopBack);
  RegMethod("array<T>", "uint size() const", &ArraySize);
  RegMethod("array<T>", "bool empty() const", &ArrayEmpty);
  RegMethod("array<T>", "void push_front(const T&in)", &ArrayPushFront);
  RegMethod("array<T>", "void removeFirst()", &ArrayRemoveFirst);
  RegMethod("array<T>", "void pop_front()", &ArrayRemoveFirst);

  // 6. Hand-written implementations.
  RegisterMathFunctions(engine);
  RegisterGameFunctions(engine);

  // 7. Auto bindings onto hpl:: functions with matching signatures.
  for (size_t i = 0; i < kAutoBindingCount; ++i) {
    const AutoBinding &b = kAutoBindings[i];
    if (!b.ok) continue;
    if (b.type) RegMethod(b.type, b.decl, b.func);
    else RegFunc(b.decl, b.func);
  }

  // 8. Stubs for the rest. HPL_LIST_STUBS logs each declaration that ends up a stub.
  static const bool bListStubs = std::getenv("HPL_LIST_STUBS") != nullptr;
  for (size_t i = 0; i < kMethodCount; ++i) {
    asITypeInfo *ot = bListStubs ? engine->GetTypeInfoById(engine->GetTypeIdByDecl(kMethods[i].type)) : nullptr;
    const bool bExisted = ot && ot->GetMethodByDecl(kMethods[i].decl);
    RegMethod(kMethods[i].type, kMethods[i].decl, &StubCall);
    if (bListStubs && !bExisted && ot && ot->GetMethodByDecl(kMethods[i].decl))
      Log("[hpl3 script] stub: %s::%s\n", kMethods[i].type, kMethods[i].decl);
  }
  for (size_t i = 0; i < kGlobalFunctionCount; ++i) {
    const bool bExisted = bListStubs && engine->GetGlobalFunctionByDecl(kGlobalFunctions[i]);
    RegFunc(kGlobalFunctions[i], &StubCall);
    if (bListStubs && !bExisted && engine->GetGlobalFunctionByDecl(kGlobalFunctions[i]))
      Log("[hpl3 script] stub: %s\n", kGlobalFunctions[i]);
  }
  for (size_t i = 0; i < kRefPropCount; ++i) {
    std::string type, name;
    bool readonly;
    if (!SplitProp(kRefProps[i].decl, type, name, readonly)) continue;
    const char *owner = kRefProps[i].type;
    asITypeInfo *ot = engine->GetTypeInfoById(engine->GetTypeIdByDecl(type.c_str()));
    const bool isRefType = ot && (ot->GetFlags() & asOBJ_REF) && type.back() != '@';
    std::string t = isRefType ? type + "@" : type;
    std::string getter = t + " get_" + name + "() const";
    RegMethod(owner, getter.c_str(), &StubCall);
    if (!readonly) {
      const bool byRef = ot && (ot->GetFlags() & asOBJ_VALUE);
      std::string setter = "void set_" + name + "(" + (byRef ? "const " + t + " &in" : t) + ")";
      RegMethod(owner, setter.c_str(), &StubCall);
    }
  }
}

} // namespace

bool ConstructDefaultValue(asIScriptEngine *engine, int typeId, void *dst) {
  if (ConstructMathValue(engine, typeId, dst)) return true;
  asITypeInfo *ot = engine->GetTypeInfoById(typeId);
  if (!ot) return false;
  const TypeDecl *t = FindType(ot->GetName());
  if (!t || t->kind != TypeKind::Struct) return false;
  t->construct(dst);
  return true;
}

void SetCastCheck(const char *derived, bool (*check)(void *)) { gCastChecks[derived] = check; }

int RegisterHpl3ScriptApi(asIScriptEngine *engine) {
  return RegisterWithProbe(engine, &RegisterAll, "hpl3 script");
}

void LogStubSummary() {
  std::lock_guard<std::mutex> lock(gStubMutex);
  Log("[hpl3 script] %d distinct unimplemented functions called\n", (int)gStubCalls.size());
}

std::string ScriptCallerInfo() {
  asIScriptContext *ctx = asGetActiveContext();
  if (!ctx) return "";
  const char *section = nullptr;
  int line = ctx->GetLineNumber(0, nullptr, &section);
  asIScriptFunction *f = ctx->GetFunction(0);
  std::string s = section ? section : "?";
  s += ":" + std::to_string(line);
  if (f) s += std::string(" ") + f->GetDeclaration(true, true);
  return s;
}

void *NewScriptRefStruct(const char *asTypeName) {
  const TypeDecl *t = FindType(asTypeName);
  return t && t->kind == TypeKind::RefStruct ? NewRefStruct(t) : nullptr;
}

void *NewEntityMessageData(int alX, const std::string &asX) {
  auto *d = static_cast<S_cLuxEntityMessageData *>(NewScriptRefStruct("cLuxEntityMessageData"));
  if (d) {
    d->mlX = alX;
    d->msX = asX;
  }
  return d;
}
void ReleaseEntityMessageData(void *apData) {
  const TypeDecl *t = FindType("cLuxEntityMessageData");
  if (!apData || !t || --HeaderOf(t, apData)->refs > 0) return;
  t->destruct(apData);
  ::operator delete(apData, std::align_val_t(alignof(std::max_align_t)));
}

} // namespace hpl3script
