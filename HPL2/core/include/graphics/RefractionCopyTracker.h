#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace hpl {

// Pixel rectangle, half-open: [x0,x1) x [y0,y1). Empty when x0 >= x1.
struct TranslucentPixelRect {
  int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  bool empty() const { return x0 >= x1 || y0 >= y1; }
  bool intersects(const TranslucentPixelRect &o) const {
    return !empty() && !o.empty() && x0 < o.x1 && o.x0 < x1 && y0 < o.y1 &&
           o.y0 < y1;
  }
};

// Where a translucent draw lands on screen, top-down rows.
struct TranslucentFootprint {
  TranslucentPixelRect rect;
  float nearestDepth = 0.0f; // smallest clip w: view depth of the nearest corner
  bool valid = false;        // false: assume every pixel
};

// Projects a world AABB (row-major view-projection, M * v). Invalid when the
// box reaches the camera plane, where the projection means nothing.
inline TranslucentFootprint ProjectTranslucentBounds(const float vp[16],
                                                     const float mn[3],
                                                     const float mx[3],
                                                     uint32_t w, uint32_t h) {
  TranslucentFootprint out;
  float nx0 = 1e30f, ny0 = 1e30f, nx1 = -1e30f, ny1 = -1e30f, depth = 1e30f;
  for (uint32_t c = 0; c < 8; ++c) {
    const float p[3] = {(c & 1) ? mx[0] : mn[0], (c & 2) ? mx[1] : mn[1],
                        (c & 4) ? mx[2] : mn[2]};
    float clip[4];
    for (int r = 0; r < 4; ++r)
      clip[r] = vp[r * 4] * p[0] + vp[r * 4 + 1] * p[1] +
                vp[r * 4 + 2] * p[2] + vp[r * 4 + 3];
    if (!(clip[3] > 1.0e-4f))
      return out;
    const float x = clip[0] / clip[3], y = clip[1] / clip[3];
    if (!std::isfinite(x) || !std::isfinite(y))
      return out;
    nx0 = std::min(nx0, x);
    nx1 = std::max(nx1, x);
    ny0 = std::min(ny0, y);
    ny1 = std::max(ny1, y);
    depth = std::min(depth, clip[3]);
  }
  constexpr float kPad = 2.0f; // raster rounding, jitter and bilinear taps
  const float fw = float(w), fh = float(h);
  out.rect.x0 = int32_t(std::clamp(std::floor((nx0 * 0.5f + 0.5f) * fw) - kPad, 0.0f, fw));
  out.rect.x1 = int32_t(std::clamp(std::ceil((nx1 * 0.5f + 0.5f) * fw) + kPad, 0.0f, fw));
  // Top-down rows: NDC +1 is row 0.
  out.rect.y0 = int32_t(std::clamp(std::floor((0.5f - ny1 * 0.5f) * fh) - kPad, 0.0f, fh));
  out.rect.y1 = int32_t(std::clamp(std::ceil((0.5f - ny0 * 0.5f) * fh) + kPad, 0.0f, fh));
  out.nearestDepth = depth;
  out.valid = true;
  return out;
}

// How a refractive draw combines with the target (soma/slang/BlendModes.slang).
enum class RefractionBlend {
  None,    // not refractive
  Compose, // composeRefraction: scales what is there by how the copy changed
  Replace, // composeRefractionReplace: overwrites it, for draws that overlap themselves
};

// Decides when the refraction scene copy must be refreshed over one frame's
// sorted translucents, across every pass that draws them.
//
// Refreshing closes the rendering scope, which costs a tile GPU a full store
// and load, so it is done only where a stale copy would show:
//  - Compose tolerates a copy that misses plain translucents, but the change it
//    applies is relative to the copy. Over an earlier refractive draw it would
//    apply that change again, and edges turn black or glow.
//  - Replace drops whatever the copy misses, so it must miss nothing there.
class RefractionCopyTracker {
public:
  // `f` is where the next draw lands.
  bool NeedsCopy(const TranslucentFootprint &f, RefractionBlend blend) const {
    if (blend == RefractionBlend::None)
      return false;
    if (m_baseStale)
      return true;
    for (const Entry &e : m_drawn)
      if ((blend == RefractionBlend::Replace || e.refractive) &&
          (!f.valid || !e.footprint.valid ||
           e.footprint.rect.intersects(f.rect)))
        return true;
    return false;
  }
  void Drew(const TranslucentFootprint &f, RefractionBlend blend) {
    // Everything is stale until the next copy anyway.
    if (!m_baseStale && !(f.valid && f.rect.empty()))
      m_drawn.push_back({f, blend != RefractionBlend::None});
  }
  // The whole scene changed: water, depth of field.
  void Invalidate() {
    m_baseStale = true;
    m_drawn.clear();
  }
  void Copied() {
    m_baseStale = false;
    m_everCopied = true;
    m_drawn.clear();
  }
  // The copy holds this frame's scene, if an outdated version of it.
  bool EverCopied() const { return m_everCopied; }

private:
  struct Entry {
    TranslucentFootprint footprint;
    bool refractive;
  };
  bool m_baseStale = true; // a new frame's copy holds the previous frame
  bool m_everCopied = false;
  std::vector<Entry> m_drawn; // since the last copy
};

} // namespace hpl
