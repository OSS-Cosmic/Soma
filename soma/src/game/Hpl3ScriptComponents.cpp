#include "Hpl3ScriptApi.h"
#include "LuxEntityComponent.h"
#include "LuxEntity.h"
#include "impl/ScriptBind.h"
#include "scriptarray.h"
namespace hpl3script {
namespace {
template<class T> T* Create(iLuxEntity* e) {
 if(!e || hpl::script::IsNullObject(e)) return nullptr;
 for(auto* c:e->GetComponents()) if(auto* found=dynamic_cast<T*>(c)) return found;
 auto* c=new T(e); e->AddComponent(c); return c;
}
cLuxCharMover* CreateMover(iLuxEntity* e, iCharacterBody* body) {
 auto* mover=Create<cLuxCharMover>(e);
 if(mover) mover->SetCharacterBody(body);
 return mover;
}
iLuxEntity* cLuxCharMover_GetEntity(cLuxCharMover* c) { return c->GetEntity(); }
int cLuxCharMover_GetType(cLuxCharMover* c) { return c->GetType(); }
void cLuxCharMover_MoveToPos(cLuxCharMover* c, const cVector3f& p, bool slow) { c->MoveToPos(p,slow); }
void cLuxCharMover_TurnToAngle(cLuxCharMover* c, float x) { c->TurnToAngle(x); }
void cLuxCharMover_StopTurning(cLuxCharMover* c) { c->StopTurning(); }
void cLuxCharMover_SetMaxForwardSpeed(cLuxCharMover* c, float x) { c->SetMaxForwardSpeed(x); }
float cLuxCharMover_GetMoveSpeed(cLuxCharMover* c) { return c->GetMoveSpeed(); }
iCharacterBody* cLuxCharMover_GetCharBody(cLuxCharMover* c) { return c->GetCharBody(); }
iLuxEntity* cLuxHeadTracker_GetEntity(cLuxHeadTracker* c) { return c->GetEntity(); }
int cLuxHeadTracker_GetType(cLuxHeadTracker* c) { return c->GetType(); }
void cLuxCharMover_LoadFromVariables(cLuxCharMover* c, cResourceVarsObject* v) { c->LoadFromVariables(v); }
void cLuxHeadTracker_LoadFromVariables(cLuxHeadTracker* c, cResourceVarsObject* v) { c->LoadFromVariables(v); }
void cLuxHeadTracker_SetMaxAngle(cLuxHeadTracker* c, float x) { c->SetMaxAngle(x); }
void cLuxHeadTracker_SetMoveSpeedMul(cLuxHeadTracker* c, float x) { c->SetMoveSpeedMul(x); }
void cLuxHeadTracker_SetMoveMaxSpeed(cLuxHeadTracker* c, float x) { c->SetMoveMaxSpeed(x); }
void cLuxHeadTracker_SetAngleOffset(cLuxHeadTracker* c, float x) { c->SetAngleOffset(x); }
float cLuxHeadTracker_GetMaxAngle(cLuxHeadTracker* c) { return c->GetMaxAngle(); }
bool cLuxHeadTracker_IsActive(cLuxHeadTracker* c) { return c->IsActive(); }
void cLuxHeadTracker_SetActive(cLuxHeadTracker* c, bool x) { c->SetActive(x); }
void cLuxHeadTracker_SetTrackEntity(cLuxHeadTracker* c, iLuxEntity* e) { c->SetTrackEntity(e); }
void cLuxCharMover_SetTurnSpeedMul(cLuxCharMover* c, float x) { c->SetTurnSpeedMul(x); }
void cLuxCharMover_SetTurnMaxSpeed(cLuxCharMover* c, float x) { c->SetTurnMaxSpeed(x); }
void cLuxCharMover_SetupWallAvoidance(cLuxCharMover* c, float radius, float steer, int samples) { c->SetupWallAvoidance(radius,steer,samples); }
void cLuxCharMover_SetupDynamicObjectAvoidance(cLuxCharMover* c, float distance, float mass, float steer) { c->SetupDynamicObjectAvoidance(distance,mass,steer); }
void cLuxCharMover_SetWallAvoidanceActive(cLuxCharMover* c, bool x) { c->SetWallAvoidanceActive(x); }
void cLuxCharMover_SetDynamicObjectAvoidanceActive(cLuxCharMover* c, bool x) { c->SetDynamicObjectAvoidanceActive(x); }
void HeadSetup(cLuxHeadTracker* c, CScriptArray& names, CScriptArray& muls) {
 std::vector<tString> n; std::vector<float> m;
 for(asUINT i=0;i<names.GetSize();++i) n.push_back(*static_cast<tString*>(names.At(i)));
 for(asUINT i=0;i<muls.GetSize();++i) m.push_back(*static_cast<float*>(muls.At(i)));
 c->Setup(n,m);
}

}
void RegisterComponentFunctions(asIScriptEngine*) {
 RegFunc("cLuxCharMover@ cLux_CreateEntityComponent_CharMover(iLuxEntity@ apEntity, iCharacterBody@ apCharBody)", &Gen<&CreateMover>);
 RegMethod("cLuxCharMover","iLuxEntity@ GetEntity()", &GenObj<&cLuxCharMover_GetEntity>);
 RegMethod("cLuxCharMover","eLuxEntityComponentType GetType()", &GenObj<&cLuxCharMover_GetType>);
 RegMethod("cLuxCharMover","void MoveToPos(const cVector3f&in p, bool slow=false)", &GenObj<&cLuxCharMover_MoveToPos>);
 RegMethod("cLuxCharMover","void StopTurning()", &GenObj<&cLuxCharMover_StopTurning>);
 RegMethod("cLuxCharMover","void SetMaxForwardSpeed(float x)", &GenObj<&cLuxCharMover_SetMaxForwardSpeed>);
 RegMethod("cLuxCharMover","iCharacterBody@ GetCharBody()", &GenObj<&cLuxCharMover_GetCharBody>);
 RegFunc("cLuxHeadTracker@ cLux_CreateEntityComponent_HeadTracker(iLuxEntity@ e)", &Gen<&Create<cLuxHeadTracker>>);
 RegMethod("cLuxHeadTracker","void Setup(array<tString> &in names, array<float> &in muls)", &GenObj<&HeadSetup>);
 RegMethod("cLuxCharMover","void TurnToAngle(float x)", &GenObj<&cLuxCharMover_TurnToAngle>);
 RegMethod("cLuxHeadTracker","iLuxEntity@ GetEntity()", &GenObj<&cLuxHeadTracker_GetEntity>);
 RegMethod("cLuxHeadTracker","eLuxEntityComponentType GetType()", &GenObj<&cLuxHeadTracker_GetType>);
 RegMethod("cLuxCharMover","void LoadFromVariables(cResourceVarsObject@ v)", &GenObj<&cLuxCharMover_LoadFromVariables>);
 RegMethod("cLuxHeadTracker","void LoadFromVariables(cResourceVarsObject@ v)", &GenObj<&cLuxHeadTracker_LoadFromVariables>);
 RegMethod("cLuxHeadTracker","void SetMaxAngle(float x)", &GenObj<&cLuxHeadTracker_SetMaxAngle>);
 RegMethod("cLuxHeadTracker","void SetMoveSpeedMul(float x)", &GenObj<&cLuxHeadTracker_SetMoveSpeedMul>);
 RegMethod("cLuxHeadTracker","void SetMoveMaxSpeed(float x)", &GenObj<&cLuxHeadTracker_SetMoveMaxSpeed>);
 RegMethod("cLuxHeadTracker","void SetAngleOffset(float x)", &GenObj<&cLuxHeadTracker_SetAngleOffset>);
 RegMethod("cLuxHeadTracker","float GetMaxAngle()", &GenObj<&cLuxHeadTracker_GetMaxAngle>);
 RegMethod("cLuxHeadTracker","bool IsActive()", &GenObj<&cLuxHeadTracker_IsActive>);
 RegMethod("cLuxHeadTracker","void SetActive(bool x)", &GenObj<&cLuxHeadTracker_SetActive>);
 RegMethod("cLuxHeadTracker","void SetTrackEntity(iLuxEntity@ e)", &GenObj<&cLuxHeadTracker_SetTrackEntity>);
 RegMethod("cLuxCharMover","void SetTurnSpeedMul(float x)", &GenObj<&cLuxCharMover_SetTurnSpeedMul>);
 RegMethod("cLuxCharMover","void SetTurnMaxSpeed(float x)", &GenObj<&cLuxCharMover_SetTurnMaxSpeed>);
 RegMethod("cLuxCharMover","void SetupWallAvoidance(float radius, float steer, int samples)", &GenObj<&cLuxCharMover_SetupWallAvoidance>);
 RegMethod("cLuxCharMover","void SetupDynamicObjectAvoidance(float distance, float mass, float steer)", &GenObj<&cLuxCharMover_SetupDynamicObjectAvoidance>);
 RegMethod("cLuxCharMover","void SetWallAvoidanceActive(bool x)", &GenObj<&cLuxCharMover_SetWallAvoidanceActive>);
 RegMethod("cLuxCharMover","void SetDynamicObjectAvoidanceActive(bool x)", &GenObj<&cLuxCharMover_SetDynamicObjectAvoidanceActive>);
}
}
