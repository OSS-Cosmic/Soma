#include "graphics/StandardRadianceCascades.h"
#include "engine/Interface.h"
#include "engine/Settings.h"

#include "graphics/GlobalManagedSets.h"
#include "graphics/RIBarrier.h"
#include "graphics/RIDescriptor.h"
#include "graphics/RIFormat.h"
#include "graphics/RIGpuProfiler.h"
#include "graphics/WorldLightBindings.h"
#include "resources/Resources.h"
#include "scene/World.h"

#include "graphics/GraphicUtils.h"
#include "graphics/LightProbeQuery.h"
#include "graphics/Material.h"
#include "graphics/RIResourceUploader.h"
#include "graphics/Renderable.h"
#include "graphics/VertexBuffer.h"
#include "math/Math.h"
#include "scene/RenderableSet.h"
#include "system/LowLevelSystem.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>

#include <tracy/Tracy.hpp>

namespace hpl {
static_assert(sizeof(RcConstants) == 112, "RcConstants layout changed");

namespace {

void DeferProgram(cGraphics *graphics, std::shared_ptr<RIProgram> &program) {
  auto old = std::move(program);
  if (old && graphics)
    graphics->graphicsDefer.push(std::function<void()>(
        [old = std::move(old), device = &graphics->device]() mutable {
          old->dispose(device);
        }));
}

uint32_t GroupCount(uint32_t n) {
  return (n + kRcGroupSize - 1u) / kRcGroupSize;
}
// Indirect images are half resolution (RcFilter.cs.slang rcHalfSize).
uint32_t HalfSize(uint32_t n) { return (n + 1u) / 2u; }

} // namespace

StandardRadianceCascadeTargets::~StandardRadianceCascadeTargets() {
  cGraphics *graphics = Interface<cGraphics>::Get();
  if (!graphics)
    return;
  for (Image *image :
       {&lightLobe, &lobeSpatial[0], &lobeSpatial[1], &indirectHistory[0],
        &indirectHistory[1], &indirectSpatial[0], &indirectSpatial[1],
        &directIds[0], &directIds[1], &directHistory[0], &directHistory[1],
        &directMeta[0], &directMeta[1], &directSpatial[0], &directSpatial[1],
        &directShare}) {
    if (!image->storage.isEmpty())
      graphics->graphicsDefer.push(image->storage);
    if (!image->sampled.isEmpty())
      graphics->graphicsDefer.push(image->sampled);
    if (!image->texture.isEmpty())
      graphics->graphicsDefer.push(image->texture);
  }
}

cStandardRadianceCascades::cStandardRadianceCascades(cGraphics *graphics,
                                                     cResources *resources)
    : mpGraphics(graphics), mpResources(resources) {}

cStandardRadianceCascades::~cStandardRadianceCascades() { DestroyData(); }

cStandardRadianceCascades::Settings
cStandardRadianceCascades::SettingsForQuality(int quality) {
  Settings s;
  static_cast<RadianceCascadeQuality &>(s) = RadianceCascadeQualityFor(quality);
  return s;
}

void cStandardRadianceCascades::SetSettings(const Settings &settings) {
  Settings s = settings;
  s.cascadeCount = std::clamp<uint32_t>(s.cascadeCount, 1u, kRcMaxCascades);
  s.pixelStride = std::clamp(s.pixelStride, 2u, 16u);
  s.rays = std::clamp(s.rays, 1u, kRcMaxRays);
  s.baseSlots = std::clamp(s.baseSlots, kRcMinBaseSlots, kRcMaxBaseSlots);
  while (s.baseSlots & (s.baseSlots - 1u)) // the table masks with slots - 1
    s.baseSlots &= s.baseSlots - 1u;
  s.baseInterval = std::max(s.baseInterval, 1.0e-3f);
  s.screenThickness = std::max(s.screenThickness, 1.0e-3f);
  m_settings = s;
}

bool cStandardRadianceCascades::LoadProgram(ComputeProgram &out,
                                            const char *shader,
                                            const char *entry) {
  auto bin =
      RIProgram::loadShaderStage(mpResources->GetFileSearcher(), shader, entry);
  if (bin.empty())
    return false;
  const RIBindlessLayout external[] = {
      mpGraphics->globalset->m_bindlessSet.layout()};
  auto program = std::make_shared<RIProgram>();
  std::array<RIProgram::ModuleStage, 1> stages = {
      RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_COMPUTE, bin, entry}};
  program->initialize(&mpGraphics->device, stages, external, shader);
  DeferProgram(mpGraphics, out.program);
  out.program = std::move(program);
  out.name = entry;
  return true;
}

bool cStandardRadianceCascades::WantsTlas() const {
  // Every RC ray is an inline ray query against the world's TLAS.
  return m_loaded;
}

bool cStandardRadianceCascades::AppendSampleBindings(
    cGraphics *graphics, StandardRadianceCascadeTargets *targets,
    std::vector<RIProgram::DescriptorBinding> &bindings) {
  const bool enabled =
      targets && targets->cacheValid && !targets->directions.isEmpty();
  RISharedPointer<RIBuffer> cache, directions;
  if (enabled) {
    cache = targets->cache;
    directions = targets->directions;
  } else {
    // Every material pipeline reflects the probe buffers, even with GI off.
    const auto dummy = [&](uint64_t bytes) {
      RISharedPointer<RIBuffer> b(
          &graphics->device,
          RIBuffer::create(&graphics->device,
                           {bytes, RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE,
                            RI_MEMORY_DEVICE, 0}));
      if (!b.isEmpty())
        graphics->graphicsDefer.push(b);
      return b;
    };
    cache = dummy(16);
    directions = dummy(32);
    if (cache.isEmpty() || directions.isEmpty())
      return false;
  }
  if (targets)
    bindings.push_back(targets->constants);
  else {
    RcConstants disabled{};
    bindings.emplace_back("gRc", RIDescriptor(), 0, false);
    graphics->UpdateFrameUBO(&bindings.back().descriptor, &disabled,
                             sizeof(disabled));
  }
  const RcConstants &k = targets ? targets->constantsSnapshot : RcConstants{};
  const uint32_t bytes =
      enabled ? 4u * rcCacheWords(k.slots, k.baseSlots) : 16u;
  const uint32_t directionBytes =
      enabled ? 32u * rcDirectionStart(k.cascadeCount, k.baseSlots) : 32u;
  bindings.emplace_back(
      "gRcCache", RIDescriptor::storageBuffer(&graphics->device, cache.Get(), 0,
                                              bytes, 4, false, true));
  bindings.emplace_back(
      "gRcDirections",
      RIDescriptor::storageBuffer(&graphics->device, directions.Get(), 0,
                                  directionBytes, 16, false, true));
  return true;
}

