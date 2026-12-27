#pragma once

namespace hpl {

// Decides when the refraction scene copy must be refreshed over one frame's
// sorted translucents, across every pass that draws them.
//
// Refreshing closes the rendering scope, which costs a tile GPU a full store
// and load. The refraction shader tolerates a copy that misses translucents
// drawn since (composeRefraction in BlendModes.slang), so one copy lasts until
// something replaces the scene itself.
class RefractionCopyTracker {
public:
  // The copy does not hold this frame's scene.
  bool NeedsBase() const { return m_baseStale; }
  // The whole scene changed: water, depth of field.
  void Invalidate() { m_baseStale = true; }
  void Copied() {
    m_baseStale = false;
    m_everCopied = true;
  }
  // The copy holds this frame's scene, if an outdated version of it.
  bool EverCopied() const { return m_everCopied; }

private:
  bool m_baseStale = true; // a new frame's copy holds the previous frame
  bool m_everCopied = false;
};

} // namespace hpl
