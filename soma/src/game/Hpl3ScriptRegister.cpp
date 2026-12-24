#include <cstdlib>
// HPL3 script API registration driver.
//
// Order: types, enums, interfaces, constants, hand-written implementations,
// class-owned reflection, then a logging
// stub for every remaining declaration from hps_api.hps. Runs through
// hpl::IReflection::Register, which skips registrations AngelScript
// rejects.

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptApi_Structs.h"
#include "impl/ScriptBind.h"
#include "impl/Reflection.h"

#include <scriptarray.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "system/LowLevelSystem.h"
#include "impl/ScriptTString.h"

#include "LuxEntity.h"
#include "LuxCritter.h"

using namespace hpl;

void ReflectLux(IReflection&);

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
      HPL_Info("Game", "[hpl3 script] unimplemented: %s", f->GetDeclaration(true, true));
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
// reference count after it. Engine getters also hand out handles to structs that
// live inside engine objects (iEntity3D::GetBoundingVolume). Those have no count,
// the memory after them is the owner's, so only our own objects are counted.
struct RefHeader { int refs; };
std::mutex gRefStructMutex;
std::unordered_set<void *> gRefStructs;
size_t RefHeaderOffset(const TypeDecl *t) { return (t->size + alignof(std::max_align_t) - 1) & ~(alignof(std::max_align_t) - 1); }
RefHeader *HeaderOf(const TypeDecl *t, void *obj) { return reinterpret_cast<RefHeader *>(static_cast<char *>(obj) + RefHeaderOffset(t)); }
void *NewRefStruct(const TypeDecl *t) {
  void *mem = ::operator new(RefHeaderOffset(t) + sizeof(RefHeader), std::align_val_t(alignof(std::max_align_t)));
  t->construct(mem);
  HeaderOf(t, mem)->refs = 1;
  std::lock_guard<std::mutex> lock(gRefStructMutex);
  gRefStructs.insert(mem);
  return mem;
}
void AddRefStruct(const TypeDecl *t, void *obj) {
  std::lock_guard<std::mutex> lock(gRefStructMutex);
  if (gRefStructs.count(obj)) ++HeaderOf(t, obj)->refs;
}
void ReleaseRefStruct(const TypeDecl *t, void *obj) {
  {
    std::lock_guard<std::mutex> lock(gRefStructMutex);
    if (!gRefStructs.count(obj) || --HeaderOf(t, obj)->refs > 0) return;
    gRefStructs.erase(obj);
  }
  t->destruct(obj);
  ::operator delete(obj, std::align_val_t(alignof(std::max_align_t)));
}
void RefStructFactory(asIScriptGeneric *g) {
  asITypeInfo *ot = g->GetEngine()->GetTypeInfoById(g->GetFunction()->GetReturnTypeId());
  const TypeDecl *t = ot ? FindType(ot->GetName()) : nullptr;
  *static_cast<void **>(g->GetAddressOfReturnLocation()) = t ? NewRefStruct(t) : nullptr;
}
void RefStructAddRef(asIScriptGeneric *g) {
  if (auto *t = TypeOfObject(g)) AddRefStruct(t, g->GetObject());
}
void RefStructRelease(asIScriptGeneric *g) {
  if (auto *t = TypeOfObject(g)) ReleaseRefStruct(t, g->GetObject());
}

