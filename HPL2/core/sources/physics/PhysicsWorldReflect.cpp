#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"
#include "math/BoundingVolume.h"
#include "physics/CharacterBody.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsWorld.h"
#include "scriptarray.h"

namespace hpl {

namespace {
using script::IsNullObject;
using script::ScriptMatrix;

void WorldGetBodiesInAABB(asIScriptGeneric *g) {
  auto *world = static_cast<iPhysicsWorld *>(g->GetObject());
  const cVector3f &vMin = **static_cast<cVector3f **>(g->GetAddressOfArg(0));
  const cVector3f &vMax = **static_cast<cVector3f **>(g->GetAddressOfArg(1));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(2));
  if (IsNullObject(world) || !world || !out) return;
  cBoundingVolume bv;
  bv.SetLocalMinMax(vMin, vMax);
  std::vector<iPhysicsBody *> vBodies;
  world->GetBodiesInBV(&bv, &vBodies);
  for (iPhysicsBody *pBody : vBodies) out->InsertLast(&pBody);
}

iCollideShape *WorldCreateSphereShape(iPhysicsWorld *w, const cVector3f &avRadii, const ScriptMatrix &a_mtx) {
  cMatrixf mtx = a_mtx;
  return w ? w->CreateSphereShape(avRadii, &mtx) : nullptr;
}
iCollideShape *WorldCreateCylinderShape(iPhysicsWorld *w, float afRadius, float afHeight, const ScriptMatrix &a_mtx) {
  cMatrixf mtx = a_mtx;
  return w ? w->CreateCylinderShape(afRadius, afHeight, &mtx) : nullptr;
}

} // namespace

void iPhysicsWorld::Reflect(ReflectContext& context) {
  auto binding = context.Class<iPhysicsWorld>("iPhysicsWorld");
  binding.Method<&iPhysicsWorld::SetMaxTimeStep>("void SetMaxTimeStep(float afTimeStep)");
  binding.Method<&iPhysicsWorld::GetMaxTimeStep>("float GetMaxTimeStep()");
  binding.Method<&iPhysicsWorld::SetWorldSize>("void SetWorldSize(const cVector3f &in avMin, const cVector3f &in avMax)");
  binding.Method<&iPhysicsWorld::GetWorldSizeMin>("cVector3f GetWorldSizeMin()");
  binding.Method<&iPhysicsWorld::GetWorldSizeMax>("cVector3f GetWorldSizeMax()");
  binding.Method<&iPhysicsWorld::SetGravity>("void SetGravity(const cVector3f&in avGravity)");
  binding.Method<&iPhysicsWorld::GetGravity>("cVector3f GetGravity()");
  binding.Method<&iPhysicsWorld::SetNumberOfThreads>("void SetNumberOfThreads(int alThreads)");
  binding.Method<&iPhysicsWorld::GetNumberOfThreads>("int GetNumberOfThreads()");
  binding.Method<&iPhysicsWorld::LoadMeshShapeFromBuffer>("iCollideShape@ LoadMeshShapeFromBuffer(cBinaryBuffer @apBuffer)");
  binding.Method<&iPhysicsWorld::SaveMeshShapeToBuffer>("void SaveMeshShapeToBuffer(iCollideShape@ apMeshShape, cBinaryBuffer @apBuffer)");
  binding.Method<&iPhysicsWorld::DestroyShape>("void DestroyShape(iCollideShape @apShape)");
  binding.Method<&iPhysicsWorld::CreateJointBall>("iPhysicsJointBall@ CreateJointBall(const tString &in asName, const cVector3f&in avPivotPoint, const cVector3f&in avPinDir, iPhysicsBody@ apParentBody, iPhysicsBody @apChildBody)");
  binding.Method<&iPhysicsWorld::CreateJointHinge>("iPhysicsJointHinge@ CreateJointHinge(const tString &in asName, const cVector3f&in avPivotPoint, const cVector3f&in avPinDir, iPhysicsBody@ apParentBody, iPhysicsBody @apChildBody)");
  binding.Method<&iPhysicsWorld::CreateJointSlider>("iPhysicsJointSlider@ CreateJointSlider(const tString &in asName, const cVector3f&in avPivotPoint, const cVector3f&in avPinDir, iPhysicsBody@ apParentBody, iPhysicsBody @apChildBody)");
  binding.Method<&iPhysicsWorld::DestroyJoint>("void DestroyJoint(iPhysicsJoint@ apJoint)");
  binding.Method<&iPhysicsWorld::GetJoint>("iPhysicsJoint@ GetJoint(const tString &in asName)");
  binding.Method<&iPhysicsWorld::JointExists>("bool JointExists(iPhysicsJoint@ apJoint)");
  binding.Method<&iPhysicsWorld::CreateMaterial>("iPhysicsMaterial@ CreateMaterial(const tString &in asName)");
  binding.Method<&iPhysicsWorld::GetMaterialFromName>("iPhysicsMaterial@ GetMaterialFromName(const tString &in asName)");
  binding.Method<&iPhysicsWorld::DestroyBody>("void DestroyBody(iPhysicsBody@ apBody)");
  binding.Method<&iPhysicsWorld::GetBody>("iPhysicsBody@ GetBody(const tString &in asName)");
  binding.Method<&iPhysicsWorld::CreateCharacterBody>("iCharacterBody@ CreateCharacterBody(const tString &in asName, const cVector3f &in avSize)");
  binding.Method<&iPhysicsWorld::DestroyCharacterBody>("void DestroyCharacterBody(iCharacterBody@ apBody)");
  binding.Method<&iPhysicsWorld::GetCharacterBody>("iPhysicsBody@ GetCharacterBody(const tString &in asName)");
  binding.Method<&iPhysicsWorld::CreateRope>("iPhysicsRope@ CreateRope(const tString &in asName, const cVector3f &in avStartPos, const cVector3f &in avEndPos)");
  binding.Method<&iPhysicsWorld::GetRope>("iPhysicsRope@ GetRope(const tString &in asName)");
  binding.Method<&iPhysicsWorld::GetRopeFromUniqueID>("iPhysicsRope@ GetRopeFromUniqueID(int alID)");
  binding.Method<&iPhysicsWorld::DestroyRope>("void DestroyRope(iPhysicsRope@ apRope)");
  binding.Method<&iPhysicsWorld::CreateController>("iPhysicsController@ CreateController(const tString &in asName)");
  binding.Method<&iPhysicsWorld::DestroyController>("void DestroyController(iPhysicsController @apController)");
  binding.Method<&iPhysicsWorld::FadeoutAllLoopSounds>("void FadeoutAllLoopSounds(float afFadeSpeed)");
  binding.Generic("void GetBodiesInAABB(const cVector3f&in avMin, const cVector3f&in avMax, array<iPhysicsBody@> &inout apBodyVec)", &WorldGetBodiesInAABB);
  binding.Adapter<&WorldCreateSphereShape>("iCollideShape@ CreateSphereShape(const cVector3f &in avRadii, cMatrixf&in a_mtxOffsetMtx)");
  binding.Adapter<&WorldCreateCylinderShape>("iCollideShape@ CreateCylinderShape(float afRadius, float afHeight, cMatrixf&in a_mtxOffsetMtx)");
}

} // namespace hpl
