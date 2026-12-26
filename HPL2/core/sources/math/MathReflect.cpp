#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "math/BoundingVolume.h"
#include "math/Frustum.h"
#include "math/Math.h"
#include "math/PidController.h"
#include "math/Quaternion.h"

namespace hpl {

void cBoundingVolume::Reflect(IReflection& context) {
  auto binding = context.Existing<cBoundingVolume>("cBoundingVolume");
  binding.Adapter<[](cBoundingVolume* self) -> cVector3f { return self->GetMax(); }>("cVector3f GetMax()");
  binding.Adapter<[](cBoundingVolume* self) -> cVector3f { return self->GetMin(); }>("cVector3f GetMin()");
  binding.Method<&cBoundingVolume::GetLocalMax>("const cVector3f& GetLocalMax()");
  binding.Method<&cBoundingVolume::GetLocalMin>("const cVector3f& GetLocalMin()");
  binding.Method<&cBoundingVolume::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Method<&cBoundingVolume::GetPosition>("cVector3f GetPosition()");
  binding.Method<&cBoundingVolume::GetSize>("cVector3f GetSize()");
  binding.Adapter<[](cBoundingVolume* self, const script::ScriptMatrix& a0, bool a1) -> void { self->SetTransform(a0, a1); }>("void SetTransform(const cMatrixf &in a_mtxTransform, bool abUpdateSize = true)");
  binding.Adapter<[](cBoundingVolume* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetTransform())); return m; }>("const cMatrixf& GetTransform()");
  binding.Method<&cBoundingVolume::GetLocalCenter>("cVector3f GetLocalCenter()");
  binding.Method<&cBoundingVolume::GetWorldCenter>("cVector3f GetWorldCenter()");
  binding.Method<&cBoundingVolume::GetRadius>("float GetRadius()");
}

void cFrustum::Reflect(IReflection& context) {
  auto binding = context.Class<cFrustum>("cFrustum");
  binding.Adapter<[](cFrustum* self, const script::ScriptMatrix& a0, const script::ScriptMatrix& a1, float a2, float a3, float a4, float a5, const cVector3f& a6) -> void { self->SetupPerspectiveProj(a0, a1, a2, a3, a4, a5, a6); }>("void SetupPerspectiveProj(const cMatrixf&in a_mtxProj, const cMatrixf&in a_mtxView, float afFarPlane, float afNearPlane, float afFOV, float afAspect, const cVector3f &in avOrigin)");
  binding.Adapter<[](cFrustum* self, const script::ScriptMatrix& a0, const script::ScriptMatrix& a1, float a2, float a3, const cVector2f& a4, const cVector3f& a5) -> void { self->SetupOrthoProj(a0, a1, a2, a3, a4, a5); }>("void SetupOrthoProj( const cMatrixf&in a_mtxProj, const cMatrixf&in a_mtxView, float afFarPlane, float afNearPlane, const cVector2f &in avViewSize, const cVector3f &in avOrigin)");
  binding.Method<&cFrustum::GetVertex>("const cVector3f& GetVertex(int alIdx)");
  binding.Method<&cFrustum::CollidePoint>("bool CollidePoint(const cVector3f&in avPoint)");
  binding.Method<&cFrustum::CollideBoundingVolume>("eCollision CollideBoundingVolume(cBoundingVolume@ apBV)");
  binding.Method<&cFrustum::CollideAABB>("eCollision CollideAABB(const cVector3f&in avMin, const cVector3f&in avMax, int alMaxPlanes)");
  binding.Adapter<[](cFrustum* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetProjectionMatrix())); return m; }>("const cMatrixf& GetProjectionMatrix()");
  binding.Adapter<[](cFrustum* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetViewMatrix())); return m; }>("const cMatrixf& GetViewMatrix() const");
  binding.Method<&cFrustum::GetFarPlane>("float GetFarPlane() const");
  binding.Method<&cFrustum::GetNearPlane>("float GetNearPlane() const");
  binding.Method<&cFrustum::GetAspect>("float GetAspect() const");
  binding.Method<&cFrustum::GetFOV>("float GetFOV() const");
  binding.Method<&cFrustum::GetInfFarPlane>("bool GetInfFarPlane()");
  binding.Method<&cFrustum::SetInvertsCullMode>("void SetInvertsCullMode(bool abX)");
  binding.Method<&cFrustum::GetInvertsCullMode>("bool GetInvertsCullMode()");
  binding.Method<&cFrustum::GetOrthoViewSize>("const cVector2f& GetOrthoViewSize() const");
  binding.Method<&cFrustum::CheckSphereNearPlaneIntersection>("bool CheckSphereNearPlaneIntersection(const cVector3f &in avCenter, float afRadius)");
  binding.Method<&cFrustum::CheckAABBNearPlaneIntersection>("bool CheckAABBNearPlaneIntersection(const cVector3f &in avMin, const cVector3f &in avMax)");
  binding.Method<&cFrustum::CheckBVNearPlaneIntersection>("bool CheckBVNearPlaneIntersection(cBoundingVolume@ aBV)");
  binding.Method<&cFrustum::CheckFrustumNearPlaneIntersection>("bool CheckFrustumNearPlaneIntersection(cFrustum@ aFrustum)");
  binding.Method<&cFrustum::GetOrigin>("const cVector3f& GetOrigin()");
  binding.Method<&cFrustum::GetOriginBV>("cBoundingVolume@ GetOriginBV()");
  binding.Method<&cFrustum::GetForward>("cVector3f GetForward()");
}

