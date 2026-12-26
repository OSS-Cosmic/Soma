#include "Hpl3ScriptApi.h"
#include "engine/Engine.h"
#include "LuxBase.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxEntity.h"
#include "LuxEntityScript.h"
#include "LuxProp.h"
#include "LuxPlayer.h"
#include "physics/CharacterBody.h"
#include "physics/CollideShape.h"
#include "Hpl3ScriptApi_Structs.h"
#include "physics/PhysicsWorld.h"
#include "physics/PhysicsBody.h"
#include <limits>
#include "LuxGameplayQueryQueue.h"
#include "Hpl3ScriptHelpers.h"
#include "LuxMapHelper.h"
#include "LuxVoiceHandler.h"
#include "impl/ScriptBind.h"

using namespace hpl;
namespace hpl3script {
namespace {
struct ClosestResult {
  int entityID;
  cLuxEntityScript *script;
  tString callback;
  bool hit;
  float distance;
  cVector3f normal;
  iPhysicsBody *body;
  int bodyID;
  std::weak_ptr<void> scriptLifetime,bodyLifetime;
};
cLuxGameplayQueryQueue<cLuxMap, ClosestResult> gClosestResults;
void QueueClosest(iLuxEntity *e,const tString &callback,bool hit,float distance,const cVector3f &normal,iPhysicsBody *body) {
  gClosestResults.Push(e->GetMap(), {e->GetID(),e->GetScriptComponent(),callback,hit,distance,normal,body,body ? body->GetUniqueID() : -1,e->GetScriptComponent()->GetQueryLifetimeToken(),body ? body->GetQueryLifetimeToken() : std::weak_ptr<void>()});
}
struct ClosestRay : iPhysicsRayCallback {
  iPhysicsBody *body = nullptr;
  float distance = std::numeric_limits<float>::max();
  bool characterCollider=false, dynamic=true;
  cVector3f normal = cVector3f(0);
  bool BeforeIntersect(iPhysicsBody *b) override { return b && b->GetCollide() && !b->IsCharacter() && (!characterCollider || (b->GetCollideCharacter() && (dynamic || b->GetMass()==0))); }
  bool OnIntersect(iPhysicsBody *b, cPhysicsRayParams *p) override {
    if(BeforeIntersect(b) && p->mfDist < distance) { body=b; distance=p->mfDist; normal=p->mvNormal; }
    return true;
  }
};
iPhysicsBody *ClosestBody(const cVector3f &start, const cVector3f &dir, float length, float &distance, cVector3f &normal) {
  distance=0; normal=cVector3f(0);
  auto *map = Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : nullptr;
  if(!map || length<=0) return nullptr;
  ClosestRay ray;
  map->GetPhysicsWorld()->CastRay(&ray,start,start+dir*length,true,true,false,true);
  if(ray.body) { distance=ray.distance; normal=ray.normal; }
  return ray.body;
}
bool ClosestChar(const cVector3f &start,const cVector3f &dir,float length,bool dynamic,S_cLuxClosestCharCollider *out) {
  if(!out || IsNullObject(out)) return false;
  *out={};
  auto *map=Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : nullptr;
  if(!map || length<=0) return false;
  ClosestRay ray; ray.characterCollider=true; ray.dynamic=dynamic;
  map->GetPhysicsWorld()->CastRay(&ray,start,start+dir*length,true,true,false,true);
  if(!ray.body) return false;
  out->mpBody=ray.body; out->mfDistance=ray.distance; out->mvNormal=ray.normal;
  return true;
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
}
void QueueClosestBody(iLuxEntity *e, const tString &callback, const cVector3f &start, const cVector3f &dir, float length) {
  if(!e->GetScriptComponent()) return;
  float distance; cVector3f normal;
  auto *body=ClosestBody(start,dir,length,distance,normal);
  QueueClosest(e,callback,body!=nullptr,distance,normal,body);
}
void QueueMapClosestBody(cLuxMap *map, const tString &callback, const cVector3f &start, const cVector3f &dir, float length) {
  float distance; cVector3f normal;
  auto *body=ClosestBody(start,dir,length,distance,normal);
  gClosestResults.Push(map, {-1,nullptr,callback,body!=nullptr,distance,normal,body,body ? body->GetUniqueID() : -1,
                             std::weak_ptr<void>(),body ? body->GetQueryLifetimeToken() : std::weak_ptr<void>()});
}
void QueueClosestCharCollider(iLuxEntity *e,const tString &callback,const cVector3f &start,const cVector3f &dir,float length,bool dynamic) {
  if(!e->GetScriptComponent()) return;
  S_cLuxClosestCharCollider result;
  bool hit=ClosestChar(start,dir,length,dynamic,&result);
  QueueClosest(e,callback,hit,result.mfDistance,result.mvNormal,static_cast<iPhysicsBody*>(result.mpBody));
}
bool GroundRay(const cVector3f &start,float length,bool dynamic,float &distance) {
  S_cLuxClosestCharCollider result;
  if(!ClosestChar(start,cVector3f(0,-1,0),length,dynamic,&result)) return false;
  distance=result.mfDistance;
  return true;
}
void ClearGameplayPhysicsQueries(cLuxMap *map) { gClosestResults.Clear(map); }
void DeliverGameplayPhysicsQueries(cLuxMap *map) {
  gClosestResults.Drain(map,[map](ClosestResult &result) {
    const bool toMap=result.script==nullptr; // asked for by the map's own script
    auto *entity=toMap ? nullptr : map->GetEntityByID(result.entityID);
    if(!toMap && (result.scriptLifetime.expired() || !entity || entity->GetScriptComponent()!=result.script)) return;
    // Results hold identity only, never ownership of physics bodies. A deleted
    // body (including an address reused for another body) becomes a miss.
    iPhysicsBody *body=nullptr;
    if(result.body && !result.bodyLifetime.expired()) {
      for (auto *candidate : map->GetPhysicsWorld()->GetBodies()) {
        if(candidate==result.body && candidate->GetUniqueID()==result.bodyID) { body=candidate; break; }
      }
    }
    bool hit=result.hit && body;
    float distance=hit ? result.distance : 0;
    cVector3f normal=hit ? result.normal : cVector3f(0);
    if(toMap) {
      LuxCallMapScript("void", result.callback, "bool, float, const cVector3f&in, iPhysicsBody@", [&](asIScriptContext *ctx) {
        ctx->SetArgByte(0,hit); ctx->SetArgFloat(1,distance); ctx->SetArgObject(2,&normal); ctx->SetArgObject(3,body);
      });
      return;
    }
    using A=cLuxScriptObject::cArg;
    A args[]={A::B(hit),A::F(distance),A::O(&normal),A::O(body)};
    tString decl="void "+result.callback+"(bool, float, const cVector3f&in, iPhysicsBody@)";
    entity->GetScriptComponent()->GetObject()->CallArgs(decl.c_str(),args,4);
  });
}
void RegisterGameplayPhysicsFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("iPhysicsBody@ cLux_GetClosestBody(const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength, float &out afDistance, cVector3f &out avSurfaceNormal)",&Gen<&ClosestBody>);
  reflection.RegFunc("bool cLux_GetClosestCharCollider(const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength, bool abCheckDynamic, cLuxClosestCharCollider @apOutput)",&Gen<&ClosestChar>);
  reflection.RegFunc("bool cLux_GetClosestEntity(const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength, int alIteractType, bool abCheckLineOfSight, cLuxClosestEntityData @apOutput)",&GetClosestEntityGeneric);
}
}
