// Probed AngelScript registration (see impl/ScriptBind.h).
//
// AngelScript sets a sticky "configuration failed" flag on any registration
// error, after which no module builds. So the whole sequence first runs on a
// throwaway probe engine; whatever fails there is skipped on the real engine
// and reported once.

#include "impl/ScriptBind.h"

#include <scriptarray.h>

#include <cassert>
#include <cctype>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "impl/ScriptTString.h"
#include "system/LowLevelSystem.h"

namespace hpl::script {

// --------------------------------------------------------------------------
// Registrar

namespace {

struct Registrar {
  asIScriptEngine *engine = nullptr;
  bool probe = false;
  const std::set<std::string> *skip = nullptr;
  std::vector<std::string> failed;
  int registered = 0;
  // Global function signatures without return type ("Foo(int, float)"):
  // recorded by the probe for each decl, and the set already present in the
  // real engine (AngelScript rejects overloads differing only in return type).
  std::map<std::string, std::string> *canon = nullptr;
  std::set<std::string> existing;
};
Registrar *gReg = nullptr;

template <class F> bool Do(const char *type, const char *decl, F &&call) {
  std::string key = std::string(type ? type : "") + "|" + decl;
  if (gReg->skip && gReg->skip->count(key))
    return false;
  int r = call();
  if (r < 0) {
    gReg->failed.push_back(key);
    return false;
  }
  if (r >= 0)
    ++gReg->registered;
  return true;
}

std::string FuncName(const char *decl) {
  const char *p = std::strchr(decl, '(');
  if (!p)
    return "";
  const char *e = p;
  while (e > decl && (e[-1] == ' '))
    --e;
  const char *b = e;
  while (b > decl && (isalnum((unsigned char)b[-1]) || b[-1] == '_'))
    --b;
  return std::string(b, e);
}

int ParamCount(const char *decl) {
  const char *p = std::strchr(decl, '(');
  const char *q = std::strrchr(decl, ')');
  if (!p || !q || q < p)
    return -1;
  int depth = 0, n = 0;
  bool any = false;
  for (const char *c = p + 1; c < q; ++c) {
    if (*c == '(' || *c == '<')
      ++depth;
    else if (*c == ')' || *c == '>')
      --depth;
    else if (*c == ',' && depth == 0)
      ++n;
    else if (*c != ' ' && *c != '\t')
      any = true;
  }
  return any ? n + 1 : 0;
}

// True when `type` already has a method with this name and parameter count;
// used so stubs never shadow or collide with hand-written methods (the dump's
// const markers do not always match what scripts need).
bool HasMethodNamed(const char *type, const char *decl) {
  asITypeInfo *ot =
      gReg->engine->GetTypeInfoById(gReg->engine->GetTypeIdByDecl(type));
  if (!ot)
    return false;
  std::string name = FuncName(decl);
  int count = ParamCount(decl);
  for (asUINT i = 0; i < ot->GetMethodCount(); ++i) {
    asIScriptFunction *f = ot->GetMethodByIndex(i);
    if (name == f->GetName() && (int)f->GetParamCount() == count)
      return true;
  }
  return false;
}

} // namespace

asIScriptEngine *RegEngine() { return gReg->engine; }

bool RegType(const char *name, int size, asDWORD flags) {
  return Do("type", name, [&] {
    return gReg->engine->RegisterObjectType(name, size, flags);
  });
}
bool RegInterface(const char *name) {
  return Do("interface", name,
            [&] { return gReg->engine->RegisterInterface(name); });
}
bool RegInterfaceMethod(const char *type, const char *decl) {
  return Do(type, decl,
            [&] { return gReg->engine->RegisterInterfaceMethod(type, decl); });
}
bool RegEnum(const char *name) {
  return Do("enum", name, [&] { return gReg->engine->RegisterEnum(name); });
}
bool RegEnumValue(const char *type, const char *name, int value) {
  return Do(type, name,
            [&] { return gReg->engine->RegisterEnumValue(type, name, value); });
}
std::string SignatureNoReturn(asIScriptFunction *f) {
  std::string d = f->GetDeclaration(false, false);
  size_t p = d.find(std::string(f->GetName()) + "(");
  return p == std::string::npos ? d : d.substr(p);
}

bool RegFunc(const char *decl, asGENFUNC_t f) {
  if (gReg->engine->GetGlobalFunctionByDecl(decl))
    return true;
  if (!gReg->probe && gReg->canon) {
    auto it = gReg->canon->find(decl);
    if (it != gReg->canon->end() && gReg->existing.count(it->second))
      return true;
  }
  bool ok = Do(nullptr, decl, [&] {
    return gReg->engine->RegisterGlobalFunction(decl, asFUNCTION(f),
                                                asCALL_GENERIC);
  });
  if (ok) {
    if (asIScriptFunction *fn = gReg->engine->GetGlobalFunctionByDecl(decl)) {
      std::string sig = SignatureNoReturn(fn);
      gReg->existing.insert(sig);
      if (gReg->probe && gReg->canon)
        (*gReg->canon)[decl] = sig;
    }
  }
  return ok;
}
bool RegMethod(const char *type, const char *decl, asGENFUNC_t f) {
  if (HasMethodNamed(type, decl)) {
    // Same name and arity already there: only a distinct overload may be added.
    asITypeInfo *ot =
        gReg->engine->GetTypeInfoById(gReg->engine->GetTypeIdByDecl(type));
    if (!ot || ot->GetMethodByDecl(decl))
      return true;
  }
  return Do(type, decl, [&] {
    return gReg->engine->RegisterObjectMethod(type, decl, asFUNCTION(f),
                                              asCALL_GENERIC);
  });
}
bool RegBehave(const char *type, asEBehaviours b, const char *decl,
               asGENFUNC_t f) {
  std::string key = std::to_string((int)b) + ":" + decl;
  return Do(type, key.c_str(), [&] {
    return gReg->engine->RegisterObjectBehaviour(type, b, decl, asFUNCTION(f),
                                                 asCALL_GENERIC);
  });
}
bool RegProp(const char *type, const char *decl, int offset) {
  return Do(type, decl, [&] {
    return gReg->engine->RegisterObjectProperty(type, decl, offset);
  });
}
bool RegGlobalProp(const char *decl, void *p) {
  return Do("global", decl,
            [&] { return gReg->engine->RegisterGlobalProperty(decl, p); });
}

namespace {
alignas(16) unsigned char gNullObject[kNullObjectSize];
void ProbeMessage(const asSMessageInfo *, void *) {}
} // namespace

void *NullObject() { return gNullObject; }

namespace detail {
void NullHandleReturn(asIScriptGeneric *g) {
  asDWORD flags = 0;
  const int typeId = g->GetFunction()->GetReturnTypeId(&flags);
  asITypeInfo *ot = g->GetEngine()->GetTypeInfoById(typeId);
  if (ot && !(ot->GetFlags() & asOBJ_NOCOUNT)) {
    // Refcounted: return null without touching reference counts.
    *static_cast<void **>(g->GetAddressOfReturnLocation()) = nullptr;
    return;
  }
  const bool engineRef =
      ot && !(ot->GetFlags() & (asOBJ_SCRIPT_OBJECT | asOBJ_TEMPLATE)) &&
      (ot->GetFlags() & asOBJ_REF);
  g->SetReturnObject(engineRef ? NullObject() : nullptr);
}

void CheckReturn(asIScriptGeneric *g, RetKind kind, size_t size,
                 const char *cppType) {
  static std::set<const asIScriptFunction *> checked;
  const asIScriptFunction *fn = g->GetFunction();
  if (!fn || !checked.insert(fn).second)
    return;
  asDWORD flags = 0;
  const int typeId = fn->GetReturnTypeId(&flags);
  const bool isRef = (flags & asTM_INOUTREF) != 0;
  asIScriptEngine *engine = g->GetEngine();
  asITypeInfo *ot = engine->GetTypeInfoById(typeId);
  if (ot && (ot->GetFlags() & asOBJ_ENUM))
    ot = nullptr; // enums are primitives
  const bool isHandle = (typeId & asTYPEID_OBJHANDLE) != 0;
  const bool isValueType = ot && (ot->GetFlags() & asOBJ_VALUE) && !isHandle;
  const char *problem = nullptr;
  switch (kind) {
  case RetKind::Void:
    if (typeId != asTYPEID_VOID)
      problem = "C++ returns void, script expects a value";
    break;
  case RetKind::Reference:
    if (!isRef)
      problem = "C++ returns a reference, script declares a value (slot left "
                "unbuilt)";
    break;
  case RetKind::Handle:
    if (isRef)
      problem = "C++ returns a pointer, script declares a reference";
    else if (isValueType)
      problem = "C++ returns a pointer, script declares a value type";
    else if (!ot)
      problem = "C++ returns a pointer, script declares a primitive";
    break;
  case RetKind::Primitive:
    if (isRef)
      problem = "C++ returns a primitive, script declares a reference";
    else if (ot)
      problem = "C++ returns a primitive, script declares an object";
    else if (size > 8)
      problem = "C++ primitive larger than 8 bytes";
    break;
  case RetKind::Value:
    if (isRef)
      problem = "C++ returns by value, script declares a reference";
    else if (!isValueType)
      problem = "C++ returns by value, script does not declare a value type";
    else if (ot->GetSize() != (int)size)
      problem = "C++ return size differs from the script type size";
    break;
  }
  if (!problem)
    return;
  const std::string decl = fn->GetDeclaration(true, true);
  HPL_Error("System", false, "[hpl3 script] bad return binding '%s': %s (C++ size %d, script size "
        "%d)\n  %s",
        decl.c_str(), problem, (int)size, ot ? (int)ot->GetSize() : -1,
        cppType);
}
} // namespace detail
bool IsNullObject(const void *p) { return p == nullptr || p == gNullObject; }

static void ArrayLength(asIScriptGeneric *g) {
  g->SetReturnDWord(static_cast<CScriptArray *>(g->GetObject())->GetSize());
}

void RegisterArrayType(asIScriptEngine *engine) {
  RegisterScriptArray(engine, true);
  // The add-on built with AS_USE_ACCESSORS registers the "length" property
  // only; SOMA's scripts use both "a.length" and "a.length()" (AngelScript 2.28
  // had both).
  int r = engine->RegisterObjectMethod("array<T>", "uint length() const",
                                       asFUNCTION(ArrayLength), asCALL_GENERIC);
  HPL_Assert(r >= 0);
  (void)r;
}

int RegisterWithProbe(asIScriptEngine *engine,
                      void (*registerAll)(asIScriptEngine *), const char *tag) {
  // Probe pass.
  asIScriptEngine *probe = asCreateScriptEngine(ANGELSCRIPT_VERSION);
  probe->SetMessageCallback(asFUNCTION(ProbeMessage), nullptr, asCALL_CDECL);
  probe->SetEngineProperty(
      asEP_ALLOW_UNSAFE_REFERENCES,
      engine->GetEngineProperty(asEP_ALLOW_UNSAFE_REFERENCES));
  probe->SetEngineProperty(
      asEP_USE_CHARACTER_LITERALS,
      engine->GetEngineProperty(asEP_USE_CHARACTER_LITERALS));
  probe->SetEngineProperty(asEP_HPL_LEGACY_COMPAT,
                           engine->GetEngineProperty(asEP_HPL_LEGACY_COMPAT));
  RegisterArrayType(probe);
  RegisterScriptTString(probe);
  std::map<std::string, std::string> canon;
  Registrar probeReg;
  probeReg.engine = probe;
  probeReg.probe = true;
  probeReg.canon = &canon;
  gReg = &probeReg;
  registerAll(probe);
  probe->Release();

  std::set<std::string> skip(probeReg.failed.begin(), probeReg.failed.end());
  Registrar reg;
  reg.engine = engine;
  reg.skip = &skip;
  reg.canon = &canon;
  for (asUINT i = 0; i < engine->GetGlobalFunctionCount(); ++i)
    reg.existing.insert(SignatureNoReturn(engine->GetGlobalFunctionByIndex(i)));
  gReg = &reg;
  registerAll(engine);
  gReg = nullptr;

  HPL_Info("System", "[%s] registered %d declarations, %d skipped as invalid", tag,
      reg.registered, (int)skip.size());
  for (size_t i = 0; i < probeReg.failed.size() && i < 64; ++i)
    HPL_Info("System", "[%s]   skipped: %s", tag, probeReg.failed[i].c_str());
  for (const std::string &f : reg.failed)
    HPL_Info("System", "[%s]   failed: %s", tag, f.c_str());
  return (int)reg.failed.size();
}

} // namespace hpl::script