bool cStandardRadianceCascades::LoadData() {
  if (m_loaded)
    return true;
  if (!mpGraphics || !mpResources || !mpGraphics->globalset)
    return false;
  // RC traces the TLAS only: local lights are taken from their emitter
  // instances there. Without ray query the renderer keeps its plain resolve.
  if (!mpGraphics->device.rayQueryEnabled)
    return false;
  m_loaded =
      LoadProgram(m_indirectTemporal, "RcFilter.cs", "rcIndirectTemporal") &&
      LoadProgram(m_indirectSpatial, "RcFilter.cs", "rcIndirectSpatial");
  if (m_loaded) {
    LoadProgram(m_age, "RcPrepare.cs", "rcAge");
    LoadProgram(m_voxelAge, "RcPrepare.cs", "rcVoxelAge");
    LoadProgram(m_register, "RcPrepare.cs", "rcRegisterProbes");
    LoadProgram(m_compact, "RcPrepare.cs", "rcCompact");
    LoadProgram(m_lightGrid, "RcPrepare.cs", "rcLightGrid");
    LoadProgram(m_deposit, "RcSplit.cs", "rcDepositRays");
    LoadProgram(m_pixelClaim, "RcSplit.cs", "rcPixelRayClaim");
    LoadProgram(m_pixelTrace, "RcSplit.cs", "rcPixelRayTrace");
    LoadProgram(m_probe, "RcProbe.cs", "rcProbe");
    LoadProgram(m_probeDirect, "RcProbeDirect.cs", "rcProbeDirect");
    LoadProgram(m_merge, "RcResolve.cs", "rcMergeProbes");
    LoadProgram(m_gather, "RcGather.cs", "rcGather");
    // Optional: without them every light takes the probes' visibility.
    LoadProgram(m_directTrace, "RcDirect.cs", "rcDirectTrace");
    LoadProgram(m_directRays, "RcDirect.cs", "rcDirectRays");
    LoadProgram(m_directTemporal, "RcDirect.cs", "rcDirectTemporal");
    LoadProgram(m_directSpatial, "RcDirect.cs", "rcDirectSpatial");
  } else {
    DestroyData();
  }
  return m_loaded;
}

void cStandardRadianceCascades::DestroyData() {
  for (ComputeProgram *p :
       {&m_gather, &m_indirectTemporal, &m_indirectSpatial, &m_voxelAge, &m_age,
        &m_register, &m_compact, &m_lightGrid, &m_deposit, &m_merge,
        &m_pixelClaim, &m_pixelTrace, &m_probe, &m_probeDirect, &m_directTrace,
        &m_directRays, &m_directTemporal, &m_directSpatial})
    DeferProgram(mpGraphics, p->program);
  m_loaded = false;
}

bool cStandardRadianceCascades::CreateImage(
    StandardRadianceCascadeTargets::Image &image, uint32_t format,
    uint32_t width, uint32_t height, uint32_t layers, const char *debugName) {
  RITextureDesc td{};
  td.type = RI_TEXTURE_2D;
  td.format = format;
  td.width = width;
  td.height = height;
  td.depth = 1;
  td.layerNum = layers;
  td.mipNum = 1;
  td.sampleCount = 1;
  // Written and read by compute, read by the resolve's fragment shader, while
  // held in UNORDERED_ACCESS for its whole life.
  td.usage = RI_USAGE_SHADER_RESOURCE | RI_USAGE_SHADER_RESOURCE_STORAGE |
             RI_USAGE_SIMULTANEOUS_ACCESS;
  RITexture created = RITexture::create(&mpGraphics->device, td);
  if (created.isEmpty())
    return false;
  image.texture = RISharedPointer<RITexture>(&mpGraphics->device, created);
  image.texture->setDebugObjectName(&mpGraphics->device, debugName);

  const bool array = layers > 1;
  RITextureViewDesc vd{};
  vd.format = format;
  vd.mipNum = 1;
  vd.layerNum = layers;
  vd.viewType = array ? RI_VIEWTYPE_SHADER_RESOURCE_STORAGE_2D_ARRAY
                      : RI_VIEWTYPE_SHADER_RESOURCE_STORAGE_2D;
  RITextureView storage =
      RITextureView::create(&mpGraphics->device, image.texture.Get(), vd);
  vd.viewType = array ? RI_VIEWTYPE_SHADER_RESOURCE_2D_ARRAY
                      : RI_VIEWTYPE_SHADER_RESOURCE_2D;
  RITextureView sampled =
      RITextureView::create(&mpGraphics->device, image.texture.Get(), vd);
  if (storage.isEmpty() || sampled.isEmpty())
    return false;
  image.storage = RISharedPointer<RITextureView>(&mpGraphics->device, storage);
  image.sampled = RISharedPointer<RITextureView>(&mpGraphics->device, sampled);
  return true;
}

void cStandardRadianceCascades::ReleaseTargets(
    StandardRadianceCascadeTargets &targets) {
  for (auto *image :
       {&targets.lightLobe, &targets.lobeSpatial[0], &targets.lobeSpatial[1],
        &targets.indirectHistory[0], &targets.indirectHistory[1],
        &targets.indirectSpatial[0], &targets.indirectSpatial[1],
        &targets.directIds[0], &targets.directIds[1], &targets.directHistory[0],
        &targets.directHistory[1], &targets.directMeta[0],
        &targets.directMeta[1], &targets.directSpatial[0],
        &targets.directSpatial[1], &targets.directShare}) {
    if (mpGraphics) {
      if (!image->storage.isEmpty())
        mpGraphics->graphicsDefer.push(image->storage);
      if (!image->sampled.isEmpty())
        mpGraphics->graphicsDefer.push(image->sampled);
      if (!image->texture.isEmpty())
        mpGraphics->graphicsDefer.push(image->texture);
    }
    *image = {};
  }
  targets.cacheValid = false;
  targets.historyValid = false;
  targets.directValid = false;
  targets.width = targets.height = 0;
  targets.initialized = false;
}

