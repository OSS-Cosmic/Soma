#include "scene/LightExcludeBox.h"

#include "system/String.h"

#include "Constants.h"
#include "SceneTypes.slang"

#include <cmath>

namespace hpl {

void cLightExcludeBox::SetLights(const tString &asPatterns) {
  tString sSeparators = " ,";
  mvPatterns.clear();
  cString::GetStringVec(asPatterns, mvPatterns, &sSeparators);
}

void cLightExcludeBox::SetBox(const cMatrixf &a_mtxTransform,
                              const cVector3f &avSize) {
  const cVector3f vCenter = a_mtxTransform.GetTranslation();
  cVector3f vHalf(0);
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
      vHalf.v[r] += std::fabs(a_mtxTransform.m[r][c]) * std::fabs(avSize.v[c]) * 0.5f;
  SetBounds(vCenter - vHalf, vCenter + vHalf);
}

bool cLightExcludeBox::MatchesLight(const tString &asLightName) const {
  for (const tString &sPattern : mvPatterns)
    if (cString::MatchWildcard(asLightName.c_str(), sPattern.c_str()))
      return true;
  return false;
}

uint32_t AppendLightExcludeBoxes(const std::list<cLightExcludeBox> &alstBoxes,
                                 const tString &asLightName,
                                 std::vector<LightExcludeBox> &avOut) {
  const uint32_t offset = (uint32_t)avOut.size();
  uint32_t count = 0;
  for (const cLightExcludeBox &box : alstBoxes) {
    if (!box.IsActive() || count >= kLightExcludeMaxPerLight)
      continue;
    const uint32_t flags = (box.GetExcludeShadow() ? kLightExcludeShadow : 0u) |
                           (box.GetExcludeBounce() ? kLightExcludeBounce : 0u);
    if (flags == 0u || !box.MatchesLight(asLightName))
      continue;
    LightExcludeBox gpu = {};
    const cVector3f &lo = box.GetMin(), &hi = box.GetMax();
    for (int k = 0; k < 3; ++k) {
      gpu.boxMin[k] = lo.v[k];
      gpu.boxMax[k] = hi.v[k];
    }
    gpu.flags = flags;
    avOut.push_back(gpu);
    ++count;
  }
  return count == 0u ? 0u : (offset << 8) | count;
}

} // namespace hpl
