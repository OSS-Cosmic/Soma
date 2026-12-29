#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "math/BoundingVolume.h"
#include "physics/CharacterBody.h"
#include "physics/CollideData.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsWorld.h"
#include "scriptarray.h"

#include <algorithm>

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

iCollideShape *WorldCreateCapsuleShape(iPhysicsWorld *w, float afRadius, float afHeight, const ScriptMatrix &a_mtx) {
  cMatrixf mtx = a_mtx;
  return w ? w->CreateCapsuleShape(afRadius, afHeight, &mtx) : nullptr;
}

template<class T> T *NotNull(T *p) { return p && !IsNullObject(p) ? p : nullptr; }

bool WorldCheckShapeWorldCollision(iPhysicsWorld *w, cVector3f &avPush, iCollideShape *apShape, const ScriptMatrix &a_mtx,
                                   iPhysicsBody *apSkip, bool abSkipStatic, bool abIsCharacter, bool abCollideCharacter) {
  avPush = cVector3f(0);
  if (!NotNull(apShape)) return false;
  return w->CheckShapeWorldCollision(&avPush, apShape, a_mtx, NotNull(apSkip), abSkipStatic, abIsCharacter, nullptr,
                                     abCollideCharacter);
}

} // namespace

void iPhysicsWorld::Reflect(IReflection& context) {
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
  binding.Adapter<&WorldCreateCapsuleShape>("iCollideShape@ CreateCapsuleShape(float afRadius, float afHeight, cMatrixf&in a_mtxOffsetMtx)");
  binding.Adapter<&WorldCheckShapeWorldCollision>("bool CheckShapeWorldCollision(cVector3f&out avPushVector, iCollideShape@ apShape, const cMatrixf&in a_mtxTransform, iPhysicsBody@ apSkipBody, bool abSkipStatic, bool abIsCharacter, bool abCollideCharacter)");
  binding.Adapter<[](iPhysicsWorld *w, cVector3f &push, iCollideShape *shape, const ScriptMatrix &mtx, iPhysicsBody *skip, bool skipStatic) {
    return WorldCheckShapeWorldCollision(w, push, shape, mtx, skip, skipStatic, false, true);
  }>("bool CheckShapeWorldCollision(cVector3f&out avPushVector, iCollideShape@ apShape, const cMatrixf&in a_mtxTransform, iPhysicsBody@ apSkipBody, bool abSkipStatic)");
  binding.Adapter<[](iPhysicsWorld *w, iCollideShape *a, const ScriptMatrix &mtxA, iCollideShape *b, const ScriptMatrix &mtxB,
                     cCollideData &data, int maxPoints, bool correctNormals, int) {
    if (!NotNull(a) || !NotNull(b)) return false;
    // The script sizes the point array; never write past it.
    data.mlNumOfPoints = 0;
    maxPoints = std::min(maxPoints, (int)data.mvContactPoints.size());
    // No bare '>' in here: GCC takes it as the end of Adapter's template arguments.
    if (maxPoints <= 0) return false;
    return w->CheckShapeCollision(a, mtxA, b, mtxB, data, maxPoints, correctNormals);
  }>("bool CheckShapeCollision(iCollideShape@ apShapeA, const cMatrixf&in a_mtxA, iCollideShape@ apShapeB, const cMatrixf&in a_mtxB, cCollideData &inout aCollideData, int alMaxPoints, bool abCorrectNormalDirection, int alThreadID=0)");
  binding.Adapter<[](iPhysicsWorld *w, iCollideShape *shape, const ScriptMatrix &mtx, const cVector3f &origin, const cVector3f &end,
                     cVector3f &normal, bool local) {
    normal = cVector3f(0);
    return NotNull(shape) ? w->CastRayOnShape(shape, mtx, origin, end, normal, local) : 2.0f;
  }>("float CastRayOnShape(iCollideShape @apShape, const cMatrixf&in a_mtxTransform, const cVector3f &in avOrigin, const cVector3f&in avEnd, cVector3f&out avOutNormal, bool abLocalRayPositions)");
  binding.Adapter<&WorldCreateCylinderShape>("iCollideShape@ CreateCylinderShape(float afRadius, float afHeight, cMatrixf&in a_mtxOffsetMtx)");
}

void cCollideData::Reflect(IReflection& context) {
  auto binding = context.Existing<cCollideData>("cCollideData");
  binding.Method<&cCollideData::SetMaxSize>("void SetMaxSize(int alSize)");
  binding.Adapter<[](cCollideData *d) { return d->mlNumOfPoints; }>("int GetPointNum()");
  binding.Adapter<[](cCollideData *d, int idx) -> const cCollidePoint & {
    static const cCollidePoint kNone{};
    return idx >= 0 && idx < (int)d->mvContactPoints.size() ? d->mvContactPoints[idx] : kNone;
  }>("const cCollidePoint& GetPoint(int alIdx)");
}

} // namespace hpl
