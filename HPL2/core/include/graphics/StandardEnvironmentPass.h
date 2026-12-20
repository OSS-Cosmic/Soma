#pragma once

#include "graphics/RIProgram.h"
#include "graphics/Graphics.h"
#include "graphics/RICommand.h"
#include "graphics/RITexture.h"
#include "graphics/RITextureView.h"
#include "graphics/GlobalManagedSets.h"
#include "math/Frustum.h"
#include "graphics/Renderer.h"
#include "graphics/TemporalCamera.h"
#include <memory>
#include <vector>
#include <span>

namespace hpl {
class cResources;
class cWorld;
class cFogArea;

class cStandardEnvironmentPass {
public:
  cStandardEnvironmentPass(cGraphics *graphics, cResources *resources);
  ~cStandardEnvironmentPass();
  bool LoadData();
  void DestroyData();
  // width/height are the SHADED (render) extent. displayWidth/displayHeight
  // are the presented extent; they differ only when a temporal provider is
  // upscaling, and they drive gPerFrame.materialMipBias. Passing 0 for either
  // (or leaving them out) means "same as render", i.e. no bias.
  bool PrepareFrame(cGraphics::FrameContext *frame, cFrustum *frustum,
                    uint32_t width, uint32_t height, float time, cWorld *world,
                    std::span<cFogArea *> visibleFogAreas,
                    const cColor &clearColor,
                    RIProgram::DescriptorBinding *frameBinding,
                    const hpl::TemporalFrameSnapshot *temporalSnapshot = nullptr,
                    uint32_t displayWidth = 0, uint32_t displayHeight = 0);
  // gFogAreas plus the volumetric fog volumes (VolumetricFog.slang): the
  // ones handed to SetVolumeBindings, or 1x1x1 placeholders.
  void AppendFogBindings(cWorld *world,
                         std::vector<RIProgram::DescriptorBinding> &bindings);

  // Volumetric fog of the next PrepareFrame only (the main view; reflection
  // captures keep the analytic fog). Grid and far plane as recorded by
  // cStandardVolumetricFogPass.
  struct VolumetricFrame {
    bool enabled = false;
    uint32_t grid[3] = {};
    float far = 0.0f;
  };
  void SetNextFrameVolumetric(const VolumetricFrame &frame) { m_nextVolumetric = frame; }
  // This frame's integrated volumes (gVolumetricInscatter/Transmittance);
  // empty binds the placeholders.
  void SetVolumeBindings(std::vector<RIProgram::DescriptorBinding> bindings) {
    m_volumeBindings = std::move(bindings);
  }
  // Moves the placeholder volume into UNORDERED_ACCESS once. Outside any
  // rendering scope; Render calls it too.
  void PrepareVolumePlaceholder(RICmd *cmd);
  bool Render(cGraphics::FrameContext *frame, RICmd *cmd, uint32_t frameIndex,
              uint32_t width, uint32_t height, RITexture *sceneColor,
              RITextureView *sceneColorView, RITextureView *positionView,
              RITextureView *outputView, cWorld *world,
              RIProgram::DescriptorBinding *frameBinding);

private:
  cGraphics *mpGraphics;
  cResources *mpResources;
  std::shared_ptr<RIProgram> m_program;
  RISharedPointer<RIBuffer> m_dummyFog;
  RISharedPointer<RITexture> m_dummyVolume;
  RISharedPointer<RITextureView> m_dummyVolumeView;
  bool m_dummyVolumeReady = false;
  VolumetricFrame m_nextVolumetric;
  std::vector<RIProgram::DescriptorBinding> m_volumeBindings;
  bool m_loaded = false;
};
}
