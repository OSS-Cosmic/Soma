// HPL3-style script math value types (cVector*, cColor, cMatrixf, cQuaternion,
// cPlanef, cRect*), tID, tWString and the math constants.
//
// HPL3's API dump lists these types without constructors or operators (they
// were native), so the operator set here follows how SOMA's scripts use them.
// Game code may bind further members on top (see soma's generated bindings).

#include "impl/ScriptMathTypes.h"
#include "impl/ScriptBind.h"
#include "engine/Engine.h"

#include <cmath>
#include <cstring>
#include <string>

#include "math/Math.h"
#include "system/String.h"

using namespace hpl;

namespace hpl::script {

namespace {

constexpr asDWORD kPodFloats = asOBJ_VALUE | asOBJ_POD | asOBJ_APP_CLASS_CAK | asOBJ_APP_CLASS_ALLFLOATS;
constexpr asDWORD kPodInts = asOBJ_VALUE | asOBJ_POD | asOBJ_APP_CLASS_CAK | asOBJ_APP_CLASS_ALLINTS;

// ------------------------------------------------------------------ vectors

template <class V> struct Construct {
  static void Default(V *p) { new (p) V(); }
  static void Copy(V *p, const V &o) { new (p) V(o); }
};

template <class V, class T> struct VecOps {
  static V Add(const V *a, const V &b) { return *a + b; }
  static V Sub(const V *a, const V &b) { return *a - b; }
  static V Mul(const V *a, const V &b) { return *a * b; }
  static V Div(const V *a, const V &b) { return *a / b; }
  static V AddS(const V *a, T b) { return *a + V(b); }
  static V SubS(const V *a, T b) { return *a - V(b); }
  static V MulS(const V *a, T b) { return *a * V(b); }
  static V DivS(const V *a, T b) { return *a / V(b); }
  static V SubR(const V *a, T b) { return V(b) - *a; }
  static V DivR(const V *a, T b) { return V(b) / *a; }
  static V Neg(const V *a) { return V(0) - *a; }
  static V &AddA(V *a, const V &b) { return *a = *a + b; }
  static V &SubA(V *a, const V &b) { return *a = *a - b; }
  static V &MulA(V *a, const V &b) { return *a = *a * b; }
  static V &DivA(V *a, const V &b) { return *a = *a / b; }
  static V &AddAS(V *a, T b) { return *a = *a + V(b); }
  static V &SubAS(V *a, T b) { return *a = *a - V(b); }
  static V &MulAS(V *a, T b) { return *a = *a * V(b); }
  static V &DivAS(V *a, T b) { return *a = *a / V(b); }
  static V &Assign(V *a, const V &b) { return *a = b; }
  static bool Equals(const V *a, const V &b) { return *a == b; }
  static T GetElement(const V *a, unsigned long long i) { return reinterpret_cast<const T *>(a)[i]; }
  static void SetElement(V *a, unsigned long long i, T x) { reinterpret_cast<T *>(a)[i] = x; }
  static T &Index(V *a, unsigned int i) { return reinterpret_cast<T *>(a)[i]; }
  static T SqrLength(const V *a) { return a->SqrLength(); }
};

template <class V, class T>
void RegisterVecOps(IReflection &reflection, const char *name, const char *scalar) {
  using O = VecOps<V, T>;
  // Placeholders: %V = vector type name, %T = scalar type name.
  auto d = [&](const char *fmt) {
    static thread_local std::string s;
    s = fmt;
    for (size_t p; (p = s.find("%V")) != std::string::npos;) s.replace(p, 2, name);
    for (size_t p; (p = s.find("%T")) != std::string::npos;) s.replace(p, 2, scalar);
    return s.c_str();
  };
  reflection.RegBehave(name, asBEHAVE_CONSTRUCT, "void f()", &GenObj<&Construct<V>::Default>);
  reflection.RegBehave(name, asBEHAVE_CONSTRUCT, d("void f(const %V &in)"), &GenObj<&Construct<V>::Copy>);
  reflection.RegMethod(name, d("%V opAdd(const %V &in) const"), &GenObj<&O::Add>);
  reflection.RegMethod(name, d("%V opSub(const %V &in) const"), &GenObj<&O::Sub>);
  reflection.RegMethod(name, d("%V opMul(const %V &in) const"), &GenObj<&O::Mul>);
  reflection.RegMethod(name, d("%V opDiv(const %V &in) const"), &GenObj<&O::Div>);
  reflection.RegMethod(name, d("%V opAdd(%T) const"), &GenObj<&O::AddS>);
  reflection.RegMethod(name, d("%V opSub(%T) const"), &GenObj<&O::SubS>);
  reflection.RegMethod(name, d("%V opMul(%T) const"), &GenObj<&O::MulS>);
  reflection.RegMethod(name, d("%V opDiv(%T) const"), &GenObj<&O::DivS>);
  reflection.RegMethod(name, d("%V opAdd_r(%T) const"), &GenObj<&O::AddS>);
  reflection.RegMethod(name, d("%V opSub_r(%T) const"), &GenObj<&O::SubR>);
  reflection.RegMethod(name, d("%V opMul_r(%T) const"), &GenObj<&O::MulS>);
  reflection.RegMethod(name, d("%V opDiv_r(%T) const"), &GenObj<&O::DivR>);
  reflection.RegMethod(name, d("%V opNeg() const"), &GenObj<&O::Neg>);
  reflection.RegMethod(name, d("%V &opAssign(const %V &in)"), &GenObj<&O::Assign>);
  reflection.RegMethod(name, d("%V &opAddAssign(const %V &in)"), &GenObj<&O::AddA>);
  reflection.RegMethod(name, d("%V &opSubAssign(const %V &in)"), &GenObj<&O::SubA>);
  reflection.RegMethod(name, d("%V &opMulAssign(const %V &in)"), &GenObj<&O::MulA>);
  reflection.RegMethod(name, d("%V &opDivAssign(const %V &in)"), &GenObj<&O::DivA>);
  reflection.RegMethod(name, d("%V &opAddAssign(%T)"), &GenObj<&O::AddAS>);
  reflection.RegMethod(name, d("%V &opSubAssign(%T)"), &GenObj<&O::SubAS>);
  reflection.RegMethod(name, d("%V &opMulAssign(%T)"), &GenObj<&O::MulAS>);
  reflection.RegMethod(name, d("%V &opDivAssign(%T)"), &GenObj<&O::DivAS>);
  reflection.RegMethod(name, d("bool opEquals(const %V &in) const"), &GenObj<&O::Equals>);
  reflection.RegMethod(name, d("%T &opIndex(uint)"), &GenObj<&O::Index>);
  // The dump marks SetElement const; register both spellings' name once.
  reflection.RegMethod(name, d("%T GetElement(uint64) const"), &GenObj<&O::GetElement>);
  reflection.RegMethod(name, d("void SetElement(uint64, %T)"), &GenObj<&O::SetElement>);
  reflection.RegMethod(name, d("%T SqrLength() const"), &GenObj<&O::SqrLength>);
}

// cVector2f / cVector3f constructors.
void V2fF(cVector2f *p, float x) { new (p) cVector2f(x); }
void V2fFF(cVector2f *p, float x, float y) { new (p) cVector2f(x, y); }
void V2fV3(cVector2f *p, const cVector3f &v) { new (p) cVector2f(v.x, v.y); }
void V2lI(cVector2l *p, int x) { new (p) cVector2l(x); }
void V2lII(cVector2l *p, int x, int y) { new (p) cVector2l(x, y); }
void V3fF(cVector3f *p, float x) { new (p) cVector3f(x); }
void V3fFFF(cVector3f *p, float x, float y, float z) { new (p) cVector3f(x, y, z); }
void V3fV2(cVector3f *p, const cVector2f &v) { new (p) cVector3f(v.x, v.y, 0); }
void V3fV2F(cVector3f *p, const cVector2f &v, float z) { new (p) cVector3f(v.x, v.y, z); }
void V3lI(cVector3l *p, int x) { new (p) cVector3l(x); }
void V3lIII(cVector3l *p, int x, int y, int z) { new (p) cVector3l(x, y, z); }

float V2fLength(const cVector2f *v) { return v->Length(); }
float V2fNormalize(cVector2f *v) { return v->Normalize(); }
float V3fLength(const cVector3f *v) { return v->Length(); }
float V3fNormalize(cVector3f *v) { return v->Normalize(); }
std::string V2fToString(const cVector2f *v) { return v->ToString(); }
std::string V3fToString(const cVector3f *v) { return v->ToString(); }

// cVector4f: plain struct (hpl has no 4-vector).
void V4Default(cVector4f *p) { new (p) cVector4f(); }
void V4F(cVector4f *p, float x) { new (p) cVector4f{x, x, x, x}; }
void V4FFFF(cVector4f *p, float x, float y, float z, float w) { new (p) cVector4f{x, y, z, w}; }
void V4Copy(cVector4f *p, const cVector4f &o) { new (p) cVector4f(o); }
void V4V3F(cVector4f *p, const cVector3f &v, float w) { new (p) cVector4f{v.x, v.y, v.z, w}; }
cVector4f V4Add(const cVector4f *a, const cVector4f &b) { return {a->x + b.x, a->y + b.y, a->z + b.z, a->w + b.w}; }
cVector4f V4Sub(const cVector4f *a, const cVector4f &b) { return {a->x - b.x, a->y - b.y, a->z - b.z, a->w - b.w}; }
cVector4f V4Mul(const cVector4f *a, const cVector4f &b) { return {a->x * b.x, a->y * b.y, a->z * b.z, a->w * b.w}; }
cVector4f V4MulS(const cVector4f *a, float b) { return {a->x * b, a->y * b, a->z * b, a->w * b}; }
cVector4f V4DivS(const cVector4f *a, float b) { return {a->x / b, a->y / b, a->z / b, a->w / b}; }
cVector4f V4Neg(const cVector4f *a) { return {-a->x, -a->y, -a->z, -a->w}; }
bool V4Equals(const cVector4f *a, const cVector4f &b) { return std::memcmp(a, &b, sizeof(b)) == 0; }
float V4SqrLength(const cVector4f *a) { return a->x * a->x + a->y * a->y + a->z * a->z + a->w * a->w; }
float V4Length(const cVector4f *a) { return std::sqrt(V4SqrLength(a)); }
float V4Normalize(cVector4f *a) {
  float l = V4Length(a);
  if (l > 0) { a->x /= l; a->y /= l; a->z /= l; a->w /= l; }
  return l;
}
float V4GetElement(const cVector4f *a, unsigned long long i) { return (&a->x)[i]; }
void V4SetElement(cVector4f *a, unsigned long long i, float x) { (&a->x)[i] = x; }

// ------------------------------------------------------------------ cColor

void ColDefault(cColor *p) { new (p) cColor(); }
void ColCopy(cColor *p, const cColor &o) { new (p) cColor(o); }
void ColF(cColor *p, float x) { new (p) cColor(x); }
void ColFF(cColor *p, float x, float a) { new (p) cColor(x, a); }
void ColFFF(cColor *p, float r, float g, float b) { new (p) cColor(r, g, b); }
void ColFFFF(cColor *p, float r, float g, float b, float a) { new (p) cColor(r, g, b, a); }
cColor ColAdd(const cColor *a, const cColor &b) { return *a + b; }
cColor ColSub(const cColor *a, const cColor &b) { return *a - b; }
cColor ColMul(const cColor *a, const cColor &b) { return *a * b; }
cColor ColDiv(const cColor *a, const cColor &b) { return *a / b; }
cColor ColMulS(const cColor *a, float b) { return *a * b; }
cColor ColDivS(const cColor *a, float b) { return *a / b; }
cColor &ColAddA(cColor *a, const cColor &b) { return *a = *a + b; }
cColor &ColSubA(cColor *a, const cColor &b) { return *a = *a - b; }
cColor &ColMulA(cColor *a, const cColor &b) { return *a = *a * b; }
cColor &ColMulAS(cColor *a, float b) { return *a = *a * b; }
cColor &ColDivAS(cColor *a, float b) { return *a = *a / b; }
cColor &ColAssign(cColor *a, const cColor &b) { return *a = b; }
bool ColEquals(const cColor *a, const cColor &b) { return *a == b; }
std::string ColToString(const cColor *a) { return a->ToString(); }
cColor ColToLinear(const cColor *a, float afPower, bool abAlpha) {
  cColor c(std::pow(a->r, afPower), std::pow(a->g, afPower), std::pow(a->b, afPower),
           abAlpha ? std::pow(a->a, afPower) : a->a);
  return c;
}
cColor ColToSRGB(const cColor *a, bool abAlpha) {
  auto enc = [](float x) { return x <= 0.0031308f ? x * 12.92f : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f; };
  return cColor(enc(a->r), enc(a->g), enc(a->b), abAlpha ? enc(a->a) : a->a);
}

// ------------------------------------------------------------------ cMatrixf

using SM = ScriptMatrix;
void MatDefault(SM *p) { new (p) SM(); }
void MatCopy(SM *p, const SM &o) { new (p) SM(o); }
void Mat16(asIScriptGeneric *g) {
  SM *p = static_cast<SM *>(g->GetObject());
  for (int i = 0; i < 16; ++i) p->m[i / 4][i % 4] = g->GetArgFloat(i);
}
SM MatMul(const SM *a, const SM &b) { return cMath::MatrixMul(cMatrixf(*a), cMatrixf(b)); }
cVector3f MatMulV(const SM *a, const cVector3f &b) { return cMath::MatrixMul(cMatrixf(*a), b); }
SM &MatAssign(SM *a, const SM &b) { return *a = b; }
bool MatEquals(const SM *a, const SM &b) { return std::memcmp(a, &b, sizeof(b)) == 0; }
float MatGetElement(const SM *a, unsigned long long r, unsigned long long c) { return a->m[r & 3][c & 3]; }
void MatSetElement(SM *a, unsigned long long r, unsigned long long c, float x) { a->m[r & 3][c & 3] = x; }
float &MatIndex(SM *a, unsigned int i) { return a->m[(i / 4) & 3][i % 4]; }
cVector3f MatGetRight(const SM *a) { return cMatrixf(*a).GetRight(); }
cVector3f MatGetUp(const SM *a) { return cMatrixf(*a).GetUp(); }
cVector3f MatGetForward(const SM *a) { return cMatrixf(*a).GetForward(); }
cVector3f MatGetTranslation(const SM *a) { return cMatrixf(*a).GetTranslation(); }
template <void (cMatrixf::*Set)(const cVector3f &)> void MatSetVec(SM *a, const cVector3f &v) {
  cMatrixf m(*a);
  (m.*Set)(v);
  *a = m;
}
SM MatGetRotation(const SM *a) { return cMatrixf(*a).GetRotation(); }
SM MatGetTranspose(const SM *a) { return cMatrixf(*a).GetTranspose(); }
void MatSetRotation(SM *a, const SM &r) {
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) a->m[i][j] = r.m[i][j];
}
void MatSetRotation9(asIScriptGeneric *g) {
  SM *a = static_cast<SM *>(g->GetObject());
  for (int i = 0; i < 9; ++i) a->m[i / 3][i % 3] = g->GetArgFloat(i);
}
std::string MatToString(const SM *a) { return cMatrixf(*a).ToString(); }

// ------------------------------------------------------------------ cQuaternion

void QDefault(cQuaternion *p) { new (p) cQuaternion(1, 0, 0, 0); }
void QCopy(cQuaternion *p, const cQuaternion &o) { new (p) cQuaternion(o); }
void QWXYZ(cQuaternion *p, float w, float x, float y, float z) { new (p) cQuaternion(w, x, y, z); }
void QAxis(cQuaternion *p, float a, const cVector3f &axis) { new (p) cQuaternion(a, axis); }
cQuaternion QMul(const cQuaternion *a, const cQuaternion &b) { return *a * b; }
cQuaternion QAdd(const cQuaternion *a, const cQuaternion &b) { return *a + b; }
cQuaternion QSub(const cQuaternion *a, const cQuaternion &b) { return *a - b; }
cQuaternion QMulS(const cQuaternion *a, float b) { return *a * b; }
cQuaternion &QAssign(cQuaternion *a, const cQuaternion &b) { return *a = b; }
float QLengthXYZ(const cQuaternion *a) { return a->v.Length(); }
float QSqrLengthXYZ(const cQuaternion *a) { return a->v.SqrLength(); }
float QSqrLength(const cQuaternion *a) { return a->v.SqrLength() + a->w * a->w; }
float QLength(const cQuaternion *a) { return std::sqrt(QSqrLength(a)); }
void QSetXYZ(cQuaternion *a, const cVector3f &v) { a->v = v; }
void QFromMatrix(cQuaternion *a, const SM &m) { a->FromRotationMatrix(cMatrixf(m)); }

// ------------------------------------------------------------------ cPlanef / cRect

void PlDefault(cPlanef *p) { new (p) cPlanef(); }
void PlCopy(cPlanef *p, const cPlanef &o) { new (p) cPlanef(o); }
void PlABCD(cPlanef *p, float a, float b, float c, float d) { new (p) cPlanef(a, b, c, d); }
void PlNP(cPlanef *p, const cVector3f &n, const cVector3f &pt) { new (p) cPlanef(); p->FromNormalPoint(n, pt); }
cPlanef &PlAssign(cPlanef *a, const cPlanef &b) { return *a = b; }
cVector3f PlGetNormal(const cPlanef *a) { return cVector3f(a->a, a->b, a->c); }

template <class R, class T> struct RectOps {
  static void Default(R *p) { new (p) R(); }
  static void Copy(R *p, const R &o) { new (p) R(o); }
  static void XYWH(R *p, T x, T y, T w, T h) { new (p) R(x, y, w, h); }
  static R &Assign(R *a, const R &b) { return *a = b; }
};

// ------------------------------------------------------------------ tID

void IDDefault(tID *p) { new (p) tID(); }
void IDCopy(tID *p, const tID &o) { new (p) tID(o); }
void IDU64(tID *p, unsigned long long x) { new (p) tID(x); }
tID &IDAssign(tID *a, const tID &b) { return *a = b; }
bool IDEquals(const tID *a, const tID &b) { return *a == b; }
bool IDIsValid(const tID *a) { return a->IsValid(); }
unsigned long long IDGetValue(const tID *a) { return a->mlValue; }

// ------------------------------------------------------------------ tWString

void WDefault(std::wstring *p) { new (p) std::wstring(); }
void WCopy(std::wstring *p, const std::wstring &o) { new (p) std::wstring(o); }
void WFromString(std::wstring *p, const std::string &s) { new (p) std::wstring(cString::To16Char(s)); }
void WDestruct(std::wstring *p) { p->~basic_string(); }
std::wstring &WAssign(std::wstring *a, const std::wstring &b) { return *a = b; }
std::wstring &WAssignS(std::wstring *a, const std::string &b) { return *a = cString::To16Char(b); }
std::wstring &WAddAssign(std::wstring *a, const std::wstring &b) { return *a += b; }
std::wstring &WAddAssignS(std::wstring *a, const std::string &b) { return *a += cString::To16Char(b); }
std::wstring WAdd(const std::wstring *a, const std::wstring &b) { return *a + b; }
std::wstring WAddS(const std::wstring *a, const std::string &b) { return *a + cString::To16Char(b); }
std::wstring WAddSR(const std::wstring *a, const std::string &b) { return cString::To16Char(b) + *a; }
std::wstring WAddI(const std::wstring *a, int b) { return *a + cString::To16Char(std::to_string(b)); }
std::wstring WAddF(const std::wstring *a, float b) { return *a + cString::ToStringW(b); }
bool WEquals(const std::wstring *a, const std::wstring &b) { return *a == b; }
int WCmp(const std::wstring *a, const std::wstring &b) { return a->compare(b); }
unsigned long long WLength(const std::wstring *a) { return a->size(); }
void WResize(std::wstring *a, unsigned long long n) { a->resize((size_t)n); }
bool WIsEmpty(const std::wstring *a) { return a->empty(); }
unsigned int &WIndex(std::wstring *a, unsigned int i) {
  static_assert(sizeof(wchar_t) == 4 || sizeof(wchar_t) == 2, "wchar_t");
  static unsigned int dummy = 0;
  if (i >= a->size()) return dummy;
  return *reinterpret_cast<unsigned int *>(&(*a)[i]);
}

// tString additions SOMA expects beyond the scriptstdstring add-on:
// concatenation with math types and ids ("pos: " + vPos).
template <class T> std::string StrOf(const T &v) { return v.ToString(); }
std::string StrOf(const tID &v) { return std::to_string(v.mlValue); }
std::string StrOf(const cVector4f &v) {
  return std::to_string(v.x) + " " + std::to_string(v.y) + " " + std::to_string(v.z) + " " + std::to_string(v.w);
}
std::string StrOf(const ScriptMatrix &m) { return cMatrixf(m).ToString(); }
template <class T> std::string SAddT(const std::string *a, const T &b) { return *a + StrOf(b); }
template <class T> std::string SAddTR(const std::string *a, const T &b) { return StrOf(b) + *a; }
template <class T> std::string &SAddAssignT(std::string *a, const T &b) { return *a += StrOf(b); }
template <class T> void RegisterStringConcat(IReflection &reflection, const char *type) {
  std::string t = type;
  reflection.RegMethod("tString", ("tString opAdd(const " + t + " &in) const").c_str(), &GenObj<&SAddT<T>>);
  reflection.RegMethod("tString", ("tString opAdd_r(const " + t + " &in) const").c_str(), &GenObj<&SAddTR<T>>);
  reflection.RegMethod("tString", ("tString &opAddAssign(const " + t + " &in)").c_str(), &GenObj<&SAddAssignT<T>>);
}

std::string SAddW(const std::string *a, const std::wstring &b) { return *a + cString::To8Char(b); }
unsigned long long SLength(const std::string *a) { return a->size(); }

// ------------------------------------------------------------------ constants

const cVector2f gV2Zero(0), gV2One(1), gV2Right(1, 0), gV2Left(-1, 0), gV2Up(0, 1), gV2Down(0, -1), gV2MinusOne(-1);
const cVector3f gV3Zero(0), gV3One(1), gV3Right(1, 0, 0), gV3Left(-1, 0, 0), gV3Up(0, 1, 0), gV3Down(0, -1, 0),
    gV3Forward(0, 0, 1), gV3Back(0, 0, -1), gV3MinusOne(-1);
const cVector4f gV4Zero{0, 0, 0, 0}, gV4One{1, 1, 1, 1}, gV4MinusOne{-1, -1, -1, -1};
const ScriptMatrix gMatIdentity;
ScriptMatrix MakeZeroMatrix() {
  ScriptMatrix m;
  std::memset(m.m, 0, sizeof(m.m));
  return m;
}
const ScriptMatrix gMatZero = MakeZeroMatrix();
const cQuaternion gQIdentity(1, 0, 0, 0);
const cColor gColRed(1, 0, 0, 1), gColGreen(0, 1, 0, 1), gColBlue(0, 0, 1, 1), gColWhite(1, 1, 1, 1);
const tID gIDInvalid;
const float gPi = kPif, gPiDiv2 = kPi2f, gPiDiv4 = kPi4f, gPiMul2 = k2Pif, gEpsilon = kEpsilonf,
            gSqrt2 = 1.41421356237f;

} // namespace

