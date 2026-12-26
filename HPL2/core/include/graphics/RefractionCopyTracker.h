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
  void unite(const TranslucentPixelRect &o) {
    if (o.empty())
      return;
    if (empty()) {
      *this = o;
      return;
    }
    x0 = std::min(x0, o.x0);
    y0 = std::min(y0, o.y0);
    x1 = std::max(x1, o.x1);
    y1 = std::max(y1, o.y1);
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

// The pixels a refractive draw can sample. Standard.translucent.3d.slang moves
// the UV by dir.xy * refractionScale * min(1 / viewDepth, 10); each component
// of dir is at most 1.
inline TranslucentFootprint RefractionReadFootprint(TranslucentFootprint f,
                                                    float refractionScale,
                                                    uint32_t w, uint32_t h) {
  if (!f.valid)
    return f;
  const float reach = std::fabs(refractionScale) *
                      std::min(1.0f / std::max(f.nearestDepth, 1.0e-3f), 10.0f);
  if (!std::isfinite(reach)) {
    f.valid = false;
    return f;
  }
  const float rx = std::min(std::ceil(reach * float(w)), float(w));
  const float ry = std::min(std::ceil(reach * float(h)), float(h));
  f.rect.x0 = std::max(f.rect.x0 - int32_t(rx), 0);
  f.rect.x1 = std::min(f.rect.x1 + int32_t(rx), int32_t(w));
  f.rect.y0 = std::max(f.rect.y0 - int32_t(ry), 0);
  f.rect.y1 = std::min(f.rect.y1 + int32_t(ry), int32_t(h));
  return f;
}

// Tracks where the refraction scene copy differs from the scene target over
// one frame's sorted translucents, across every pass that draws them.
//
// Refreshing the copy closes the rendering scope, which costs a tile GPU a
// store, a load and an idle gap of over a millisecond. A refractive draw only
// needs it when something drawn since the last refresh lies in the pixels it
// samples; anywhere else copy and target are already the same.
class RefractionCopyTracker {
public:
  // `f` is about to be drawn into the target.
  void Wrote(const TranslucentFootprint &f) {
    if (!f.valid)
      Invalidate();
    else if (!m_all && !f.rect.empty())
      m_stale.push_back(f.rect);
  }
  // Something of unknown extent changed the target.
  void Invalidate() {
    m_all = true;
    m_stale.clear();
  }
  bool NeedsCopy(const TranslucentFootprint &read) const {
    if (m_all)
      return true;
    if (!read.valid)
      return !m_stale.empty();
    for (const TranslucentPixelRect &r : m_stale)
      if (r.intersects(read.rect))
        return true;
    return false;
  }
  // The region a refresh must cover; false means the whole target.
  bool StaleRegion(TranslucentPixelRect &out) const {
    out = {};
    if (m_all)
      return false;
    for (const TranslucentPixelRect &r : m_stale)
      out.unite(r);
    return true;
  }
  void Copied() {
    m_all = false;
    m_everCopied = true;
    m_stale.clear();
  }

  // The copy holds this frame's scene, even if parts of it are stale.
  bool EverCopied() const { return m_everCopied; }

private:
  bool m_everCopied = false;
  bool m_all = true; // a new frame's copy holds the previous frame
  std::vector<TranslucentPixelRect> m_stale;
};

} // namespace hpl
