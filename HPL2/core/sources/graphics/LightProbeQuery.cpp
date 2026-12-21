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

#include "graphics/LightProbeQuery.h"

#include "graphics/RIBarrier.h"
#include "graphics/RICommand.h"
#include "graphics/RIRenderer.h"
#include "scene/Light.h"
#include "system/LowLevelSystem.h" // Error

#include <chrono>
#include <cstring>

// The shared host/shader header; on a C++ translation unit it emits the
// SHARED_CONSTs as real constants, which is how the static_asserts below
// compare the CPU mirror against the shader's own values.
#include "Constants.h"

namespace hpl {

//------------------------------------------------------------------------

static_assert(
    cLightProbeQuery::kMaxProbes == (int)kMaxLightProbes,
    "kMaxProbes must match kMaxLightProbes in soma/slang/Constants.h");
static_assert(kLightProbeSampleCount > 0u && kLightProbeSampleCount <= 1024u &&
                  (kLightProbeSampleCount & (kLightProbeSampleCount - 1u)) ==
                      0u,
              "Light probe reduction needs a power-of-two workgroup size");

// Scalar layout: probeBase, probeCount.
static_assert(
    sizeof(cLightProbeQuery::cPushConstants) == sizeof(uint32_t) * 2,
    "cPushConstants must match LightProbePC in LightProbePass.cs.slang");

// packLightId in Scene.slang: top 2 bits type, low 30 bits the light's stable
// per-type GPU slot. Mirrored here so the exclusion list the probe compares
// against is built from the same identity the light grid stores.
static const uint32_t kLightSlotBits = 30u;
static const uint32_t kLightSlotMask = (1u << kLightSlotBits) - 1u;

static uint32_t PackLightId(uint32_t alType, uint32_t alSlot) {
  return (alType << kLightSlotBits) | (alSlot & kLightSlotMask);
}

// The id the light grid stores for `apLight`, or kNoExclude when the light has
// none: never uploaded (no slot, so nothing in the grid to exclude either), or
// a box light, which is never binned.
static uint32_t ExcludeIdOf(iLight *apLight) {
  if (apLight == NULL)
    return cLightProbeSlotTable::kNoExclude;
  const uint32_t lSlot = apLight->GetGpuLightSlot();
  if (lSlot == UINT32_MAX)
    return cLightProbeSlotTable::kNoExclude;
  switch (apLight->GetLightType()) {
  case eLightType_Point:
    return PackLightId(0u, lSlot);
  case eLightType_Spot:
    return PackLightId(1u, lSlot);
  case eLightType_Area:
    return PackLightId(2u, lSlot);
  case eLightType_Directional:
    return PackLightId(3u, lSlot);
  default:
    return cLightProbeSlotTable::kNoExclude;
  }
}

// Sensors expire on wall time, not frames: gameplay asks at its own fixed
// rates (the player twice a second), whatever the frame rate.
static uint64_t NowMs() {
  return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

//------------------------------------------------------------------------

cLightProbeQuery::cLightProbeQuery() {}

cLightProbeQuery::~cLightProbeQuery() {
  // Buffers must have been released through Dispose while the device was still
  // alive; nothing to do here.
}

//------------------------------------------------------------------------

void cLightProbeQuery::Init(RIDevice *apDevice) {
  if (mbInitialized || apDevice == NULL)
    return;

  const uint64_t lRequestSize = sizeof(cGpuRequest) * (uint64_t)kMaxProbes;
  const uint64_t lResultSize = sizeof(cGpuResult) * (uint64_t)kMaxProbes;

  for (size_t i = 0; i < mvSlots.size(); ++i) {
    cFrameSlot &slot = mvSlots[i];

    // Read-only on the GPU: LightProbePass.cs declares gProbeRequests as a
    // StructuredBuffer (t#), never an RWStructuredBuffer. Asking only for
    // SHADER_RESOURCE is what keeps this host-mapped on D3D12, whose upload
    // heaps cannot carry UAV flags -- RID3D12Buffer.cpp rejects
    // HOST_UPLOAD + SHADER_RESOURCE_STORAGE outright. Both flags map to
    // VK_BUFFER_USAGE_STORAGE_BUFFER_BIT on Vulkan (RIVK.h), so this is a no-op
    // there, and RIProgram picks SRV vs UAV from the reflected register class
    // rather than the descriptor type, so the binding side in
    // cHybridRenderer::Draw is unchanged on both backends.
    RIBufferDesc reqDesc = {};
    reqDesc.size = lRequestSize;
    reqDesc.usage = RI_BUFFER_USAGE_SHADER_RESOURCE;
    reqDesc.location = RI_MEMORY_HOST_UPLOAD;
    slot.mRequests = RIBuffer::create(apDevice, reqDesc);

    RIBufferDesc resDesc = {};
    resDesc.size = lResultSize;
    resDesc.usage =
        RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE | RI_BUFFER_USAGE_TRANSFER_SRC;
    resDesc.location = RI_MEMORY_DEVICE;
    slot.mResults = RIBuffer::create(apDevice, resDesc);

    RIBufferDesc backDesc = {};
    backDesc.size = lResultSize;
    backDesc.usage = RI_BUFFER_USAGE_TRANSFER_DST;
    backDesc.location = RI_MEMORY_HOST_READBACK;
    slot.mReadback = RIBuffer::create(apDevice, backDesc);

    // A failed allocation leaves the whole service off rather than half-armed:
    // every entry point checks mbInitialized, and Sense then reports "no
    // answer", which every caller already has to handle. Name the buffer that
    // failed -- disabling the sensor silently makes the player read as
    // permanently lit (cLuxLightProbeBrightness resets to fully lit), with
    // nothing in the log to say why the darkness never arrived.
    if (slot.mRequests.isEmpty() || slot.mResults.isEmpty() ||
        slot.mReadback.isEmpty()) {
      HPL_Error("Graphics", false, "cLightProbeQuery: frame slot %d failed to allocate its %s buffer; "
            "the GPU light sensor is disabled for this run and every Sense "
            "will report 'no answer'. See the RI warning above for the backend "
            "reason.",
            (int)i,
            slot.mRequests.isEmpty() ? "request (host-upload, shader-resource)"
            : slot.mResults.isEmpty()
                ? "result (device, storage)"
                : "readback (host-readback, transfer-dst)");
      Dispose(apDevice);
      return;
    }

    slot.mRequests.setDebugObjectName(apDevice, "LightProbe.Requests");
    slot.mResults.setDebugObjectName(apDevice, "LightProbe.Results");
    slot.mReadback.setDebugObjectName(apDevice, "LightProbe.Readback");
  }

  mbInitialized = true;
}

//------------------------------------------------------------------------

void cLightProbeQuery::Dispose(RIDevice *apDevice) {
  if (apDevice == NULL)
    return;

  for (size_t i = 0; i < mvSlots.size(); ++i) {
    cFrameSlot &slot = mvSlots[i];
    slot.mRequests.dispose(apDevice);
    slot.mResults.dispose(apDevice);
    slot.mReadback.dispose(apDevice);
    slot.mlStageValue = 0;
    slot.mlProbeCount = 0;
  }
  mbInitialized = false;
  Reset();
}

//------------------------------------------------------------------------

uint64_t cLightProbeQuery::Key(const void *apOwner, uint32_t alIndex) {
  // Objects are at least 8-byte aligned and user-space addresses fit in 48
  // bits, so the owner's low bits and the top 16 are free for the index.
  return ((uint64_t)(uintptr_t)apOwner << 13) ^ (uint64_t)alIndex;
}

//------------------------------------------------------------------------

bool cLightProbeQuery::Sense(uint64_t alKey, const cVector3f &avPos,
                             iLight *apExclude, cVector3f &avIrradiance) {
  if (!mbInitialized)
    return false;

  const float vPos[3] = {avPos.x, avPos.y, avPos.z};
  const int lSlot = mTable.Touch(alKey, vPos, ExcludeIdOf(apExclude), NowMs());
  float vResult[3];
  if (!mTable.GetResult(lSlot, vResult))
    return false;
  avIrradiance = cVector3f(vResult[0], vResult[1], vResult[2]);
  return true;
}

//------------------------------------------------------------------------

void cLightProbeQuery::Reset() {
  mTable.Clear();
  mlPackedCount = 0;
  for (size_t i = 0; i < mvSlots.size(); ++i) {
    // Drop the in-flight copies too. Their results describe the old world; the
    // buffers themselves stay and are simply overwritten by the next frame.
    mvSlots[i].mlStageValue = 0;
    mvSlots[i].mlProbeCount = 0;
  }
}

//------------------------------------------------------------------------

void cLightProbeQuery::Poll(RIDevice *apDevice,
                            uint64_t alCompletedTimelineValue) {
  if (!mbInitialized || apDevice == NULL)
    return;

  // Harvest every slot whose copy has executed, newest last so the freshest
  // answer is the one each sensor keeps.
  uint64_t lNewest = 0;
  for (size_t i = 0; i < mvSlots.size(); ++i) {
    cFrameSlot &slot = mvSlots[i];
    if (slot.mlStageValue == 0 || slot.mlStageValue > alCompletedTimelineValue)
      continue;

    if (slot.mlStageValue >= lNewest && slot.mReadback.mappedAddress != NULL) {
      lNewest = slot.mlStageValue;
      const int lTotal = slot.mlProbeCount;
      if (lTotal > 0) {
        // The readback allocation may have landed in HOST_CACHED memory, where
        // the mapped pointer alone would hand back stale cache lines. Routed
        // through RIBuffer so the active backend's invalidate runs: Vulkan is
        // compiled in unconditionally (RIDefines.h), so a bare #if here would
        // feed union-aliased d3d12 members to VMA on a D3D12 run. (0, 0) means
        // the whole buffer from offset 0 -- VK_WHOLE_SIZE on Vulkan, an
        // unmap/remap on D3D12.
        slot.mReadback.invalidateMappedRange(apDevice, 0, 0);
        // D3D12's invalidate republishes mappedAddress and leaves it null if
        // the remap failed, so re-check rather than read from null.
        if (slot.mReadback.mappedAddress != NULL) {
          const cGpuResult *pSrc =
              static_cast<const cGpuResult *>(slot.mReadback.mappedAddress);
          for (int p = 0; p < lTotal; ++p)
            mTable.Store(slot.mvPacked[p], pSrc[p].mvIrradiance);
        }
      }
    }
    slot.mlStageValue = 0;
  }
}

//------------------------------------------------------------------------

bool cLightProbeQuery::BeginFrame(uint32_t alFrameIndex) {
  mlPackedCount = 0;
  if (!mbInitialized)
    return false;

  cFrameSlot &slot = mvSlots[alFrameIndex % RI_NUMBER_FRAMES_FLIGHT];
  if (slot.mRequests.mappedAddress == NULL)
    return false;

  // Overwriting this slot is safe: the frame that last used it is the one
  // RI_NUMBER_FRAMES_FLIGHT frames back, which the frame fence has already
  // retired before the engine handed us this frame index.
  slot.mlProbeCount =
      mTable.Pack(NowMs(), static_cast<cGpuRequest *>(slot.mRequests.mappedAddress),
                  slot.mvPacked.data());
  mlPackedCount = slot.mlProbeCount;
  return mlPackedCount > 0;
}

//------------------------------------------------------------------------

RIBuffer *cLightProbeQuery::GetRequestBuffer(uint32_t alFrameIndex) {
  if (!mbInitialized)
    return NULL;
  return &mvSlots[alFrameIndex % RI_NUMBER_FRAMES_FLIGHT].mRequests;
}

RIBuffer *cLightProbeQuery::GetResultBuffer(uint32_t alFrameIndex) {
  if (!mbInitialized)
    return NULL;
  return &mvSlots[alFrameIndex % RI_NUMBER_FRAMES_FLIGHT].mResults;
}

uint64_t cLightProbeQuery::GetRequestBufferRange() const {
  return sizeof(cGpuRequest) * (uint64_t)kMaxProbes;
}

uint64_t cLightProbeQuery::GetResultBufferRange() const {
  return sizeof(cGpuResult) * (uint64_t)kMaxProbes;
}

//------------------------------------------------------------------------

cLightProbeQuery::cPushConstants cLightProbeQuery::GetPushConstants() const {
  cPushConstants push = {};
  push.mlProbeBase = 0u;
  push.mlProbeCount = (uint32_t)mlPackedCount;
  return push;
}

//------------------------------------------------------------------------

void cLightProbeQuery::RecordReadback(RIDevice *apDevice, RICmd *apCmd,
                                      uint32_t alFrameIndex,
                                      uint64_t alPendingTimelineValue) {
  if (!mbInitialized || apDevice == NULL || apCmd == NULL)
    return;

  cFrameSlot &slot = mvSlots[alFrameIndex % RI_NUMBER_FRAMES_FLIGHT];
  if (slot.mlProbeCount <= 0)
    return;

  const uint64_t lSize = sizeof(cGpuResult) * (uint64_t)slot.mlProbeCount;

  apCmd->vk_d3d12_bufferBarrier(RIBufferBarrier(
      &slot.mResults, RI_RESOURCE_STATE_STORAGE_WRITE,
      RI_RESOURCE_STATE_COPY_SRC, RI_STAGE_COMPUTE, RI_STAGE_COPY));

  apCmd->copyBuffer(apDevice, &slot.mResults, 0, &slot.mReadback, 0, lSize);

  // The copy is part of the frame currently being recorded, so it has executed
  // once the graphics timeline passes the value that frame's submit signals.
  slot.mlStageValue = alPendingTimelineValue;
}

//------------------------------------------------------------------------

} // namespace hpl