void RegisterMathTypes(IReflection &reflection) {
  // Types first: methods reference each other.
  reflection.RegType("cVector2f", sizeof(cVector2f), kPodFloats);
  reflection.RegType("cVector3f", sizeof(cVector3f), kPodFloats);
  reflection.RegType("cVector4f", sizeof(cVector4f), kPodFloats);
  reflection.RegType("cVector2l", sizeof(cVector2l), kPodInts);
  reflection.RegType("cVector3l", sizeof(cVector3l), kPodInts);
  reflection.RegType("cColor", sizeof(cColor), kPodFloats);
  reflection.RegType("cMatrixf", sizeof(ScriptMatrix), kPodFloats);
  reflection.RegType("cQuaternion", sizeof(cQuaternion), kPodFloats);
  reflection.RegType("cPlanef", sizeof(cPlanef), kPodFloats);
  reflection.RegType("cRect2f", sizeof(cRect2f), kPodFloats);
  reflection.RegType("cRect2l", sizeof(cRect2l), kPodInts);
  reflection.RegType("tID", sizeof(tID), asOBJ_VALUE | asOBJ_POD | asOBJ_APP_PRIMITIVE);
  reflection.RegType("tWString", sizeof(std::wstring), asOBJ_VALUE | asOBJ_APP_CLASS_CDAK);

  // Vectors.
  RegisterVecOps<cVector2f, float>(reflection, "cVector2f", "float");
  RegisterVecOps<cVector3f, float>(reflection, "cVector3f", "float");
  RegisterVecOps<cVector2l, int>(reflection, "cVector2l", "int");
  RegisterVecOps<cVector3l, int>(reflection, "cVector3l", "int");
  reflection.RegBehave("cVector2f", asBEHAVE_CONSTRUCT, "void f(float)", &GenObj<&V2fF>);
  reflection.RegBehave("cVector2f", asBEHAVE_CONSTRUCT, "void f(float, float)", &GenObj<&V2fFF>);
  reflection.RegBehave("cVector2f", asBEHAVE_CONSTRUCT, "void f(const cVector3f &in)", &GenObj<&V2fV3>);
  reflection.RegBehave("cVector2l", asBEHAVE_CONSTRUCT, "void f(int)", &GenObj<&V2lI>);
  reflection.RegBehave("cVector2l", asBEHAVE_CONSTRUCT, "void f(int, int)", &GenObj<&V2lII>);
  reflection.RegBehave("cVector3f", asBEHAVE_CONSTRUCT, "void f(float)", &GenObj<&V3fF>);
  reflection.RegBehave("cVector3f", asBEHAVE_CONSTRUCT, "void f(float, float, float)", &GenObj<&V3fFFF>);
  reflection.RegBehave("cVector3f", asBEHAVE_CONSTRUCT, "void f(const cVector2f &in)", &GenObj<&V3fV2>);
  reflection.RegBehave("cVector3f", asBEHAVE_CONSTRUCT, "void f(const cVector2f &in, float)", &GenObj<&V3fV2F>);
  reflection.RegBehave("cVector3l", asBEHAVE_CONSTRUCT, "void f(int)", &GenObj<&V3lI>);
  reflection.RegBehave("cVector3l", asBEHAVE_CONSTRUCT, "void f(int, int, int)", &GenObj<&V3lIII>);
  reflection.RegMethod("cVector2f", "float Length() const", &GenObj<&V2fLength>);
  reflection.RegMethod("cVector2f", "float Normalize()", &GenObj<&V2fNormalize>);
  reflection.RegMethod("cVector2f", "tString ToString() const", &GenObj<&V2fToString>);
  reflection.RegMethod("cVector3f", "float Length() const", &GenObj<&V3fLength>);
  reflection.RegMethod("cVector3f", "float Normalize()", &GenObj<&V3fNormalize>);
  reflection.RegMethod("cVector3f", "tString ToString() const", &GenObj<&V3fToString>);
  reflection.RegProp("cVector2f", "float x", offsetof(cVector2f, x));
  reflection.RegProp("cVector2f", "float y", offsetof(cVector2f, y));
  reflection.RegProp("cVector3f", "float x", offsetof(cVector3f, x));
  reflection.RegProp("cVector3f", "float y", offsetof(cVector3f, y));
  reflection.RegProp("cVector3f", "float z", offsetof(cVector3f, z));
  reflection.RegProp("cVector2l", "int x", offsetof(cVector2l, x));
  reflection.RegProp("cVector2l", "int y", offsetof(cVector2l, y));
  reflection.RegProp("cVector3l", "int x", offsetof(cVector3l, x));
  reflection.RegProp("cVector3l", "int y", offsetof(cVector3l, y));
  reflection.RegProp("cVector3l", "int z", offsetof(cVector3l, z));

  reflection.RegBehave("cVector4f", asBEHAVE_CONSTRUCT, "void f()", &GenObj<&V4Default>);
  reflection.RegBehave("cVector4f", asBEHAVE_CONSTRUCT, "void f(float)", &GenObj<&V4F>);
  reflection.RegBehave("cVector4f", asBEHAVE_CONSTRUCT, "void f(float, float, float, float)", &GenObj<&V4FFFF>);
  reflection.RegBehave("cVector4f", asBEHAVE_CONSTRUCT, "void f(const cVector4f &in)", &GenObj<&V4Copy>);
  reflection.RegBehave("cVector4f", asBEHAVE_CONSTRUCT, "void f(const cVector3f &in, float)", &GenObj<&V4V3F>);
  reflection.RegMethod("cVector4f", "cVector4f opAdd(const cVector4f &in) const", &GenObj<&V4Add>);
  reflection.RegMethod("cVector4f", "cVector4f opSub(const cVector4f &in) const", &GenObj<&V4Sub>);
  reflection.RegMethod("cVector4f", "cVector4f opMul(const cVector4f &in) const", &GenObj<&V4Mul>);
  reflection.RegMethod("cVector4f", "cVector4f opMul(float) const", &GenObj<&V4MulS>);
  reflection.RegMethod("cVector4f", "cVector4f opMul_r(float) const", &GenObj<&V4MulS>);
  reflection.RegMethod("cVector4f", "cVector4f opDiv(float) const", &GenObj<&V4DivS>);
  reflection.RegMethod("cVector4f", "cVector4f opNeg() const", &GenObj<&V4Neg>);
  reflection.RegMethod("cVector4f", "bool opEquals(const cVector4f &in) const", &GenObj<&V4Equals>);
  reflection.RegMethod("cVector4f", "float GetElement(uint64) const", &GenObj<&V4GetElement>);
  reflection.RegMethod("cVector4f", "void SetElement(uint64, float)", &GenObj<&V4SetElement>);
  reflection.RegMethod("cVector4f", "float SqrLength() const", &GenObj<&V4SqrLength>);
  reflection.RegMethod("cVector4f", "float Length() const", &GenObj<&V4Length>);
  reflection.RegMethod("cVector4f", "float Normalize()", &GenObj<&V4Normalize>);
  reflection.RegProp("cVector4f", "float x", offsetof(cVector4f, x));
  reflection.RegProp("cVector4f", "float y", offsetof(cVector4f, y));
  reflection.RegProp("cVector4f", "float z", offsetof(cVector4f, z));
  reflection.RegProp("cVector4f", "float w", offsetof(cVector4f, w));

  // Color.
  reflection.RegBehave("cColor", asBEHAVE_CONSTRUCT, "void f()", &GenObj<&ColDefault>);
  reflection.RegBehave("cColor", asBEHAVE_CONSTRUCT, "void f(const cColor &in)", &GenObj<&ColCopy>);
  reflection.RegBehave("cColor", asBEHAVE_CONSTRUCT, "void f(float)", &GenObj<&ColF>);
  reflection.RegBehave("cColor", asBEHAVE_CONSTRUCT, "void f(float, float)", &GenObj<&ColFF>);
  reflection.RegBehave("cColor", asBEHAVE_CONSTRUCT, "void f(float, float, float)", &GenObj<&ColFFF>);
  reflection.RegBehave("cColor", asBEHAVE_CONSTRUCT, "void f(float, float, float, float)", &GenObj<&ColFFFF>);
  reflection.RegMethod("cColor", "cColor opAdd(const cColor &in) const", &GenObj<&ColAdd>);
  reflection.RegMethod("cColor", "cColor opSub(const cColor &in) const", &GenObj<&ColSub>);
  reflection.RegMethod("cColor", "cColor opMul(const cColor &in) const", &GenObj<&ColMul>);
  reflection.RegMethod("cColor", "cColor opDiv(const cColor &in) const", &GenObj<&ColDiv>);
  reflection.RegMethod("cColor", "cColor opMul(float) const", &GenObj<&ColMulS>);
  reflection.RegMethod("cColor", "cColor opMul_r(float) const", &GenObj<&ColMulS>);
  reflection.RegMethod("cColor", "cColor opDiv(float) const", &GenObj<&ColDivS>);
  reflection.RegMethod("cColor", "cColor &opAssign(const cColor &in)", &GenObj<&ColAssign>);
  reflection.RegMethod("cColor", "cColor &opAddAssign(const cColor &in)", &GenObj<&ColAddA>);
  reflection.RegMethod("cColor", "cColor &opSubAssign(const cColor &in)", &GenObj<&ColSubA>);
  reflection.RegMethod("cColor", "cColor &opMulAssign(const cColor &in)", &GenObj<&ColMulA>);
  reflection.RegMethod("cColor", "cColor &opMulAssign(float)", &GenObj<&ColMulAS>);
  reflection.RegMethod("cColor", "cColor &opDivAssign(float)", &GenObj<&ColDivAS>);
  reflection.RegMethod("cColor", "bool opEquals(const cColor &in) const", &GenObj<&ColEquals>);
  reflection.RegMethod("cColor", "tString ToString() const", &GenObj<&ColToString>);
  reflection.RegMethod("cColor", "cColor ToLinearSpace(const float, const bool) const", &GenObj<&ColToLinear>);
  reflection.RegMethod("cColor", "cColor ToSRGB(const bool) const", &GenObj<&ColToSRGB>);
  reflection.RegProp("cColor", "float r", offsetof(cColor, r));
  reflection.RegProp("cColor", "float g", offsetof(cColor, g));
  reflection.RegProp("cColor", "float b", offsetof(cColor, b));
  reflection.RegProp("cColor", "float a", offsetof(cColor, a));

  // Matrix.
  reflection.RegBehave("cMatrixf", asBEHAVE_CONSTRUCT, "void f()", &GenObj<&MatDefault>);
  reflection.RegBehave("cMatrixf", asBEHAVE_CONSTRUCT, "void f(const cMatrixf &in)", &GenObj<&MatCopy>);
  reflection.RegBehave("cMatrixf", asBEHAVE_CONSTRUCT,
            "void f(float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float)",
            &Mat16);
  reflection.RegMethod("cMatrixf", "cMatrixf opMul(const cMatrixf &in) const", &GenObj<&MatMul>);
  reflection.RegMethod("cMatrixf", "cVector3f opMul(const cVector3f &in) const", &GenObj<&MatMulV>);
  reflection.RegMethod("cMatrixf", "cMatrixf &opAssign(const cMatrixf &in)", &GenObj<&MatAssign>);
  reflection.RegMethod("cMatrixf", "bool opEquals(const cMatrixf &in) const", &GenObj<&MatEquals>);
  reflection.RegMethod("cMatrixf", "float &opIndex(uint)", &GenObj<&MatIndex>);
  reflection.RegMethod("cMatrixf", "float GetElement(uint64, uint64) const", &GenObj<&MatGetElement>);
  reflection.RegMethod("cMatrixf", "void SetElement(uint64, uint64, float)", &GenObj<&MatSetElement>);
  reflection.RegMethod("cMatrixf", "cVector3f GetRight() const", &GenObj<&MatGetRight>);
  reflection.RegMethod("cMatrixf", "cVector3f GetUp() const", &GenObj<&MatGetUp>);
  reflection.RegMethod("cMatrixf", "cVector3f GetForward() const", &GenObj<&MatGetForward>);
  reflection.RegMethod("cMatrixf", "cVector3f GetTranslation() const", &GenObj<&MatGetTranslation>);
  reflection.RegMethod("cMatrixf", "void SetRight(const cVector3f &in)", &GenObj<&MatSetVec<&cMatrixf::SetRight>>);
  reflection.RegMethod("cMatrixf", "void SetUp(const cVector3f &in)", &GenObj<&MatSetVec<&cMatrixf::SetUp>>);
  reflection.RegMethod("cMatrixf", "void SetForward(const cVector3f &in)", &GenObj<&MatSetVec<&cMatrixf::SetForward>>);
  reflection.RegMethod("cMatrixf", "void SetTranslation(const cVector3f &in)", &GenObj<&MatSetVec<&cMatrixf::SetTranslation>>);
  reflection.RegMethod("cMatrixf", "cMatrixf GetRotation() const", &GenObj<&MatGetRotation>);
  reflection.RegMethod("cMatrixf", "cMatrixf GetTranspose() const", &GenObj<&MatGetTranspose>);
  reflection.RegMethod("cMatrixf", "void SetRotation(const cMatrixf &in)", &GenObj<&MatSetRotation>);
  reflection.RegMethod("cMatrixf", "void SetRotation(float, float, float, float, float, float, float, float, float)", &MatSetRotation9);
  reflection.RegMethod("cMatrixf", "tString ToString() const", &GenObj<&MatToString>);

  // Quaternion.
  reflection.RegBehave("cQuaternion", asBEHAVE_CONSTRUCT, "void f()", &GenObj<&QDefault>);
  reflection.RegBehave("cQuaternion", asBEHAVE_CONSTRUCT, "void f(const cQuaternion &in)", &GenObj<&QCopy>);
  reflection.RegBehave("cQuaternion", asBEHAVE_CONSTRUCT, "void f(float, float, float, float)", &GenObj<&QWXYZ>);
  reflection.RegBehave("cQuaternion", asBEHAVE_CONSTRUCT, "void f(float, const cVector3f &in)", &GenObj<&QAxis>);
  reflection.RegMethod("cQuaternion", "cQuaternion opMul(const cQuaternion &in) const", &GenObj<&QMul>);
  reflection.RegMethod("cQuaternion", "cQuaternion opAdd(const cQuaternion &in) const", &GenObj<&QAdd>);
  reflection.RegMethod("cQuaternion", "cQuaternion opSub(const cQuaternion &in) const", &GenObj<&QSub>);
  reflection.RegMethod("cQuaternion", "cQuaternion opMul(float) const", &GenObj<&QMulS>);
  reflection.RegMethod("cQuaternion", "cQuaternion &opAssign(const cQuaternion &in)", &GenObj<&QAssign>);
  reflection.RegMethod("cQuaternion", "float Length() const", &GenObj<&QLength>);
  reflection.RegMethod("cQuaternion", "float LengthXYZ() const", &GenObj<&QLengthXYZ>);
  reflection.RegMethod("cQuaternion", "float SqrLength() const", &GenObj<&QSqrLength>);
  reflection.RegMethod("cQuaternion", "float SqrLengthXYZ() const", &GenObj<&QSqrLengthXYZ>);
  reflection.RegMethod("cQuaternion", "void SetXYZ(const cVector3f &in)", &GenObj<&QSetXYZ>);
  reflection.RegMethod("cQuaternion", "void FromRotationMatrix(const cMatrixf &in)", &GenObj<&QFromMatrix>);
  reflection.RegProp("cQuaternion", "float w", offsetof(cQuaternion, w));
  reflection.RegProp("cQuaternion", "float x", offsetof(cQuaternion, v) + offsetof(cVector3f, x));
  reflection.RegProp("cQuaternion", "float y", offsetof(cQuaternion, v) + offsetof(cVector3f, y));
  reflection.RegProp("cQuaternion", "float z", offsetof(cQuaternion, v) + offsetof(cVector3f, z));

  // Plane / rects.
  reflection.RegBehave("cPlanef", asBEHAVE_CONSTRUCT, "void f()", &GenObj<&PlDefault>);
  reflection.RegBehave("cPlanef", asBEHAVE_CONSTRUCT, "void f(const cPlanef &in)", &GenObj<&PlCopy>);
  reflection.RegBehave("cPlanef", asBEHAVE_CONSTRUCT, "void f(float, float, float, float)", &GenObj<&PlABCD>);
  reflection.RegBehave("cPlanef", asBEHAVE_CONSTRUCT, "void f(const cVector3f &in, const cVector3f &in)", &GenObj<&PlNP>);
  reflection.RegMethod("cPlanef", "cPlanef &opAssign(const cPlanef &in)", &GenObj<&PlAssign>);
  reflection.RegMethod("cPlanef", "cVector3f GetNormal() const", &GenObj<&PlGetNormal>);
  reflection.RegProp("cPlanef", "float a", offsetof(cPlanef, a));
  reflection.RegProp("cPlanef", "float b", offsetof(cPlanef, b));
  reflection.RegProp("cPlanef", "float c", offsetof(cPlanef, c));
  reflection.RegProp("cPlanef", "float d", offsetof(cPlanef, d));
  using RF = RectOps<cRect2f, float>;
  using RL = RectOps<cRect2l, int>;
  reflection.RegBehave("cRect2f", asBEHAVE_CONSTRUCT, "void f()", &GenObj<&RF::Default>);
  reflection.RegBehave("cRect2f", asBEHAVE_CONSTRUCT, "void f(const cRect2f &in)", &GenObj<&RF::Copy>);
  reflection.RegBehave("cRect2f", asBEHAVE_CONSTRUCT, "void f(float, float, float, float)", &GenObj<&RF::XYWH>);
  reflection.RegMethod("cRect2f", "cRect2f &opAssign(const cRect2f &in)", &GenObj<&RF::Assign>);
  reflection.RegBehave("cRect2l", asBEHAVE_CONSTRUCT, "void f()", &GenObj<&RL::Default>);
  reflection.RegBehave("cRect2l", asBEHAVE_CONSTRUCT, "void f(const cRect2l &in)", &GenObj<&RL::Copy>);
  reflection.RegBehave("cRect2l", asBEHAVE_CONSTRUCT, "void f(int, int, int, int)", &GenObj<&RL::XYWH>);
  reflection.RegMethod("cRect2l", "cRect2l &opAssign(const cRect2l &in)", &GenObj<&RL::Assign>);
  for (const char *n : {"cRect2f", "cRect2l"}) {
    const bool f = n[6] == 'f';
    reflection.RegProp(n, f ? "float x" : "int x", f ? offsetof(cRect2f, x) : offsetof(cRect2l, x));
    reflection.RegProp(n, f ? "float y" : "int y", f ? offsetof(cRect2f, y) : offsetof(cRect2l, y));
    reflection.RegProp(n, f ? "float w" : "int w", f ? offsetof(cRect2f, w) : offsetof(cRect2l, w));
    reflection.RegProp(n, f ? "float h" : "int h", f ? offsetof(cRect2f, h) : offsetof(cRect2l, h));
  }

  // tID.
  reflection.RegBehave("tID", asBEHAVE_CONSTRUCT, "void f()", &GenObj<&IDDefault>);
  reflection.RegBehave("tID", asBEHAVE_CONSTRUCT, "void f(const tID &in)", &GenObj<&IDCopy>);
  reflection.RegBehave("tID", asBEHAVE_CONSTRUCT, "void f(uint64)", &GenObj<&IDU64>);
  reflection.RegMethod("tID", "tID &opAssign(const tID &in)", &GenObj<&IDAssign>);
  reflection.RegMethod("tID", "bool opEquals(const tID &in) const", &GenObj<&IDEquals>);
  reflection.RegMethod("tID", "bool IsValid() const", &GenObj<&IDIsValid>);
  reflection.RegMethod("tID", "uint64 GetValue() const", &GenObj<&IDGetValue>);

  // tWString.
  reflection.RegBehave("tWString", asBEHAVE_CONSTRUCT, "void f()", &GenObj<&WDefault>);
  reflection.RegBehave("tWString", asBEHAVE_CONSTRUCT, "void f(const tWString &in)", &GenObj<&WCopy>);
  reflection.RegBehave("tWString", asBEHAVE_CONSTRUCT, "void f(const tString &in)", &GenObj<&WFromString>);
  reflection.RegBehave("tWString", asBEHAVE_DESTRUCT, "void f()", &GenObj<&WDestruct>);
  reflection.RegMethod("tWString", "tWString &opAssign(const tWString &in)", &GenObj<&WAssign>);
  reflection.RegMethod("tWString", "tWString &opAssign(const tString &in)", &GenObj<&WAssignS>);
  reflection.RegMethod("tWString", "tWString &opAddAssign(const tWString &in)", &GenObj<&WAddAssign>);
  reflection.RegMethod("tWString", "tWString &opAddAssign(const tString &in)", &GenObj<&WAddAssignS>);
  reflection.RegMethod("tWString", "tWString opAdd(const tWString &in) const", &GenObj<&WAdd>);
  reflection.RegMethod("tWString", "tWString opAdd(const tString &in) const", &GenObj<&WAddS>);
  reflection.RegMethod("tWString", "tWString opAdd_r(const tString &in) const", &GenObj<&WAddSR>);
  reflection.RegMethod("tWString", "tWString opAdd(int) const", &GenObj<&WAddI>);
  reflection.RegMethod("tWString", "tWString opAdd(float) const", &GenObj<&WAddF>);
  reflection.RegMethod("tWString", "bool opEquals(const tWString &in) const", &GenObj<&WEquals>);
  reflection.RegMethod("tWString", "int opCmp(const tWString &in) const", &GenObj<&WCmp>);
  reflection.RegMethod("tWString", "uint64 length() const", &GenObj<&WLength>);
  reflection.RegMethod("tWString", "void resize(uint64)", &GenObj<&WResize>);
  reflection.RegMethod("tWString", "bool isEmpty() const", &GenObj<&WIsEmpty>);
  reflection.RegMethod("tWString", "uint &opIndex(uint)", &GenObj<&WIndex>);
  (void)SAddW;
  (void)SLength;
}

