#pragma once

// Light-model switches shared by every per-frame constant fill
// (HybridRenderer, StandardEnvironmentPass). Read once from the environment.
//
//   HPL_PHYSICAL_LIGHTS=0        point/spot/tube lights use the retail SOMA
//                                falloff instead of physical sphere/capsule
//                                emitters (default 1 = physical).
//   HPL_PT_LIGHT_ESTIMATOR=mis|nee|bsdf
//                                path-tracer light estimator (debug). All three
//                                must converge to the same image; default mis.

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace hpl {

inline uint32_t LightingModelPhysicalLights() {
  static const uint32_t kValue = [] {
    const char *env = std::getenv("HPL_PHYSICAL_LIGHTS");
    return (env && *env && env[0] == '0') ? 0u : 1u;
  }();
  return kValue;
}

// Values mirror kPtLightEstimator* in soma/slang/Constants.h.
inline uint32_t LightingModelPtLightEstimator() {
  static const uint32_t kValue = [] {
    const char *env = std::getenv("HPL_PT_LIGHT_ESTIMATOR");
    if (env && std::strcmp(env, "nee") == 0) return 1u;
    if (env && std::strcmp(env, "bsdf") == 0) return 2u;
    return 0u;
  }();
  return kValue;
}

} // namespace hpl