void cMath::Reflect(IReflection& context) {
  context.Function<&cMath::RandRectl>("int cMath_RandRectl(int alMin, int alMax)");
  context.Function<&cMath::RandRectf>("float cMath_RandRectf(float alMin, float alMax)");
  context.Function<&cMath::RandRectVector2f>("cVector2f cMath_RandRectVector2f(const cVector2f &in avMin, const cVector2f &in avMax)");
  context.Function<&cMath::RandRectVector3f>("cVector3f cMath_RandRectVector3f(const cVector3f &in avMin, const cVector3f &in avMax)");
  context.Function<&cMath::RandRectColor>("cColor cMath_RandRectColor(const cColor &in aMin, const cColor &in aMax)");
  context.Function<&cMath::Randomize>("void cMath_Randomize(int alSeed)");
  context.Function<[](const cRect2l& a0, const cRect2l& a1) -> bool { return cMath::CheckRectIntersection(a0, a1); }>("bool cMath_CheckRectIntersection(const cRect2l&in aRect1, const cRect2l&in aRect2)");
  context.Function<[](const cRect2f& a0, const cRect2f& a1) -> bool { return cMath::CheckRectIntersection(a0, a1); }>("bool cMath_CheckRectIntersection(const cRect2f&in aRect1, const cRect2f&in aRect2)");
  context.Function<&cMath::CheckPointInRectIntersection>("bool cMath_CheckPointInRectIntersection(const cVector2f&in avPoint, const cRect2f&in aRect)");
  context.Function<[](const cRect2l& a0, const cRect2l& a1) -> bool { return cMath::CheckRectFit(a0, a1); }>("bool cMath_CheckRectFit(const cRect2l&in aRectSrc, const cRect2l&in aRectDest)");
  context.Function<[](const cRect2f& a0, const cRect2f& a1) -> bool { return cMath::CheckRectFit(a0, a1); }>("bool cMath_CheckRectFit(const cRect2f&in aRectSrc, const cRect2f&in aRectDest)");
  context.Function<&cMath::GetClipRect>("cRect2f cMath_GetClipRect(const cRect2f&in aRectSrc, const cRect2f&in aRectDest)");
  context.Function<&cMath::CheckPointInSphereIntersection>("bool cMath_CheckPointInSphereIntersection(const cVector3f&in avPoint, const cVector3f&in avSpherePos, float afSphereRadius)");
  context.Function<&cMath::CheckSphereIntersection>("bool cMath_CheckSphereIntersection(const cVector3f&in avPosA, float afRadiusA, const cVector3f&in avPosB, float afRadiusB)");
  context.Function<&cMath::CheckAABBIntersection>("bool cMath_CheckAABBIntersection( const cVector3f&in avMin1, const cVector3f&in avMax1, const cVector3f&in avMin2, const cVector3f&in avMax2)");
  context.Function<&cMath::CheckAABBInside>("bool cMath_CheckAABBInside(const cVector3f&in avInsideMin, const cVector3f&in avInsideMax, const cVector3f&in avOutsideMin, const cVector3f&in avOutsideMax)");
  context.Function<&cMath::CheckPointInAABBIntersection>("bool cMath_CheckPointInAABBIntersection(const cVector3f&in avPoint, const cVector3f&in avMin, const cVector3f&in avMax)");
  context.Function<&cMath::GetClipRectFromNormalizedMinMax>("cRect2l cMath_GetClipRectFromNormalizedMinMax(const cVector3f&in avMin, const cVector3f&in avMax, const cVector2l &in avScreenSize)");
  context.Function<[](float a0) -> int { return cMath::RoundToInt(a0); }>("int cMath_RoundToInt(float afVal)");
  context.Function<[](const cVector2f& a0) -> cVector2l { return cMath::RoundToInt(a0); }>("cVector2l cMath_RoundToInt(const cVector2f&in avX)");
  context.Function<[](const cVector3f& a0) -> cVector3l { return cMath::RoundToInt(a0); }>("cVector3l cMath_RoundToInt(const cVector3f&in avX)");
  context.Function<&cMath::RoundFloatToDecimals>("float cMath_RoundFloatToDecimals(float afVal, int alPrecision)");
  context.Function<&cMath::GetFraction>("float cMath_GetFraction(float afVal)");
  context.Function<&cMath::Modulus>("float cMath_Modulus(float afDividend, float afDivisor)");
  context.Function<&cMath::ToRad>("float cMath_ToRad(float afAngle)");
  context.Function<&cMath::ToDeg>("float cMath_ToDeg(float afAngle)");
  context.Function<&cMath::Log2ToInt>("int cMath_Log2ToInt(int alX)");
  context.Function<&cMath::Pow2>("int cMath_Pow2(int alX)");
  context.Function<&cMath::IsPow2>("bool cMath_IsPow2(int alX)");
  context.Function<&cMath::Wrap>("float cMath_Wrap(float afX, float afMin, float afMax)");
  context.Function<&cMath::Clamp>("float cMath_Clamp(float afX, float afMin, float afMax)");
  context.Function<[](int a0, int a1, int a2) -> int { return cMath::Clamp(a0, a1, a2); }>("int cMath_Clamp(int alX, int alMin, int alMax)");
  context.Function<[](float a0, float a1) -> float { return cMath::Max(a0, a1); }>("float cMath_Max(float afX, float afY)");
  context.Function<[](float a0, float a1) -> float { return cMath::Min(a0, a1); }>("float cMath_Min(float afX, float afY)");
  context.Function<[](int a0, int a1) -> int { return cMath::Max(a0, a1); }>("int cMath_Max(int alX, int alY)");
  context.Function<[](int a0, int a1) -> int { return cMath::Min(a0, a1); }>("int cMath_Min(int alX, int alY)");
  context.Function<[](float a0) -> float { return cMath::Abs(a0); }>("float cMath_Abs(float afX)");
  context.Function<[](int a0) -> int { return cMath::Abs(a0); }>("int cMath_Abs(int alX)");
  context.Function<[](float a0) -> float { return cMath::Sign(a0); }>("float cMath_Sign(float afX)");
  context.Function<[](int a0) -> int { return cMath::Sign(a0); }>("int cMath_Sign(int alX)");
  context.Function<&cMath::GetAngleDistance>("float cMath_GetAngleDistance(float afAngle1, float afAngle2, float afMaxAngle)");
  context.Function<&cMath::GetAngleDistanceRad>("float cMath_GetAngleDistanceRad(float afAngle1, float afAngle2)");
  context.Function<&cMath::GetAngleDistanceDeg>("float cMath_GetAngleDistanceDeg(float afAngle1, float afAngle2)");
  context.Function<&cMath::TurnAngle>("float cMath_TurnAngle(float afAngle, float afFinalAngle, float afSpeed, float afMaxAngle)");
  context.Function<&cMath::TurnAngleRad>("float cMath_TurnAngleRad(float afAngle, float afFinalAngle, float afSpeed)");
  context.Function<&cMath::TurnAngleDeg>("float cMath_TurnAngleDeg(float afAngle, float afFinalAngle, float afSpeed)");
  context.Function<&cMath::GetCorrectSignOfSpeed>("float cMath_GetCorrectSignOfSpeed(float afCurrent, float afDest, float afSpeed)");
  context.Function<&cMath::IncreaseTo>("float cMath_IncreaseTo(float afX, float afAdd, float afDest)");
  context.Function<&cMath::Vector2Dist>("float cMath_Vector2Dist(const cVector2f &in avPosA, const cVector2f &in avPosB)");
  context.Function<&cMath::Vector2DistXY>("float cMath_Vector2DistXY(const cVector3f &in avPosA, const cVector3f &in avPosB)");
  context.Function<&cMath::Vector2DistXZ>("float cMath_Vector2DistXZ(const cVector3f &in avPosA, const cVector3f &in avPosB)");
  context.Function<&cMath::Vector2DistSqr>("float cMath_Vector2DistSqr(const cVector2f &in avPosA, const cVector2f &in avPosB)");
  context.Function<&cMath::Vector2DistSqrXY>("float cMath_Vector2DistSqrXY(const cVector3f &in avPosA, const cVector3f &in avPosB)");
  context.Function<&cMath::Vector2DistSqrXZ>("float cMath_Vector2DistSqrXZ(const cVector3f &in avPosA, const cVector3f &in avPosB)");
  context.Function<&cMath::Vector2IncreaseTo>("cVector2f cMath_Vector2IncreaseTo(const cVector2f&in avX, const cVector2f&in avAdd, const cVector2f&in avDest)");
  context.Function<&cMath::GetAngleFromPoints2D>("float cMath_GetAngleFromPoints2D(const cVector2f &in aStartPos, const cVector2f &in avGoalPos)");
  context.Function<&cMath::GetVectorFromAngle2D>("cVector2f cMath_GetVectorFromAngle2D(float afAngle, float afLength)");
  context.Function<&cMath::ProjectVector2D>("cVector2f cMath_ProjectVector2D(const cVector2f &in avSrcVec, const cVector2f &in avDestVec)");
  context.Function<&cMath::Vector2Floor>("cVector2f cMath_Vector2Floor(const cVector2f &in avVec)");
  context.Function<&cMath::Vector2Ceil>("cVector2f cMath_Vector2Ceil(const cVector2f &in avVec)");
  context.Function<&cMath::Vector2Abs>("cVector2f cMath_Vector2Abs(const cVector2f &in avVec)");
  context.Function<&cMath::Vector2Min>("cVector2f cMath_Vector2Min(const cVector2f &in avVecA, const cVector2f &in avVecB)");
  context.Function<&cMath::Vector2Max>("cVector2f cMath_Vector2Max(const cVector2f &in avVecA, const cVector2f &in avVecB)");
  context.Function<&cMath::Vector2Normalize>("cVector2f cMath_Vector2Normalize(const cVector2f &in avVec)");
  context.Function<&cMath::Vector2ToRad>("cVector2f cMath_Vector2ToRad(const cVector2f &in avVec)");
  context.Function<&cMath::Vector2ToDeg>("cVector2f cMath_Vector2ToDeg(const cVector2f &in avVec)");
  context.Function<&cMath::Vector3MaxLength>("cVector3f cMath_Vector3MaxLength(const cVector3f &in avVec, float afMaxLength)");
  context.Function<&cMath::Vector3MinLength>("cVector3f cMath_Vector3MinLength(const cVector3f &in avVec, float afMinLength)");
  context.Function<&cMath::Vector3ClampLength>("cVector3f cMath_Vector3ClampLength(const cVector3f &in avVec, float afMinLength, float afMaxLength)");
  context.Function<&cMath::Vector3ToRad>("cVector3f cMath_Vector3ToRad(const cVector3f &in avVec)");
  context.Function<&cMath::Vector3ToDeg>("cVector3f cMath_Vector3ToDeg(const cVector3f &in avVec)");
  context.Function<&cMath::Vector3AngleDistance>("cVector3f cMath_Vector3AngleDistance(const cVector3f &in avAngles1, const cVector3f &in avAngles2, float afMaxAngle)");
  context.Function<&cMath::Vector3AngleDistanceRad>("cVector3f cMath_Vector3AngleDistanceRad(const cVector3f &in avAngles1, const cVector3f &in avAngles2)");
  context.Function<&cMath::Vector3AngleDistanceDeg>("cVector3f cMath_Vector3AngleDistanceDeg(const cVector3f &in avAngles1, const cVector3f &in avAngles2)");
  context.Function<&cMath::Vector3Floor>("cVector3f cMath_Vector3Floor(const cVector3f &in avVec)");
  context.Function<&cMath::Vector3Ceil>("cVector3f cMath_Vector3Ceil(const cVector3f &in avVec)");
  context.Function<&cMath::Vector3Abs>("cVector3f cMath_Vector3Abs(const cVector3f &in avVec)");
  context.Function<&cMath::Vector3Min>("cVector3f cMath_Vector3Min(const cVector3f &in avVecA, const cVector3f &in avVecB)");
  context.Function<&cMath::Vector3Max>("cVector3f cMath_Vector3Max(const cVector3f &in avVecA, const cVector3f &in avVecB)");
  context.Function<&cMath::Vector3Normalize>("cVector3f cMath_Vector3Normalize(const cVector3f &in avVec)");
  context.Function<&cMath::Vector3DistSqr>("float cMath_Vector3DistSqr(const cVector3f &in avStartPos, const cVector3f &in avEndPos)");
  context.Function<&cMath::Vector3Dist>("float cMath_Vector3Dist(const cVector3f &in avStartPos, const cVector3f &in avEndPos)");
  context.Function<&cMath::GetAngleFromPoints3D>("cVector3f cMath_GetAngleFromPoints3D(const cVector3f &in avStartPos, const cVector3f &in avGoalPos)");
  context.Function<&cMath::Vector3Cross>("cVector3f cMath_Vector3Cross(const cVector3f&in avVecA, const cVector3f&in avVecB)");
  context.Function<&cMath::Vector3Dot>("float cMath_Vector3Dot(const cVector3f&in avVecA, const cVector3f&in avVecB)");
  context.Function<&cMath::Vector3Project>("cVector3f cMath_Vector3Project(const cVector3f &in avSrcVec, const cVector3f &in avDestVec)");
  context.Function<&cMath::Vector3Reflect>("cVector3f cMath_Vector3Reflect(const cVector3f &in avVec, const cVector3f &in avNormal)");
  context.Function<&cMath::Vector3Angle>("float cMath_Vector3Angle(const cVector3f&in avVecA, const cVector3f&in avVecB)");
  context.Function<[](const cVector3f& a0, const cRect2f& a1, const script::ScriptMatrix& a2) -> cVector3f { return cMath::Vector3UnProject(a0, a1, a2); }>("cVector3f cMath_Vector3UnProject(const cVector3f&in avVec, const cRect2f &in aScreenRect, const cMatrixf&in a_mtxViewProj)");
  context.Function<&cMath::Vector3OrthonormalizeBasis>("void cMath_Vector3OrthonormalizeBasis(const cVector3f&in avSrcRight, const cVector3f&in avSrcUp, const cVector3f&in avSrcForward, cVector3f&out avDstRight, cVector3f&out avDstUp, cVector3f&out avDstForward)");
  context.Function<&cMath::Vector3SphereSurfacePoint>("cVector3f cMath_Vector3SphereSurfacePoint(const cVector2f&in avSeed, float afRadius)");
  context.Function<&cMath::GetSphericalCoordsFromPoint3D>("cVector2f cMath_GetSphericalCoordsFromPoint3D(const cVector3f&in avSphCenter, const cVector3f&in avPoint)");
  context.Function<&cMath::GetPoint3DFromSphericalCoords>("cVector3f cMath_GetPoint3DFromSphericalCoords(const cVector3f&in avSphCenter, float afSphRadius, const cVector2f&in avSphCoords)");
  context.Function<&cMath::PlaneDot>("float cMath_PlaneDot(const cPlanef&in aPlaneA, const cPlanef&in aPlaneB)");
  context.Function<&cMath::PlaneParallel>("bool cMath_PlaneParallel(const cPlanef&in aPlaneA, const cPlanef&in aPlaneB)");
  context.Function<[](const script::ScriptMatrix& a0, const cPlanef& a1) -> cPlanef { return cMath::TransformPlane(a0, a1); }>("cPlanef cMath_TransformPlane(const cMatrixf &in a_mtxTransform, const cPlanef&in aPlane)");
  context.Function<&cMath::PlaneToPointDist>("float cMath_PlaneToPointDist(const cPlanef&in aPlane, const cVector3f&in avVec)");
  context.Function<[](const cPlanef& a0, const cVector3f& a1, float a2) -> bool { return cMath::CheckPlaneSphereCollision(a0, a1, a2); }>("bool cMath_CheckPlaneSphereCollision(const cPlanef&in aPlane, const cVector3f &in avCenter, float afRadius)");
  context.Function<[](const cPlanef& a0, const cVector3f& a1, const cVector3f& a2, const cVector3f& a3, float a4) -> bool { return cMath::CheckPlaneAABBCollision(a0, a1, a2, a3, a4); }>("bool cMath_CheckPlaneAABBCollision(const cPlanef&in aPlane, const cVector3f &in avMin, const cVector3f &in avMax, const cVector3f &in avSphereCenter, float afSphereRadius)");
  context.Function<[](const cPlanef& a0, const cVector3f& a1, const cVector3f& a2) -> bool { return cMath::CheckPlaneAABBCollision(a0, a1, a2); }>("bool cMath_CheckPlaneAABBCollision(const cPlanef&in aPlane, const cVector3f &in avMin, const cVector3f &in avMax)");
  context.Function<&cMath::QuaternionSlerp>("cQuaternion cMath_QuaternionSlerp(float afT, const cQuaternion&in aqA, const cQuaternion&in aqB, bool abShortestPath)");
  context.Function<&cMath::QuaternionDot>("float cMath_QuaternionDot(const cQuaternion&in aqA, const cQuaternion&in aqB)");
  context.Function<&cMath::QuaternionMul>("cQuaternion cMath_QuaternionMul(const cQuaternion&in aqA, const cQuaternion&in aqB)");
  context.Function<[](float a0, const script::ScriptMatrix& a1, const script::ScriptMatrix& a2, bool a3) -> script::ScriptMatrix { return cMath::MatrixSlerp(a0, a1, a2, a3); }>("cMatrixf cMath_MatrixSlerp(float afT, const cMatrixf&in a_mtxA, const cMatrixf&in a_mtxB, bool abShortestPath)");
  context.Function<[](const script::ScriptMatrix& a0, const script::ScriptMatrix& a1) -> script::ScriptMatrix { return cMath::MatrixMul(a0, a1); }>("cMatrixf cMath_MatrixMul(const cMatrixf &in a_mtxA, const cMatrixf &in a_mtxB)");
  context.Function<[](const script::ScriptMatrix& a0, const cVector3f& a1) -> cVector3f { return cMath::MatrixMul(a0, a1); }>("cVector3f cMath_MatrixMul(const cMatrixf &in a_mtxA, const cVector3f &in avB)");
  context.Function<[](const script::ScriptMatrix& a0, const cVector3f& a1) -> cVector3f { return cMath::MatrixMul3x3(a0, a1); }>("cVector3f cMath_MatrixMul3x3(const cMatrixf &in a_mtxA, const cVector3f &in avB)");
  context.Function<[](const script::ScriptMatrix& a0, const cVector3f& a1) -> cVector3f { return cMath::MatrixMulDivideW(a0, a1); }>("cVector3f cMath_MatrixMulDivideW(const cMatrixf &in a_mtxA, const cVector3f &in avB)");
  context.Function<[](const script::ScriptMatrix& a0, float a1) -> script::ScriptMatrix { return cMath::MatrixMulScalar(a0, a1); }>("cMatrixf cMath_MatrixMulScalar(const cMatrixf &in a_mtxA, float afB)");
  context.Function<[](float a0) -> script::ScriptMatrix { return cMath::MatrixRotateX(a0); }>("cMatrixf cMath_MatrixRotateX(float afAngle)");
  context.Function<[](float a0) -> script::ScriptMatrix { return cMath::MatrixRotateY(a0); }>("cMatrixf cMath_MatrixRotateY(float afAngle)");
  context.Function<[](float a0) -> script::ScriptMatrix { return cMath::MatrixRotateZ(a0); }>("cMatrixf cMath_MatrixRotateZ(float afAngle)");
  context.Function<[](const cVector3f& a0) -> script::ScriptMatrix { return cMath::MatrixScale(a0); }>("cMatrixf cMath_MatrixScale(const cVector3f&in avScale)");
  context.Function<[](const cVector3f& a0) -> script::ScriptMatrix { return cMath::MatrixTranslate(a0); }>("cMatrixf cMath_MatrixTranslate(const cVector3f&in avTrans)");
  context.Function<[](const cQuaternion& a0) -> script::ScriptMatrix { return cMath::MatrixQuaternion(a0); }>("cMatrixf cMath_MatrixQuaternion(const cQuaternion &in aqRot)");
  context.Function<[](const script::ScriptMatrix& a0) -> script::ScriptMatrix { return cMath::MatrixInverse(a0); }>("cMatrixf cMath_MatrixInverse(const cMatrixf &in a_mtxA)");
  context.Function<[](const cPlanef& a0) -> script::ScriptMatrix { return cMath::MatrixPlaneMirror(a0); }>("cMatrixf cMath_MatrixPlaneMirror(const cPlanef &in aPlane)");
  context.Function<[](const script::ScriptMatrix& a0, const script::ScriptMatrix& a1) -> cVector3f { return cMath::MatrixEulerAngleDistance(a0, a1); }>("cVector3f cMath_MatrixEulerAngleDistance(const cMatrixf &in a_mtxA, const cMatrixf &in a_mtxB)");
  context.Function<[](const cVector3f& a0, const cVector3f& a1, const cVector3f& a2, const cVector3f& a3) -> script::ScriptMatrix { return cMath::MatrixUnitVectors(a0, a1, a2, a3); }>("cMatrixf cMath_MatrixUnitVectors(const cVector3f&in avRight, const cVector3f&in avUp, const cVector3f&in avForward, const cVector3f&in avTranslate)");
  context.Function<[](const script::ScriptMatrix& a0, const cPlanef& a1) -> script::ScriptMatrix { return cMath::ProjectionMatrixObliqueNearClipPlane(a0, a1); }>("cMatrixf cMath_ProjectionMatrixObliqueNearClipPlane(const cMatrixf &in a_mtxProjMatrix, const cPlanef&in aClipPlane)");
  context.Function<[](float a0, float a1, float a2, float a3, bool a4) -> script::ScriptMatrix { return cMath::MatrixPerspectiveProjection(a0, a1, a2, a3, a4); }>("cMatrixf cMath_MatrixPerspectiveProjection(float afNearClipPlane, float afFarClipPlane, float afFOV, float afAspect, bool abInfFarPlane)");
  context.Function<[](float a0, float a1, const cVector2f& a2) -> script::ScriptMatrix { return cMath::MatrixOrthographicProjection(a0, a1, a2); }>("cMatrixf cMath_MatrixOrthographicProjection(float afNearClipPlane, float afFarClipPlane, const cVector2f&in avViewSize)");
  context.Function<&cMath::HSBToRGB>("cColor cMath_HSBToRGB(const cVector3f &in avHSB)");
  context.Function<&cMath::RGBToHSB>("cVector3f cMath_RGBToHSB(const cColor &in aX)");
  context.Function<&cMath::HexToRGB>("cColor cMath_HexToRGB(const tString &in asHex)");
  context.Function<&cMath::RGBToHex>("tString cMath_RGBToHex(const cColor &in aRGB)");
  context.Function<&cMath::HexWToRGB>("cColor cMath_HexWToRGB(const tWString &in asHex)");
  context.Function<&cMath::RGBToHexW>("tWString cMath_RGBToHexW(const cColor &in aRGB)");
}

