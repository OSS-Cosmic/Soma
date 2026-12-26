#ifndef HPL_VISIBILITY_WATCH_H
#define HPL_VISIBILITY_WATCH_H

#include <algorithm>
#include <cstdint>
#include <unordered_map>

namespace hpl {

// What the occlusion cull said about renderables of the main view in the newest
// frame the GPU has finished. Hiding something wrongly shows, so an object is
// only hidden on a recent, explicit answer.
class cVisibilityWatchResults {
public:
  uint64_t Frame() const { return m_frame; }

  // Starts the results of a newer frame. An object without an answer in it is
  // unknown again, and starts over when it comes back.
  void Begin(uint64_t frame) {
    // A frame or two can finish unread; after a longer pause nothing carries over.
    constexpr uint64_t kMaxGap = 3;
    m_previous.clear();
    if (frame - m_frame <= kMaxGap)
      m_previous.swap(m_hiddenFrames);
    m_hiddenFrames.clear();
    m_frame = frame;
  }
  // One answer per draw command, so an object can have several.
  void Add(uint64_t cookie, bool drawn) {
    const auto before = m_previous.find(cookie);
    const uint32_t hidden =
        drawn ? 0u : 1u + (before == m_previous.end() ? 0u : before->second);
    const auto [it, added] = m_hiddenFrames.try_emplace(cookie, hidden);
    if (!added)
      it->second = std::min(it->second, hidden);
  }
  void Clear() {
    m_hiddenFrames.clear();
    m_previous.clear();
  }

  // minFrames: how many results in a row must have said hidden.
  bool IsKnownHidden(uint64_t cookie, uint64_t currentFrame, uint64_t maxAge,
                     uint32_t minFrames = 1) const {
    if (currentFrame - m_frame > maxAge)
      return false;
    const auto it = m_hiddenFrames.find(cookie);
    return it != m_hiddenFrames.end() && it->second >= minFrames;
  }

private:
  uint64_t m_frame = 0;
  // Unique cookie -> results in a row without a draw, 0 = drawn.
  std::unordered_map<uint64_t, uint32_t> m_hiddenFrames, m_previous;
};

} // namespace hpl

#endif // HPL_VISIBILITY_WATCH_H
