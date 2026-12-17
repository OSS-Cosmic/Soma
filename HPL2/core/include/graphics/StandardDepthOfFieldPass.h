#pragma once

#include "graphics/Graphics.h"
#include "graphics/RIProgram.h"
#include "graphics/RITexture.h"
#include "graphics/RITextureView.h"
#include "scene/Viewport.h"

#include <memory>

namespace hpl {
class cResources;
class cFrustum;
class cWorld;

// SOMA (HPL3) script-driven depth of field (cWorld::SetDepthOfField*).
//
// Retail runs it in the deferred renderer on the HDR scene after the opaque
// pass, before translucents and tone mapping (cRendererDeferred::RenderDOF):
// a circle-of-confusion pass, then a separable 16-tap gather blur. Here the
// three passes are compute dispatches into two scratch targets the pass owns,
// and the result is copied back over the scene. See Standard.dof.cs.slang.
class cStandardDepthOfFieldPass {
public:
  cStandardDepthOfFieldPass(cGraphics *graphics, cResources *resources);
  ~cStandardDepthOfFieldPass();

  bool LoadData();
  void DestroyData();
  bool IsLoaded() const { return m_loaded && m_coc && m_blur; }

  // Records the effect when the world has depth of field active. The scene
  // and depth must be in SHADER_RESOURCE (fragment stage) and are left there.
  // Returns false without recording when the effect is off or unavailable.
  bool Render(RICmd *cmd, uint32_t frameIndex, cViewport::StandardViewportState *state,
              uint32_t image, cFrustum *frustum, cWorld *world);

private:
  bool EnsureTargets(uint32_t width, uint32_t height);
  void DeferTargets();

  cGraphics *mpGraphics;
  cResources *mpResources;
  std::shared_ptr<RIProgram> m_coc;
  std::shared_ptr<RIProgram> m_blur;
  // Scratch targets. Every texel is rewritten each use, and the queue orders
  // frames, so one pair serves all swapchain images.
  RISharedPointer<RITexture> m_target[2];
  RISharedPointer<RITextureView> m_targetView[2];
  uint32_t m_width = 0;
  uint32_t m_height = 0;
  bool m_loaded = false;
};
} // namespace hpl