bool cStandardRadianceCascades::EnsureTargets(
    StandardRadianceCascadeTargets &targets, uint32_t width, uint32_t height) {
  if (targets.width == width && targets.height == height &&
      !targets.lightLobe.texture.isEmpty())
    return true;
  ReleaseTargets(targets);
  // Light visibility lobe: half resolution, one packed texel (RcTypes.h
  // rcLobeBin).
  if (!CreateImage(targets.lightLobe, RI_FORMAT_RGBA32_UINT, HalfSize(width),
                   HalfSize(height), 1, "RC.lightLobe") ||
      !CreateImage(targets.lobeSpatial[0], RI_FORMAT_RGBA32_UINT,
                   HalfSize(width), HalfSize(height), 1, "RC.lobeSpatial0") ||
      !CreateImage(targets.lobeSpatial[1], RI_FORMAT_RGBA32_UINT,
                   HalfSize(width), HalfSize(height), 1, "RC.lobeSpatial1") ||
      // Indirect diffuse + specular: half resolution, three layers
      // (RcFilter.cs.slang).
      !CreateImage(targets.indirectHistory[0], RI_FORMAT_RGBA16_SFLOAT,
                   HalfSize(width), HalfSize(height), 3,
                   "RC.indirectHistory0") ||
      !CreateImage(targets.indirectHistory[1], RI_FORMAT_RGBA16_SFLOAT,
                   HalfSize(width), HalfSize(height), 3,
                   "RC.indirectHistory1") ||
      !CreateImage(targets.indirectSpatial[0], RI_FORMAT_RGBA16_SFLOAT,
                   HalfSize(width), HalfSize(height), 3,
                   "RC.indirectSpatial0") ||
      !CreateImage(targets.indirectSpatial[1], RI_FORMAT_RGBA16_SFLOAT,
                   HalfSize(width), HalfSize(height), 3,
                   "RC.indirectSpatial1") ||
      // Per-pixel traced light visibility: full resolution (RcDirect.cs.slang).
      // Two layers: the lights with a slot, then the ray the others share.
      !CreateImage(targets.directIds[0], RI_FORMAT_R32_UINT, width, height, 1,
                   "RC.directIds0") ||
      !CreateImage(targets.directIds[1], RI_FORMAT_R32_UINT, width, height, 1,
                   "RC.directIds1") ||
      !CreateImage(targets.directHistory[0], RI_FORMAT_RGBA16_SFLOAT, width,
                   height, 2, "RC.directHistory0") ||
      !CreateImage(targets.directHistory[1], RI_FORMAT_RGBA16_SFLOAT, width,
                   height, 2, "RC.directHistory1") ||
      !CreateImage(targets.directMeta[0], RI_FORMAT_RGBA16_SFLOAT, width,
                   height, 2, "RC.directMeta0") ||
      !CreateImage(targets.directMeta[1], RI_FORMAT_RGBA16_SFLOAT, width,
                   height, 2, "RC.directMeta1") ||
      !CreateImage(targets.directSpatial[0], RI_FORMAT_RGBA8_UNORM, width,
                   height, 2, "RC.directSpatial0") ||
      !CreateImage(targets.directSpatial[1], RI_FORMAT_RGBA8_UNORM, width,
                   height, 2, "RC.directSpatial1") ||
      !CreateImage(targets.directShare, RI_FORMAT_RGBA8_UNORM, width, height, 1,
                   "RC.directShare")) {
    ReleaseTargets(targets);
    return false;
  }
  targets.width = width;
  targets.height = height;
  targets.initialized = false;
  return true;
}

void cStandardRadianceCascades::Dispatch(
    RICmd *cmd, uint32_t frameIndex, ComputeProgram &program,
    std::vector<RIProgram::DescriptorBinding> &bindings, const void *push,
    size_t pushSize, uint32_t x, uint32_t y, RIBuffer *indirect,
    uint64_t indirectOffset) {
  if (!program.program || x == 0 || y == 0)
    return;
  ZoneScopedN("RC::Dispatch");
  program.program->bindComputePipeline(
      &mpGraphics->device, cmd, hash_u32(HASH_INITIAL_VALUE, 0u), program.name);
  program.program->bindBindlessDescriptorSet(
      cmd, &mpGraphics->globalset->m_bindlessSet, 0,
      VK_PIPELINE_BIND_POINT_COMPUTE);
  program.program->bindDescriptors(&mpGraphics->device, cmd, frameIndex,
                                   bindings.data(), bindings.size(),
                                   VK_PIPELINE_BIND_POINT_COMPUTE);
  if (push && pushSize)
    cmd->vk_d3d12_setPushConstants(&mpGraphics->device, *program.program, 0,
                                   static_cast<uint32_t>(pushSize), push);
  if (indirect)
    cmd->dispatchIndirect(&mpGraphics->device, indirect, indirectOffset);
  else
    cmd->dispatch(&mpGraphics->device, x, y, 1);
}

