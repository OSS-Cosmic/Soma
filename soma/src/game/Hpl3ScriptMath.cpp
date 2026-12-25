// HPL3 cMath_ script functions that have no same-named hpl::cMath function,
// registered before class reflection and compatibility stubs.

#include "Hpl3ScriptApi.h"
#include "engine/Engine.h"
#include "impl/ScriptBind.h"
#include "impl/ScriptMathTypes.h"

#include <angelscript.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include "gui/ImGui.h"
#include "math/Math.h"

using namespace hpl;
using namespace hpl::script;

namespace hpl3script {

namespace {

constexpr float kPi = 3.14159265358979323846f;

// ------------------------------------------------------------------ scalar

float Sin(float x) { return std::sin(x); }
float Cos(float x) { return std::cos(x); }
float Tan(float x) { return std::tan(x); }
float ASin(float x) { return std::asin(std::clamp(x, -1.0f, 1.0f)); }
float ACos(float x) { return std::acos(std::clamp(x, -1.0f, 1.0f)); }
float ATan(float x) { return std::atan(x); }
float ATan2(float y, float x) { return std::atan2(y, x); }
float Sqrt(float x) { return std::sqrt(x); }
float Pow(float x, float e) { return std::pow(x, e); }
float Log(float x) { return std::log(x); }
float Round(float x) { return std::round(x); }

// Smooth 0..1 S-curve (SOMA scripts feed it 0..1 and expect 0..1).
float SigmoidCurve(float x) {
  x = std::clamp(x, 0.0f, 1.0f);
  return x * x * (3.0f - 2.0f * x);
}

float Easing(eEasing aType, float afT, float afMin, float afMax) {
  return cMath::Easing(aType, afT, afMin, afMax);
}

float InterpolateLinear(float a, float b, float t) { return a + (b - a) * t; }
float InterpolateCosine(float a, float b, float t) {
  float f = (1.0f - std::cos(t * kPi)) * 0.5f;
  return a + (b - a) * f;
}
float InterpolateSigmoid(float a, float b, float t) { return a + (b - a) * SigmoidCurve(t); }
float InterpolateCubic(float x0, float x1, float x2, float x3, float t) {
  float t2 = t * t;
  float a0 = x3 - x2 - x0 + x1;
  float a1 = x0 - x1 - a0;
  float a2 = x2 - x0;
  return a0 * t * t2 + a1 * t2 + a2 * t + x1;
}
float InterpolateHermite(float x0, float x1, float x2, float x3, float t, float tension, float bias) {
  float t2 = t * t, t3 = t2 * t;
  float m0 = (x1 - x0) * (1 + bias) * (1 - tension) / 2 + (x2 - x1) * (1 - bias) * (1 - tension) / 2;
  float m1 = (x2 - x1) * (1 + bias) * (1 - tension) / 2 + (x3 - x2) * (1 - bias) * (1 - tension) / 2;
  float a0 = 2 * t3 - 3 * t2 + 1;
  float a1 = t3 - 2 * t2 + t;
  float a2 = t3 - t2;
  float a3 = -2 * t3 + 3 * t2;
  return a0 * x1 + a1 * m0 + a2 * m1 + a3 * x2;
}

// Deterministic pseudo random value in [-1, 1] for a seed.
float FastRandomFloat(int alSeed) {
  uint32_t x = static_cast<uint32_t>(alSeed);
  x = (x << 13) ^ x;
  uint32_t v = (x * (x * x * 15731u + 789221u) + 1376312589u) & 0x7fffffffu;
  return 1.0f - static_cast<float>(v) / 1073741824.0f;
}

int GetBit(int alBitNum) { return 1 << alBitNum; }
bool GetBitFlag(int alFlags, int alBit) { return (alFlags & alBit) != 0; }
void SetBitFlag(int &alFlags, int alBit, bool abSet) {
  if (abSet) alFlags |= alBit;
  else alFlags &= ~alBit;
}

// ------------------------------------------------------------------ vectors

float Vector2Dot(const cVector2f &a, const cVector2f &b) { return a.x * b.x + a.y * b.y; }
float Vector2MaxElement(const cVector2f &v) { return std::max(v.x, v.y); }
float Vector2MinElement(const cVector2f &v) { return std::min(v.x, v.y); }
float Vector3MaxElement(const cVector3f &v) { return std::max({v.x, v.y, v.z}); }
float Vector3MinElement(const cVector3f &v) { return std::min({v.x, v.y, v.z}); }
float Vector2DistSqrYZ(const cVector3f &a, const cVector3f &b) {
  float dy = a.y - b.y, dz = a.z - b.z;
  return dy * dy + dz * dz;
}
float Vector2DistYZ(const cVector3f &a, const cVector3f &b) { return std::sqrt(Vector2DistSqrYZ(a, b)); }
cVector2f Vector2Rotate(const cVector2f &v, float afAngle) {
  float c = std::cos(afAngle), s = std::sin(afAngle);
  return cVector2f(v.x * c - v.y * s, v.x * s + v.y * c);
}
template <class V> V CatmullRom(const V &p0, const V &p1, const V &p2, const V &p3, float t) {
  float t2 = t * t, t3 = t2 * t;
  return ((p1 * 2.0f) + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 +
          (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f;
}
cVector2f Vector2CatmullRom(const cVector2f &a, const cVector2f &b, const cVector2f &c, const cVector2f &d, float t) {
  return CatmullRom(a, b, c, d, t);
}
cVector3f Vector3CatmullRom(const cVector3f &a, const cVector3f &b, const cVector3f &c, const cVector3f &d, float t) {
  return CatmullRom(a, b, c, d, t);
}
// Global Math_CatmullRom(cVector3f&out, p0, p1, p2, p3, t).
void MathCatmullRomOut(cVector3f &out, const cVector3f &a, const cVector3f &b, const cVector3f &c, const cVector3f &d, float t) {
  out = CatmullRom(a, b, c, d, t);
}
float IncreaseTo(float x, float add, float dest) {
  add = std::fabs(add);
  if (x < dest) return std::min(x + add, dest);
  return std::max(x - add, dest);
}
cVector3f Vector3IncreaseTo(const cVector3f &x, const cVector3f &add, const cVector3f &dest) {
  return cVector3f(IncreaseTo(x.x, add.x, dest.x), IncreaseTo(x.y, add.y, dest.y), IncreaseTo(x.z, add.z, dest.z));
}
cVector3f Vector3ProjectOnPlane(const cVector3f &v, const cVector3f &n) {
  return v - n * cMath::Vector3Dot(v, n);
}
cVector2f RandomCircleEdgePoint(float afRadius) {
  float a = cMath::RandRectf(0, 2 * kPi);
  return cVector2f(std::cos(a), std::sin(a)) * afRadius;
}

cVector2f AngleDist2(const cVector2f &a, const cVector2f &b, float afMax) {
  return cVector2f(cMath::GetAngleDistance(a.x, b.x, afMax), cMath::GetAngleDistance(a.y, b.y, afMax));
}
cVector2f AngleDist2Rad(const cVector2f &a, const cVector2f &b) { return AngleDist2(a, b, 2 * kPi); }
cVector2f AngleDist2Deg(const cVector2f &a, const cVector2f &b) { return AngleDist2(a, b, 360.0f); }
cVector3f AngleDist3(const cVector3f &a, const cVector3f &b, float afMax) {
  return cVector3f(cMath::GetAngleDistance(a.x, b.x, afMax), cMath::GetAngleDistance(a.y, b.y, afMax),
                   cMath::GetAngleDistance(a.z, b.z, afMax));
}
cVector3f AngleDist3Rad(const cVector3f &a, const cVector3f &b) { return AngleDist3(a, b, 2 * kPi); }
cVector3f AngleDist3Deg(const cVector3f &a, const cVector3f &b) { return AngleDist3(a, b, 360.0f); }

// ------------------------------------------------------------------ AABB

cVector3f ExpandAABBMin(const cVector3f &a, const cVector3f &b) {
  return cVector3f(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z));
}
cVector3f ExpandAABBMax(const cVector3f &a, const cVector3f &b) {
  return cVector3f(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z));
}
bool CheckAABBSphereCollision(const cVector3f &avMin, const cVector3f &avMax, const cVector3f &c, float r) {
  float d = 0;
  for (int i = 0; i < 3; ++i) {
    float v = c.v[i];
    if (v < avMin.v[i]) d += (avMin.v[i] - v) * (avMin.v[i] - v);
    else if (v > avMax.v[i]) d += (v - avMax.v[i]) * (v - avMax.v[i]);
  }
  return d <= r * r;
}

// ------------------------------------------------------------------ matrix / quaternion

template <eEulerRotationOrder O> ScriptMatrix MatrixRotateOrder(const cVector3f &avRot) {
  return ScriptMatrix(cMath::MatrixRotate(avRot, O));
}
cVector3f MatrixToEulerAnglesXYZ(const ScriptMatrix &m) {
  return cMath::MatrixToEulerAngles(cMatrixf(m), eEulerRotationOrder_XYZ);
}
cVector3f MatrixToEulerAnglesMultiSolution(const ScriptMatrix &m, cVector3f &s1, cVector3f &s2) {
  cVector3f v = cMath::MatrixToEulerAngles(cMatrixf(m), eEulerRotationOrder_XYZ);
  s1 = v;
  s2 = v;
  return v;
}

cQuaternion QuaternionConjugate(const cQuaternion &q) { return cQuaternion(q.w, -q.v.x, -q.v.y, -q.v.z); }
cQuaternion QuaternionNormalize(const cQuaternion &q) {
  cQuaternion r = q;
  r.Normalize();
  return r;
}
cQuaternion QuaternionInverse(const cQuaternion &q) {
  float l = q.w * q.w + q.v.x * q.v.x + q.v.y * q.v.y + q.v.z * q.v.z;
  if (l <= 0) return q;
  cQuaternion c = QuaternionConjugate(q);
  return cQuaternion(c.w / l, c.v.x / l, c.v.y / l, c.v.z / l);
}
cQuaternion QuaternionLerp(float t, const cQuaternion &a, const cQuaternion &b) { return a * (1.0f - t) + b * t; }
cQuaternion QuaternionNlerp(float t, const cQuaternion &a, const cQuaternion &b) {
  float dot = a.w * b.w + a.v.x * b.v.x + a.v.y * b.v.y + a.v.z * b.v.z;
  cQuaternion r = dot < 0 ? a * (1.0f - t) - b * t : a * (1.0f - t) + b * t;
  r.Normalize();
  return r;
}
cQuaternion QuaternionMatrix(const ScriptMatrix &m) { return cMath::MatrixToQuaternion(cMatrixf(m)); }
cQuaternion QuaternionEuler(const cVector3f &avEuler, eEulerRotationOrder aOrder) {
  return cMath::MatrixToQuaternion(cMath::MatrixRotate(avEuler, aOrder));
}

// ------------------------------------------------------------------ intersections

bool CheckPlaneLineIntersection(const cPlanef &aPlane, const cVector3f &avStart, const cVector3f &avEnd, cVector3f &avPos, float &afT) {
  avPos = cVector3f(0);
  afT = 0;
  return cMath::CheckPlaneLineIntersection(aPlane, avStart, avEnd, &avPos, &afT);
}
bool CheckPointInBVIntersection(const cVector3f &avPoint, cBoundingVolume *apBV) {
  return apBV && cMath::CheckPointInBVIntersection(avPoint, *apBV);
}

void GetAngleFromVector(const cVector2f &avVec, float &afAngle, float &afLength) {
  cMath::GetAngleFromVector(avVec, &afAngle, &afLength);
}

// ------------------------------------------------------------------ noise

// Retail cNoiseGenerator::GetNoisePerlin1D: random gradients at whole numbers,
// joined with a smooth curve.
float NoisePerlin1D(float x) {
  static const std::vector<float> gradients = [] {
    std::minstd_rand random(1);
    std::uniform_real_distribution<float> range(-1.0f, 1.0f);
    std::vector<float> values(256);
    for (float &value : values) value = range(random);
    return values;
  }();
  const float cell = std::floor(x);
  const float t = x - cell;
  const int i = static_cast<int>(cell) & 255;
  return std::lerp(gradients[i] * t, gradients[(i + 1) & 255] * (t - 1.0f), SigmoidCurve(t));
}

// Random unit gradients at the corners of whole-number cells, blended with the same curve.
float NoisePerlin2D(const cVector2f &avPos) {
  static const std::vector<cVector2f> gradients = [] {
    std::minstd_rand random(1);
    std::uniform_real_distribution<float> range(0.0f, 2.0f * kPif);
    std::vector<cVector2f> values(256);
    for (cVector2f &value : values) {
      const float angle = range(random);
      value = cVector2f(std::cos(angle), std::sin(angle));
    }
    return values;
  }();
  const cVector2f cell(std::floor(avPos.x), std::floor(avPos.y));
  const cVector2f t = avPos - cell;
  const auto corner = [&](int dx, int dy) {
    const int row = (static_cast<int>(cell.y) + dy) * 57;
    const cVector2f &gradient = gradients[(static_cast<int>(cell.x) + dx + row) & 255];
    return gradient.x * (t.x - dx) + gradient.y * (t.y - dy);
  };
  const float x = SigmoidCurve(t.x);
  return std::lerp(std::lerp(corner(0, 0), corner(1, 0), x), std::lerp(corner(0, 1), corner(1, 1), x), SigmoidCurve(t.y));
}

} // namespace

void RegisterMathExtraFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("float cGenerate_GetNoisePerlin1D(float afX)", &Gen<&NoisePerlin1D>);
  reflection.RegFunc("float cGenerate_GetNoisePerlin2D(const cVector2f&in avPos)", &Gen<&NoisePerlin2D>);
  reflection.RegFunc("void cMath_GetAngleFromVector(const cVector2f &in avVec, float &out afAngle, float &out afLength)", &Gen<&GetAngleFromVector>);
  reflection.RegFunc("float cMath_Sin(float afX)", &Gen<&Sin>);
  reflection.RegFunc("float cMath_Cos(float afX)", &Gen<&Cos>);
  reflection.RegFunc("float cMath_Tan(float afX)", &Gen<&Tan>);
  reflection.RegFunc("float cMath_ASin(float afX)", &Gen<&ASin>);
  reflection.RegFunc("float cMath_ACos(float afX)", &Gen<&ACos>);
  reflection.RegFunc("float cMath_ATan(float afX)", &Gen<&ATan>);
  reflection.RegFunc("float cMath_ATan2(float afY, float afX)", &Gen<&ATan2>);
  reflection.RegFunc("float cMath_Sqrt(float afX)", &Gen<&Sqrt>);
  reflection.RegFunc("float cMath_Pow(float afX, float afExp)", &Gen<&Pow>);
  reflection.RegFunc("float cMath_Log(float afX)", &Gen<&Log>);
  reflection.RegFunc("float cMath_Round(float afVal)", &Gen<&Round>);
  reflection.RegFunc("float cMath_SigmoidCurve(float afX)", &Gen<&SigmoidCurve>);
  reflection.RegFunc("float cMath_Easing(eEasing aType, float afT, float afMin=0, float afMax=1)", &Gen<&Easing>);
  reflection.RegFunc("float cMath_InterpolateLinear(float afA, float afB, float afT)", &Gen<&InterpolateLinear>);
  reflection.RegFunc("float cMath_InterpolateCosine(float afA, float afB, float afT)", &Gen<&InterpolateCosine>);
  reflection.RegFunc("float cMath_InterpolateSigmoid(float afA, float afB, float afT)", &Gen<&InterpolateSigmoid>);
  reflection.RegFunc("float cMath_InterpolateCubic(float afX0, float afX1, float afX2, float afX3, float afT)",
          &Gen<&InterpolateCubic>);
  reflection.RegFunc("float cMath_InterpolateHermite(float afX0, float afX1, float afX2, float afX3, float afT, float afTension, "
          "float afBias)",
          &Gen<&InterpolateHermite>);
  reflection.RegFunc("bool cMath_CheckPlaneLineIntersection(const cPlanef&in aPlane, const cVector3f &in avLineStart, "
          "const cVector3f &in avLineEnd, cVector3f&out avIntersectionPos, float&out afT)",
          &Gen<&CheckPlaneLineIntersection>);
  reflection.RegFunc("bool cMath_CheckPointInBVIntersection(const cVector3f&in avPoint, cBoundingVolume@ aBV)",
          &Gen<&CheckPointInBVIntersection>);
  reflection.RegFunc("float cMath_FastRandomFloat(int alSeed)", &Gen<&FastRandomFloat>);
  reflection.RegFunc("int cMath_GetBit(int alBitNum)", &Gen<&GetBit>);
  reflection.RegFunc("bool cMath_GetBitFlag(int alFlagNum, int alBit)", &Gen<&GetBitFlag>);
  reflection.RegFunc("void cMath_SetBitFlag(int&out alFlagNum, int alBit, bool abSet)", &Gen<&SetBitFlag>);

