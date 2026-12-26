/* CPU/GPU ABI for the raster renderer's opaque resolve. */
#ifndef HPL_STANDARD_LIGHT_DATA_H
#define HPL_STANDARD_LIGHT_DATA_H

#include <cstdint>

namespace hpl {

// Which camera-centred grid lists the lights of a cell this frame
// (StandardLighting.slang kStandardLightGrid*).
enum eStandardLightGrid : uint32_t {
  eStandardLightGrid_None = 0,     // none: shaders walk every light
  eStandardLightGrid_World = 1,    // LightGridBuildPass binLights
  eStandardLightGrid_Cascades = 2, // the radiance cascades' lists (RC/RcLightList.h)
};

// Opaque resolve constants shared with StandardLighting.slang.
struct StandardLightCounts {
  float specularIntensity; // global scale on the resolve's specular (1 = authored)
  uint32_t decalSurface;   // 1 = the decal pass wrote its specular target this frame
  uint32_t useLightGrid;   // eStandardLightGrid
  uint32_t meshDecalMask; // bit 0 = multiply, bit 1 = additive
};
static_assert(sizeof(StandardLightCounts) == 16);

class cWorld;
class iRenderable;

// Per-object light level for AffectedByLightLevel translucent meshes and
// particles: the CPU twin of Scene.slang lightLevelAt. Defined in
// StandardTranslucentPass.cpp.

} // namespace hpl

#endif
