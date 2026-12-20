#pragma once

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
struct RcSoftwareTree;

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
  Image visibility; // RGBA16F x2: diffuse visibility (a = shadowed light present), specular visibility
  Image history[2]; // temporal visibility + view depth, world normal + history length, specular, moments
  Image display;    // final a-trous output the resolve reads (same layout as history)
  // Indirect diffuse denoise (RcFilter.cs.slang rcIndirect*): RGBA16F x2,
  // layer 0 rgb + view depth, layer 1 world normal + history length.
  Image indirectHistory[2]; // half resolution; temporal result; [current] is next frame's history
  Image indirectSpatial[2]; // a-trous ping-pong; [1] is the final image the resolve reads
  Image reservoir[2]; // RG32_UINT temporal light reservoir (RcTypes.h rcReservoirPack)
  uint32_t current = 0;
  std::shared_ptr<RcSoftwareTree> trees[2];
  RISharedPointer<RIBuffer> cache, directions, lights, dispatchArgs;
  RISharedPointer<RIBuffer> rayCount; // rays handed out per base slot (rcPixelRayClaim)
  RISharedPointer<RIBuffer> rayItems;  // one entry per claimed pixel ray (rcPixelRayTrace)
  RISharedPointer<RIBuffer> pixelArgs; // rcPixelRayTrace indirect args + item count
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
  bool cacheValid = false;
  bool historyValid = false;
  cWorld *previousWorld = nullptr;
  uint32_t previousGi = 0;
  bool previousAllCast = false;
  RcConstants constantsSnapshot{};
  bool initialized = false; // images moved into UNORDERED_ACCESS
  RIProgram::DescriptorBinding constants;
  uint64_t recordedFrame = UINT64_MAX;
  // Geometry the frame's shadow rays traced (rcTraceGeometry): the TLAS, or
  // null when the software trees were used. Valid for recordedFrame.
  struct RIAccelStructure *tlas = nullptr;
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
    float minEmitterRadius = 0.01f; // safety floor only: every light now uploads a real sourceRadius >= kLightMinSourceRadius (World.cpp EmitterSourceRadius), so RC visibility uses the same sphere the path tracer hits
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
  // rcTraceGeometry inputs for another pass recorded after Record this
  // frame (gRc + gRtAccel, or gRc + gRcStatic/gRcMoving). False when this
  // frame recorded no RC work. `hardware` says which tracer to compile.
  static bool AppendTraceBindings(cGraphics *graphics, StandardRadianceCascadeTargets *targets,
                                  std::vector<RIProgram::DescriptorBinding> &bindings,
                                  bool &hardware);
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
    uint32_t giQuality = 0;
    cGraphics::FrameContext *context = nullptr;
    cFrustum *frustum = nullptr;
    cWorld *world = nullptr;
    RIProgram::DescriptorBinding frameBinding;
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
                uint32_t x, uint32_t y, RIBuffer *indirect = nullptr);
  void HarvestStats(StandardRadianceCascadeTargets &targets);
  void RecordStats(RICmd *cmd, StandardRadianceCascadeTargets &targets, uint32_t frameIndex,
                   uint32_t slots, uint32_t baseSlots);

  cGraphics *mpGraphics;
  cResources *mpResources;
  Settings m_settings;
  bool m_loaded = false;
  ComputeProgram m_shadow, m_filter, m_spatial, m_shadowRQ;
  ComputeProgram m_indirectTemporal, m_indirectSpatial; // indirect diffuse denoise
  ComputeProgram m_voxelAge; // RcVoxel.h upkeep; the cache is off without it
  ComputeProgram m_age, m_register, m_compact, m_lightGrid, m_deposit, m_depositRQ, m_merge, m_gather;
  ComputeProgram m_pixelClaim, m_pixelTrace, m_pixelTraceRQ;
  ComputeProgram m_probe, m_probeRQ; // gameplay light sensor (RcProbe.cs)
};

} // namespace hpl
