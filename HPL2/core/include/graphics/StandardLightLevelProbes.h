// SPDX-License-Identifier: GPL-3.0
#pragma once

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
  // the camera's ambient light must not blow out.
  uint32_t Acquire(uint64_t cookie, const cVector3f &centre,
                   const cVector3f &halfExtent = cVector3f(0), bool held = false);

  // "gLightLevelProbes" for a pass's fragment shader. Always a legal
  // descriptor, also when the buffers could not be created.
  void AppendBinding(std::vector<RIProgram::DescriptorBinding> &bindings) const;

  // Radiance cascades, once per frame: drop the probes of objects no longer
  // drawn and make the result buffer writable. `count` probes, from index
  // `base`, are to be evaluated between Begin and End; false when there are
  // none. A quarter of the live probes a frame, in turn (a light level moves
  // slowly; each probe costs rays to every light around it); all of them in a
  // frame that has a probe still waiting for its first answer.
  // Calling Begin at all tells Acquire that a sensor is running.
  bool BeginDispatch(RICmd *cmd, uint32_t &base, uint32_t &count);
  void EndDispatch(RICmd *cmd);

  RIBuffer *GetRequestBuffer() { return &mRequests; }
  RIBuffer *GetResultBuffer() { return &mResults; }
  uint64_t GetRequestBufferRange() const;
  uint64_t GetResultBufferRange() const;

private:
  struct Slot {
    uint64_t cookie = 0;
    uint64_t touchedFrame = 0;
    bool used = false;
    bool answered = false; // a dispatch has covered it since it was assigned
  };

  cGraphics *mpGraphics;
  RIBuffer mRequests = {}; // host-written positions
  RIBuffer mResults = {};  // device-local, written by the sensor, read by fragments
  bool mResultsWritten = false;
  std::vector<Slot> mSlots;
  std::vector<uint32_t> mFree;
  std::unordered_map<uint64_t, uint32_t> mByCookie;
  uint32_t mDispatchBase = 0;  // first slot of the dispatch in progress
  uint32_t mDispatchCount = 0; // slots covered by the dispatch in progress
  uint32_t mNextSlice = 0;     // where the next partial dispatch starts
  uint64_t mBeginFrame = UINT64_MAX; // frame of the last BeginDispatch
};

} // namespace hpl
