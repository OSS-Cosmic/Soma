#include "graphics/StandardVolumetricFogPass.h"

#include "graphics/RICommand.h"
#include "graphics/RIGpuProfiler.h"
#include "graphics/StandardRadianceCascades.h"
#include "graphics/WorldLightBindings.h"
#include "resources/Resources.h"
#include "scene/World.h"

#include "VolumetricMedium.h"

#include <tracy/Tracy.hpp>
#include <algorithm>
#include <cmath>

namespace hpl {

namespace {

// Matches VolumetricConstants (Volumetric/VolumetricCommon.h).
struct VolumetricConstants {
  uint32_t grid[3];
  uint32_t frame;
  uint32_t historyValid;
  uint32_t lightSamples;
  uint32_t shadowsEnabled;
  float historyBlend;
};
static_assert(sizeof(VolumetricConstants) == 32, "VolumetricConstants layout changed");

constexpr uint32_t kFormat = RI_FORMAT_RGBA16_SFLOAT;
// Fog beyond this view depth is extended analytically (VolumetricFog.slang).
constexpr float kMaxVolumeDepth = 256.0f;

uint32_t Groups(uint32_t n, uint32_t size) { return (n + size - 1u) / size; }

void DeferProgram(cGraphics *graphics, std::shared_ptr<RIProgram> &program) {
  auto old = std::move(program);
  if (old && graphics)
    graphics->graphicsDefer.push(std::function<void()>(
        [old = std::move(old), device = &graphics->device]() mutable { old->dispose(device); }));
}

void DeferVolume(cGraphics *graphics, StandardVolumetricFogTargets::Volume &v) {
  if (!graphics)
    return;
  if (!v.storage.isEmpty())
    graphics->graphicsDefer.push(v.storage);
  if (!v.sampled.isEmpty())
    graphics->graphicsDefer.push(v.sampled);
  if (!v.texture.isEmpty())
    graphics->graphicsDefer.push(v.texture);
  v = {};
}

template <typename F> void ForEachVolume(StandardVolumetricFogTargets &t, F &&f) {
  for (auto *v : {&t.scatter[0], &t.scatter[1], &t.extinction[0], &t.extinction[1], &t.inscatter,
                  &t.transmittance})
    f(*v);
}

} // namespace

StandardVolumetricFogTargets::~StandardVolumetricFogTargets() {
  cGraphics *graphics = Interface<cGraphics>::Get();
  ForEachVolume(*this, [&](Volume &v) { DeferVolume(graphics, v); });
}

cStandardVolumetricFogPass::cStandardVolumetricFogPass(cGraphics *graphics, cResources *resources)
    : mpGraphics(graphics), mpResources(resources) {}

cStandardVolumetricFogPass::~cStandardVolumetricFogPass() { DestroyData(); }

bool cStandardVolumetricFogPass::LoadProgram(std::shared_ptr<RIProgram> &out, const char *shader,
                                             const char *entry) {
  auto bin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(), shader, entry);
  if (bin.empty())
    return false;
  const RIBindlessLayout external[] = {mpGraphics->globalset->m_bindlessSet.layout()};
  auto program = std::make_shared<RIProgram>();
  std::array<RIProgram::ModuleStage, 1> stages = {
      RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_COMPUTE, bin, entry}};
  program->initialize(&mpGraphics->device, stages, external, shader);
  DeferProgram(mpGraphics, out);
  out = std::move(program);
  return true;
}