void RegisterMathConstants(IReflection &reflection) {
  reflection.RegGlobalProp("const cVector2f cVector2f_Zero", (void *)&gV2Zero);
  reflection.RegGlobalProp("const cVector2f cVector2f_One", (void *)&gV2One);
  reflection.RegGlobalProp("const cVector2f cVector2f_Right", (void *)&gV2Right);
  reflection.RegGlobalProp("const cVector2f cVector2f_Left", (void *)&gV2Left);
  reflection.RegGlobalProp("const cVector2f cVector2f_Up", (void *)&gV2Up);
  reflection.RegGlobalProp("const cVector2f cVector2f_Down", (void *)&gV2Down);
  reflection.RegGlobalProp("const cVector2f cVector2f_MinusOne", (void *)&gV2MinusOne);
  reflection.RegGlobalProp("const cVector3f cVector3f_Zero", (void *)&gV3Zero);
  reflection.RegGlobalProp("const cVector3f cVector3f_One", (void *)&gV3One);
  reflection.RegGlobalProp("const cVector3f cVector3f_Right", (void *)&gV3Right);
  reflection.RegGlobalProp("const cVector3f cVector3f_Left", (void *)&gV3Left);
  reflection.RegGlobalProp("const cVector3f cVector3f_Up", (void *)&gV3Up);
  reflection.RegGlobalProp("const cVector3f cVector3f_Down", (void *)&gV3Down);
  reflection.RegGlobalProp("const cVector3f cVector3f_Forward", (void *)&gV3Forward);
  reflection.RegGlobalProp("const cVector3f cVector3f_Back", (void *)&gV3Back);
  reflection.RegGlobalProp("const cVector3f cVector3f_MinusOne", (void *)&gV3MinusOne);
  reflection.RegGlobalProp("const cVector4f cVector4f_Zero", (void *)&gV4Zero);
  reflection.RegGlobalProp("const cVector4f cVector4f_One", (void *)&gV4One);
  reflection.RegGlobalProp("const cVector4f cVector4f_MinusOne", (void *)&gV4MinusOne);
  reflection.RegGlobalProp("const cMatrixf cMatrixf_Identity", (void *)&gMatIdentity);
  reflection.RegGlobalProp("const cMatrixf cMatrixf_Zero", (void *)&gMatZero);
  reflection.RegGlobalProp("const cQuaternion cQuaternion_Identity", (void *)&gQIdentity);
  reflection.RegGlobalProp("const cColor cColor_Red", (void *)&gColRed);
  reflection.RegGlobalProp("const cColor cColor_Green", (void *)&gColGreen);
  reflection.RegGlobalProp("const cColor cColor_Blue", (void *)&gColBlue);
  reflection.RegGlobalProp("const cColor cColor_White", (void *)&gColWhite);
  reflection.RegGlobalProp("const tID tID_Invalid", (void *)&gIDInvalid);
  reflection.RegGlobalProp("const float cMath_Pi", (void *)&gPi);
  reflection.RegGlobalProp("const float cMath_PiDiv2", (void *)&gPiDiv2);
  reflection.RegGlobalProp("const float cMath_PiDiv4", (void *)&gPiDiv4);
  reflection.RegGlobalProp("const float cMath_PiMul2", (void *)&gPiMul2);
  reflection.RegGlobalProp("const float cMath_Epsilon", (void *)&gEpsilon);
  reflection.RegGlobalProp("const float cMath_Sqrt2", (void *)&gSqrt2);
}

