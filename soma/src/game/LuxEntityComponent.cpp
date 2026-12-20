#include "LuxEntityComponent.h"
#include "LuxEntity.h"
#include "LuxProp_Script.h"
#include "physics/CharacterBody.h"
#include "resources/Resources.h"
#include <cmath>
#include <sstream>
#include "LuxComponentMath.h"
#include "LuxMap.h"
#include "scene/World.h"
#include "scene/MeshEntity.h"
#include "scene/Entity3D.h"
#include "graphics/BoneState.h"
#include "graphics/Mesh.h"
#include "graphics/Skeleton.h"
#include "graphics/Bone.h"
#include "math/Quaternion.h"
#include "physics/PhysicsWorld.h"
#include "physics/PhysicsBody.h"
#include "math/Math.h"
iCharacterBody* cLuxCharMover::GetCharBody() {
 if(mpCharBody) return mpCharBody;
 auto* prop=dynamic_cast<cLuxProp_Script*>(mpEntity);
 return prop?prop->GetAgentCharBody():nullptr;
}
void cLuxCharMover::LoadFromVariables(cResourceVarsObject* v) {
 if(!v) return;
 msIdleAnim=v->GetVarString("CharMover_IdleAnim","");
 msWalkAnim=v->GetVarString("CharMover_WalkAnim","");
 msRunAnim=v->GetVarString("CharMover_RunAnim","");
 msBackwardAnim=v->GetVarString("CharMover_BackwardAnim","");
 msCurrentAnim.clear();
}
void cLuxCharMover::Update(float dt) {
 auto* body=GetCharBody();
 if(!body || dt<=0 || !std::isfinite(dt)) return;
 if(mbTurning) body->SetYaw(luxcomponent::ApproachAngle(body->GetYaw(),mfYaw,mfTurnMul,mfTurnMax,dt));
 if(!mbMoving) { UpdateAnimation(false); return; }
 cVector3f delta=mvGoal-body->GetFeetPosition();
 float distance=std::sqrt(delta.x*delta.x+delta.z*delta.z);
 if(distance<0.05f) { mbMoving=false; body->StopMovement(); return; }
 cVector3f direction=Steer(cVector3f(delta.x/distance,0,delta.z/distance));
 body->SetYaw(luxcomponent::ApproachAngle(body->GetYaw(),std::atan2(-direction.x,-direction.z),mfTurnMul,mfTurnMax,dt));
 float speed=std::min(mfSpeed,distance/dt);
 if(mbSlow) speed=std::min(speed,distance*2.0f);
 body->SetMaxPositiveMoveSpeed(eCharDir_Forward,mfSpeed);
 body->SetMoveSpeed(eCharDir_Forward,speed);
 body->Move(eCharDir_Forward,1.0f);
 UpdateAnimation(true);
}

int cLuxCharMover::PlayAnimation(const tString& name, float fade, bool loop,
                                bool transition, const tString& callback) {
 auto* prop = dynamic_cast<iLuxProp*>(mpEntity);
 if (!prop) return -1;
 // The prop owns transitions, animation events and the map callback.
 const int index = prop->PlayAnimation(name, fade, loop, transition, callback);
 if (index >= 0) {
  mlScriptLoop = loop ? index : -1;
  msCurrentAnim.clear();
 }
 return index;
}

