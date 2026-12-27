#include "scene/LightParameters.h"

#include <cstring>

namespace hpl {

cLightElementInfo GetLightElementInfo(const char *asTag) {
  struct Entry {
    const char *mpTag;
    eLightElementShape mShape;
    bool mbRayTracedOnly;
  };
  static constexpr Entry kEntries[] = {
      {"PointLight", eLightElementShape_Point, false},
      {"SpotLight", eLightElementShape_Spot, false},
      {"BoxLight", eLightElementShape_Box, false},
      // Area lights never had a retail class.
      {"AreaLight", eLightElementShape_Area, true},
      // Sun / moon for outdoor scenes; the retail games had none.
      {"DirectionalLight", eLightElementShape_Directional, true},
      // Tube light: a point light stretched along local X. Both backends.
      {"CylinderLight", eLightElementShape_Cylinder, false},
      // Box emitter: a point light whose source is an oriented box.
      {"BoxEmitterLight", eLightElementShape_BoxEmitter, false},
      // The glass of one sub mesh, from a glass emission bake.
      {"BakedLight", eLightElementShape_Baked, false},
  };
  cLightElementInfo info;
  if (asTag == nullptr)
    return info;
  for (const Entry &entry : kEntries) {
    if (std::strcmp(asTag, entry.mpTag) == 0) {
      info.mbValid = true;
      info.mShape = entry.mShape;
      info.mbRayTracedOnly = entry.mbRayTracedOnly;
      return info;
    }
  }
  return info;
}

eLightGoboType ParseLightGoboType(const char *asValue) {
  if (asValue == nullptr)
    return eLightGoboType_Diffuse;
  auto equalsNoCase = [](const char *a, const char *b) {
    for (; *a && *b; ++a, ++b) {
      char ca = *a, cb = *b;
      if (ca >= 'A' && ca <= 'Z')
        ca = char(ca - 'A' + 'a');
      if (cb >= 'A' && cb <= 'Z')
        cb = char(cb - 'A' + 'a');
      if (ca != cb)
        return false;
    }
    return *a == *b;
  };
  if (equalsNoCase(asValue, "specular"))
    return eLightGoboType_Specular;
  if (equalsNoCase(asValue, "diffusespecular"))
    return eLightGoboType_DiffuseSpecular;
  return eLightGoboType_Diffuse;
}

} // namespace hpl