void RegisterStringExtras(IReflection &reflection) {
  reflection.RegMethod("tString", "tString opAdd(const tWString &in) const", &GenObj<&SAddW>);
  RegisterStringConcat<cVector2f>(reflection, "cVector2f");
  RegisterStringConcat<cVector3f>(reflection, "cVector3f");
  RegisterStringConcat<cVector4f>(reflection, "cVector4f");
  RegisterStringConcat<cVector2l>(reflection, "cVector2l");
  RegisterStringConcat<cVector3l>(reflection, "cVector3l");
  RegisterStringConcat<cColor>(reflection, "cColor");
  RegisterStringConcat<ScriptMatrix>(reflection, "cMatrixf");
  RegisterStringConcat<tID>(reflection, "tID");
}

bool ConstructMathValue(asIScriptEngine *engine, int typeId, void *dst) {
  asITypeInfo *ot = engine->GetTypeInfoById(typeId);
  if (!ot) return false;
  const char *n = ot->GetName();
  struct Entry { const char *name; void (*fn)(void *); };
  static const Entry kEntries[] = {
      {"tString", [](void *p) { new (p) std::string(); }},
      {"tWString", [](void *p) { new (p) std::wstring(); }},
      {"tID", [](void *p) { new (p) tID(); }},
      {"cVector2f", [](void *p) { new (p) cVector2f(); }},
      {"cVector3f", [](void *p) { new (p) cVector3f(); }},
      {"cVector4f", [](void *p) { new (p) cVector4f(); }},
      {"cVector2l", [](void *p) { new (p) cVector2l(); }},
      {"cVector3l", [](void *p) { new (p) cVector3l(); }},
      {"cColor", [](void *p) { new (p) cColor(); }},
      {"cMatrixf", [](void *p) { new (p) ScriptMatrix(); }},
      {"cQuaternion", [](void *p) { new (p) cQuaternion(); }},
      {"cPlanef", [](void *p) { new (p) cPlanef(); }},
      {"cRect2f", [](void *p) { new (p) cRect2f(); }},
      {"cRect2l", [](void *p) { new (p) cRect2l(); }},
  };
  for (const Entry &e : kEntries) {
    if (std::strcmp(e.name, n) == 0) {
      e.fn(dst);
      return true;
    }
  }
  return false;
}

} // namespace hpl::script