// Handle casts between engine classes. The object pointer is unchanged.
// Generic casts involve a script type with no C++ class, whose objects can
// only be the inert object. A real engine object never becomes one of those
// (their fields live in the inert object's memory): upcasts give the inert
// object instead, downcasts give null.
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
// Critter fields are real members: only a real critter may pass.
void CastDownCritter(asIScriptGeneric *g) {
  void *obj = g->GetObject();
  g->SetReturnObject(IsNullObject(obj) ? nullptr : LuxToCritter(static_cast<iLuxEntity *>(obj)));
}
asGENFUNC_t EntityDownCast(const char *derived) {
  if (std::strcmp(derived, "cLuxProp") == 0) return &CastDownEntity<eLuxEntityType_Prop>;
  if (std::strcmp(derived, "cLuxArea") == 0) return &CastDownEntity<eLuxEntityType_Area>;
  if (std::strcmp(derived, "cLuxCritter") == 0) return &CastDownCritter;
  return &CastDownEntity<eLuxEntityType_Enemy>; // agents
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

void ReflectAll(IReflection &reflection, IReflection::Pass pass) {
  reflection.SetPass(pass);
  ReflectEngine(reflection);
  ReflectLux(reflection);
}

void RegisterAll(IReflection &reflection) {
  asIScriptEngine *engine = reflection.GetScriptEngine();
  // 1. Types. Engine classes are no-refcount references: scripts only ever
  // get handles to objects the engine owns.
  RegisterMathTypes(reflection);
  ReflectAll(reflection, IReflection::Pass::Declare);
  for (size_t i = 0; i < kTypeCount; ++i) {
    const TypeDecl &t = kTypes[i];
    if (t.kind == TypeKind::Ref) {
      // Only types without a native owner need a compatibility handle.
      if (!engine->GetTypeInfoByName(t.name)) reflection.RegType(t.name, 0, asOBJ_REF | asOBJ_NOCOUNT);
    }
    else if (t.kind == TypeKind::Struct) reflection.RegType(t.name, (int)t.size, asOBJ_VALUE | asOBJ_APP_CLASS_CDAK);
    else if (t.kind == TypeKind::RefStruct) reflection.RegType(t.name, 0, asOBJ_REF);
    else reflection.RegInterface(t.name);
  }
  // 2. Enums.
  for (size_t i = 0; i < kEnumCount; ++i) reflection.RegEnum(kEnumNames[i]);
  for (size_t i = 0; i < kEnumValueCount; ++i)
    reflection.RegEnumValue(kEnumValues[i].enumName, kEnumValues[i].name, kEnumValues[i].value);

  // 3. Struct behaviours and fields.
  for (size_t i = 0; i < kTypeCount; ++i) {
    const TypeDecl &t = kTypes[i];
    if (t.kind != TypeKind::RefStruct) continue;
    std::string factory = std::string(t.name) + "@ f()";
    std::string assign = std::string(t.name) + " &opAssign(const " + t.name + " &in)";
    reflection.RegBehave(t.name, asBEHAVE_FACTORY, factory.c_str(), &RefStructFactory);
    reflection.RegBehave(t.name, asBEHAVE_ADDREF, "void f()", &RefStructAddRef);
    reflection.RegBehave(t.name, asBEHAVE_RELEASE, "void f()", &RefStructRelease);
    reflection.RegMethod(t.name, assign.c_str(), &StructAssign);
  }
  for (size_t i = 0; i < kTypeCount; ++i) {
    const TypeDecl &t = kTypes[i];
    if (t.kind != TypeKind::Struct) continue;
    std::string copy = std::string("void f(const ") + t.name + " &in)";
    std::string assign = std::string(t.name) + " &opAssign(const " + t.name + " &in)";
    reflection.RegBehave(t.name, asBEHAVE_CONSTRUCT, "void f()", &StructConstruct);
    reflection.RegBehave(t.name, asBEHAVE_CONSTRUCT, copy.c_str(), &StructCopyConstruct);
    reflection.RegBehave(t.name, asBEHAVE_DESTRUCT, "void f()", &StructDestruct);
    reflection.RegMethod(t.name, assign.c_str(), &StructAssign);
  }
  for (size_t i = 0; i < kStructPropCount; ++i)
    reflection.RegProp(kStructProps[i].type, kStructProps[i].decl, (int)kStructProps[i].offset);
  for (size_t i = 0; i < kRefFieldPropCount; ++i)
    reflection.RegProp(kRefFieldProps[i].type, kRefFieldProps[i].decl, (int)kRefFieldProps[i].offset);

  // 4. Constants, string extras, interfaces.
  RegisterMathConstants(reflection);
  RegisterStringExtras(reflection);
  for (size_t i = 0; i < kInterfaceMethodCount; ++i)
    reflection.RegInterfaceMethod(kInterfaceMethods[i].type, kInterfaceMethods[i].decl);

  // 5. Array extensions.
  reflection.RegMethod("array<T>", "void insertBack(const T&in)", &ArrayInsertBack);
  reflection.RegMethod("array<T>", "void push_back(const T&in)", &ArrayPushBack);
  reflection.RegMethod("array<T>", "void pop_back()", &ArrayPopBack);
  reflection.RegMethod("array<T>", "uint size() const", &ArraySize);
  reflection.RegMethod("array<T>", "bool empty() const", &ArrayEmpty);
  reflection.RegMethod("array<T>", "void push_front(const T&in)", &ArrayPushFront);
  reflection.RegMethod("array<T>", "void removeFirst()", &ArrayRemoveFirst);
  reflection.RegMethod("array<T>", "void pop_front()", &ArrayRemoveFirst);

  // 6. Hand-written implementations.
  RegisterMathFunctions(reflection);
  RegisterGameFunctions(reflection);

  // 7. Native methods and casts precede the script-only fallback casts.
  ReflectAll(reflection, IReflection::Pass::Bind);
  auto regCast = [&reflection](const char *derived, const char *base, asGENFUNC_t up, asGENFUNC_t down) {
    std::string sUp = std::string(base) + "@ opImplCast()";
    std::string sUpConst = std::string("const ") + base + "@ opImplCast() const";
    std::string sDown = std::string(derived) + "@ opCast()";
    std::string sDownConst = std::string("const ") + derived + "@ opCast() const";
    reflection.RegMethod(derived, sUp.c_str(), up);
    reflection.RegMethod(derived, sUpConst.c_str(), up);
    reflection.RegMethod(base, sDown.c_str(), down);
    reflection.RegMethod(base, sDownConst.c_str(), down);
  };
  for (size_t i = 0; i < kCastCount; ++i) {
    const char *derived = kCasts[i].type, *base = kCasts[i].decl;
    if (IsEntityCast(derived, base)) regCast(derived, base, &CastUpEntity, EntityDownCast(derived));
    else regCast(derived, base, &CastUp, &CastDown);
  }
  // 8. Stubs for the rest. HPL_LIST_STUBS logs each declaration that ends up a stub.
  static const bool bListStubs = std::getenv("HPL_LIST_STUBS") != nullptr;
  for (size_t i = 0; i < kMethodCount; ++i) {
    asITypeInfo *ot = bListStubs ? engine->GetTypeInfoById(engine->GetTypeIdByDecl(kMethods[i].type)) : nullptr;
    const bool bExisted = ot && ot->GetMethodByDecl(kMethods[i].decl);
    reflection.RegMethod(kMethods[i].type, kMethods[i].decl, &StubCall);
    if (bListStubs && !bExisted && ot && ot->GetMethodByDecl(kMethods[i].decl))
      HPL_Info("Game", "[hpl3 script] stub: %s::%s", kMethods[i].type, kMethods[i].decl);
  }
  for (size_t i = 0; i < kGlobalFunctionCount; ++i) {
    const bool bExisted = bListStubs && engine->GetGlobalFunctionByDecl(kGlobalFunctions[i]);
    reflection.RegFunc(kGlobalFunctions[i], &StubCall);
    if (bListStubs && !bExisted && engine->GetGlobalFunctionByDecl(kGlobalFunctions[i]))
      HPL_Info("Game", "[hpl3 script] stub: %s", kGlobalFunctions[i]);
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
    reflection.RegMethod(owner, getter.c_str(), &StubCall);
    if (!readonly) {
      const bool byRef = ot && (ot->GetFlags() & asOBJ_VALUE);
      std::string setter = "void set_" + name + "(" + (byRef ? "const " + t + " &in" : t) + ")";
      reflection.RegMethod(owner, setter.c_str(), &StubCall);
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

int RegisterHpl3ScriptApi(hpl::IReflection &reflection) {
  return reflection.Register(&RegisterAll, "hpl3 script");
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

void *NewEntityMessageData(const cLuxEntityMessage &aMessage) {
  auto *d = static_cast<S_cLuxEntityMessageData *>(NewScriptRefStruct("cLuxEntityMessageData"));
  if (d) {
    d->mvX = aMessage.mvX;
    d->mlX = aMessage.mlX;
    d->mID = hpl::script::tID(aMessage.mID);
    d->msX = aMessage.msX;
  }
  return d;
}
void *RetainEntityMessageData(void *data) {
  if (data) AddRefStruct(FindType("cLuxEntityMessageData"), data);
  return data;
}
void ReleaseEntityMessageData(void *apData) {
  if (apData) ReleaseRefStruct(FindType("cLuxEntityMessageData"), apData);
}

} // namespace hpl3script
