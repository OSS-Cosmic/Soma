#pragma once

#include "graphics/Graphics.h"
#include "graphics/RIProgram.h"
#include "graphics/RITexture.h"
#include "graphics/RITextureView.h"
#include "scene/Viewport.h"

#include <memory>
#include <vector>

namespace hpl {
class cResources;
class cWorld;
struct StandardRadianceCascadeTargets;

// Froxel volumes of one viewport. Every image lives in UNORDERED_ACCESS
// (simultaneous access) once created, like the radiance-cascade images.
struct StandardVolumetricFogTargets {
  StandardVolumetricFogTargets() = default;
  ~StandardVolumetricFogTargets(); // hands the images to the graphics deferral queue
  StandardVolumetricFogTargets(const StandardVolumetricFogTargets &) = delete;
  StandardVolumetricFogTargets &operator=(const StandardVolumetricFogTargets &) = delete;

  struct Volume {
    RISharedPointer<RITexture> texture;
    RISharedPointer<RITextureView> storage;
    RISharedPointer<RITextureView> sampled;
  };
  uint32_t grid[3] = {};
  Volume scatter[2];    // in-scatter rgb + extinction luminance, ping-pong history
  Volume extinction[2]; // extinction rgb, ping-pong history
  Volume inscatter;     // integrated in-scatter to each slice's far edge
  Volume transmittance; // integrated transmittance to each slice's far edge
  uint32_t current = 0;
  bool initialized = false; // moved into UNORDERED_ACCESS
  bool historyValid = false;
  uint64_t recordedFrame = UINT64_MAX;
  cWorld *world = nullptr;
};

// Physically based single scattering for the Standard renderer's fog
// (soma/slang/Volumetric). Begin() decides, before the frame constants are
// built, whether this frame has a volume; Record() fills it after the
// radiance cascades so shadow rays can use their geometry.
class cStandardVolumetricFogPass {
public:
  // 0 off, 1 low (64 slices, 1 light sample), 2 high (128 slices, 2 samples).
  enum Quality { Off = 0, Low = 1, High = 2 };

  cStandardVolumetricFogPass(cGraphics *graphics, cResources *resources);
  ~cStandardVolumetricFogPass();

  bool LoadData();
  void DestroyData();
  bool IsLoaded() const { return m_loaded; }

  struct Frame {
    bool enabled = false;
    uint32_t grid[3] = {};
    float far = 0.0f; // view depth of the last slice
  };
  // Sizes the viewport's volumes for this frame. `enabled` false keeps the
  // legacy analytic fog (no fog in view, setting off, or creation failed).
  Frame Begin(cViewport::StandardViewportState *state, cWorld *world, int quality,
              bool fogVisible, float zFar);

  // Injects, reprojects and integrates. `rc` may be null or not recorded this
  // frame: lights are then unshadowed. Returns false when nothing was recorded
  // (the frame's consumers then must not read the volume; Begin already told
  // them it is valid, so this only fails on programming errors).
  bool Record(RICmd *cmd, uint32_t frameIndex, cViewport::StandardViewportState *state,
              const Frame &frame, int quality, RIProgram::DescriptorBinding frameBinding,
              cWorld *world, StandardRadianceCascadeTargets *rc, bool reset);

  // Integrated volumes the Standard fog consumers sample (VolumetricFog.slang)
  // when this viewport recorded them this frame; appends nothing otherwise
  // (cStandardEnvironmentPass then binds its placeholders).
  void AppendSampleBindings(cViewport::StandardViewportState *state,
                            std::vector<RIProgram::DescriptorBinding> &bindings) const;

private:
  bool LoadProgram(std::shared_ptr<RIProgram> &out, const char *shader, const char *entry);
  bool CreateVolume(StandardVolumetricFogTargets::Volume &v, uint32_t format, uint32_t w,
                    uint32_t h, uint32_t d, const char *name);
  void Dispatch(RICmd *cmd, uint32_t frameIndex, RIProgram *program, const char *name,
                std::vector<RIProgram::DescriptorBinding> &bindings, uint32_t x, uint32_t y,
                uint32_t z);

  cGraphics *mpGraphics;
  cResources *mpResources;
  std::shared_ptr<RIProgram> m_inject;   // unshadowed
  std::shared_ptr<RIProgram> m_injectRC; // software BVH shadows
  std::shared_ptr<RIProgram> m_injectRQ; // ray-query shadows
  std::shared_ptr<RIProgram> m_integrate;
  bool m_loaded = false;
};
}
