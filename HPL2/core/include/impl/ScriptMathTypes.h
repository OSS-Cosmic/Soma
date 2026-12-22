#pragma once
// HPL3-style math value types for AngelScript: cVector2f/3f/4f/2l/3l, cColor,
// cMatrixf, cQuaternion, cPlanef, cRect2f/2l, tID and tWString, with their
// operators and constants (cVector3f_Zero, cColor_White, cMath_Pi ...).
// Registered through the IReflection (engine/Engine.h).

#include <angelscript.h>

#include <cstdint>

#include "graphics/Color.h"
#include "math/MathTypes.h"
#include "math/Matrix.h"
#include "math/Quaternion.h"

namespace hpl { class IReflection; }

namespace hpl::script {

// HPL3 entity / object id. Scripts only construct, copy and compare it.
struct tID {
  uint64_t mlValue = 0xFFFFFFFFFFFFFFFFull;
  tID() = default;
  explicit tID(uint64_t alX) : mlValue(alX) {}
  bool operator==(const tID &o) const { return mlValue == o.mlValue; }
  bool IsValid() const { return mlValue != 0xFFFFFFFFFFFFFFFFull; }
  // Objects with no engine id (bodies, joints, lights, sounds, billboards) use their address.
  static tID FromAddress(const void *p) { return p ? tID((uint64_t)(uintptr_t)p) : tID(); }
};
inline const tID kInvalidID{};

struct cVector4f {
  float x = 0, y = 0, z = 0, w = 0;
};

// Script-side cMatrixf. hpl::cMatrixf is alignas(16) (Newton needs it), but
// AngelScript keeps value-type locals on its dword-aligned stack, so scripts get
// this unaligned twin that converts to and from the engine type.
struct ScriptMatrix {
  float m[4][4];
  ScriptMatrix() { for (int i = 0; i < 16; ++i) m[i / 4][i % 4] = (i % 5 == 0) ? 1.0f : 0.0f; }
  ScriptMatrix(const hpl::cMatrixf &a) { for (int i = 0; i < 16; ++i) m[i / 4][i % 4] = a.v[i]; }
  operator hpl::cMatrixf() const {
    hpl::cMatrixf r;
    for (int i = 0; i < 16; ++i) r.v[i] = m[i / 4][i % 4];
    return r;
  }
};

// Value types and their methods. Call before anything that uses them.
void RegisterMathTypes(IReflection &reflection);
// Global constants (cVector3f_Zero, cMatrixf_Identity, tID_Invalid, cMath_Pi ...).
void RegisterMathConstants(IReflection &reflection);
// tString + tWString / vector / colour / matrix / tID concatenation.
void RegisterStringExtras(IReflection &reflection);
// Default-constructs one of the math value types into `dst`. False for others.
bool ConstructMathValue(asIScriptEngine *engine, int typeId, void *dst);

} // namespace hpl::script