void cQuaternion::Reflect(IReflection& context) {
  auto binding = context.Existing<cQuaternion>("cQuaternion");
  binding.Method<&cQuaternion::Normalize>("void Normalize()");
  binding.Method<&cQuaternion::FromAngleAxis>("void FromAngleAxis(float afAngle, const cVector3f &in)");
}

void ReflectMath(IReflection& context) {
  cBoundingVolume::Reflect(context);
  cFrustum::Reflect(context);
  cMath::Reflect(context);
  cQuaternion::Reflect(context);
  {
    auto binding = context.Existing<cPlanef>("cPlanef");
    binding.Method<&cPlanef::FromNormalPoint>("void FromNormalPoint(const cVector3f &in avNormal, const cVector3f &in avPoint)");
    binding.Method<&cPlanef::FromPoints>("void FromPoints(const cVector3f &in avPoint0, const cVector3f &in avPoint1, const cVector3f &in avPoint2)");
    binding.Method<&cPlanef::Normalize>("void Normalize()");
  }
  {
    auto binding = context.Existing<cPidControllerVec3>("cPidControllerVec3");
    binding.Adapter<[](cPidControllerVec3* self, const cVector3f& a0, float a1) -> cVector3f { return self->Output(a0, a1); }>("cVector3f Output(const cVector3f&in avError, float afTimeStep)");
    binding.Method<&cPidControllerVec3::SetErrorNum>("void SetErrorNum(int alErrorNum)");
    binding.Method<&cPidControllerVec3::Reset>("void Reset()");
    binding.Method<&cPidControllerVec3::GetLastError>("cVector3f GetLastError()");
    binding.Method<&cPidControllerVec3::GetLastDerivative>("cVector3f GetLastDerivative()");
    binding.Method<&cPidControllerVec3::GetLastIntegral>("cVector3f GetLastIntegral()");
  }
  {
    auto binding = context.Existing<cPidControllerf>("cPidControllerf");
    binding.Adapter<[](cPidControllerf* self, const float& a0, float a1) -> float { return self->Output(a0, a1); }>("float Output(const float&in afError, float afTimeStep)");
    binding.Method<&cPidControllerf::SetErrorNum>("void SetErrorNum(int alErrorNum)");
    binding.Method<&cPidControllerf::Reset>("void Reset()");
    binding.Method<&cPidControllerf::GetLastError>("float GetLastError()");
    binding.Method<&cPidControllerf::GetLastDerivative>("float GetLastDerivative()");
    binding.Method<&cPidControllerf::GetLastIntegral>("float GetLastIntegral()");
  }
}

} // namespace hpl
