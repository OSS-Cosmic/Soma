#pragma once

#include "math/MathTypes.h"

#include <cmath>
#include <limits>

namespace hpl {
// Sort key of a translucent shell around another translucent of the same model
// (a bottle around its fluid). Keys are view-space Z, ascending back-to-front.
//
// Each key is the depth where the line from the eye to that part's own centre
// enters its bounds, so for nested parts the inner one can come out nearer and
// the order flips for a frame as the model turns. Returns the shell's key,
// raised just past the inner part's when the shell's bounds hold it.
inline float TranslucentShellSortZ(const cVector3f &shellMin, const cVector3f &shellMax,
                                   float shellZ, const cVector3f &innerMin,
                                   const cVector3f &innerMax, float innerZ) {
  const bool holds = shellMin.x <= innerMin.x && shellMin.y <= innerMin.y &&
                     shellMin.z <= innerMin.z && shellMax.x >= innerMax.x &&
                     shellMax.y >= innerMax.y && shellMax.z >= innerMax.z;
  const bool same = shellMin == innerMin && shellMax == innerMax;
  if (!holds || same || shellZ > innerZ)
    return shellZ;
  return std::nextafter(innerZ, std::numeric_limits<float>::infinity());
}
} // namespace hpl
