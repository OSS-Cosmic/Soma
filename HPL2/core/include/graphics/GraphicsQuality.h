#ifndef HPL_GRAPHICS_QUALITY_H
#define HPL_GRAPHICS_QUALITY_H

#include <cstring>

namespace hpl {

// The renderer settings an overall quality level covers. The defaults are the
// High level.
struct cGraphicsQuality {
  // Shadow rays per pixel of the Standard renderer:
  //   0 none, lights take the radiance cascade probes' soft visibility
  //   1 the pixel's two strongest local lights and two directional lights
  //   2 as 1, and one ray shared by all its other lights
  //   3 as 2, without reusing settled answers between frames
  int tracedShadows = 2;
  // Level 0, direct light only, is very dark: no setting offers it.
  int globalIllumination = 2; // 1 low, 2 medium, 3 high
  int ambientOcclusion = 3;   // 0 off, 1 low, 2 medium, 3 high
  bool waterReflections = true;

  bool operator==(const cGraphicsQuality &o) const {
    return tracedShadows == o.tracedShadows && globalIllumination == o.globalIllumination &&
           ambientOcclusion == o.ambientOcclusion && waterReflections == o.waterReflections;
  }
  bool operator!=(const cGraphicsQuality &o) const { return !(*this == o); }

  // The cheaper of the two, setting by setting.
  cGraphicsQuality CappedBy(const cGraphicsQuality &cap) const {
    cGraphicsQuality q;
    q.tracedShadows = tracedShadows < cap.tracedShadows ? tracedShadows : cap.tracedShadows;
    q.globalIllumination =
        globalIllumination < cap.globalIllumination ? globalIllumination : cap.globalIllumination;
    q.ambientOcclusion = ambientOcclusion < cap.ambientOcclusion ? ambientOcclusion : cap.ambientOcclusion;
    q.waterReflections = waterReflections && cap.waterReflections;
    return q;
  }
};

enum eGraphicsPreset {
  eGraphicsPreset_Custom = -1,
  eGraphicsPreset_VeryLow,
  eGraphicsPreset_Low,
  eGraphicsPreset_Medium,
  eGraphicsPreset_High,
  eGraphicsPreset_VeryHigh,
  eGraphicsPreset_LastEnum
};

inline cGraphicsQuality GraphicsQualityFromPreset(int preset) {
  static constexpr cGraphicsQuality kPresets[eGraphicsPreset_LastEnum] = {
      {0, 1, 0, false}, // very low
      {0, 1, 1, false}, // low
      {1, 2, 2, true},  // medium
      {2, 2, 3, true},  // high
      {3, 3, 3, true},  // very high
  };
  return preset >= 0 && preset < eGraphicsPreset_LastEnum ? kPresets[preset] : cGraphicsQuality();
}

// The level whose settings these are, or eGraphicsPreset_Custom.
inline int GraphicsPresetFromQuality(const cGraphicsQuality &quality) {
  for (int i = 0; i < eGraphicsPreset_LastEnum; ++i)
    if (GraphicsQualityFromPreset(i) == quality)
      return i;
  return eGraphicsPreset_Custom;
}

// The level auto-detect starts a GPU on. Unknown discrete cards get the default.
inline int GraphicsPresetForAdapter(const char *name, bool integrated) {
  if (std::strncmp(name, "Apple", 5) == 0) {
    const bool larger = std::strstr(name, "Pro") || std::strstr(name, "Max") || std::strstr(name, "Ultra");
    return larger ? eGraphicsPreset_Medium : eGraphicsPreset_Low;
  }
  return integrated ? eGraphicsPreset_Low : eGraphicsPreset_High;
}

// Which parts of the per-pixel shadow tracing a tracedShadows level runs.
struct TracedShadowPasses {
  bool rays;        // the strongest lights get rays of their own
  bool sharedRay;   // the other lights share one
  bool reuseSettled; // settled answers are not traced again every frame
};
inline TracedShadowPasses TracedShadowPassesFor(int tracedShadows) {
  return {tracedShadows >= 1, tracedShadows >= 2, tracedShadows < 3};
}

} // namespace hpl

#endif // HPL_GRAPHICS_QUALITY_H
