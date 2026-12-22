/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef HPL_LIGHT_PROBE_QUERY_H
#define HPL_LIGHT_PROBE_QUERY_H

#include "graphics/HPLGraphicsConfig.h"
#include "graphics/LightProbeSlotTable.h"
#include "graphics/RIBuffer.h"
#include "math/MathTypes.h"

#include <array>
#include <cstdint>

// The RI layer lives at global scope, not in hpl -- declaring these inside the
// namespace would shadow the real types for every later `struct RICmd*`
// parameter in a translation unit that includes this header first.
struct RICmd;
struct RIDevice;

namespace hpl {

class iLight;

//------------------------------------------------------------------------
// GPU illumination sensor, CPU side.
//
// Gameplay asks "how lit is this world point?" for a handful of points; the
// renderer answers with the data it already has (the world-space light grid,
// ILight radiance, ray-traced occlusion, and one-bounce surface lighting) in
// LightProbePass.cs, and the answer comes back over a host-readback buffer.
//
// This replaces the base game's CPU sensor (cLuxMapHelper::GetLightLevelAtPos),
// which walked every light in the world and never occlusion-tested point lights
// at all, so a player standing behind cover inside a lamp's radius still read as
// fully lit. There is no CPU estimate left: the player, enemies, photocells,
// scripts and the environment particle field all read this.
//
// Timing: the result is the GPU's answer from a couple of frames ago
// (RI_NUMBER_FRAMES_FLIGHT), because the CPU only reads a readback slot once the
// graphics timeline says the copy has actually executed — no stall, ever. Every
// consumer of this is a slow sensor (the player's light level updates twice a
// second), so the latency does not matter; what matters is that a caller must
// cope with having NO result yet, which is the state on the first frames after a
// map load and forever on a device that never dispatched the pass. Sense
// reports that honestly so callers can retain their last reading or startup default.
//------------------------------------------------------------------------

class cLightProbeQuery {
public:
  // Mirrors kMaxLightProbes in soma/slang/Constants.h. A static_assert in the
  // .cpp keeps them in lockstep.
  static const int kMaxProbes = cLightProbeSlotTable::kCapacity;

  cLightProbeQuery();
  ~cLightProbeQuery();

  void Init(RIDevice *apDevice);
  void Dispose(RIDevice *apDevice);

  /////////////////////////////////////////////////
  // Gameplay side

  // Names one sensor: its owner and the owner's own numbering of its points.
  static uint64_t Key(const void *apOwner, uint32_t alIndex);

  // Measure `avPos` for the sensor `alKey`, and fetch that sensor's newest
  // answer. Call it every time a reading is wanted; a sensor nobody asked
  // about for a couple of seconds is dropped.
  //
  // `apExclude` is one light the sensor must not see, at the point and at the
  // surfaces around it. The player's lantern is the case: it is a gameplay
  // bonus added on top, so it may not also count as the environment. A light
  // with no GPU slot yet is ignored.
  //
  // False when no answer has landed for this sensor yet (the first frames after
  // it is created or after a map load, or a device that never dispatched) or
  // when all kMaxProbes sensors are taken. The caller keeps what it had.
  bool Sense(uint64_t alKey, const cVector3f &avPos, iLight *apExclude,
             cVector3f &avIrradiance);

  // Drop every sensor and every pending answer. Call on map change: the
  // answers describe a world that no longer exists, and a stale "you are lit"
  // would suppress the first darkness tick in the new one.
  void Reset();

  /////////////////////////////////////////////////
  // Renderer side

  // Harvest any readback whose copy the GPU has finished. Cheap; call once a
  // frame before recording.
  void Poll(RIDevice *apDevice, uint64_t alCompletedTimelineValue);

  // True when there is something to evaluate this frame. The renderer skips the
  // whole pass otherwise, so menu and load frames cost nothing.
  bool WantsDispatch() const { return !mTable.Empty(); }

  // Upload this frame's requests into the frame's slot. Returns false (nothing
  // recorded) if the buffers are not up. Call before binding descriptors.
  bool BeginFrame(uint32_t alFrameIndex);

  RIBuffer *GetRequestBuffer(uint32_t alFrameIndex);
  RIBuffer *GetResultBuffer(uint32_t alFrameIndex);
  uint64_t GetRequestBufferRange() const;
  uint64_t GetResultBufferRange() const;

  // Push-constant payload, matching LightProbePC in LightProbePass.cs.slang
  // and RcProbePush in RcProbeCommon.h. Valid after BeginFrame.
  struct cPushConstants {
    uint32_t mlProbeBase;
    uint32_t mlProbeCount;
  };
  cPushConstants GetPushConstants() const;

  // Record the results->host copy and arm the timeline value the copy will have
  // passed once it has executed. Call after the dispatch, inside the same
  // command buffer.
  void RecordReadback(RIDevice *apDevice, RICmd *apCmd, uint32_t alFrameIndex,
                      uint64_t alPendingTimelineValue);

private:
  // Matches LightProbeRequest / LightProbeResult in SceneTypes.slang under
  // scalar layout (32 and 16 bytes).
  typedef cLightProbeSlotTable::cRequest cGpuRequest;
  struct cGpuResult {
    float mvIrradiance[3];
    float mfPadding;
  };

  static_assert(sizeof(cGpuRequest) == 32, "LightProbeRequest must be 32 bytes");
  static_assert(sizeof(cGpuResult) == 16, "LightProbeResult must be 16 bytes");

  struct cFrameSlot {
    RIBuffer mRequests = {};  // host-upload, read by the pass
    RIBuffer mResults = {};   // device-local, written by the pass
    RIBuffer mReadback = {};  // host-readback, the copy target
    // 0 = no copy in flight. Otherwise the graphics-timeline value the copy
    // will have passed once the GPU has executed it.
    uint64_t mlStageValue = 0;
    int mlProbeCount = 0;
    // Which sensor each packed request belongs to.
    std::array<cLightProbeSlotTable::cPacked, kMaxProbes> mvPacked = {};
  };

  bool mbInitialized = false;
  std::array<cFrameSlot, RI_NUMBER_FRAMES_FLIGHT> mvSlots;

  cLightProbeSlotTable mTable;
  // Requests packed by the last BeginFrame.
  int mlPackedCount = 0;
};

} // namespace hpl

#endif // HPL_LIGHT_PROBE_QUERY_H
