#pragma once
// HPL3 (SOMA) script API for the AngelScript engine.
//
// SOMA's scripts are written against the HPL3 API: class based map / prop /
// module scripts, `tString` strings, math value types and ~1000 global
// functions. The declarations come from the `hps_api.hps` dump that ships with
// the game (see scripts/gen_hpl3_script_api.py). Native classes own their Reflect methods.
// Game-specific adapters live in Hpl3Script*.cpp; every declaration without one is registered as a
// stub that logs its first call and returns a default value, so every script
// compiles and runs while systems are filled in.

#include <angelscript.h>

#include <cstddef>
#include <cstdint>
#include <new>
#include <string>

#include "LuxEntityMessage.h"
#include "impl/ScriptBind.h"
#include "impl/ScriptMathTypes.h"

namespace hpl { class IReflection; }

namespace hpl3script {

// Binding helpers and math value types live in HPL2 (impl/ScriptBind.h,
// impl/ScriptMathTypes.h).
using namespace hpl::script;

// Ref: engine object (no refcount, handles only). Struct: value type.
// RefStruct: data type scripts hold by value and by handle; heap allocated
// and reference counted. Interface: application interface.
enum class TypeKind { Ref, Struct, RefStruct, Interface };

template <class T> struct StructOps {
  static void Construct(void *p) { new (p) T(); }
  static void Destruct(void *p) { static_cast<T *>(p)->~T(); }
  static void Copy(void *dst, const void *src) { new (dst) T(*static_cast<const T *>(src)); }
  static void Assign(void *dst, const void *src) { *static_cast<T *>(dst) = *static_cast<const T *>(src); }
};

struct TypeDecl {
  const char *name;
  TypeKind kind;
  size_t size;
  void (*construct)(void *);
  void (*destruct)(void *);
  void (*copy)(void *, const void *);
  void (*assign)(void *, const void *);
};
struct EnumValueDecl { const char *enumName; const char *name; int value; };
struct PropDecl { const char *type; const char *decl; size_t offset; };
struct MemberDecl { const char *type; const char *decl; };
// Compatibility declarations imported from the retail dump.
extern const TypeDecl kTypes[];
extern const size_t kTypeCount;
extern const EnumValueDecl kEnumValues[];
extern const size_t kEnumValueCount;
extern const char *const kEnumNames[];
extern const size_t kEnumCount;
extern const PropDecl kStructProps[];
extern const size_t kStructPropCount;
extern const PropDecl kRefFieldProps[];
extern const size_t kRefFieldPropCount;
extern const MemberDecl kRefProps[];
extern const size_t kRefPropCount;
extern const MemberDecl kMethods[];
extern const size_t kMethodCount;
extern const MemberDecl kInterfaceMethods[];
extern const size_t kInterfaceMethodCount;
extern const char *const kGlobalFunctions[];
extern const size_t kGlobalFunctionCount;
extern const MemberDecl kCasts[]; // {derived, base}
extern const size_t kCastCount;

// Registration entry points.
void RegisterMathFunctions(hpl::IReflection &reflection);
void RegisterGameFunctions(hpl::IReflection &reflection); // cLux_, cInput_, logging; calls the ones below (Hpl3ScriptGame.cpp)
void RegisterScriptArgFunctions(hpl::IReflection &reflection); // cScript_ (Hpl3ScriptArgs.cpp)
void RegisterEntityFunctions(hpl::IReflection &reflection); // Entity_ (Hpl3ScriptEntity.cpp)
void RegisterPropFunctions(hpl::IReflection &reflection); // Prop_, Lamp_, SwingDoor_, ... (Hpl3ScriptProps.cpp)
void RegisterTerminalFunctions(hpl::IReflection &reflection); // Terminal_ (Hpl3ScriptTerminal.cpp)
void RegisterImGuiFunctions(hpl::IReflection &reflection);
void RegisterScreenTextFunctions(hpl::IReflection &reflection); // cLux_ParseString*, cLux_DrawHint/ScreenText (Hpl3ScriptScreenText.cpp)
void RegisterPostEffectFunctions(hpl::IReflection &reflection); // post effects + tone mapping (Hpl3ScriptPostEffect.cpp)
void RegisterGameplayPhysicsFunctions(hpl::IReflection &reflection);
void RegisterForceFieldFunctions(hpl::IReflection &reflection);
void ReflectXml(hpl::IReflection &reflection); // XML documents (Hpl3ScriptXml.cpp)
void RegisterSoundFunctions(hpl::IReflection &reflection); // cSound_ globals (Hpl3ScriptSound.cpp)
// cScript_SetGlobalArgString from engine code (dialog response selection).
void SetGlobalFuncArgString(int i, const std::string &x);
void SetGlobalFuncArgBool(int i, bool x);
void SetGlobalFuncArgInt(int i, int x);
void SetGlobalFuncArgFloat(int i, float x);
void RegisterWorldFxFunctions(hpl::IReflection &reflection); // light/billboard/particle globals (Hpl3ScriptWorldFx.cpp)
// Last value a script passed to cScript_SetGlobalReturnBool/Float (Hpl3ScriptArgs.cpp).
bool GetGlobalReturnBool();
float GetGlobalReturnFloat();
int GetGlobalReturnInt();
const std::string &GetGlobalReturnString();
hpl::cVector3f GetGlobalReturnVector3f();
// A new reference-counted script struct (TypeKind::RefStruct, refcount 1) to
// return through a handle; NULL for unknown types (Hpl3ScriptRegister.cpp).
void *NewScriptRefStruct(const char *asTypeName);
// cLuxEntityMessageData (refcount 1) for OnRecieveMessage, and dropping that reference.
void *NewEntityMessageData(const cLuxEntityMessage &aMessage);
void ReleaseEntityMessageData(void *apData);
// "file:line function" of the script code calling the current binding ("" outside scripts).
std::string ScriptCallerInfo();
void RegisterMathExtraFunctions(hpl::IReflection &reflection); // cMath_ functions hpl::cMath lacks (Hpl3ScriptMath.cpp) // cImGui extras, cLux_ ImGui globals (Hpl3ScriptImGui.cpp)

// Game only: resolve '#include' through the resource file index.
void InstallGameIncludeResolver();

// Registers the whole HPL3 API: types, enums, constants, hand-written
// implementations, then stubs for everything else. Returns the number of
// declarations that failed to register (logged).
int RegisterHpl3ScriptApi(hpl::IReflection &reflection);

// Default-constructs a value of a registered value type into `dst` (used by
// stubs returning values). Returns false for unknown types.
bool ConstructDefaultValue(asIScriptEngine *engine, int typeId, void *dst);

} // namespace hpl3script