bool cStandardRadianceCascades::Record(RICmd *cmd, uint32_t frameIndex,
                                       StandardRadianceCascadeTargets &targets,
                                       uint32_t width, uint32_t height,
                                       const Inputs &inputs) {
  ZoneScopedN("cStandardRadianceCascades::Record");
  if (!m_loaded || !cmd || width == 0 || height == 0 || !inputs.position ||
      !inputs.normal || !inputs.surface || !inputs.velocity || !inputs.world)
    return false;
  if (!EnsureTargets(targets, width, height))
    return false;
  const cGraphicsQuality &quality = inputs.quality;

  RIDevice *dev = &mpGraphics->device;
  {
    ZoneScopedN("RC::HarvestStats");
    HarvestStats(targets);
  }
  if (!targets.initialized) {
    for (auto *image :
         {&targets.lightLobe, &targets.lobeSpatial[0], &targets.lobeSpatial[1],
          &targets.indirectHistory[0], &targets.indirectHistory[1],
          &targets.indirectSpatial[0], &targets.indirectSpatial[1],
          &targets.directIds[0], &targets.directIds[1],
          &targets.directHistory[0], &targets.directHistory[1],
          &targets.directMeta[0], &targets.directMeta[1],
          &targets.directSpatial[0], &targets.directSpatial[1],
          &targets.directShare})
      cmd->vk_d3d12_textureBarrier(
          RITextureBarrier(image->texture.Get(), RI_RESOURCE_STATE_UNDEFINED,
                           RI_RESOURCE_STATE_UNORDERED_ACCESS, RI_STAGE_NONE,
                           RI_STAGE_COMPUTE | RI_STAGE_FRAGMENT));
    targets.initialized = true;
  }

  RcConstants constants{};
  constants.rays = m_settings.rays;
  // Registration indices share a 20-bit field with the representative hash.
  constants.pixelStride =
      rcFitStride(width, height, m_settings.pixelStride, m_settings.baseSlots);
  // HPL_RC_SECONDARY=0 drops the multi-bounce feedback (diagnostic: compares
  // RC at a single bounce against the path tracer's fixed depth).
  static const bool kSecondaryAllowed = [] {
    const char *env = std::getenv("HPL_RC_SECONDARY");
    return !(env && env[0] == '0');
  }();
  constants.secondary =
      (kSecondaryAllowed && quality.globalIllumination >= 2) ? 1u : 0u;
  constants.baseSlots = m_settings.baseSlots;
  constants.slots = rcSlotStart(m_settings.cascadeCount, constants.baseSlots);
  constants.cascadeCount = m_settings.cascadeCount;
  constants.screenWidth = width;
  constants.screenHeight = height;
  // The probes carry the shadows of direct light, so they run at every GI
  // quality; quality 0 only leaves their bounce light out of the image.
  const bool wantSplit = true;
  auto *tlas = WantsTlas() && inputs.world->NeedsTlas()
                   ? inputs.world->GetTlas()
                   : nullptr;
  // Not built yet (the frame RC was enabled): the plain resolve lights it.
  if (!tlas)
    return false;
  constants.tick = targets.tick++;
  constants.geometry = uint4(0, 0, 0, 0);
  constants.baseInterval = m_settings.baseInterval;
  constants.screenThickness = m_settings.screenThickness;
  static const uint32_t debug = [] {
    return rcParseDebugView(std::getenv("HPL_RC_DEBUG"));
  }();
  constants.shadowDebug = debug;
  // HPL_RC_EMISSION=0: probe hits ignore emissive surfaces (diagnostic).
  static const uint32_t emission = [] {
    const char *v = std::getenv("HPL_RC_EMISSION");
    return (v && v[0] == '0' && v[1] == '\0') ? 0u : 1u;
  }();
  constants.emissionEnabled = emission;
  // HPL_RC_VOXEL=0: bounce hits always shade, no static-surface cache (A/B).
  static const bool kVoxelAllowed = [] {
    const char *v = std::getenv("HPL_RC_VOXEL");
    return !(v && v[0] == '0');
  }();
  // HPL_RC_ADAPTIVE=0: every probe keeps its full ray budget (A/B).
  static const uint32_t adaptive = [] {
    const char *v = std::getenv("HPL_RC_ADAPTIVE");
    return (v && v[0] == '0') ? 0u : 1u;
  }();
  constants.adaptive = adaptive;
  const cColor skyLight = inputs.world->GetSkyBoxLightScale();
  constants.skyLightR = skyLight.r;
  constants.skyLightG = skyLight.g;
  constants.skyLightB = skyLight.b;
  const bool reuse =
      !inputs.reset && targets.constantsSnapshot.screenWidth == width &&
      targets.constantsSnapshot.screenHeight == height &&
      targets.previousWorld == inputs.world &&
      targets.previousGi == quality.globalIllumination &&
      targets.constantsSnapshot.baseInterval == constants.baseInterval &&
      targets.constantsSnapshot.baseSlots == constants.baseSlots &&
      targets.constantsSnapshot.cascadeCount == constants.cascadeCount &&
      targets.constantsSnapshot.screenThickness == constants.screenThickness &&
      rcReuseGap(targets.recordedFrame, mpGraphics->frameIndex);
  auto &deposit = m_deposit;
  auto &pixelTrace = m_pixelTrace;
  bool split = wantSplit && m_age.program && m_register.program &&
               m_compact.program && m_lightGrid.program && deposit.program &&
               m_pixelClaim.program && pixelTrace.program && m_merge.program &&
               m_gather.program;
  const uint32_t cacheBytes =
      4u * rcCacheWords(constants.slots, constants.baseSlots);
  const uint32_t directionBytes =
      32u * rcDirectionStart(constants.cascadeCount, constants.baseSlots);
  const bool useIndirect = !RIIsTargetSelected(RI_DEVICE_API_D3D12);
  const uint32_t rayCountBytes = 4u * rcRayCountWords(constants.baseSlots);
  const uint32_t listArgsBytes = 4u * rcListArgs(kRcLists);
  // One 8-byte item per claimed pixel ray; a base probe claims at most
  // kRcMaxRays.
  const uint32_t rayItemBytes = 8u * constants.baseSlots * kRcMaxRays;
  if (split) {
    if (targets.allocatedCascades != constants.cascadeCount ||
        targets.allocatedBaseSlots != constants.baseSlots) {
      targets.cache = {};
      targets.directions = {};
      targets.rayCount = {};
      targets.rayItems = {};
      targets.allocatedCascades = constants.cascadeCount;
      targets.allocatedBaseSlots = constants.baseSlots;
      targets.cacheValid = false;
    }
    auto ensure = [&](RISharedPointer<RIBuffer> &buffer, uint32_t bytes,
                      uint32_t extra = 0) {
      if (dev->physicalAdapter.storageBufferMaxRange &&
          bytes > dev->physicalAdapter.storageBufferMaxRange)
        return false;
      if (buffer.isEmpty())
        buffer = RISharedPointer<RIBuffer>(
            dev,
            RIBuffer::create(
                dev, {bytes, RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE | extra,
                      RI_MEMORY_DEVICE, 0}));
      if (buffer.isEmpty())
        return false;
      mpGraphics->graphicsDefer.push(buffer);
      return true;
    };
    split = ensure(targets.cache, cacheBytes, RI_BUFFER_USAGE_TRANSFER_SRC) &&
            ensure(targets.directions, directionBytes) &&
            ensure(targets.rayCount, rayCountBytes) &&
            ensure(targets.rayItems, rayItemBytes) &&
            ensure(targets.pixelArgs, 16,
                   useIndirect ? RI_BUFFER_USAGE_INDIRECT : 0) &&
            ensure(targets.dispatchArgs, listArgsBytes,
                   useIndirect ? RI_BUFFER_USAGE_INDIRECT : 0);
    // One 8-byte item per pixel at most. Bound to every split pass (rcAge
    // resets the args), used by the direct passes.
    if (targets.directItemPixels != width * height) {
      targets.directItems = {};
      targets.directItemPixels = width * height;
    }
    split = split && ensure(targets.directItems, 8u * width * height) &&
            ensure(targets.directArgs, 16,
                   useIndirect ? RI_BUFFER_USAGE_INDIRECT : 0);
    // Always bound (the split shaders reflect it); used only when enabled.
    // A fresh buffer holds garbage: run the reset path (geometry.w = 0) once.
    const bool newVoxels = targets.voxels.isEmpty();
    split =
        split && ensure(targets.voxels, 4u * kRcVoxelEntries * kRcVoxelWords);
    constants.voxelCache =
        split && kVoxelAllowed && m_voxelAge.program ? 1u : 0u;
    if (newVoxels)
      targets.cacheValid = false;
  }
  // The traced shadows setting; the environment switches can only take away.
  const TracedShadowPasses shadowPasses =
      TracedShadowPassesFor(quality.tracedShadows);
  // HPL_RC_DIRECT=0: every light takes the probes' visibility (A/B).
  static const bool kDirectAllowed = [] {
    const char *v = std::getenv("HPL_RC_DIRECT");
    return !(v && v[0] == '0');
  }();
  const bool direct = split && kDirectAllowed && shadowPasses.rays &&
                      m_directTrace.program && m_directRays.program &&
                      m_directTemporal.program && m_directSpatial.program;
  constants.directEnabled = direct ? 1u : 0u;
  // HPL_RC_DIRECT_REST=0: only the two strongest local lights of a pixel are
  // traced; the others take the probes' visibility (A/B).
  static const bool kDirectRestAllowed = [] {
    const char *v = std::getenv("HPL_RC_DIRECT_REST");
    return !(v && v[0] == '0');
  }();
  constants.directRestEnabled =
      direct && kDirectRestAllowed && shadowPasses.sharedRay ? 1u : 0u;
  // The traced history is read with [current ^ 1] below: valid only when the
  // last Record wrote it.
  const bool directHistory = direct && reuse && targets.directValid;
  // HPL_RC_DIRECT_SETTLE=0: every chosen light gets its ray every frame (A/B).
  static const bool kDirectSettleAllowed = [] {
    const char *v = std::getenv("HPL_RC_DIRECT_SETTLE");
    return !(v && v[0] == '0');
  }();
  constants.directSettle =
      directHistory && kDirectSettleAllowed && shadowPasses.reuseSettled ? 1u
                                                                         : 0u;
  constants.indirectEnabled = split && quality.globalIllumination > 0 ? 1u : 0u;
  constants.visibilityEnabled = split ? 1u : 0u;
  constants.geometry.w = split && reuse && targets.cacheValid ? 1u : 0u;
  targets.cacheValid = split;
  // Validity only: the temporal pass blends by per-pixel history length.
  constants.historyWeight = reuse && targets.historyValid ? 1.0f : 0.0f;
  targets.constants =
      RIProgram::DescriptorBinding("gRc", RIDescriptor(), 0, false);
  mpGraphics->UpdateFrameUBO(&targets.constants.descriptor, &constants,
                             sizeof(constants));

  RIGpuScope _gs(&mpGraphics->profiler, cmd, "StandardRC");
  // Finish earlier fragment reads before recycling any cache slots.
  cmd->vk_d3d12_memoryBarrier(RIMemoryBarrier(
      RI_RESOURCE_STATE_UNORDERED_ACCESS, RI_RESOURCE_STATE_UNORDERED_ACCESS,
      RI_STAGE_COMPUTE | RI_STAGE_ALL_GRAPHICS, RI_STAGE_COMPUTE));

  const RIProgram::DescriptorBinding position(
      "gRcPosition", RIDescriptor::sampledImage(dev, inputs.position));
  const RIProgram::DescriptorBinding normal(
      "gRcNormal", RIDescriptor::sampledImage(dev, inputs.normal));
  const auto uavBarrier = [&](uint32_t after) {
    cmd->vk_d3d12_memoryBarrier(RIMemoryBarrier(
        RI_RESOURCE_STATE_UNORDERED_ACCESS, RI_RESOURCE_STATE_UNORDERED_ACCESS,
        RI_STAGE_COMPUTE, after));
  };

  const auto appendGeometry =
      [&](std::vector<RIProgram::DescriptorBinding> &b) {
        b.emplace_back("gRtAccel",
                       RIDescriptor::accelerationStructure(dev, tlas));
        return true;
      };

  // The light sensor: world points measured with the traced shadows the frame
  // shows, plus the cascade bounce light when this frame has it. `base` is the
  // binding set of the pass it rides on. Without scene geometry it stays
  // silent, rather than handing out unoccluded readings.
  const auto dispatchSensor =
      [&](const std::vector<RIProgram::DescriptorBinding> &base,
          ComputeProgram &program) {
        if (!program.program)
          return;
        // Gameplay (cLightProbeQuery): darkness, photocells, enemy glow. Read
        // back.
        cLightProbeQuery *query =
            inputs.gameplayProbes ? mpGraphics->lightProbe : nullptr;
        RIBuffer *requests =
            query ? query->GetRequestBuffer(mpGraphics->frameIndex) : nullptr;
        RIBuffer *results =
            query ? query->GetResultBuffer(mpGraphics->frameIndex) : nullptr;
        if (requests && results && query->WantsDispatch() &&
            query->BeginFrame(mpGraphics->frameIndex)) {
          RIGpuScope scope(&mpGraphics->profiler, cmd, "RC.LightProbe");
          std::vector<RIProgram::DescriptorBinding> pb = base;
          pb.emplace_back("gProbeRequests",
                          RIDescriptor::storageBuffer(
                              dev, requests, 0, query->GetRequestBufferRange()));
          pb.emplace_back("gProbeResults",
                          RIDescriptor::storageBuffer(
                              dev, results, 0, query->GetResultBufferRange()));
          const cLightProbeQuery::cPushConstants push = query->GetPushConstants();
          Dispatch(cmd, frameIndex, program, pb, &push, sizeof(push),
                   push.mlProbeCount, 1);
          query->RecordReadback(dev, cmd, mpGraphics->frameIndex,
                                mpGraphics->graphicsTimeline.pending() + 1);
        }
      };

  if (split) {
    std::vector<RIProgram::DescriptorBinding> b = {
        inputs.frameBinding, targets.constants, position, normal};
    auto storage = [&](const char *name, RISharedPointer<RIBuffer> &buffer,
                       uint32_t bytes, uint32_t stride) {
      b.emplace_back(name,
                     RIDescriptor::storageBuffer(dev, buffer.Get(), 0, bytes,
                                                 stride, false, true));
    };
    storage("gRcCache", targets.cache, cacheBytes, 4);
    storage("gRcDirections", targets.directions, directionBytes, 16);
    storage("gRcDispatch", targets.dispatchArgs, listArgsBytes, 4);
    storage("gRcRayCount", targets.rayCount, rayCountBytes, 4);
    storage("gRcRayItems", targets.rayItems, rayItemBytes, 8);
    storage("gRcPixelArgs", targets.pixelArgs, 16, 4);
    storage("gRcDirectItems", targets.directItems, 8u * width * height, 8);
    storage("gRcDirectArgs", targets.directArgs, 16, 4);
    storage("gRcVoxels", targets.voxels, 4u * kRcVoxelEntries * kRcVoxelWords,
            4);
    if (!appendGeometry(b))
      return false;
    AppendWorldLightBindings(b, inputs.world);
    // The work lists' indirect arguments. Without indirect dispatch: the worst
    // case, the tail exits on the list's length.
    RIBuffer *args = useIndirect ? targets.dispatchArgs.Get() : nullptr;
    const auto listOffset = [](uint32_t list) {
      return uint64_t(4u * rcListArgs(list));
    };
    {
      RIGpuScope scope(&mpGraphics->profiler, cmd, "RC.Prepare");
      const uint32_t groups = rcProbeCount(constants.slots, 128);
      Dispatch(cmd, frameIndex, m_age, b, nullptr, 0, groups, 1);
      if (constants.voxelCache)
        Dispatch(cmd, frameIndex, m_voxelAge, b, nullptr, 0,
                 kRcVoxelEntries / 128u, 1);
      uavBarrier(RI_STAGE_COMPUTE);
      uint32_t requests = rcProbeCount(width, constants.pixelStride) *
                          rcProbeCount(height, constants.pixelStride);
      if (constants.secondary)
        requests += constants.baseSlots;
      const uint32_t registrationGroups = rcProbeCount(requests, 128);
      Dispatch(cmd, frameIndex, m_register, b, nullptr, 0,
               std::min(registrationGroups, kRcRequestGroupsX),
               rcProbeCount(registrationGroups, kRcRequestGroupsX));
      // One group per 4x4x4 block of cells.
      Dispatch(cmd, frameIndex, m_lightGrid, b, nullptr, 0,
               kRcLightLevels * kRcLightCells / 64, 1);
      uavBarrier(RI_STAGE_COMPUTE);
      Dispatch(cmd, frameIndex, m_compact, b, nullptr, 0, groups, 1);
      uavBarrier(RI_STAGE_COMPUTE);
      if (args)
        cmd->vk_d3d12_bufferBarrier(
            RIBufferBarrier(args, RI_RESOURCE_STATE_STORAGE_WRITE,
                            RI_RESOURCE_STATE_INDIRECT_ARGUMENT,
                            RI_STAGE_COMPUTE, RI_STAGE_DRAW_INDIRECT));
    }
    {
      // Visible probes: rays from the pixels that see them (chandra
      // compute_rays). Claim hands the rays out per pixel into a dense list;
      // trace runs one thread per ray, so idle pixels don't hold lanes beside
      // the tracing ones.
      RIGpuScope scope(&mpGraphics->profiler, cmd, "RC.PixelRays");
      const uint32_t pixelGroups =
          rcProbeCount(rcProbeCount(width, constants.pixelStride) *
                           rcProbeCount(height, constants.pixelStride),
                       128);
      Dispatch(cmd, frameIndex, m_pixelClaim, b, nullptr, 0,
               std::min(pixelGroups, kRcRequestGroupsX),
               rcProbeCount(pixelGroups, kRcRequestGroupsX));
      uavBarrier(RI_STAGE_COMPUTE);
      RIBuffer *pixelArgs = useIndirect ? targets.pixelArgs.Get() : nullptr;
      if (pixelArgs)
        cmd->vk_d3d12_bufferBarrier(
            RIBufferBarrier(pixelArgs, RI_RESOURCE_STATE_STORAGE_WRITE,
                            RI_RESOURCE_STATE_INDIRECT_ARGUMENT,
                            RI_STAGE_COMPUTE, RI_STAGE_DRAW_INDIRECT));
      // Without indirect dispatch: the worst case, the tail exits on the item
      // count.
      Dispatch(cmd, frameIndex, pixelTrace, b, nullptr, 0,
               rcProbeCount(constants.baseSlots * kRcMaxRays, 128), 1,
               pixelArgs);
    }
    {
      // Secondary probes: rays from last frame's hit records.
      RIGpuScope scope(&mpGraphics->profiler, cmd, "RC.Split");
      Dispatch(cmd, frameIndex, deposit, b, nullptr, 0,
               rcDepositGroups(constants.baseSlots), 1, args,
               listOffset(kRcListSecondary));
      uavBarrier(RI_STAGE_COMPUTE);
    }
    {
      RIGpuScope scope(&mpGraphics->profiler, cmd, "RC.Merge");
      for (uint32_t c = constants.cascadeCount; c-- > 0;) {
        Dispatch(cmd, frameIndex, m_merge, b, &c, sizeof(c),
                 rcSlots(c, constants.baseSlots), 1);
        uavBarrier(RI_STAGE_COMPUTE);
      }
    }
    {
      RIGpuScope scope(&mpGraphics->profiler, cmd, "RC.Irradiance");
      Dispatch(cmd, frameIndex, m_gather, b, nullptr, 0, constants.baseSlots, 1,
               args, listOffset(kRcListActive));
      if (args)
        cmd->vk_d3d12_bufferBarrier(
            RIBufferBarrier(args, RI_RESOURCE_STATE_INDIRECT_ARGUMENT,
                            RI_RESOURCE_STATE_UNORDERED_ACCESS,
                            RI_STAGE_DRAW_INDIRECT, RI_STAGE_COMPUTE));
    }
    RecordStats(cmd, targets, frameIndex, constants.slots, constants.baseSlots);

    dispatchSensor(b, m_probe);

    if (direct) {
      // The strongest lights of each pixel, a shadow ray each: written to the
      // image the temporal pass reads below, once `current` has flipped.
      RIGpuScope scope(&mpGraphics->profiler, cmd, "RC.Direct.Trace");
      std::vector<RIProgram::DescriptorBinding> db = b;
      db.emplace_back(
          "gRcDirectIdsOut",
          RIDescriptor::storageImage(
              dev, targets.directIds[targets.current ^ 1u].storage.Get()));
      db.emplace_back(
          "gRcDirectShareOut",
          RIDescriptor::storageImage(dev, targets.directShare.storage.Get()));
      // Last frame's answers, for the rays that can be skipped
      // (constants.directSettle): `current` still names that frame.
      const auto prior =
          [&](const char *name,
              const StandardRadianceCascadeTargets::Image &image) {
            db.emplace_back(name, RIDescriptor::sampledImage(
                                      dev, image.sampled.Get(),
                                      RI_RESOURCE_STATE_UNORDERED_ACCESS));
          };
      db.emplace_back("gRcMotion",
                      RIDescriptor::sampledImage(dev, inputs.velocity));
      prior("gRcDirectIdsPrev", targets.directIds[targets.current]);
      prior("gRcDirectPrev", targets.directHistory[targets.current]);
      prior("gRcDirectMetaPrev", targets.directMeta[targets.current]);
      {
        RIGpuScope rank(&mpGraphics->profiler, cmd, "RC.Direct.Rank");
        Dispatch(cmd, frameIndex, m_directTrace, db, nullptr, 0,
                 GroupCount(width), GroupCount(height));
      }
      uavBarrier(RI_STAGE_COMPUTE);
      // The rays it listed. Without indirect dispatch: the worst case, the
      // tail exits on the item count.
      RIBuffer *directArgs = useIndirect ? targets.directArgs.Get() : nullptr;
      if (directArgs)
        cmd->vk_d3d12_bufferBarrier(
            RIBufferBarrier(directArgs, RI_RESOURCE_STATE_STORAGE_WRITE,
                            RI_RESOURCE_STATE_INDIRECT_ARGUMENT,
                            RI_STAGE_COMPUTE, RI_STAGE_DRAW_INDIRECT));
      {
        RIGpuScope rays(&mpGraphics->profiler, cmd, "RC.Direct.Rays");
        Dispatch(cmd, frameIndex, m_directRays, db, nullptr, 0,
                 kRcDirectRowGroups, rcDirectItemRows(width * height),
                 directArgs);
      }
      if (directArgs)
        cmd->vk_d3d12_bufferBarrier(
            RIBufferBarrier(directArgs, RI_RESOURCE_STATE_INDIRECT_ARGUMENT,
                            RI_RESOURCE_STATE_UNORDERED_ACCESS,
                            RI_STAGE_DRAW_INDIRECT, RI_STAGE_COMPUTE));
      uavBarrier(RI_STAGE_COMPUTE);
    }
  }

  // No probes this frame (a buffer could not be made): the sensor still
  // answers, from direct light alone.
  if (!split) {
    std::vector<RIProgram::DescriptorBinding> b = {
        inputs.frameBinding, targets.constants, position, normal};
    AppendWorldLightBindings(b, inputs.world);
    if (!appendGeometry(b))
      return false;
    dispatchSensor(b, m_probeDirect);
  }
  targets.current ^= 1u;
  if (direct) {
    RIGpuScope scope(&mpGraphics->profiler, cmd, "RC.Direct.Filter");
    const uint32_t cur = targets.current, prev = cur ^ 1u;
    const auto sampled =
        [&](const char *name,
            const StandardRadianceCascadeTargets::Image &image) {
          return RIProgram::DescriptorBinding(
              name,
              RIDescriptor::sampledImage(dev, image.sampled.Get(),
                                         RI_RESOURCE_STATE_UNORDERED_ACCESS));
        };
    // Its own constants: the history flag differs from the cascades'.
    RcConstants directConstants = constants;
    directConstants.historyWeight = directHistory ? 1.0f : 0.0f;
    RIProgram::DescriptorBinding directBinding("gRc", RIDescriptor(), 0, false);
    mpGraphics->UpdateFrameUBO(&directBinding.descriptor, &directConstants,
                               sizeof(directConstants));
    std::vector<RIProgram::DescriptorBinding> tb = {
        inputs.frameBinding, directBinding, position, normal};
    tb.emplace_back("gRcMotion",
                    RIDescriptor::sampledImage(dev, inputs.velocity));
    tb.push_back(sampled("gRcDirectIds", targets.directIds[cur]));
    tb.push_back(sampled("gRcDirectShare", targets.directShare));
    tb.push_back(sampled("gRcDirectIdsPrev", targets.directIds[prev]));
    tb.push_back(sampled("gRcDirectPrev", targets.directHistory[prev]));
    tb.push_back(sampled("gRcDirectMetaPrev", targets.directMeta[prev]));
    tb.emplace_back("gRcDirectOut",
                    RIDescriptor::storageImage(
                        dev, targets.directHistory[cur].storage.Get()));
    tb.emplace_back(
        "gRcDirectMetaOut",
        RIDescriptor::storageImage(dev, targets.directMeta[cur].storage.Get()));
    const uint32_t groupsX = GroupCount(width), groupsY = GroupCount(height);
    Dispatch(cmd, frameIndex, m_directTemporal, tb, nullptr, 0, groupsX,
             groupsY);
    uavBarrier(RI_STAGE_COMPUTE);
    // history[cur] -> spatial[0] -> spatial[1]
    static_assert(kRcDirectPasses == 2u, "resolve reads directSpatial[1]");
    const StandardRadianceCascadeTargets::Image *source =
        &targets.directHistory[cur];
    for (uint32_t pass = 0; pass < kRcDirectPasses; ++pass) {
      const StandardRadianceCascadeTargets::Image *dest =
          &targets.directSpatial[pass & 1u];
      std::vector<RIProgram::DescriptorBinding> sb = {
          inputs.frameBinding, directBinding, position, normal};
      sb.push_back(sampled("gRcDirectIds", targets.directIds[cur]));
      sb.push_back(sampled("gRcDirectIn", *source));
      sb.emplace_back("gRcDirectOut",
                      RIDescriptor::storageImage(dev, dest->storage.Get()));
      const uint32_t step = 1u << pass;
      Dispatch(cmd, frameIndex, m_directSpatial, sb, &step, sizeof(step),
               groupsX, groupsY);
      uavBarrier(RI_STAGE_COMPUTE);
      source = dest;
    }
  }
  targets.directValid = direct;
  // Indirect diffuse and specular: evaluate the probe cache once per 2x2
  // block, accumulate it temporally, then smooth probe-sized blotches with
  // depth/normal-aware a-trous passes; the resolve upsamples it. The resolve
  // reads indirectSpatial[1]. The cache bindings are sized from
  // constantsSnapshot, so it is updated first.
  targets.constantsSnapshot = constants;
  {
    RIGpuScope indirectScope(&mpGraphics->profiler, cmd, "RC.Indirect");
    const uint32_t cur = targets.current, prevIndex = cur ^ 1u;
    std::vector<RIProgram::DescriptorBinding> ib = {inputs.frameBinding,
                                                    position, normal};
    if (!AppendSampleBindings(mpGraphics, &targets, ib))
      return false;
    ib.emplace_back("gRcMotion",
                    RIDescriptor::sampledImage(dev, inputs.velocity));
    ib.emplace_back("gRcSurface",
                    RIDescriptor::sampledImage(dev, inputs.surface));
    // Without a shading normal the geometric one gives the reflection vector.
    ib.emplace_back("gRcShadingNormal",
                    RIDescriptor::sampledImage(dev, inputs.shadingNormal
                                                        ? inputs.shadingNormal
                                                        : inputs.normal));
    ib.emplace_back("gRcIndirectPrev",
                    RIDescriptor::sampledImage(
                        dev, targets.indirectHistory[prevIndex].sampled.Get(),
                        RI_RESOURCE_STATE_UNORDERED_ACCESS));
    ib.emplace_back("gRcIndirectHistory",
                    RIDescriptor::storageImage(
                        dev, targets.indirectHistory[cur].storage.Get()));
    ib.emplace_back(
        "gRcLightLobeOut",
        RIDescriptor::storageImage(dev, targets.lightLobe.storage.Get()));
    const uint32_t halfGroupsX = GroupCount(HalfSize(width)),
                   halfGroupsY = GroupCount(HalfSize(height));
    Dispatch(cmd, frameIndex, m_indirectTemporal, ib, nullptr, 0, halfGroupsX,
             halfGroupsY);
    uavBarrier(RI_STAGE_COMPUTE);
    // history[cur] -> spatial[0] -> spatial[1] -> spatial[0] -> spatial[1]
    const StandardRadianceCascadeTargets::Image *source =
        &targets.indirectHistory[cur];
    // The light lobe takes the same route, for the passes up to
    // kRcLobeFilterStep: lightLobe -> lobeSpatial[0] -> [1], which the later
    // ones do not write.
    static_assert(kRcLobeFilterStep == 2u, "resolve reads lobeSpatial[1]");
    const StandardRadianceCascadeTargets::Image *lobeSource =
        &targets.lightLobe;
    for (uint32_t pass = 0; pass < kRcIndirectPasses; ++pass) {
      const StandardRadianceCascadeTargets::Image *dest =
          &targets.indirectSpatial[pass & 1u];
      std::vector<RIProgram::DescriptorBinding> sb = {inputs.frameBinding,
                                                      targets.constants};
      sb.emplace_back("gRcIndirectIn", RIDescriptor::sampledImage(
                                           dev, source->sampled.Get(),
                                           RI_RESOURCE_STATE_UNORDERED_ACCESS));
      sb.emplace_back("gRcIndirectPrev",
                      RIDescriptor::sampledImage(
                          dev, targets.indirectHistory[cur].sampled.Get(),
                          RI_RESOURCE_STATE_UNORDERED_ACCESS));
      sb.emplace_back("gRcIndirectOut",
                      RIDescriptor::storageImage(dev, dest->storage.Get()));
      const StandardRadianceCascadeTargets::Image *lobeDest =
          &targets.lobeSpatial[pass & 1u];
      sb.emplace_back(
          "gRcLightLobeIn",
          RIDescriptor::sampledImage(dev, lobeSource->sampled.Get(),
                                     RI_RESOURCE_STATE_UNORDERED_ACCESS));
      sb.emplace_back("gRcLightLobeOut",
                      RIDescriptor::storageImage(dev, lobeDest->storage.Get()));
      const uint32_t push[] = {1u << pass, pass + 1u == kRcIndirectPasses
                                               ? 1u
                                               : 0u}; // RcSpatialPush
      Dispatch(cmd, frameIndex, m_indirectSpatial, sb, push, sizeof(push),
               halfGroupsX, halfGroupsY);
      uavBarrier(RI_STAGE_COMPUTE);
      source = dest;
      lobeSource = lobeDest;
    }
  }
  uavBarrier(RI_STAGE_COMPUTE |
             RI_STAGE_ALL_GRAPHICS); // particles read the cache per vertex
  targets.historyValid = true;
  targets.previousWorld = inputs.world;
  targets.previousGi = quality.globalIllumination;
  targets.recordedFrame = mpGraphics->frameIndex;
  return true;
}