void cLuxCharMover::UpdateAnimation(bool moving) {
 if (auto* prop = dynamic_cast<iLuxProp*>(mpEntity)) {
  if (prop->HasPendingAnimation()) return;
  if (mlScriptLoop >= 0 && prop->GetCurrentAnimIndex() == mlScriptLoop) return;
  mlScriptLoop = -1;
 }
 auto* mesh=mpEntity->GetMeshEntity();
 const tString& name=moving?msWalkAnim:msIdleAnim;
 if(!mesh || name.empty() || name==msCurrentAnim) return;
 if(mesh->GetAnimationStateFromName(name)) { mesh->PlayFadeToName(name,true,0.3f); msCurrentAnim=name; }
}
namespace {
struct WallRay: iPhysicsRayCallback {
 iPhysicsBody* self; float distance; cVector3f normal=0;
 explicit WallRay(iPhysicsBody* body,float length):self(body),distance(length) {}
 bool BeforeIntersect(iPhysicsBody* b) { return b!=self && b->GetCollideCharacter() && b->GetCollide(); }
 bool OnIntersect(iPhysicsBody* b,cPhysicsRayParams* hit) {
  if(BeforeIntersect(b) && hit->mfDist<distance) { distance=hit->mfDist; normal=hit->mvNormal; }
  return true;
 }
};
}
cVector3f cLuxCharMover::Steer(const cVector3f& direction) {
 auto* body=GetCharBody(); auto* self=body?body->GetCurrentBody():nullptr;
 if(!self) return direction;
 auto* world=self->GetWorld(); cVector3f result=direction, origin=body->GetPosition();
 if(mbWall && mfWallRadius>0) {
  for(int i=0;i<mlWallSamples;++i) {
   float angle=mlWallSamples==1?0:(float(i)/(mlWallSamples-1)-0.5f)*luxcomponent::Pi;
   float sn=std::sin(angle), cs=std::cos(angle);
   cVector3f ray(direction.x*cs-direction.z*sn,0,direction.x*sn+direction.z*cs);
   WallRay hit(self,mfWallRadius);
   world->CastRay(&hit,origin,origin+ray*mfWallRadius,true,true,false,true);
   float weight=luxcomponent::AvoidanceWeight(hit.distance,mfWallRadius)*mfWallSteer/mlWallSamples;
   result.x+=hit.normal.x*weight; result.z+=hit.normal.z*weight;
  }
 }
 if(mbDynamic && mfDynamicDistance>0) {
  for (auto* other : world->GetBodies()) {
   if(other==self || !other->GetCollide() || !other->GetCollideCharacter() || other->GetMass()<=0 || other->GetMass()<mfDynamicMass) continue;
   cVector3f delta=origin-other->GetWorldPosition();
   if(std::fabs(delta.y)>body->GetSize().y) continue;
   float d=std::sqrt(delta.x*delta.x+delta.z*delta.z);
   if(d<0.0001f) continue;
   float weight=luxcomponent::AvoidanceWeight(d,mfDynamicDistance)*mfDynamicSteer;
   result.x+=delta.x/d*weight; result.z+=delta.z/d*weight;
  }
 }
 return result;
}
void cLuxHeadTracker::SetTrackEntity(iLuxEntity* target) {
 mlTargetID=target && target->GetMap()==mpEntity->GetMap()?target->GetID():-1;
}
void cLuxHeadTracker::Setup(const std::vector<tString>& names,const std::vector<float>& muls) {
 auto* mesh=mpEntity->GetMeshEntity();
 if(mesh) for(const auto& bone:mvBones) if(auto* state=mesh->GetBoneStateFromName(bone.name)) {
  state->SetPostTransform(cMatrixf::Identity); state->SetUsePostTransform(false);
 }
 mvBones.clear();
 for(size_t i=0;i<names.size() && i<muls.size();++i)
  if(std::isfinite(muls[i])) {
   cVector3f axis(0,1,0);
   auto* skeleton=mesh?mesh->GetMesh()->GetSkeleton():nullptr;
   if(skeleton) if(auto* rest=skeleton->GetBoneByName(names[i]))
    axis=cMath::MatrixMul3x3(rest->GetInvWorldTransform(),axis);
   axis.Normalize();
   mvBones.push_back({names[i],muls[i],axis});
  }
}
void cLuxHeadTracker::Update(float dt) {
 auto* mesh=mpEntity->GetMeshEntity();
 if(!mesh || mvBones.empty()) return;
 auto* target=mlTargetID<0?nullptr:mpEntity->GetMap()->GetEntityByID(mlTargetID);
 float wanted=0;
 auto* bone=mesh->GetBoneStateFromName(mvBones.back().name);
 if(mbActive && target && bone && target->GetAttachEntity()) {
  cVector3f delta=target->GetAttachEntity()->GetWorldPosition()-bone->GetWorldPosition();
  cMatrixf frame=mesh->GetWorldMatrix();
  if(!msChestBone.empty()) if(auto* chest=mesh->GetBoneStateFromName(msChestBone)) {
   auto* skeleton=mesh->GetMesh()->GetSkeleton();
   if(skeleton) if(auto* rest=skeleton->GetBoneByName(msChestBone))
    frame=cMath::MatrixMul(chest->GetWorldMatrix(),rest->GetInvWorldTransform());
  }
  delta=cMath::MatrixMul3x3(cMath::MatrixInverse(frame),delta);
  wanted=luxcomponent::BoundedYaw(delta.x,delta.z,mfOffset,mfMaxAngle);
 }
 mfAngle=luxcomponent::ApproachAngle(mfAngle,wanted,mfSpeedMul,mfMaxSpeed,dt);
 for(const auto& entry:mvBones) if(auto* state=mesh->GetBoneStateFromName(entry.name)) {
  state->SetUsePostTransform(true);
  state->SetPostTransform(cMath::MatrixQuaternion(cQuaternion(mfAngle*entry.mul,entry.axis)));
 }
}
void cLuxHeadTracker::LoadFromVariables(cResourceVarsObject* v) {
 if(!v) return;
 SetMoveSpeedMul(v->GetVarFloat("HeadTracker_SpeedMul",0));
 SetMoveMaxSpeed(v->GetVarFloat("HeadTracker_MaxSpeed",0));
 SetMaxAngle(v->GetVarFloat("HeadTracker_MaxAngle",0)*luxcomponent::Pi/180);
 msChestBone=v->GetVarString("HeadTracker_ChestBone","");
 tString nameText=v->GetVarString("HeadTracker_Bones",""), mulText=v->GetVarString("HeadTracker_BoneMuls","");
 for(auto& ch:nameText) if(ch==',') ch=' ';
 for(auto& ch:mulText) if(ch==',') ch=' ';
 std::istringstream names(nameText), muls(mulText);
 std::vector<tString> boneNames; std::vector<float> weights; tString name; float weight;
 while(names>>name) boneNames.push_back(name);
 while(muls>>weight) weights.push_back(weight);
 Setup(boneNames,weights);
}