bool cStandardVolumetricFogPass::CreateVolume(StandardVolumetricFogTargets::Volume &v,
                                              uint32_t format, uint32_t w, uint32_t h, uint32_t d,
                                              const char *name) {
  RITextureDesc td{};
  td.type = RI_TEXTURE_3D;
  td.format = format;
  td.width = w;
  td.height = h;
  td.depth = d;
  td.layerNum = 1;
  td.mipNum = 1;
  td.sampleCount = 1;
  td.usage = RI_USAGE_SHADER_RESOURCE | RI_USAGE_SHADER_RESOURCE_STORAGE |
             RI_USAGE_SIMULTANEOUS_ACCESS;
  RITexture created = RITexture::create(&mpGraphics->device, td);
  if (created.isEmpty())
    return false;
  v.texture = RISharedPointer<RITexture>(&mpGraphics->device, created);
  v.texture->setDebugObjectName(&mpGraphics->device, name);
  RITextureViewDesc vd{};
  vd.format = format;
  vd.mipNum = 1;
  vd.layerNum = 1;
  vd.viewType = RI_VIEWTYPE_SHADER_RESOURCE_STORAGE_3D;
  RITextureView storage = RITextureView::create(&mpGraphics->device, v.texture.Get(), vd);
  vd.viewType = RI_VIEWTYPE_SHADER_RESOURCE_3D;
  RITextureView sampled = RITextureView::create(&mpGraphics->device, v.texture.Get(), vd);
  if (storage.isEmpty() || sampled.isEmpty())
    return false;
  v.storage = RISharedPointer<RITextureView>(&mpGraphics->device, storage);
  v.sampled = RISharedPointer<RITextureView>(&mpGraphics->device, sampled);
  return true;
}

bool cStandardVolumetricFogPass::LoadData() {
  if (m_loaded)
    return true;
  m_loaded = LoadProgram(m_inject, "VolumetricInject.cs", "volumetricInject") &&
             LoadProgram(m_integrate, "VolumetricIntegrate.cs", "volumetricIntegrate");
  if (m_loaded) {
    LoadProgram(m_injectRC, "VolumetricInjectRC.cs", "volumetricInject");
    if (mpGraphics->device.rayQueryEnabled)
      LoadProgram(m_injectRQ, "VolumetricInjectRQ.cs", "volumetricInject");
  }
  return m_loaded;
}

void cStandardVolumetricFogPass::DestroyData() {
  DeferProgram(mpGraphics, m_inject);
  DeferProgram(mpGraphics, m_injectRC);
  DeferProgram(mpGraphics, m_injectRQ);
  DeferProgram(mpGraphics, m_integrate);
  m_loaded = false;
}

cStandardVolumetricFogPass::Frame
cStandardVolumetricFogPass::Begin(cViewport::StandardViewportState *state, cWorld *world,
                                  int quality, bool fogVisible, float zFar) {
  Frame f;
  if (!m_loaded || !state || !world || quality <= Off || !fogVisible || state->width == 0 ||
      state->height == 0)
    return f;
  auto &targets = state->volumetricFog;
  if (!targets)
    targets = std::make_shared<StandardVolumetricFogTargets>();
  const uint32_t grid[3] = {Groups(state->width, kVolumetricTile),
                            Groups(state->height, kVolumetricTile), quality >= High ? 128u : 64u};
  if (grid[0] != targets->grid[0] || grid[1] != targets->grid[1] || grid[2] != targets->grid[2] ||
      targets->inscatter.texture.isEmpty()) {
    ForEachVolume(*targets, [&](auto &v) { DeferVolume(mpGraphics, v); });
    targets->grid[0] = targets->grid[1] = targets->grid[2] = 0;
    targets->initialized = false;
    targets->historyValid = false;
    bool ok = CreateVolume(targets->scatter[0], kFormat, grid[0], grid[1], grid[2],
                           "StandardVolumetric.scatter0") &&
              CreateVolume(targets->scatter[1], kFormat, grid[0], grid[1], grid[2],
                           "StandardVolumetric.scatter1") &&
              CreateVolume(targets->extinction[0], kFormat, grid[0], grid[1], grid[2],
                           "StandardVolumetric.extinction0") &&
              CreateVolume(targets->extinction[1], kFormat, grid[0], grid[1], grid[2],
                           "StandardVolumetric.extinction1") &&
              CreateVolume(targets->inscatter, kFormat, grid[0], grid[1], grid[2],
                           "StandardVolumetric.inscatter") &&
              CreateVolume(targets->transmittance, kFormat, grid[0], grid[1], grid[2],
                           "StandardVolumetric.transmittance");
    if (!ok) {
      ForEachVolume(*targets, [&](auto &v) { DeferVolume(mpGraphics, v); });
      return f;
    }
    std::copy(grid, grid + 3, targets->grid);
  }
  f.enabled = true;
  std::copy(grid, grid + 3, f.grid);
  f.far = std::max(std::min(zFar, kMaxVolumeDepth), 1.0f);
  return f;
}

