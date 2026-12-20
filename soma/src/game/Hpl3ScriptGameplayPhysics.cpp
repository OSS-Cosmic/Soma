#include "Hpl3ScriptApi.h"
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
void EntityClosest(iLuxEntity *e, const tString &callback, const cVector3f &start, const cVector3f &dir, float length) {
  if(!e || IsNullObject(e) || !e->GetScriptComponent()) return;
  float distance; cVector3f normal;
  auto *body=ClosestBody(start,dir,length,distance,normal);
  QueueClosest(e,callback,body!=nullptr,distance,normal,body);
}
bool ShapeCollision(iLuxEntity *e,iCollideShape *shape,const ScriptMatrix &matrix,cLuxMap *map) {
  if(!e || IsNullObject(e) || !shape) return false;
  if(!map) map=e->GetMap();
  if(!map) return false;
  cCollideData data; data.SetMaxSize(1);
  for(int i=0;i<e->GetBodyNum();++i) {
    auto *b=e->GetBody(i);
    if(b && map->GetPhysicsWorld()->CheckShapeCollision(shape,matrix,b->GetShape(),b->GetWorldMatrix(),data,1,false)) return true;
  }
  return false;
}
bool BodyCollision(iLuxEntity *e,iPhysicsBody *b,cLuxMap *m) {
  return b && !IsNullObject(b) && ShapeCollision(e,b->GetShape(),ScriptMatrix(b->GetWorldMatrix()),m);
}
bool CharacterCollision(iLuxEntity *e,iCharacterBody *b,cLuxMap *m) { return b && !IsNullObject(b) && BodyCollision(e,b->GetCurrentBody(),m); }
bool PlayerCollision(iLuxEntity *e) { return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpPlayer && CharacterCollision(e,Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody(),nullptr); }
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
void EntityClosestChar(iLuxEntity *e,const tString &callback,const cVector3f &start,const cVector3f &dir,float length,bool dynamic) {
  if(!e || IsNullObject(e) || !e->GetScriptComponent()) return;
  S_cLuxClosestCharCollider result;
  bool hit=ClosestChar(start,dir,length,dynamic,&result);
  QueueClosest(e,callback,hit,result.mfDistance,result.mvNormal,static_cast<iPhysicsBody*>(result.mpBody));
}
void PropCallback(iLuxProp *p,bool b) { if(p && !IsNullObject(p)) p->SetScriptCollisionCallbackActive(b); }
bool PropCallbackActive(iLuxProp *p) { return p && !IsNullObject(p) && p->GetScriptCollisionCallbackActive(); }
void PropEnable(iLuxProp *p) { if(p && !IsNullObject(p)) p->EnableBodyCollisionCallback(); }
void PropUntilStopped(iLuxProp *p) { if(p && !IsNullObject(p)) p->EnableCharCollisionUntilStopped(); }
}
void ClearGameplayPhysicsQueries(cLuxMap *map) { gClosestResults.Clear(map); }
void DeliverGameplayPhysicsQueries(cLuxMap *map) {
  gClosestResults.Drain(map,[map](ClosestResult &result) {
    if(result.scriptLifetime.expired()) return;
    auto *entity=map->GetEntityByID(result.entityID);
    if(!entity || entity->GetScriptComponent()!=result.script) return;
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
    using A=cLuxScriptObject::cArg;
    A args[]={A::B(hit),A::F(distance),A::O(&normal),A::O(body)};
    tString decl="void "+result.callback+"(bool, float, const cVector3f&in, iPhysicsBody@)";
    entity->GetScriptComponent()->GetObject()->CallArgs(decl.c_str(),args,4);
  });
}
void RegisterGameplayPhysicsFunctions(asIScriptEngine *) {
  RegFunc("iPhysicsBody@ cLux_GetClosestBody(const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength, float &out afDistance, cVector3f &out avSurfaceNormal)",&Gen<&ClosestBody>);
  RegFunc("bool cLux_GetClosestCharCollider(const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength, bool abCheckDynamic, cLuxClosestCharCollider @apOutput)",&Gen<&ClosestChar>);
  for(const char *type : {"iLuxEntity","cLuxArea","cLuxProp","cLuxCritter","cLuxAgent","cLuxLiquidArea","cLuxSoundscapeArea","cLuxVisibilityArea","cLuxVisibilityPortal"}) {
    RegMethod(type,"void GetClosestCharCollider(const tString&in asCallbackFunc, const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength, bool abCheckDynamic)",&GenObj<&EntityClosestChar>);
    RegMethod(type,"bool CheckBodyCollision(iPhysicsBody @apBody, cLuxMap @apMap)",&GenObj<&BodyCollision>);
    RegMethod(type,"bool CheckCharacterCollision(iCharacterBody @apBody, cLuxMap @apMap)",&GenObj<&CharacterCollision>);
    RegMethod(type,"bool CollidesWithPlayer()",&GenObj<&PlayerCollision>);
    RegMethod(type,"void GetClosestBody(const tString&in asCallbackFunc, const cVector3f&in avStart, const cVector3f&in avDir, float afRayLength)",&GenObj<&EntityClosest>);
  }
  RegMethod("cLuxProp","void SetScriptCollisionCallbackActive(bool abX)",&GenObj<&PropCallback>);
  RegMethod("cLuxProp","bool GetScriptCollisionCallbackActive()",&GenObj<&PropCallbackActive>);
  RegMethod("cLuxProp","void EnableBodyCollisionCallback()",&GenObj<&PropEnable>);
  RegMethod("cLuxProp","void EnableCharCollisionUntilStopped()",&GenObj<&PropUntilStopped>);
}
}
