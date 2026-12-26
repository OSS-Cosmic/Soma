// SPDX-License-Identifier: GPL-3.0
#pragma once

#include "graphics/LightProbeSchedule.h"
#include "graphics/RIBuffer.h"
#include "graphics/RIProgram.h"
#include "math/MathTypes.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

struct RICmd;

namespace hpl {

class cGraphics;

// Light level of the Standard renderer's AffectedByLightLevel translucents and
// particle systems: one physical probe per object at its bounds centre,
// evaluated by the radiance cascades' light sensor (RcProbe.cs) and read by
// the object's fragment shader. Nothing comes back to the CPU.
//
// A pass acquires the probe of each object it draws; the cascades evaluate
// every live probe at the start of the next frame. The level an object is
// drawn with is therefore one frame old, which also serves objects only a
// later pass discovers (the water reflection's translucents). An object keeps
// its probe while it is drawn and loses it a few frames after it stops.
class cStandardLightLevelProbes {
public:
  static constexpr uint32_t kCapacity = 4096;
  // Sphere integral followed by the three signed RGB directional moments.
  static constexpr uint32_t kResultsPerProbe = 4;
  // Push-constant values in place of a probe index; the shaders match them.
  static constexpr uint32_t kNoSensor = 0xffffffffu; // not measured: draw at full level
  static constexpr uint32_t kPending = 0xfffffffeu;  // measured from next frame: draw dark

  explicit cStandardLightLevelProbes(cGraphics *graphics) : mpGraphics(graphics) {}
  ~cStandardLightLevelProbes() { Dispose(); }

  bool Init();
  void Dispose();

  // The probe of the object `cookie` (iRenderable::GetUniqueCookie), measuring
  // `centre` from now on. Returns its first result index for the shader, kPending for the
  // frame before its first answer, or kNoSensor when nothing evaluates probes
  // (no cascades this frame) or all are taken. `halfExtent` spreads the shadow
  // rays over the object, so a shadow edge fades across it instead of switching
  // it; zero measures the centre alone. `held`: a model the player holds, which
  // the camera's ambient light must not blow out. `hidden`: nothing of the
  // object shows in the view that asks; hidden in all of them, it is measured
  // less often.
  uint32_t Acquire(uint64_t cookie, const cVector3f &centre,
                   const cVector3f &halfExtent = cVector3f(0), bool held = false,
                   bool hidden = false);

  // "gLightLevelProbes" for a pass's fragment shader. Always a legal
  // descriptor, also when the buffers could not be created.
  void AppendBinding(std::vector<RIProgram::DescriptorBinding> &bindings) const;

  // Radiance cascades, once per frame: drop the probes of objects no longer
  // drawn and make the result buffer writable. The probes named by `count`
  // entries of the list buffer, from entry `base`, are to be evaluated between
  // Begin and End (SelectLightProbes); false when there are none.
  // Calling Begin at all tells Acquire that a sensor is running.
  bool BeginDispatch(RICmd *cmd, uint32_t &base, uint32_t &count);
  void EndDispatch(RICmd *cmd);

  RIBuffer *GetRequestBuffer() { return &mRequests; }
  RIBuffer *GetResultBuffer() { return &mResults; }
  RIBuffer *GetListBuffer() { return &mList; }
  uint64_t GetRequestBufferRange() const;
  uint64_t GetResultBufferRange() const;
  uint64_t GetListBufferRange() const;

private:
  struct Slot {
    uint64_t cookie = 0;
    uint64_t touchedFrame = 0;
    uint64_t measuredFrame = 0;
    bool used = false;
    bool answered = false; // a dispatch has covered it since it was assigned
    bool hidden = false;   // in every view of touchedFrame
  };

  cGraphics *mpGraphics;
  RIBuffer mRequests = {}; // host-written positions
  RIBuffer mResults = {};  // device-local, written by the sensor, read by fragments
  RIBuffer mList = {};     // host-written probe indices, a part per frame in flight
  bool mResultsWritten = false;
  std::vector<Slot> mSlots;
  std::vector<uint32_t> mFree;
  std::unordered_map<uint64_t, uint32_t> mByCookie;
  std::vector<LightProbeCandidate> mCandidates; // scratch
  std::vector<uint32_t> mDispatched; // slots covered by the dispatch in progress
  uint64_t mBeginFrame = UINT64_MAX; // frame of the last BeginDispatch
};

} // namespace hpl
