#pragma once

#include "graphics/GraphicsQuality.h"
#include "graphics/Graphics.h"
#include "graphics/RIProgram.h"
#include "graphics/RISharedPointer.h"
#include "graphics/RITypes.h"

#include "RC/RcTypes.h"

#include <memory>
#include <vector>

namespace hpl {
class cResources;
class cWorld;
class cFrustum;

// Probe state, triangle acceleration structures and direct visibility history per viewport.
struct StandardRadianceCascadeTargets {
  StandardRadianceCascadeTargets() = default;
  // Hands the images to the graphics deferral queue: in-flight frames may
  // still read them when the viewport goes away.
  ~StandardRadianceCascadeTargets();
  StandardRadianceCascadeTargets(const StandardRadianceCascadeTargets &) = delete;
  StandardRadianceCascadeTargets &operator=(const StandardRadianceCascadeTargets &) = delete;

  uint32_t width = 0; // screen the cascades were laid out for
  uint32_t height = 0;
  struct Image {
    RISharedPointer<RITexture> texture;
    RISharedPointer<RITextureView> storage;
    RISharedPointer<RITextureView> sampled;
  };
  // RGBA32_UINT, half resolution: light visibility around each block's
  // surface, from the probes (RcSample.slang rcLightLobe). The resolve dims
  // its analytic lights with it.
  Image lightLobe;
  // The lobe through the indirect a-trous passes; the resolve reads [1].
  Image lobeSpatial[2];
  // Indirect diffuse denoise (RcFilter.cs.slang rcIndirect*): RGBA16F x2,
  // layer 0 rgb + view depth, layer 1 world normal + history length.
  Image indirectHistory[2]; // half resolution; temporal result; [current] is next frame's history
  Image indirectSpatial[2]; // a-trous ping-pong; [1] is the final image the resolve reads
  // Per-pixel traced light visibility (RcDirect.cs.slang), full resolution.
  // R32_UINT: the pixel's two light indices and this frame's ray answers;
  // [current] is next frame's history.
  Image directIds[2];
  // Two layers each: 0 the lights with a slot, 1 the ray the other lights share.
  Image directHistory[2]; // RGBA16F temporal result per light
  Image directMeta[2];    // RGBA16F view depth + history lengths
  Image directSpatial[2]; // RGBA8 a-trous ping-pong; [1] is what the resolve reads
  Image directShare;      // RGBA8 rcDirectShare of the two local lights, this frame
  bool directValid = false; // directSpatial[1] and directIds[current] were written last Record
  uint32_t current = 0;
  RISharedPointer<RIBuffer> cache, directions, dispatchArgs;
  // Rays handed out per base slot (rcPixelRayClaim), then the work lists
  // dispatchArgs measures (RcTypes.h "Work lists of a frame").
  RISharedPointer<RIBuffer> rayCount;
  RISharedPointer<RIBuffer> rayItems;  // one entry per claimed pixel ray (rcPixelRayTrace)
  RISharedPointer<RIBuffer> pixelArgs; // rcPixelRayTrace indirect args + item count
  RISharedPointer<RIBuffer> directItems; // one entry per pixel with light rays this frame (rcDirectRays)
  RISharedPointer<RIBuffer> directArgs;  // rcDirectRays indirect args + item count
  uint32_t directItemPixels = 0;         // pixels directItems was sized for
  RISharedPointer<RIBuffer> voxels;   // static-surface radiance cache (RC/RcVoxel.h)
  uint32_t allocatedCascades = 0;
  uint32_t allocatedBaseSlots = 0;
  // Probe-table statistics (active, failed inserts, light-list overflow, rays),
  // copied each frame into a host-visible ring and read once the graphics
  // timeline has passed that frame, so no frame waits on the GPU.
  struct StatsSlot {
    RISharedPointer<RIBuffer> buffer;
    uint64_t timeline = 0; // 0: nothing in flight
  };
  StatsSlot stats[RI_NUMBER_FRAMES_FLIGHT];
  uint32_t lastStats[4] = {};
  bool warnedFailed = false;
  bool warnedLights = false;
  bool cacheValid = false; // the last Record filled the cache, its light lists included
  bool historyValid = false;
  cWorld *previousWorld = nullptr;
  uint32_t previousGi = 0;
  bool previousAllCast = false;
  RcConstants constantsSnapshot{};
  bool initialized = false; // images moved into UNORDERED_ACCESS
  RIProgram::DescriptorBinding constants;
  uint64_t recordedFrame = UINT64_MAX;
  // RcConstants::tick: updates of this cache, not frames. An in-game camera
  // renders only every few frames, and its probes age by its own renders.
  uint32_t tick = 0;
};

// Sparse world-space indirect illumination and optional direct triangle shadows.
class cStandardRadianceCascades {
public:
  struct Settings {
    uint32_t cascadeCount = 5;
    uint32_t pixelStride = 4; // G-buffer subsampling for registration
    uint32_t rays = 8;        // per active base probe
    uint32_t baseSlots = kRcMaxBaseSlots; // cascade-0 hash slots, power of two
    float baseInterval = 0.08f;
    float screenThickness = 0.15f;  // assumed depth-buffer thickness, world units
  };

