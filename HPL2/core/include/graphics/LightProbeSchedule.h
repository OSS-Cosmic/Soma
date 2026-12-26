#ifndef HPL_LIGHT_PROBE_SCHEDULE_H
#define HPL_LIGHT_PROBE_SCHEDULE_H

#include <algorithm>
#include <cstdint>
#include <vector>

namespace hpl {

// Which light level probes are measured in a frame (cStandardLightLevelProbes).
struct LightProbeCandidate {
  uint32_t index = 0;
  uint64_t measuredFrame = 0; // of its last answer
  bool answered = false;
  bool hidden = false; // every view that asked for it knows its object is hidden
};

// Frames for every probe to get its turn. A light level moves slowly, and each
// probe costs rays to every light around it.
constexpr uint32_t kLightProbeRounds = 4;
constexpr uint32_t kLightProbeHiddenRounds = 32;

// Appends the indices to measure to `out`: every probe without an answer yet
// (its object is drawn dark until then), then the longest unmeasured of the
// others, at a steady number per frame. A probe that was hidden has waited
// longest, so it goes first once its object is seen again.
inline void SelectLightProbes(std::vector<LightProbeCandidate> &candidates,
                              std::vector<uint32_t> &out) {
  const auto begin = candidates.begin(), end = candidates.end();
  const auto waiting = std::partition(
      begin, end, [](const LightProbeCandidate &c) { return !c.answered; });
  const auto seen = std::partition(
      waiting, end, [](const LightProbeCandidate &c) { return !c.hidden; });
  for (auto it = begin; it != waiting; ++it)
    out.push_back(it->index);
  const auto oldest = [&out](auto first, auto last, uint32_t rounds) {
    const auto count = (last - first + rounds - 1) / rounds;
    std::partial_sort(first, first + count, last,
                      [](const LightProbeCandidate &a, const LightProbeCandidate &b) {
                        return a.measuredFrame != b.measuredFrame
                                   ? a.measuredFrame < b.measuredFrame
                                   : a.index < b.index;
                      });
    for (auto it = first; it != first + count; ++it)
      out.push_back(it->index);
  };
  oldest(waiting, seen, kLightProbeRounds);
  oldest(seen, end, kLightProbeHiddenRounds);
}

} // namespace hpl

#endif // HPL_LIGHT_PROBE_SCHEDULE_H