void cStandardVolumetricFogPass::Dispatch(RICmd *cmd, uint32_t frameIndex, RIProgram *program,
                                          const char *name,
                                          std::vector<RIProgram::DescriptorBinding> &bindings,
                                          uint32_t x, uint32_t y, uint32_t z) {
  program->bindComputePipeline(&mpGraphics->device, cmd, hash_u32(HASH_INITIAL_VALUE, 0u), name);
  program->bindBindlessDescriptorSet(cmd, &mpGraphics->globalset->m_bindlessSet, 0,
                                     VK_PIPELINE_BIND_POINT_COMPUTE);
  program->bindDescriptors(&mpGraphics->device, cmd, frameIndex, bindings.data(), bindings.size(),
                           VK_PIPELINE_BIND_POINT_COMPUTE);
  cmd->dispatch(&mpGraphics->device, x, y, z);
}

bool cStandardVolumetricFogPass::Record(RICmd *cmd, uint32_t frameIndex,
                                        cViewport::StandardViewportState *state,
                                        const Frame &frame, int quality,
                                        RIProgram::DescriptorBinding frameBinding, cWorld *world,
                                        StandardRadianceCascadeTargets *rc, bool reset) {
  ZoneScopedN("cStandardVolumetricFogPass::Record");
  if (!frame.enabled || !m_loaded || !cmd || !state || !state->volumetricFog || !world ||
      frameBinding.descriptor.isEmpty())
    return false;
  auto &t = *state->volumetricFog;
  RIDevice *dev = &mpGraphics->device;
  RIGpuScope _gs(&mpGraphics->profiler, cmd, "Standard.volumetricFog");

  if (!t.initialized) {
    ForEachVolume(t, [&](auto &v) {
      cmd->vk_d3d12_textureBarrier(RITextureBarrier(v.texture.Get(), RI_RESOURCE_STATE_UNDEFINED,
                                                    RI_RESOURCE_STATE_UNORDERED_ACCESS,
                                                    RI_STAGE_NONE,
                                                    RI_STAGE_COMPUTE | RI_STAGE_FRAGMENT));
    });
    t.initialized = true;
    t.historyValid = false;
  }
  // Last frame's fragment reads of the integrated volumes finish first.
  cmd->vk_d3d12_memoryBarrier(RIMemoryBarrier(RI_RESOURCE_STATE_UNORDERED_ACCESS,
                                              RI_RESOURCE_STATE_UNORDERED_ACCESS,
                                              RI_STAGE_COMPUTE | RI_STAGE_FRAGMENT,
                                              RI_STAGE_COMPUTE));

  // Shadow rays reuse the radiance cascades' geometry when RC ran this frame.
  std::vector<RIProgram::DescriptorBinding> trace;
  bool hardware = false;
  const bool traced =
      cStandardRadianceCascades::AppendTraceBindings(mpGraphics, rc, trace, hardware);
  RIProgram *inject = m_inject.get();
  if (traced && hardware && m_injectRQ)
    inject = m_injectRQ.get();
  else if (traced && !hardware && m_injectRC)
    inject = m_injectRC.get();
  const bool shadows = inject != m_inject.get();

  const bool consecutive = t.recordedFrame + 1 == mpGraphics->frameIndex;
  VolumetricConstants c{};
  std::copy(frame.grid, frame.grid + 3, c.grid);
  c.frame = static_cast<uint32_t>(mpGraphics->frameIndex);
  c.historyValid = (t.historyValid && consecutive && !reset && t.world == world) ? 1u : 0u;
  c.lightSamples = quality >= High ? 2u : 1u;
  c.shadowsEnabled = shadows ? 1u : 0u;
  c.historyBlend = 0.1f;
  RIProgram::DescriptorBinding constants("gVolumetric", RIDescriptor(), 0, false);
  mpGraphics->UpdateFrameUBO(&constants.descriptor, &c, sizeof(c));

  const uint32_t cur = t.current ^ 1u, prev = t.current;
  {
    RIGpuScope scope(&mpGraphics->profiler, cmd, "Volumetric.Inject");
    std::vector<RIProgram::DescriptorBinding> b = {frameBinding, constants};
    if (shadows)
      b.insert(b.end(), trace.begin(), trace.end());
    AppendWorldLightBindings(b, world);
    RIBuffer *fog = world->GetFogAreaBuffer();
    if (fog)
      b.emplace_back("gFogAreas",
                     RIDescriptor::storageBuffer(dev, fog, 0,
                                                 sizeof(FogAreaParams) *
                                                     std::max(world->GetFogAreaCount(), 1u)));
    b.emplace_back("gVolumetricScatter", RIDescriptor::storageImage(dev, t.scatter[cur].storage.Get()));
    b.emplace_back("gVolumetricExtinction",
                   RIDescriptor::storageImage(dev, t.extinction[cur].storage.Get()));
    b.emplace_back("gVolumetricHistory",
                   RIDescriptor::sampledImage(dev, t.scatter[prev].sampled.Get(),
                                              RI_RESOURCE_STATE_UNORDERED_ACCESS));
    b.emplace_back("gVolumetricHistoryExtinction",
                   RIDescriptor::sampledImage(dev, t.extinction[prev].sampled.Get(),
                                              RI_RESOURCE_STATE_UNORDERED_ACCESS));
    Dispatch(cmd, frameIndex, inject, "volumetricInject", b, Groups(c.grid[0], kVolumetricGroup),
             Groups(c.grid[1], kVolumetricGroup), Groups(c.grid[2], kVolumetricGroup));
  }
  cmd->vk_d3d12_memoryBarrier(RIMemoryBarrier(RI_RESOURCE_STATE_UNORDERED_ACCESS,
                                              RI_RESOURCE_STATE_UNORDERED_ACCESS, RI_STAGE_COMPUTE,
                                              RI_STAGE_COMPUTE));
  {
    RIGpuScope scope(&mpGraphics->profiler, cmd, "Volumetric.Integrate");
    std::vector<RIProgram::DescriptorBinding> b = {frameBinding, constants};
    b.emplace_back("gVolumetricScatterIn",
                   RIDescriptor::sampledImage(dev, t.scatter[cur].sampled.Get(),
                                              RI_RESOURCE_STATE_UNORDERED_ACCESS));
    b.emplace_back("gVolumetricExtinctionIn",
                   RIDescriptor::sampledImage(dev, t.extinction[cur].sampled.Get(),
                                              RI_RESOURCE_STATE_UNORDERED_ACCESS));
    b.emplace_back("gVolumetricInscatterOut",
                   RIDescriptor::storageImage(dev, t.inscatter.storage.Get()));
    b.emplace_back("gVolumetricTransmittanceOut",
                   RIDescriptor::storageImage(dev, t.transmittance.storage.Get()));
    Dispatch(cmd, frameIndex, m_integrate.get(), "volumetricIntegrate", b, Groups(c.grid[0], 8u),
             Groups(c.grid[1], 8u), 1u);
  }
  // The environment, translucent, particle and water fragments read it.
  cmd->vk_d3d12_memoryBarrier(RIMemoryBarrier(RI_RESOURCE_STATE_UNORDERED_ACCESS,
                                              RI_RESOURCE_STATE_UNORDERED_ACCESS, RI_STAGE_COMPUTE,
                                              RI_STAGE_FRAGMENT | RI_STAGE_COMPUTE));
  t.current = cur;
  t.historyValid = true;
  t.recordedFrame = mpGraphics->frameIndex;
  t.world = world;
  return true;
}

void cStandardVolumetricFogPass::AppendSampleBindings(
    cViewport::StandardViewportState *state,
    std::vector<RIProgram::DescriptorBinding> &bindings) const {
  RIDevice *dev = &mpGraphics->device;
  const StandardVolumetricFogTargets *t = state ? state->volumetricFog.get() : nullptr;
  if (!t || !t->initialized || t->inscatter.sampled.isEmpty() ||
      t->recordedFrame != mpGraphics->frameIndex)
    return;
  RITextureView *inscatter = t->inscatter.sampled.Get();
  RITextureView *transmittance = t->transmittance.sampled.Get();
  bindings.emplace_back("gVolumetricInscatter",
                        RIDescriptor::sampledImage(dev, inscatter, RI_RESOURCE_STATE_UNORDERED_ACCESS));
  bindings.emplace_back("gVolumetricTransmittance",
                        RIDescriptor::sampledImage(dev, transmittance,
                                                   RI_RESOURCE_STATE_UNORDERED_ACCESS));
}

} // namespace hpl
