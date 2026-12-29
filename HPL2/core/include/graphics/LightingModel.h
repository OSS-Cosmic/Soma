#pragma once

// Light-model switches shared by every per-frame constant fill
// (HybridRenderer, StandardEnvironmentPass). Read once from the environment.
//
//   HPL_PHYSICAL_LIGHTS=0        point/spot/tube lights use the retail SOMA
//                                falloff instead of physical sphere/capsule
//                                emitters (default 1 = physical).

#include <cstdint>
#include <cstdlib>

namespace hpl {

inline uint32_t LightingModelPhysicalLights() {
  static const uint32_t kValue = [] {
    const char *env = std::getenv("HPL_PHYSICAL_LIGHTS");
    return (env && *env && env[0] == '0') ? 0u : 1u;
  }();
  return kValue;
}

} // namespace hpl
