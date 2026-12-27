#pragma once

#include "graphics/RIProgram.h"
#include "graphics/Graphics.h"
#include "graphics/RITexture.h"
#include "graphics/RITextureView.h"
#include "graphics/StandardLightData.h"
#include <functional>
#include <memory>
#include <span>
#include <unordered_map>

namespace hpl {
class cFrustum;
class cMaterial;
class cResources;
class cWorld;
class iRenderable;

// RT-free translucent pass used by cStandardRenderer after environment
// compositing. Geometry is always copied into the frame scratch ring, so a
// viewport never consumes another viewport's billboard/beam orientation.
class cStandardParticlePass {
public:
  cStandardParticlePass(cGraphics *graphics, cResources *resources);
  ~cStandardParticlePass();
  bool LoadData();
  void DestroyData();

  // One object's submitted geometry, shared by its two depth of field layers
  // within one viewport and frame: building it again would advance the
  // object's animation twice, and later draws can grow the scratch buffers.
  struct SubmittedDraw {
    uint32_t slot = UINT32_MAX;
    uint32_t indexCount = 0;
  };

  using SubmittedDraws = std::unordered_map<iRenderable *, SubmittedDraw>;

  // Refraction source and the caller's rendering scope. Render opens the
  // scope with begin() and closes it with end(); a refractive emitter closes
  // it, copies the target into sceneCopy and reopens it, as the mesh
  // translucent pass does. sceneCopy/sceneCopyView are required (the shader
  // always binds the copy); refraction is used only when the global setting
  // is on.
  struct Scope {
    std::function<void()> begin;
    std::function<void()> end;
    RITexture *sceneCopy = nullptr;
    RITextureView *sceneCopyView = nullptr;
    bool *sceneCopyInitialized = nullptr;
    bool environment = false;
    // Set when the objects may be drawn again this frame.
    SubmittedDraws *submitted = nullptr;
    float focusEnd = 0;
    float focusScale = 0; // positive for the far layer, negative for the near layer
    // The caller already opened the scope (shared with other passes) and will
    // close it: Render neither opens nor closes it, and only uses begin/end
    // around a refraction copy. The scene copy must already be initialized.
    bool shared = false;
    // Shared with the mesh pass, so one scene copy serves both. Null: nothing
    // else reads the copy, and every refractive emitter takes its own.
    class RefractionCopyTracker *copyTracker = nullptr;
  };

  bool Render(cGraphics::FrameContext *frame, RICmd *cmd, uint32_t frameIndex,
              uint32_t width, uint32_t height, RITexture *target,
              RITextureView *targetView, RITextureView *depthSampleView,
              cFrustum *frustum, float frameTime,
              std::span<iRenderable *> translucents, cWorld *world,
              uint32_t viewportSalt,
              RIProgram::DescriptorBinding *frameBinding,
              const RIProgram::DescriptorBinding &fogBinding,
              const Scope &scope);

  // The frame's cascades, or null when they were not recorded: then
  // AffectedByLightLevel materials draw at full level.
  void SetIndirectLighting(struct StandardRadianceCascadeTargets *gi) { m_rcTargets = gi; }
  // Which lists hold the lights of a cell this frame.
  void SetLightGrid(eStandardLightGrid grid) { m_lightGrid = grid; }

private:
  struct StandardRadianceCascadeTargets *m_rcTargets = nullptr;
  eStandardLightGrid m_lightGrid = eStandardLightGrid_None;
  cGraphics *mpGraphics;
  cResources *mpResources;
  std::shared_ptr<RIProgram> m_program;
  std::shared_ptr<RIProgram> m_refractProgram; // psRefract, BLEND_REFRACT
  bool m_loaded = false;
};
}