void cStandardRadianceCascades::HarvestStats(
    StandardRadianceCascadeTargets &targets) {
  const uint64_t completed =
      mpGraphics->graphicsTimeline.completed(&mpGraphics->device);
  uint64_t newest = 0;
  for (auto &slot : targets.stats) {
    if (!slot.timeline || slot.timeline > completed || slot.buffer.isEmpty())
      continue;
    if (slot.timeline > newest) {
      slot.buffer->invalidateMappedRange(&mpGraphics->device, 0, 0);
      if (slot.buffer->mappedAddress) {
        std::memcpy(targets.lastStats, slot.buffer->mappedAddress,
                    sizeof(targets.lastStats));
        newest = slot.timeline;
      }
    }
    slot.timeline = 0;
  }
  if (!newest)
    return;
  const uint32_t *v = targets.lastStats;
  static const bool log = std::getenv("HPL_RC_DEBUG") != nullptr;
  if (log && mpGraphics->frameIndex % 120 == 0)
    HPL_Info("Graphics",
             "StandardRC: active=%u failedInserts=%u lightOverflow=%u rays=%u "
             "slots=%u",
             v[0], v[1], v[2], v[3], m_settings.baseSlots);
  // Failed inserts leave holes in the indirect light; a light cell that
  // overflows at the coarsest level falls back to the full list (correct but
  // slower).
  if (v[1] && !targets.warnedFailed) {
    HPL_Warning("Graphics", false,
                "StandardRC: %u probe inserts failed (base slots %u); indirect "
                "light has holes",
                v[1], m_settings.baseSlots);
    targets.warnedFailed = true;
  }
  if (v[2] && !targets.warnedLights) {
    HPL_Warning("Graphics", false,
                "StandardRC: %u coarse light cells overflowed %u entries", v[2],
                kRcLightCapacity1);
    targets.warnedLights = true;
  }
}

