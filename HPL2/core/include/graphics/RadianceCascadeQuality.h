#pragma once

#include "RC/RcTypes.h"

#include <cstdint>

namespace hpl {

// What a global illumination level changes about the radiance cascades. The
// defaults are the Medium level.
struct RadianceCascadeQuality {
  // How far a probe sees: with 4, light from across a room is missing and the
  // bounce light is dark and patchy.
  uint32_t cascadeCount = 5;
  uint32_t pixelStride = 4; // G-buffer subsampling for registration
  // Per active base probe. rcMergeChanged needs 4 in one frame to notice a
  // light change, and a settled probe traces half.
  uint32_t rays = 8;
  uint32_t baseSlots = kRcMaxBaseSlots; // cascade-0 hash slots, power of two
};

// Level: 0 low, 1 medium, 2 high. Low also leaves out multi-bounce light
// (cStandardRadianceCascades::Record).
inline RadianceCascadeQuality RadianceCascadeQualityFor(int level) {
  RadianceCascadeQuality q;
  if (level <= 0) {
    q.pixelStride = 8;
  } else if (level >= 2) {
    q.cascadeCount = 6;
    q.pixelStride = 2;
    q.rays = kRcMaxRays;
  }
  return q;
}

} // namespace hpl