  reflection.RegFunc("float cMath_Vector2Dot(const cVector2f &in avPosA, const cVector2f &in avPosB)", &Gen<&Vector2Dot>);
  reflection.RegFunc("float cMath_Vector2MaxElement(const cVector2f &in avVec)", &Gen<&Vector2MaxElement>);
  reflection.RegFunc("float cMath_Vector2MinElement(const cVector2f &in avVec)", &Gen<&Vector2MinElement>);
  reflection.RegFunc("float cMath_Vector3MaxElement(const cVector3f &in avVec)", &Gen<&Vector3MaxElement>);
  reflection.RegFunc("float cMath_Vector3MinElement(const cVector3f &in avVec)", &Gen<&Vector3MinElement>);
  reflection.RegFunc("float cMath_Vector2DistSqrYZ(const cVector3f &in avPosA, const cVector3f &in avPosB)",
          &Gen<&Vector2DistSqrYZ>);
  reflection.RegFunc("float cMath_Vector2DistYZ(const cVector3f &in avPosA, const cVector3f &in avPosB)", &Gen<&Vector2DistYZ>);
  reflection.RegFunc("cVector2f cMath_Vector2Rotate(const cVector2f &in avVec, float afAngle)", &Gen<&Vector2Rotate>);
  reflection.RegFunc("cVector2f cMath_Vector2CatmullRom(const cVector2f &in avP0, const cVector2f &in avP1, const cVector2f &in "
          "avP2, const cVector2f &in avP3, float afFract)",
          &Gen<&Vector2CatmullRom>);
  reflection.RegFunc("cVector3f cMath_Vector3CatmullRom(const cVector3f&in avP0, const cVector3f&in avP1, const cVector3f&in avP2, "
          "const cVector3f&in avP3, float afFract)",
          &Gen<&Vector3CatmullRom>);
  reflection.RegFunc("void Math_CatmullRom(cVector3f&out avOut, const cVector3f&in avP0, const cVector3f&in avP1, "
          "const cVector3f&in avP2, const cVector3f&in avP3, float afT)",
          &Gen<&MathCatmullRomOut>);
  reflection.RegFunc("cVector3f cMath_Vector3IncreaseTo(const cVector3f&in avX, const cVector3f&in avAdd, const cVector3f&in "
          "avDest)",
          &Gen<&Vector3IncreaseTo>);
  reflection.RegFunc("cVector3f cMath_Vector3ProjectOnPlane(const cVector3f &in avSrcVec, const cVector3f &in avPlaneNormal)",
          &Gen<&Vector3ProjectOnPlane>);
  reflection.RegFunc("cVector2f cMath_RandomCircleEdgePoint(float afRadius)", &Gen<&RandomCircleEdgePoint>);
  reflection.RegFunc("cVector2f cMath_GetAngleDistanceVector2f(const cVector2f&in avAngle1, const cVector2f&in avAngle2, float "
          "afMaxAngle)",
          &Gen<&AngleDist2>);
  reflection.RegFunc("cVector2f cMath_GetAngleDistanceVector2fRad(const cVector2f&in avAngle1, const cVector2f&in avAngle2)",
          &Gen<&AngleDist2Rad>);
  reflection.RegFunc("cVector2f cMath_GetAngleDistanceVector2fDeg(const cVector2f&in avAngle1, const cVector2f&in avAngle2)",
          &Gen<&AngleDist2Deg>);
  reflection.RegFunc("cVector3f cMath_GetAngleDistanceVector3f(const cVector3f&in avAngle1, const cVector3f&in avAngle2, float "
          "afMaxAngle)",
          &Gen<&AngleDist3>);
  reflection.RegFunc("cVector3f cMath_GetAngleDistanceVector3fRad(const cVector3f&in avAngle1, const cVector3f&in avAngle2)",
          &Gen<&AngleDist3Rad>);
  reflection.RegFunc("cVector3f cMath_GetAngleDistanceVector3fDeg(const cVector3f&in avAngle1, const cVector3f&in avAngle2)",
          &Gen<&AngleDist3Deg>);