void cStandardRadianceCascades::RecordStats(
    RICmd *cmd, StandardRadianceCascadeTargets &targets, uint32_t frameIndex,
    uint32_t slots, uint32_t baseSlots) {
  auto &slot = targets.stats[frameIndex % RI_NUMBER_FRAMES_FLIGHT];
  RIDevice *dev = &mpGraphics->device;
  if (slot.buffer.isEmpty()) {
    slot.buffer = RISharedPointer<RIBuffer>(
        dev, RIBuffer::create(dev, {sizeof(targets.lastStats),
                                    RI_BUFFER_USAGE_TRANSFER_DST,
                                    RI_MEMORY_HOST_READBACK, 0}));
    if (slot.buffer.isEmpty())
      return;
  }
  // The stats words sit before the light visibility that ends the probe records
  // (RcCache.h rcStats(), rcVis()).
  const uint64_t at = 4ull * (rcCacheLightStart(slots, baseSlots) -
                              baseSlots * kRcVisWords - 4u);
  cmd->vk_d3d12_bufferBarrier(RIBufferBarrier(
      targets.cache.Get(), RI_RESOURCE_STATE_UNORDERED_ACCESS,
      RI_RESOURCE_STATE_COPY_SRC, RI_STAGE_COMPUTE, RI_STAGE_COPY));
  cmd->copyBuffer(dev, targets.cache.Get(), at, slot.buffer.Get(), 0,
                  sizeof(targets.lastStats));
  cmd->vk_d3d12_bufferBarrier(
      RIBufferBarrier(targets.cache.Get(), RI_RESOURCE_STATE_COPY_SRC,
                      RI_RESOURCE_STATE_UNORDERED_ACCESS, RI_STAGE_COPY,
                      RI_STAGE_COMPUTE | RI_STAGE_FRAGMENT));
  // The copy rides this frame's submit.
  slot.timeline = mpGraphics->graphicsTimeline.pending() + 1;
}

