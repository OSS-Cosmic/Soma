#pragma once
#include "math/Math.h"
#include "scene/LightSpot.h"
#include "scene/World.h"
#include <algorithm>
#include <cmath>

namespace hpl {
// CPU counterpart of Scene.slang lightLevelAt. Intensity is the promoted
// falloff distance. Each visible light contributes its peak colour.
inline float TranslucentLightLevelAt(cWorld *world, const cVector3f &centre) {
  float level = 0.0f;
  for (iLight *light : *world->GetLightList()) {
    if (!light || light->GetLightType() == eLightType_Box ||
        !light->IsVisible())
      continue;
    const cColor color = light->GetDiffuseColor();
    const float peak = std::max(std::max(color.r, color.g), color.b);
    if (light->GetLightType() == eLightType_Directional) {
      if (light->GetIntensity() > 0.0f)
        level += peak;
    } else {
      const float falloff = light->GetIntensity();
      if (!(falloff > 0.0f))
        continue;
      const cVector3f toPoint = centre - light->GetWorldPosition();
      const float distance = toPoint.Length();
      if (light->GetLightType() == eLightType_Spot && distance > 1e-4f) {
        iLightSpot *spot = static_cast<iLightSpot *>(light);
        const cMatrixf &m = spot->GetWorldMatrix();
        const cVector3f forward(-m.m[0][2], -m.m[1][2], -m.m[2][2]);
        if (cMath::Vector3Dot(toPoint / distance, forward) <
            std::cos(spot->GetFOV() * 0.5f))
          continue;
      }
      level += peak * std::max(1.0f - distance / falloff, 0.0f);
    }
    if (level >= 1.0f)
      return 1.0f;
  }
  return std::max(level, 0.0f);
}

} // namespace hpl
