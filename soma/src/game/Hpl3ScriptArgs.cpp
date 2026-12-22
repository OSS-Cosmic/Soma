// HPL3 script API: cScript_ globals: script variables, and the arguments and
// return value of cScript_RunGlobalFunc.

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptHelpers.h"
#include "engine/Engine.h"
#include "impl/ScriptBind.h"
#include "LuxScriptObject.h"

#include <map>
#include <string>

using namespace hpl;

namespace hpl3script {

namespace {

std::map<std::string, ScriptValue> gGlobalVars;
std::map<int, ScriptValue> gGlobalArgs;
ScriptValue gGlobalReturn;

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
void SetVarVec2(const std::string &n, const cVector2f &x) { gGlobalVars[n].v2 = x; }
void SetVarVec3(const std::string &n, const cVector3f &x) { gGlobalVars[n].v3 = x; }
cVector2f GetVarVec2(const std::string &n) { return gGlobalVars[n].v2; }
cVector3f GetVarVec3(const std::string &n) { return gGlobalVars[n].v3; }
void SetArgVec2(int i, const cVector2f &x) { gGlobalArgs[i].v2 = x; }
void SetArgVec3(int i, const cVector3f &x) { gGlobalArgs[i].v3 = x; }
cVector2f GetArgVec2(int i) { return gGlobalArgs[i].v2; }
cVector3f GetArgVec3(int i) { return gGlobalArgs[i].v3; }
void SetReturnVec2(const cVector2f &x) { gGlobalReturn.v2 = x; }
void SetReturnVec3(const cVector3f &x) { gGlobalReturn.v3 = x; }
cVector2f GetReturnVec2() { return gGlobalReturn.v2; }
cVector3f GetReturnVec3() { return gGlobalReturn.v3; }

bool RunGlobalFunc(const std::string &asObj, const std::string &asClass, const std::string &asFunc) {
  return cLuxScriptObject::RunGlobalFunc(asObj, asClass, asFunc);
}

} // namespace

tScriptValueMap &AllGlobalVars() { return gGlobalVars; }

// The cScript_SetGlobalReturn* value, for native callers of cScript_RunGlobalFunc.
bool GetGlobalReturnBool() { return gGlobalReturn.b; }
float GetGlobalReturnFloat() { return gGlobalReturn.f; }
cVector3f GetGlobalReturnVector3f() { return gGlobalReturn.v3; }
int GetGlobalReturnInt() { return gGlobalReturn.i; }
const std::string &GetGlobalReturnString() { return gGlobalReturn.s; }

void SetGlobalFuncArgString(int i, const std::string &x) { SetArgString(i, x); }
void SetGlobalFuncArgBool(int i, bool x) { SetArgBool(i, x); }
void SetGlobalFuncArgInt(int i, int x) { SetArgInt(i, x); }
void SetGlobalFuncArgFloat(int i, float x) { SetArgFloat(i, x); }

void RegisterScriptArgFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("void cScript_SetGlobalVarString(const tString &in asName, const tString &in asVar)", &Gen<&SetVarString>);
  reflection.RegFunc("void cScript_SetGlobalVarBool(const tString &in asName, bool abX)", &Gen<&SetVarBool>);
  reflection.RegFunc("void cScript_SetGlobalVarInt(const tString &in asName, int alX)", &Gen<&SetVarInt>);
  reflection.RegFunc("void cScript_SetGlobalVarID(const tString &in asName, tID alX)", &Gen<&SetVarID>);
  reflection.RegFunc("void cScript_SetGlobalVarFloat(const tString &in asName, float afX)", &Gen<&SetVarFloat>);
  reflection.RegFunc("void cScript_SetGlobalVarMatrix(const tString &in asName, const cMatrixf&in a_mtxX)", &Gen<&SetVarMatrix>);
  reflection.RegFunc("void cScript_SetGlobalVarColor(const tString &in asName, const cColor&in aX)", &Gen<&SetVarColor>);
  reflection.RegFunc("tString cScript_GetGlobalVarString(const tString &in asName)", &Gen<&GetVarString>);
  reflection.RegFunc("bool cScript_GetGlobalVarBool(const tString &in asName)", &Gen<&GetVarBool>);
  reflection.RegFunc("int cScript_GetGlobalVarInt(const tString &in asName)", &Gen<&GetVarInt>);
  reflection.RegFunc("tID cScript_GetGlobalVarID(const tString &in asName)", &Gen<&GetVarID>);
  reflection.RegFunc("float cScript_GetGlobalVarFloat(const tString &in asName)", &Gen<&GetVarFloat>);
  reflection.RegFunc("cMatrixf cScript_GetGlobalVarMatrix(const tString &in asName)", &Gen<&GetVarMatrix>);
  reflection.RegFunc("cColor cScript_GetGlobalVarColor(const tString &in asName)", &Gen<&GetVarColor>);
  reflection.RegFunc("void cScript_SetGlobalArgString(int alIdx, const tString &in asVar)", &Gen<&SetArgString>);
  reflection.RegFunc("void cScript_SetGlobalArgBool(int alIdx, bool abX)", &Gen<&SetArgBool>);
  reflection.RegFunc("void cScript_SetGlobalArgInt(int alIdx, int alX)", &Gen<&SetArgInt>);
  reflection.RegFunc("void cScript_SetGlobalArgID(int alIdx, tID alX)", &Gen<&SetArgID>);
  reflection.RegFunc("void cScript_SetGlobalArgFloat(int alIdx, float afX)", &Gen<&SetArgFloat>);
  reflection.RegFunc("void cScript_SetGlobalArgMatrix(int alIdx, const cMatrixf&in a_mtxX)", &Gen<&SetArgMatrix>);
  reflection.RegFunc("void cScript_SetGlobalArgColor(int alIdx, const cColor&in aX)", &Gen<&SetArgColor>);
  reflection.RegFunc("tString cScript_GetGlobalArgString(int alIdx)", &Gen<&GetArgString>);
  reflection.RegFunc("bool cScript_GetGlobalArgBool(int alIdx)", &Gen<&GetArgBool>);
  reflection.RegFunc("int cScript_GetGlobalArgInt(int alIdx)", &Gen<&GetArgInt>);
  reflection.RegFunc("tID cScript_GetGlobalArgID(int alIdx)", &Gen<&GetArgID>);
  reflection.RegFunc("float cScript_GetGlobalArgFloat(int alIdx)", &Gen<&GetArgFloat>);
  reflection.RegFunc("cMatrixf cScript_GetGlobalArgMatrix(int alIdx)", &Gen<&GetArgMatrix>);
  reflection.RegFunc("cColor cScript_GetGlobalArgColor(int alIdx)", &Gen<&GetArgColor>);
  reflection.RegFunc("void cScript_SetGlobalReturnString(const tString &in asVar)", &Gen<&SetReturnString>);
  reflection.RegFunc("void cScript_SetGlobalReturnBool(bool abX)", &Gen<&SetReturnBool>);
  reflection.RegFunc("void cScript_SetGlobalReturnInt(int alX)", &Gen<&SetReturnInt>);
  reflection.RegFunc("void cScript_SetGlobalReturnID(tID alX)", &Gen<&SetReturnID>);
  reflection.RegFunc("void cScript_SetGlobalReturnFloat(float afX)", &Gen<&SetReturnFloat>);
  reflection.RegFunc("void cScript_SetGlobalReturnMatrix(const cMatrixf&in a_mtxX)", &Gen<&SetReturnMatrix>);
  reflection.RegFunc("void cScript_SetGlobalReturnColor(const cColor&in aX)", &Gen<&SetReturnColor>);
  reflection.RegFunc("const tString& cScript_GetGlobalReturnString()", &Gen<&GetReturnString>);
  reflection.RegFunc("bool cScript_GetGlobalReturnBool()", &Gen<&GetReturnBool>);
  reflection.RegFunc("int cScript_GetGlobalReturnInt()", &Gen<&GetReturnInt>);
  reflection.RegFunc("tID cScript_GetGlobalReturnID()", &Gen<&GetReturnID>);
  reflection.RegFunc("float cScript_GetGlobalReturnFloat()", &Gen<&GetReturnFloat>);
  reflection.RegFunc("cMatrixf cScript_GetGlobalReturnMatrix()", &Gen<&GetReturnMatrix>);
  reflection.RegFunc("cColor cScript_GetGlobalReturnColor()", &Gen<&GetReturnColor>);
  reflection.RegFunc("void cScript_SetGlobalVarVector2f(const tString &in asName, const cVector2f&in avX)", &Gen<&SetVarVec2>);
  reflection.RegFunc("void cScript_SetGlobalVarVector3f(const tString &in asName, const cVector3f&in avX)", &Gen<&SetVarVec3>);
  reflection.RegFunc("cVector2f cScript_GetGlobalVarVector2f(const tString &in asName)", &Gen<&GetVarVec2>);
  reflection.RegFunc("cVector3f cScript_GetGlobalVarVector3f(const tString &in asName)", &Gen<&GetVarVec3>);
  reflection.RegFunc("void cScript_SetGlobalArgVector2f(int alIdx, const cVector2f&in avX)", &Gen<&SetArgVec2>);
  reflection.RegFunc("void cScript_SetGlobalArgVector3f(int alIdx, const cVector3f&in avX)", &Gen<&SetArgVec3>);
  reflection.RegFunc("cVector2f cScript_GetGlobalArgVector2f(int alIdx)", &Gen<&GetArgVec2>);
  reflection.RegFunc("cVector3f cScript_GetGlobalArgVector3f(int alIdx)", &Gen<&GetArgVec3>);
  reflection.RegFunc("void cScript_SetGlobalReturnVector2f(const cVector2f&in avX)", &Gen<&SetReturnVec2>);
  reflection.RegFunc("void cScript_SetGlobalReturnVector3f(const cVector3f&in avX)", &Gen<&SetReturnVec3>);
  reflection.RegFunc("cVector2f cScript_GetGlobalReturnVector2f()", &Gen<&GetReturnVec2>);
  reflection.RegFunc("cVector3f cScript_GetGlobalReturnVector3f()", &Gen<&GetReturnVec3>);
  reflection.RegFunc("bool cScript_RunGlobalFunc(const tString&in asObjName, const tString&in asClassName, const tString&in asFuncName)",
          &Gen<&RunGlobalFunc>);
}

} // namespace hpl3script