void cStandardRadianceCascades::AppendResolveBindings(
    StandardRadianceCascadeTargets &targets,
    std::vector<RIProgram::DescriptorBinding> &bindings) const {
  AppendSampleBindings(mpGraphics, &targets, bindings);
  // Light visibility around each half-resolution block, after the a-trous
  // chain (kRcIndirectPasses is even).
  bindings.emplace_back(
      "gRcLightLobe",
      RIDescriptor::sampledImage(&mpGraphics->device,
                                 targets.lobeSpatial[1].sampled.Get(),
                                 RI_RESOURCE_STATE_UNORDERED_ACCESS));
  // Per-pixel traced visibility; read only when constants.directEnabled, but
  // the resolve reflects both either way.
  bindings.emplace_back("gRcDirect", RIDescriptor::sampledImage(
                                         &mpGraphics->device,
                                         targets.directSpatial[1].sampled.Get(),
                                         RI_RESOURCE_STATE_UNORDERED_ACCESS));
  bindings.emplace_back("gRcDirectIds",
                        RIDescriptor::sampledImage(
                            &mpGraphics->device,
                            targets.directIds[targets.current].sampled.Get(),
                            RI_RESOURCE_STATE_UNORDERED_ACCESS));
  // Final image of the indirect a-trous chain (kRcIndirectPasses is even).
  static_assert((kRcIndirectPasses & 1u) == 0u,
                "resolve reads indirectSpatial[1]");
  bindings.emplace_back(
      "gRcIndirect",
      RIDescriptor::sampledImage(&mpGraphics->device,
                                 targets.indirectSpatial[1].sampled.Get(),
                                 RI_RESOURCE_STATE_UNORDERED_ACCESS));
}

} // namespace hpl
