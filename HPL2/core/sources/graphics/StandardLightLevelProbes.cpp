// SPDX-License-Identifier: GPL-3.0
#include "graphics/StandardLightLevelProbes.h"
#include <algorithm>
#include "system/Trace.h"

#include "graphics/GlobalManagedSets.h"
#include "graphics/Graphics.h"
#include "graphics/LightProbeSlotTable.h"
#include "graphics/RIBarrier.h"
#include "graphics/RICommand.h"
#include "graphics/RIDescriptor.h"

#include <cmath>
#include <cstring>
#include <functional>

namespace hpl {
namespace {
// LightProbeRequest / LightProbeResult in SceneTypes.slang.
typedef cLightProbeSlotTable::cRequest Request;
constexpr uint64_t kResultStride = 16;
// An object leaves the draw lists for a frame or two when it is culled; keep
// its probe that long so it does not come back dark.
constexpr uint64_t kIdleFrames = 4;
} // namespace

bool cStandardLightLevelProbes::Init() {
  if (!mRequests.isEmpty() && !mResults.isEmpty())
    return true;
  Dispose();
  RIDevice *device = &mpGraphics->device;
  // Host-written and only read by the GPU, so it stays an upload buffer; the
  // results are written by compute and must be device-local (D3D12 upload
  // heaps cannot be UAVs).
  mRequests = detail::CreateBindlessSlotBuffer(device, kCapacity, sizeof(Request),
                                               RI_BUFFER_USAGE_SHADER_RESOURCE, false,
                                               "Standard.lightLevelProbeRequests");
  mResults = detail::CreateBindlessSlotBuffer(
      device, kCapacity * kResultsPerProbe, kResultStride,
      RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE | RI_BUFFER_USAGE_SHADER_RESOURCE, true,
      "Standard.lightLevelProbeResults");
  if (mRequests.isEmpty() || mResults.isEmpty() || !mRequests.mappedAddress) {
    HPL_Error("Graphics", false, "Standard renderer: light level probe buffers failed to allocate; "
          "AffectedByLightLevel translucents and particles draw at full level");
    Dispose();
    return false;
  }
  mResultsWritten = false;
  return true;
}

void cStandardLightLevelProbes::Dispose() {
  // In-flight frames may still read them.
  for (RIBuffer *buffer : {&mRequests, &mResults})
    if (!buffer->isEmpty())
      mpGraphics->graphicsDefer.push(std::function<void()>(
          [old = *buffer, device = &mpGraphics->device]() mutable { old.dispose(device); }));
  mRequests = {};
  mResults = {};
  mSlots.clear();
  mFree.clear();
  mByCookie.clear();
  mDispatchCount = 0;
  mBeginFrame = UINT64_MAX;
}

uint32_t cStandardLightLevelProbes::Acquire(uint64_t cookie, const cVector3f &centre,
                                            const cVector3f &halfExtent, bool held) {
  const uint64_t frame = mpGraphics->frameIndex;
  // No sensor ran this frame or the last: nothing would ever answer.
  if (mRequests.isEmpty() || mBeginFrame == UINT64_MAX || frame - mBeginFrame > 1 ||
      !std::isfinite(centre.x) || !std::isfinite(centre.y) || !std::isfinite(centre.z))
    return kNoSensor;

  uint32_t index;
  auto found = mByCookie.find(cookie);
  if (found != mByCookie.end()) {
    index = found->second;
  } else {
    if (!mFree.empty()) {
      index = mFree.back();
      mFree.pop_back();
    } else if (mSlots.size() < kCapacity) {
      index = static_cast<uint32_t>(mSlots.size());
      mSlots.emplace_back();
    } else {
      return kNoSensor;
    }
    Slot &slot = mSlots[index];
    slot.cookie = cookie;
    slot.used = true;
    slot.answered = false;
    mByCookie.emplace(cookie, index);
  }

  Slot &slot = mSlots[index];
  slot.touchedFrame = frame;
  Request request = {};
  request.mvPos[0] = centre.x;
  request.mvPos[1] = centre.y;
  request.mvPos[2] = centre.z;
  // Physical scene lighting: the lantern lights a pane of glass like any lamp.
  request.mlExcludeId = cLightProbeSlotTable::kNoExclude;
  if (std::isfinite(halfExtent.x) && std::isfinite(halfExtent.y) && std::isfinite(halfExtent.z)) {
    request.mvHalfExtent[0] = halfExtent.x;
    request.mvHalfExtent[1] = halfExtent.y;
    request.mvHalfExtent[2] = halfExtent.z;
  }
  request.mlFlags = held ? kLightProbeFlagHeld : 0u;
  std::memcpy(static_cast<uint8_t *>(mRequests.mappedAddress) + uint64_t(index) * sizeof(Request),
              &request, sizeof(request));
  return slot.answered ? index * kResultsPerProbe : kPending;
}

void cStandardLightLevelProbes::AppendBinding(
    std::vector<RIProgram::DescriptorBinding> &bindings) const {
  RIDevice *device = &mpGraphics->device;
  // Without probes every draw pushes kNoSensor and the shader never reads the
  // buffer; any structured buffer keeps the descriptor legal.
  if (mResults.isEmpty())
    bindings.emplace_back("gLightLevelProbes",
                          RIDescriptor::storageBuffer(device, &mpGraphics->globalset->m_objectBuffer,
                                                      0, kResultStride));
  else
    bindings.emplace_back("gLightLevelProbes",
                          RIDescriptor::storageBuffer(
                              device, const_cast<RIBuffer *>(&mResults), 0, GetResultBufferRange()));
}

bool cStandardLightLevelProbes::BeginDispatch(RICmd *cmd, uint32_t &base, uint32_t &count) {
  base = 0;
  count = 0;
  const uint64_t frame = mpGraphics->frameIndex;
  // One evaluation a frame serves every viewport: a probe is a world point.
  if (mRequests.isEmpty() || !cmd || mBeginFrame == frame)
    return false;
  mBeginFrame = frame;

  for (uint32_t i = 0; i < mSlots.size(); ++i) {
    Slot &slot = mSlots[i];
    if (slot.used && frame - slot.touchedFrame > kIdleFrames) {
      mByCookie.erase(slot.cookie);
      slot = Slot();
      mFree.push_back(i);
    }
  }
  // Freed slots below a live one are still evaluated, at their old position;
  // only the unused tail is skipped.
  uint32_t live = static_cast<uint32_t>(mSlots.size());
  while (live > 0 && !mSlots[live - 1].used)
    --live;
  if (live == 0)
    return false;

  mRequests.flushMappedRange(&mpGraphics->device, 0, uint64_t(live) * sizeof(Request));
  cmd->vk_d3d12_bufferBarrier(RIBufferBarrier(
      &mResults, mResultsWritten ? RI_RESOURCE_STATE_SHADER_RESOURCE : RI_RESOURCE_STATE_UNDEFINED,
      RI_RESOURCE_STATE_STORAGE_WRITE, mResultsWritten ? RI_STAGE_FRAGMENT : RI_STAGE_NONE,
      RI_STAGE_COMPUTE));
  mResultsWritten = true;
  bool waiting = false;
  for (uint32_t i = 0; i < live && !waiting; ++i)
    waiting = mSlots[i].used && !mSlots[i].answered;
  constexpr uint32_t kSlices = 4;
  if (waiting || live <= kSlices) {
    mDispatchBase = 0;
    mDispatchCount = live;
  } else {
    const uint32_t slice = (live + kSlices - 1) / kSlices;
    if (mNextSlice >= live)
      mNextSlice = 0;
    mDispatchBase = mNextSlice;
    mDispatchCount = std::min(slice, live - mNextSlice);
    mNextSlice += mDispatchCount;
  }
  base = mDispatchBase;
  count = mDispatchCount;
  return true;
}

void cStandardLightLevelProbes::EndDispatch(RICmd *cmd) {
  cmd->vk_d3d12_bufferBarrier(RIBufferBarrier(&mResults, RI_RESOURCE_STATE_STORAGE_WRITE,
                                              RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_COMPUTE,
                                              RI_STAGE_FRAGMENT));
  for (uint32_t i = mDispatchBase; i < mDispatchBase + mDispatchCount && i < mSlots.size(); ++i)
    if (mSlots[i].used)
      mSlots[i].answered = true;
  mDispatchCount = 0;
}

uint64_t cStandardLightLevelProbes::GetRequestBufferRange() const {
  return uint64_t(kCapacity) * sizeof(Request);
}

uint64_t cStandardLightLevelProbes::GetResultBufferRange() const {
  return uint64_t(kCapacity) * kResultsPerProbe * kResultStride;
}

} // namespace hpl
