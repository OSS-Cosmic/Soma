// HPL3 script API: cLuxMap's iScriptUserClassInterface calls
// (ScriptPrepare / SetArg* / ScriptExecute / GetReturn*). Scripts use them to
// run callbacks named in level data, e.g. the camera animation node
// CallbackFunc in PlayerState_InteractiveCameraAnimation.hps.
//
// Retail ScriptPrepare(decl): a '$' in decl is removed and decl is looked up
// as a global function of the map module; otherwise it is a method of the map
// class instance. The call runs in its own context so it can be made from
// inside a running script.

#include "Hpl3ScriptApi.h"
#include "system/Trace.h"
#include "impl/ScriptBind.h"

#include <algorithm>
#include <cstdlib>
#include <string>

#include "LuxBase.h"
#include "LuxMap.h"
#include "LuxMapHelper.h"
#include "LuxEntity.h"
#include "impl/PhysicsBodyNewton.h"
#include <Newton.h>
#include "LuxPlayer.h"
#include "physics/CharacterBody.h"
#include "scene/Camera.h"
#include "LuxArea.h"
#include "LuxProp.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "physics/PhysicsBody.h"
#include "math/BoundingVolume.h"
#include "Hpl3ScriptApi_Structs.h"
#include "impl/SqScript.h"

using namespace hpl;

namespace hpl3script {

namespace {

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

bool MapScriptPrepare(cLuxMap *m, const std::string &asDecl) {
  ReleasePrepared();
  asIScriptObject *pObj = nullptr;
  asIScriptFunction *f = FindMapFunction(m, asDecl, &pObj);
  if (f == nullptr) {
    HPL_Info("Game", "Map script callback not found: '%s'", asDecl.c_str());
    return false;
  }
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
bool MapScriptPrepareFast(cLuxMap *m, const std::string &asDecl, int) { return MapScriptPrepare(m, asDecl); }

bool MapScriptMethodExists(cLuxMap *m, const std::string &asDecl) {
  asIScriptObject *pObj = nullptr;
  return FindMapFunction(m, asDecl, &pObj) != nullptr;
}
bool MapScriptMethodExistsFast(cLuxMap *m, const std::string &asDecl, int) { return MapScriptMethodExists(m, asDecl); }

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
    HPL_Error("Game", false, "Script exception in map callback '%s' (map %s): %s", f ? f->GetDeclaration() : "",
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

// cGlobalScriptFuncs::GetClosestEntity (0x92f1f0): forwards to
// cLuxMapHelper::GetClosestEntity and fills the output struct. The port's
// helper has no interact type / line of sight filter yet.
bool GetClosestEntity(const cVector3f &avStart, const cVector3f &avDir, float afRayLength, int, bool,
                      S_cLuxClosestEntityData *apOut) {
  float fDist = 0;
  iPhysicsBody *pBody = nullptr;
  iLuxEntity *pEntity = nullptr;
  bool bRet = Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHelper &&
              Interface<cLuxBase>::Get()->mpMapHelper->GetClosestEntity(avStart, avDir, afRayLength, &fDist, &pBody, &pEntity);
  if (apOut && !IsNullObject(apOut)) {
    apOut->mfDistance = fDist;
    apOut->mpBody = pBody;
    apOut->mpEntity = pEntity;
  }
  return bRet;
}

// AngelScript releases object-handle arguments of generic calls itself after the
// call (asCContext::CallGeneric), so the output handle must not be released here.
void GetClosestEntityGeneric(asIScriptGeneric *g) {
  const cVector3f &vStart = **static_cast<cVector3f **>(g->GetAddressOfArg(0));
  const cVector3f &vDir = **static_cast<cVector3f **>(g->GetAddressOfArg(1));
  float fLength = *static_cast<float *>(g->GetAddressOfArg(2));
  int lType = *static_cast<int *>(g->GetAddressOfArg(3));
  bool bLOS = *static_cast<bool *>(g->GetAddressOfArg(4));
  void *pOut = *static_cast<void **>(g->GetAddressOfArg(5));
  bool bRet = GetClosestEntity(vStart, vDir, fLength, lType, bLOS, static_cast<S_cLuxClosestEntityData *>(pOut));
  g->SetReturnByte(bRet ? 1 : 0);
}

} // namespace

void RegisterMapCallFunctions(asIScriptEngine *) {
  RegFunc("bool cLux_GetClosestEntity(const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength, int alIteractType, bool abCheckLineOfSight, cLuxClosestEntityData @apOutput)",
          &GetClosestEntityGeneric);
  RegMethod("cLuxMap", "bool ScriptPrepare(const tString&in asMethod)", &GenObj<&MapScriptPrepare>);
  RegMethod("cLuxMap", "bool ScriptPrepareFast(const tString&in asMethod, int alId)", &GenObj<&MapScriptPrepareFast>);
  RegMethod("cLuxMap", "bool ScriptExecute()", &GenObj<&MapScriptExecute>);
  RegMethod("cLuxMap", "bool ScriptMethodExists(const tString&in asMethod)", &GenObj<&MapScriptMethodExists>);
  RegMethod("cLuxMap", "bool ScriptMethodExistsFast(const tString&in asMethod, int alId)", &GenObj<&MapScriptMethodExistsFast>);
  RegMethod("cLuxMap", "void SetArgBool(int alArgNum, bool abVal)", &GenObj<&MapSetArgBool>);
  RegMethod("cLuxMap", "void SetArgInt(int alArg, int alX)", &GenObj<&MapSetArgInt>);
  RegMethod("cLuxMap", "void SetArgFloat(int alArg, float afX)", &GenObj<&MapSetArgFloat>);
  RegMethod("cLuxMap", "void SetArgString(int alArg, const tString &in asStr)", &GenObj<&MapSetArgString>);
  RegMethod("cLuxMap", "void SetArgVector2f(int alArg, const cVector2f &in avX)", &GenObj<&MapSetArgVec2f>);
  RegMethod("cLuxMap", "void SetArgVector3f(int alArg, const cVector3f &in avX)", &GenObj<&MapSetArgVec3f>);
  RegMethod("cLuxMap", "void SetArgVector2l(int alArg, const cVector2l &in avX)", &GenObj<&MapSetArgVec2l>);
  RegMethod("cLuxMap", "void SetArgVector3l(int alArg, const cVector3l &in avX)", &GenObj<&MapSetArgVec3l>);
  RegMethod("cLuxMap", "bool GetReturnBool()", &GenObj<&MapGetReturnBool>);
  RegMethod("cLuxMap", "int GetReturnInt()", &GenObj<&MapGetReturnInt>);
  RegMethod("cLuxMap", "float GetReturnFloat()", &GenObj<&MapGetReturnFloat>);
  RegMethod("cLuxMap", "tString GetReturnString()", &GenObj<&MapGetReturnString>);
}

} // namespace hpl3script
