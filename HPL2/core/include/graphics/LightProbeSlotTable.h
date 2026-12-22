// SPDX-License-Identifier: GPL-3.0
#ifndef HPL_LIGHT_PROBE_SLOT_TABLE_H
#define HPL_LIGHT_PROBE_SLOT_TABLE_H

#include <array>
#include <cstdint>

namespace hpl {

// Bookkeeping behind cLightProbeQuery: which caller owns which probe, and which
// GPU answer belongs to whom. No device and no engine types, so it is tested
// headless (tests/graphics/light_probe_slot_table.cpp).
//
// A caller names its sensor with a key and touches it whenever it wants a
// reading. A sensor nobody touched for kIdleMs is dropped. The live sensors are
// packed densely into each frame's request buffer, so an answer is matched back
// through the (slot, generation) pair recorded at pack time: a slot handed to
// another caller in the meantime has a new generation, and the late answer for
// its previous owner is discarded.
class cLightProbeSlotTable {
public:
  static const int kCapacity = 64;
  static const uint64_t kIdleMs = 2000;
  static const uint32_t kNoExclude = 0xffffffffu;

  // 32 bytes, the layout of LightProbeRequest in SceneTypes.slang. Gameplay
  // sensors are points: the last two stay zero.
  struct cRequest {
    float mvPos[3];
    uint32_t mlExcludeId;
    float mvHalfExtent[3];
    uint32_t mlFlags;
  };

  struct cPacked {
    uint32_t mlSlot = 0;
    uint32_t mlGeneration = 0;
  };

  // Find or create the sensor for `alKey` and update what it measures.
  // Returns its slot, or -1 when the table is full.
  int Touch(uint64_t alKey, const float avPos[3], uint32_t alExcludeId, uint64_t alNowMs) {
    int lFree = -1;
    for (int i = 0; i < kCapacity; ++i) {
      cSlot &slot = mvSlots[i];
      if (slot.mbUsed && slot.mlKey == alKey) {
        Assign(slot, avPos, alExcludeId, alNowMs);
        return i;
      }
      if (!slot.mbUsed && lFree < 0)
        lFree = i;
    }
    if (lFree < 0)
      return -1;
    cSlot &slot = mvSlots[lFree];
    slot.mbUsed = true;
    slot.mbHasResult = false;
    slot.mlKey = alKey;
    ++slot.mlGeneration;
    Assign(slot, avPos, alExcludeId, alNowMs);
    return lFree;
  }

  // Newest answer for a slot. False until one has landed.
  bool GetResult(int alSlot, float avOut[3]) const {
    if (alSlot < 0 || alSlot >= kCapacity)
      return false;
    const cSlot &slot = mvSlots[alSlot];
    if (!slot.mbUsed || !slot.mbHasResult)
      return false;
    for (int c = 0; c < 3; ++c)
      avOut[c] = slot.mvResult[c];
    return true;
  }

  // Drop idle sensors, then write the live ones to `apRequests` and their
  // identities to `apPacked` (both kCapacity long). Returns the count.
  int Pack(uint64_t alNowMs, cRequest *apRequests, cPacked *apPacked) {
    int lCount = 0;
    for (int i = 0; i < kCapacity; ++i) {
      cSlot &slot = mvSlots[i];
      if (!slot.mbUsed)
        continue;
      if (alNowMs - slot.mlTouchedMs > kIdleMs) {
        slot.mbUsed = false;
        slot.mbHasResult = false;
        continue;
      }
      apRequests[lCount] = slot.mRequest;
      apPacked[lCount].mlSlot = (uint32_t)i;
      apPacked[lCount].mlGeneration = slot.mlGeneration;
      ++lCount;
    }
    return lCount;
  }

  // Deliver an answer to the sensor it was packed for, if that sensor still
  // owns the slot.
  void Store(const cPacked &aPacked, const float avResult[3]) {
    if (aPacked.mlSlot >= (uint32_t)kCapacity)
      return;
    cSlot &slot = mvSlots[aPacked.mlSlot];
    if (!slot.mbUsed || slot.mlGeneration != aPacked.mlGeneration)
      return;
    for (int c = 0; c < 3; ++c)
      slot.mvResult[c] = avResult[c];
    slot.mbHasResult = true;
  }

  bool Empty() const {
    for (const cSlot &slot : mvSlots)
      if (slot.mbUsed)
        return false;
    return true;
  }

  // Forget every sensor. Generations keep counting, so answers still in flight
  // for the old sensors cannot land on new ones.
  void Clear() {
    for (cSlot &slot : mvSlots) {
      slot.mbUsed = false;
      slot.mbHasResult = false;
    }
  }

private:
  struct cSlot {
    uint64_t mlKey = 0;
    uint64_t mlTouchedMs = 0;
    cRequest mRequest = {};
    float mvResult[3] = {};
    uint32_t mlGeneration = 0;
    bool mbUsed = false;
    bool mbHasResult = false;
  };

  static void Assign(cSlot &aSlot, const float avPos[3], uint32_t alExcludeId, uint64_t alNowMs) {
    for (int c = 0; c < 3; ++c)
      aSlot.mRequest.mvPos[c] = avPos[c];
    aSlot.mRequest.mlExcludeId = alExcludeId;
    aSlot.mlTouchedMs = alNowMs;
  }

  std::array<cSlot, kCapacity> mvSlots;
};

} // namespace hpl

#endif