  // Indirect lighting presets: 0 low, 1 medium, 2 high.
  static Settings SettingsForQuality(int quality);

  cStandardRadianceCascades(cGraphics *graphics, cResources *resources);
  ~cStandardRadianceCascades();
  cStandardRadianceCascades(const cStandardRadianceCascades &) = delete;
  cStandardRadianceCascades &operator=(const cStandardRadianceCascades &) = delete;

  bool LoadData();
  bool WantsTlas() const;
  static bool AppendSampleBindings(cGraphics *graphics, StandardRadianceCascadeTargets *targets,
                                   std::vector<RIProgram::DescriptorBinding> &bindings);
  void DestroyData();
  bool IsLoaded() const { return m_loaded; }

  void SetSettings(const Settings &settings);
  const Settings &GetSettings() const { return m_settings; }

  struct Inputs {
    RITextureView *position = nullptr; // world position, w <= 0: no surface
    RITextureView *normal = nullptr;   // geometric view-space normal
    RITextureView *surface = nullptr;
    RITextureView *shadingNormal = nullptr; // view-space shading normal, w = uv footprint
    RITextureView *velocity = nullptr;
    bool reset = false;
    cGraphics::FrameContext *context = nullptr;
    cFrustum *frustum = nullptr;
    cWorld *world = nullptr;
    RIProgram::DescriptorBinding frameBinding;
    cGraphicsQuality quality; // this view's, after its cap
    bool gameplayProbes = true; // evaluate cLightProbeQuery with this view
  };

  // Records trace, merge and gather for one viewport. Returns false (nothing
  // usable recorded) when not loaded or the targets could not be allocated;
  // the resolve then falls back to unshadowed analytic lights.
  bool Record(RICmd *cmd, uint32_t frameIndex, StandardRadianceCascadeTargets &targets, uint32_t width,
              uint32_t height, const Inputs &inputs);

  // Opaque resolve reads probe irradiance, visibility and constants.
  void AppendResolveBindings(StandardRadianceCascadeTargets &targets,
                             std::vector<RIProgram::DescriptorBinding> &bindings) const;

private:
  struct ComputeProgram {
    std::shared_ptr<RIProgram> program;
    const char *name = nullptr;
  };

  bool LoadProgram(ComputeProgram &out, const char *shader, const char *entry);
  bool EnsureTargets(StandardRadianceCascadeTargets &targets, uint32_t width, uint32_t height);
  bool CreateImage(StandardRadianceCascadeTargets::Image &image, uint32_t format, uint32_t width,
                   uint32_t height, uint32_t layers, const char *debugName);
  void ReleaseTargets(StandardRadianceCascadeTargets &targets);
  void Dispatch(RICmd *cmd, uint32_t frameIndex, ComputeProgram &program,
                std::vector<RIProgram::DescriptorBinding> &bindings, const void *push, size_t pushSize,
                uint32_t x, uint32_t y, RIBuffer *indirect = nullptr, uint64_t indirectOffset = 0);
  void HarvestStats(StandardRadianceCascadeTargets &targets);
  void RecordStats(RICmd *cmd, StandardRadianceCascadeTargets &targets, uint32_t frameIndex,
                   uint32_t slots, uint32_t baseSlots);

  cGraphics *mpGraphics;
  cResources *mpResources;
  Settings m_settings;
  bool m_loaded = false;
  ComputeProgram m_indirectTemporal, m_indirectSpatial; // indirect diffuse denoise
  ComputeProgram m_voxelAge; // RcVoxel.h upkeep; the cache is off without it
  ComputeProgram m_age, m_register, m_compact, m_lightGrid, m_deposit, m_merge, m_gather;
  ComputeProgram m_pixelClaim, m_pixelTrace;
  ComputeProgram m_directTrace, m_directRays, m_directTemporal, m_directSpatial; // RcDirect.cs; optional
  // Gameplay light sensor (RcProbe.cs); the direct pair runs without a cascade cache.
  ComputeProgram m_probe, m_probeDirect;
};

} // namespace hpl
