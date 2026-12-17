#pragma once
// HPL3 (SOMA) script API for the AngelScript engine.
//
// SOMA's scripts are written against the HPL3 API: class based map / prop /
// module scripts, `tString` strings, math value types and ~1000 global
// functions. The declarations come from the `hps_api.hps` dump that ships with
// the game (see scripts/gen_hpl3_script_api.py). Hand-written implementations
// live in Hpl3Script*.cpp; every declaration without one is registered as a
// stub that logs its first call and returns a default value, so every script
// compiles and runs while systems are filled in.

#include <angelscript.h>

#include <cstddef>
#include <cstdint>
#include <new>
#include <string>

#include "impl/ScriptBind.h"
#include "impl/ScriptMathTypes.h"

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
// A declaration forwarded to an existing C++ function (hpl::cMath, hpl::cString
// or a math type member) when `ok`; type is null for global functions.
struct NativeCast { const char *derived; const char *base; bool ok; asGENFUNC_t up; asGENFUNC_t down; };
struct AutoBinding { const char *type; const char *decl; bool ok; asGENFUNC_t func; };

// Generated tables (Hpl3ScriptApi_Generated.cpp).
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
extern const char *const kGlobalConsts[];
extern const size_t kGlobalConstCount;
extern const MemberDecl kCasts[]; // {derived, base}
extern const size_t kCastCount;
extern const NativeCast kNativeCasts[];
extern const size_t kNativeCastCount;
extern const AutoBinding kAutoBindings[];
extern const size_t kAutoBindingCount;
extern const char *const kArrayMethods[];
extern const size_t kArrayMethodCount;

// Registration entry points.
void RegisterMathFunctions(asIScriptEngine *engine);
void RegisterGameFunctions(asIScriptEngine *engine); // cLux_, cScript_, Entity_, map (Hpl3ScriptGame.cpp)
void RegisterImGuiFunctions(asIScriptEngine *engine);
void RegisterScreenTextFunctions(asIScriptEngine *engine); // cLux_ParseString*, cLux_DrawHint/ScreenText (Hpl3ScriptScreenText.cpp)
void RegisterPostEffectFunctions(asIScriptEngine *engine); // post effects + tone mapping (Hpl3ScriptPostEffect.cpp)
void RegisterComponentFunctions(asIScriptEngine *engine);
void RegisterTimers();
void RegisterGameplayPhysicsFunctions(asIScriptEngine *engine);
void RegisterForceFieldFunctions(asIScriptEngine *engine);
void RegisterEntityFunctions(asIScriptEngine *engine); // entity base-object methods (Hpl3ScriptEntity.cpp)
void RegisterSoundFunctions(asIScriptEngine *engine); // cSound_ globals + cSoundEntry (Hpl3ScriptSound.cpp)
void RegisterVoiceFunctions(asIScriptEngine *engine); // voice + dialog handlers (Hpl3ScriptVoice.cpp)
// cScript_SetGlobalArgString from engine code (dialog response selection).
void SetGlobalFuncArgString(int i, const std::string &x);
void SetGlobalFuncArgBool(int i, bool x);
void SetGlobalFuncArgInt(int i, int x);
void SetGlobalFuncArgFloat(int i, float x);
void RegisterMapCallFunctions(asIScriptEngine *engine); // cLuxMap ScriptPrepare/SetArg/Execute (Hpl3ScriptMapCall.cpp)
void RegisterWorldFxFunctions(asIScriptEngine *engine); // light/billboard/particle/effects globals (Hpl3ScriptWorldFx.cpp)
// Last value a script passed to cScript_SetGlobalReturnBool/Float (Hpl3ScriptGame.cpp).
bool GetGlobalReturnBool();
float GetGlobalReturnFloat();
int GetGlobalReturnInt();
hpl::cVector3f GetGlobalReturnVector3f();
// A new reference-counted script struct (TypeKind::RefStruct, refcount 1) to
// return through a handle; NULL for unknown types (Hpl3ScriptRegister.cpp).
void *NewScriptRefStruct(const char *asTypeName);
// cLuxEntityMessageData (refcount 1) for OnRecieveMessage, and dropping that reference.
void *NewEntityMessageData(int alX, const std::string &asX);
void ReleaseEntityMessageData(void *apData);
// "file:line function" of the script code calling the current binding ("" outside scripts).
std::string ScriptCallerInfo();
void RegisterMathExtraFunctions(asIScriptEngine *engine); // cMath_ functions hpl::cMath lacks (Hpl3ScriptMath.cpp) // cImGui extras, cLux_ ImGui globals (Hpl3ScriptImGui.cpp)

// Game only: resolve '#include' through the resource file index.
void InstallGameIncludeResolver();

// Registers the whole HPL3 API: types, enums, constants, hand-written
// implementations, then stubs for everything else. Returns the number of
// declarations that failed to register (logged).
int RegisterHpl3ScriptApi(asIScriptEngine *engine);

// Default-constructs a value of a registered value type into `dst` (used by
// stubs returning values). Returns false for unknown types.
bool ConstructDefaultValue(asIScriptEngine *engine, int typeId, void *dst);

// Vetoes handle downcasts (cast<Derived>(base)) of real objects that are not
// of the derived type.
void SetCastCheck(const char *derived, bool (*check)(void *));

// Statistics of stub calls, for the debug log.
void LogStubSummary();

} // namespace hpl3script