  reflection.RegFunc("cVector3f cMath_ExpandAABBMin(const cVector3f&in avBaseMin, const cVector3f&in avAddMin)",
          &Gen<&ExpandAABBMin>);
  reflection.RegFunc("cVector3f cMath_ExpandAABBMax(const cVector3f&in avBaseMax, const cVector3f&in avAddMax)",
          &Gen<&ExpandAABBMax>);
  reflection.RegFunc("bool cMath_CheckAABBSphereCollision(const cVector3f&in avMin, const cVector3f&in avMax, const cVector3f&in "
          "avCenter, float afRadius)",
          &Gen<&CheckAABBSphereCollision>);

  reflection.RegFunc("cMatrixf cMath_MatrixRotateXYZ(const cVector3f&in avRot)",
          &Gen<&MatrixRotateOrder<eEulerRotationOrder_XYZ>>);
  reflection.RegFunc("cMatrixf cMath_MatrixRotateXZY(const cVector3f&in avRot)",
          &Gen<&MatrixRotateOrder<eEulerRotationOrder_XZY>>);
  reflection.RegFunc("cMatrixf cMath_MatrixRotateYXZ(const cVector3f&in avRot)",
          &Gen<&MatrixRotateOrder<eEulerRotationOrder_YXZ>>);
  reflection.RegFunc("cMatrixf cMath_MatrixRotateYZX(const cVector3f&in avRot)",
          &Gen<&MatrixRotateOrder<eEulerRotationOrder_YZX>>);
  reflection.RegFunc("cMatrixf cMath_MatrixRotateZXY(const cVector3f&in avRot)",
          &Gen<&MatrixRotateOrder<eEulerRotationOrder_ZXY>>);
  reflection.RegFunc("cMatrixf cMath_MatrixRotateZYX(const cVector3f&in avRot)",
          &Gen<&MatrixRotateOrder<eEulerRotationOrder_ZYX>>);
  reflection.RegFunc("cVector3f cMath_MatrixToEulerAngles(const cMatrixf &in a_mtxA)", &Gen<&MatrixToEulerAnglesXYZ>);
  reflection.RegFunc("cVector3f cMath_MatrixToEulerAnglesMultiSolution(const cMatrixf &in a_mtxA, cVector3f &out avSolution1, "
          "cVector3f &out avSolution2)",
          &Gen<&MatrixToEulerAnglesMultiSolution>);
  reflection.RegFunc("cQuaternion cMath_QuaternionConjugate(const cQuaternion&in aqA)", &Gen<&QuaternionConjugate>);
  reflection.RegFunc("cQuaternion cMath_QuaternionInverse(const cQuaternion&in aqA)", &Gen<&QuaternionInverse>);
  reflection.RegFunc("cQuaternion cMath_QuaternionNormalize(const cQuaternion&in aqA)", &Gen<&QuaternionNormalize>);
  reflection.RegFunc("cQuaternion cMath_QuaternionLerp(float afT, const cQuaternion&in aqA, const cQuaternion&in aqB)",
          &Gen<&QuaternionLerp>);
  reflection.RegFunc("cQuaternion cMath_QuaternionNlerp(float afT, const cQuaternion&in aqA, const cQuaternion&in aqB)",
          &Gen<&QuaternionNlerp>);
  reflection.RegFunc("cQuaternion cMath_QuaternionMatrix(const cMatrixf &in a_mtxA)", &Gen<&QuaternionMatrix>);
  reflection.RegFunc("cQuaternion cMath_QuaternionEuler(const cVector3f&in avEuler, eEulerRotationOrder aOrder)",
          &Gen<&QuaternionEuler>);
}

} // namespace hpl3script
