#pragma once

#include "math/MathTypes.h"
#include "system/SystemTypes.h"

#include <cstdint>
#include <list>
#include <vector>

namespace hpl {

struct LightExcludeBox; // SceneTypes.slang (GPU layout)

// A LightExclude area (map Area of that type): a world AABB that the lights
// its Lights patterns name ('*' / '?' wildcards, space or comma separated)
// treat specially. Shadow: their shadow rays ignore geometry inside the box.
// Bounce: surfaces inside it get none of their light in GI. PrepareFrame
// matches boxes to lights by name every frame and uploads them per light
// (LightExcludeBox[], LightExclude.slang), so edits need no dirty flag.
class cLightExcludeBox {
public:
  explicit cLightExcludeBox(const tString &asName) : msName(asName) {}

  const tString &GetName() const { return msName; }

  // World-space corners; min > max on any axis disables the box.
  void SetBounds(const cVector3f &avMin, const cVector3f &avMax) {
    mvMin = avMin;
    mvMax = avMax;
  }
  // The world AABB of a box of `avSize` (full extents) placed by `a_mtxTransform`.
  void SetBox(const cMatrixf &a_mtxTransform, const cVector3f &avSize);
  const cVector3f &GetMin() const { return mvMin; }
  const cVector3f &GetMax() const { return mvMax; }

  void SetLights(const tString &asPatterns);
  const tStringVec &GetLightPatterns() const { return mvPatterns; }
  bool MatchesLight(const tString &asLightName) const;

  void SetExcludeShadow(bool abX) { mbShadow = abX; }
  bool GetExcludeShadow() const { return mbShadow; }
  void SetExcludeBounce(bool abX) { mbBounce = abX; }
  bool GetExcludeBounce() const { return mbBounce; }

  void SetActive(bool abX) { mbActive = abX; }
  bool IsActive() const { return mbActive; }

private:
  tString msName;
  cVector3f mvMin = cVector3f(0);
  cVector3f mvMax = cVector3f(0);
  tStringVec mvPatterns;
  bool mbShadow = false;
  bool mbBounce = true;
  bool mbActive = true;
};

// Appends the active boxes that name `asLightName` and carry a flag to
// `avOut` (GPU layout) and returns the light's excludeList,
// (offset << 8) | count, or 0 when none apply. At most
// kLightExcludeMaxPerLight boxes per light.
uint32_t AppendLightExcludeBoxes(const std::list<cLightExcludeBox> &alstBoxes,
                                 const tString &asLightName,
                                 std::vector<LightExcludeBox> &avOut);

} // namespace hpl
