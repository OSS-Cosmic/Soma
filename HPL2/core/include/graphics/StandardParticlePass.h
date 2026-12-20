#pragma once

#include "graphics/RIProgram.h"
#include "graphics/Graphics.h"
#include "graphics/RITexture.h"
#include "graphics/RITextureView.h"
#include "graphics/StandardLightData.h"
#include <functional>
#include <memory>
#include <span>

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
  };

  bool Render(cGraphics::FrameContext *frame, RICmd *cmd, uint32_t frameIndex,
              uint32_t width, uint32_t height, RITexture *target,
              RITextureView *targetView, RITextureView *depthSampleView,
              cFrustum *frustum, float frameTime,
              std::span<iRenderable *> translucents, cWorld *world,
              uint32_t viewportSalt,
              RIProgram::DescriptorBinding *frameBinding,
              std::span<const RIProgram::DescriptorBinding> fogBindings,
              const Scope &scope);

private:
  cGraphics *mpGraphics;
  cResources *mpResources;
  std::shared_ptr<RIProgram> m_program;
  bool m_loaded = false;
};
}
