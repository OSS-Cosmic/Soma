// The compiled-out side of HPL_Assert / HPL_Verify, in its own translation
// unit because HPL_ENABLE_ASSERTS is fixed when system/Trace.h is included.
#define HPL_ENABLE_ASSERTS 0

#include "system/Trace.h"

// HPL_Assert must not evaluate its expression when compiled out.
bool AssertCompiledOutWithAssertsOff() {
  int evaluations = 0;
  HPL_Assert(++evaluations == 100, "never evaluated");
  (void)evaluations;
  return evaluations == 0;
}

// HPL_Verify must still evaluate its expression exactly once.
int VerifyEvaluatesWithAssertsOff() {
  int evaluations = 0;
  HPL_Verify(++evaluations == 1, "side effect kept");
  return evaluations;
}
