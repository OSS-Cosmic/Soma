/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 */

#include "graphics/StandardRenderer.h"
#include "engine/Interface.h"
#include "engine/Settings.h"
#include "graphics/StandardOpaqueDraw.h"

#include "graphics/DebugDraw.h"
#include "graphics/DecalPipelineDesc.h"
#include "graphics/GBufferMRTPipelineDesc.h"
#include "graphics/GlobalManagedSets.h"
#include "graphics/GraphicUtils.h"
#include "graphics/Graphics.h"
#include "graphics/GraphicsTypes.h"
#include "graphics/Image.h"
#include "graphics/LightProbeQuery.h"
#include "graphics/Material.h"
#include "graphics/MeshCreator.h"
#include "graphics/PostEffectComposite.h"
#include "graphics/PostEffect_ToneMap.h"
#include "graphics/RIProgram.h"
#include "graphics/RIRenderer.h"
#include "graphics/RIResourceUploader.h"
#include "graphics/RITypes.h"
#include "graphics/RIVK.h"
#include "graphics/Renderable.h"
#include "graphics/StandardAmbientOcclusionPass.h"
#include "graphics/StandardDecalGlass.h"
#include "graphics/StandardDecalPass.h"
#include "graphics/StandardDepthOfFieldPass.h"
#include "graphics/StandardEnvironmentPass.h"
#include "graphics/StandardHaloPass.h"
#include "graphics/StandardHiZPass.h"
#include "graphics/StandardMeshDecalStreams.h"
#include "graphics/StandardParticlePass.h"
#include "graphics/StandardRadianceCascades.h"
#include "graphics/StandardShadowCull.h"
#include "graphics/StandardTranslucentPass.h"
#include "graphics/StandardWaterPass.h"
#include "graphics/TemporalCamera.h"
#include "graphics/TemporalReactiveMask.h"
#include "graphics/Texture.h"
#include "graphics/VertexBuffer.h"
#include "graphics/WorldLightBindings.h"
#include "math/BoundingVolume.h"
#include "resources/Resources.h"
#include "scene/ParticleEmitter.h"
#include "scene/BillBoard.h"
#include "scene/EnvironmentParticles.h"
#include "scene/Light.h"
#include "scene/RenderableSet.h"
#include "scene/Viewport.h"
#include "scene/World.h"
#include "system/LowLevelSystem.h"

#include "math/Frustum.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <new>
#include <optional>
#include <utility>
#include <vector>

#include <tracy/Tracy.hpp>
#include <tracy/TracyC.h>

namespace hpl {

namespace {

DecalPipelineDesc::BlendMode MeshDecalBlend(eMaterialBlendMode mode) {
  switch (mode) {
  case eMaterialBlendMode_MulX2:
    return DecalPipelineDesc::BLEND_MULX2;
  case eMaterialBlendMode_Add:
    return DecalPipelineDesc::BLEND_ADD;
  default:
    return DecalPipelineDesc::BLEND_MUL;
  }
}

bool HasTargets(const cViewport::StandardViewportState &state,
                uint32_t imageCount) {
  if (state.width == 0 || state.height == 0 || imageCount == 0 ||
      imageCount > RI_MAX_SWAPCHAIN_IMAGES)
    return false;
  for (uint32_t i = 0; i < imageCount && i < RI_MAX_SWAPCHAIN_IMAGES; ++i) {
    if (state.aoInitialized[i])
      return true;
    if (state.renderTarget[i].isEmpty() ||
        state.renderTargetView[i].isEmpty() ||
        state.renderTargetAttachmentView[i].isEmpty() ||
        state.depthTextures[i].isEmpty() || state.depthView[i].isEmpty())
      return false;
    if (state.depthSampleView[i].isEmpty() ||
        state.positionTexture[i].isEmpty() || state.positionView[i].isEmpty() ||
        state.positionAttachmentView[i].isEmpty() ||
        state.normalTexture[i].isEmpty() || state.normalView[i].isEmpty() ||
        state.normalAttachmentView[i].isEmpty() ||
        state.shadingNormalTexture[i].isEmpty() ||
        state.shadingNormalView[i].isEmpty() ||
        state.shadingNormalAttachmentView[i].isEmpty() ||
        state.surfaceTexture[i].isEmpty() || state.surfaceView[i].isEmpty() ||
        state.surfaceAttachmentView[i].isEmpty() ||
        state.velocityTexture[i].isEmpty() || state.velocityView[i].isEmpty() ||
        state.velocityAttachmentView[i].isEmpty() ||
        state.materialColorTexture[i].isEmpty() ||
        state.materialColorView[i].isEmpty() ||
        state.materialColorAttachmentView[i].isEmpty() ||
        state.decalColorTexture[i].isEmpty() ||
        state.decalColorView[i].isEmpty() ||
        state.decalColorAttachmentView[i].isEmpty() ||
        state.decalNormalTexture[i].isEmpty() ||
        state.decalNormalView[i].isEmpty() ||
        state.decalNormalAttachmentView[i].isEmpty() ||
        state.decalSpecularTexture[i].isEmpty() ||
        state.decalSpecularView[i].isEmpty() ||
        state.decalSpecularAttachmentView[i].isEmpty() ||
        state.decalMulTexture[i].isEmpty() || state.decalMulView[i].isEmpty() ||
        state.decalMulAttachmentView[i].isEmpty() ||
        state.decalAddTexture[i].isEmpty() || state.decalAddView[i].isEmpty() ||
        state.decalAddAttachmentView[i].isEmpty() ||
        state.environmentTexture[i].isEmpty() ||
        state.environmentView[i].isEmpty() ||
        state.environmentAttachmentView[i].isEmpty() ||
        state.translucentSceneCopy[i].isEmpty() ||
        state.translucentSceneCopyView[i].isEmpty())
      return false;
  }
  return true;
}

// Full-resolution material reconstruction writes five MRTs: diagnostic
// albedo, world position/validity, geometric view normal/validity, authored
// shading normal, and stable packed UV/material/object IDs. The hit image is
// only its input.
// writesVelocity appends cGraphics::VelocityFormat as attachment 5 for the
// fallback raster pass (Standard.fallback's SV_TARGET5); the reconstruct pass
// writes only the five material targets.
RIGraphicsPipelineDesc MakeStandardReconstructPipelineDesc(
    RI_Format_e color, RI_Format_e position, RI_Format_e normal,
    RI_Format_e shadingNormal, RI_Format_e surface, RI_Format_e depthFormat,
    bool rasterGeometry, bool writesVelocity = false) {
  RIGraphicsPipelineDesc desc = {};
  const uint32_t count = writesVelocity ? 6u : 5u;
  const RI_Format_e f[6] = {color,         position, normal,
                            shadingNormal, surface,  cGraphics::VelocityFormat};

  // No vertex input: the fullscreen/visibility VS pulls everything it needs.
  desc.topology = RI_TOPOLOGY_TRIANGLE_LIST;
  desc.raster.polygonMode = RI_POLYGON_MODE_FILL;
  desc.raster.cullMode = rasterGeometry ? RI_CULL_MODE_BACK : RI_CULL_MODE_NONE;
  desc.raster.frontFace = RI_FRONT_FACE_CLOCKWISE;

  desc.depthStencil.depthTest = rasterGeometry;
  desc.depthStencil.depthWrite = rasterGeometry;
  desc.depthStencil.depthCompare = RI_COMPARE_LESS_EQUAL;

  desc.blendCount = count;
  desc.renderTarget.colorCount = count;
  for (uint32_t i = 0; i < count; ++i) {
    desc.renderTarget.colorFormats[i] = f[i];
    // No blending; every target writes all four channels raw.
    desc.blend[i].blendEnable = false;
    desc.blend[i].writeMask = RI_COLOR_WRITE_RGBA;
  }
  // Depth only exists when this variant rasterizes geometry.
  desc.renderTarget.depthFormat =
      rasterGeometry ? depthFormat : RI_FORMAT_UNKNOWN;
  return desc;
}

// Single opaque full-screen target, no depth, no blend.
RIGraphicsPipelineDesc MakeStandardResolvePipelineDesc(RI_Format_e format) {
  RIGraphicsPipelineDesc desc = {};
  desc.topology = RI_TOPOLOGY_TRIANGLE_LIST;
  desc.raster.polygonMode = RI_POLYGON_MODE_FILL;
  desc.raster.cullMode = RI_CULL_MODE_NONE;
  desc.raster.frontFace = RI_FRONT_FACE_CLOCKWISE;
  desc.blendCount = 1;
  desc.blend[0].blendEnable = false;
  desc.blend[0].writeMask = RI_COLOR_WRITE_RGBA;
  desc.renderTarget.colorCount = 1;
  desc.renderTarget.colorFormats[0] = format;
  return desc;
}

bool CreateDepthSampleView(cGraphics *graphics, uint32_t index,
                           cViewport::StandardViewportState &state) {
  RITextureViewDesc desc = {};
  desc.viewType = RI_VIEWTYPE_SHADER_RESOURCE_2D;
  desc.format = cGraphics::DepthFormat;
  desc.mipNum = 1;
  desc.layerNum = 1;
  RITextureView view = RITextureView::create(
      &graphics->device, state.depthTextures[index].Get(), desc);
  if (view.isEmpty())
    return false;
  state.depthSampleView[index] =
      RISharedPointer<RITextureView>(&graphics->device, view);
  return true;
}

void DeferDepthSampleViews(cGraphics *graphics,
                           cViewport::StandardViewportState &state) {
  for (uint32_t i = 0; i < RI_MAX_SWAPCHAIN_IMAGES; ++i)
    graphics->graphicsDefer.push(state.depthSampleView[i]);
}

void MoveDepthSampleViews(cViewport::StandardViewportState &destination,
                          cViewport::StandardViewportState &source) {
  for (uint32_t i = 0; i < RI_MAX_SWAPCHAIN_IMAGES; ++i)
    destination.depthSampleView[i] = std::move(source.depthSampleView[i]);
}

// Names an image for Vulkan validation messages and captures.
// RITexture::setDebugObjectName dispatches to vkSetDebugUtilsObjectNameEXT or
// ID3D12Object::SetName, so both backends report the image by name instead of a
// bare handle.
static void NameStandardImage(cGraphics *graphics, RITexture &texture,
                              const char *name) {
  if (!graphics || !name || texture.isEmpty())
    return;
  texture.setDebugObjectName(&graphics->device, name);
}

// StandardCull.h has to mirror these by value: it is included from Slang,
// which cannot see the C++-only headers that define them. Assert the mirrors
// here, where both are visible, so a renumber cannot silently desync the
// kernel's flag tests from the engine's.
static_assert(kStandardCullShadowCasterBit == eRenderableFlag_ShadowCaster,
              "StandardCull.h shadow-caster mirror is stale");
static_assert(kStandardCullVariabilityStatic == eObjectVariabilityFlag_Static,
              "StandardCull.h static-variability mirror is stale");
static_assert(kStandardCullVariabilityDynamic == eObjectVariabilityFlag_Dynamic,
              "StandardCull.h dynamic-variability mirror is stale");

// Camera records live one per occlusion-testing tile per frame; only the camera
// pass allocates them, so a small ring is plenty.
static constexpr uint32_t kStandardCullMaxCameras = 64;

// Draws the translucent occlusion cull can cover in one frame. Each one costs a
// 20-byte command slot and a 48-byte candidate; past this the pass falls back
// to direct draws rather than culling part of a sorted list.
static constexpr uint32_t kStandardTranslucentMaxDraws = 4096;

// Water is only left out while the camera is within this far (metres) and this
// much turning (1 degree) of where the cull saw it hidden.
static constexpr float kWaterWatchMove = 0.5f;
static constexpr float kWaterWatchTurnCos = 0.99985f;

// Opaque draws the camera cull can cover in one frame.
static constexpr uint32_t kStandardCameraMaxDraws = 16384;
// Persistent visibility slots. A renderable maps to one by hashing its cookie,
// so two can collide: the loser is either drawn in phase 1 while hidden (depth
// rejects it) or skipped there and picked up by phase 2. Costs efficiency,
// never correctness, which is what lets this be a plain lossy table.
static constexpr uint32_t kStandardCullVisibilityKeys = 65536;

// Each occlusion pass reserves one tile and a group per candidate batch.
static constexpr uint32_t kStandardCullGroupRing =
    (kStandardCameraMaxDraws + kStandardTranslucentMaxDraws) /
        kStandardCullGroupSize +
    kStandardCullMaxCameras;

} // namespace

cStandardRenderer::cStandardRenderer(cGraphics *apGraphics,
                                     cResources *apResources)
    : iRenderer(apGraphics, apResources), m_visibility(nullptr),
      m_fallback(nullptr), m_reconstruct(nullptr), m_lighting(nullptr) {
  m_environment =
      std::make_unique<cStandardEnvironmentPass>(mpGraphics, apResources);
  m_particles =
      std::make_unique<cStandardParticlePass>(mpGraphics, apResources);
  m_decals = std::make_unique<cStandardDecalPass>(mpGraphics, apResources);
  m_occlusionCull =
      std::make_unique<cStandardShadowCullPass>(mpGraphics, apResources);
  m_hiZ = std::make_unique<cStandardHiZPass>(mpGraphics, apResources);
  m_halo = std::make_unique<cStandardHaloPass>(mpGraphics, apResources);
  m_translucent =
      std::make_unique<cStandardTranslucentPass>(mpGraphics, apResources);
  m_water = std::make_unique<cStandardWaterPass>(mpGraphics, apResources);
  m_ambientOcclusion =
      std::make_unique<cStandardAmbientOcclusionPass>(mpGraphics, apResources);
  m_depthOfField =
      std::make_unique<cStandardDepthOfFieldPass>(mpGraphics, apResources);
  m_radianceCascades =
      std::make_unique<cStandardRadianceCascades>(mpGraphics, apResources);
  m_forceFallback = std::getenv("HPL_STANDARD_FORCE_FALLBACK") != nullptr;
  RISegmentAllocDesc desc = {};
  desc.numSegments = RI_NUMBER_FRAMES_FLIGHT;
  desc.elementStride = sizeof(VkDrawIndirectCommand);
  desc.maxElements = kObjectSlotCapacity;
  m_indirectSegment = RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS>(&desc);
  // Host-built: the two-phase camera cull only rewrites each command's
  // instanceCount word.
  m_indirectDrawBuffer.Create(
      &mpGraphics->device, kObjectSlotCapacity, sizeof(VkDrawIndirectCommand),
      /*hostWritten*/ true, "StandardRenderer.indirectDraw");
  m_indirectDrawFirstUse = true;
  CreateCullBuffers();
  // Like cRendererSimple: cGraphics::Init no longer loads renderers, and Draw
  // returns immediately until the fallback and lighting programs exist.
  if (!LoadData())
    HPL_Error(
        "Graphics", false,
        "Standard renderer failed to load its shaders; nothing will render. "
        "See log.");
}

// GPU cull buffers. Created here rather than in LoadData's body so both the
// constructor and a shader hot-reload land on the same code, and idempotent so
// LoadData can call it after DestroyData has handed the old ones back.
//
// The inputs stay host-mapped: the host writes each one linearly once per Draw
// and the GPU only reads them, so a staged device-local copy would add an
// upload for no benefit.
void cStandardRenderer::CreateCullBuffers() {
  // Buffer classification matters here, because D3D12 upload heaps cannot carry
  // UAV flags (RID3D12Buffer.cpp rejects HOST_UPLOAD + SHADER_RESOURCE_STORAGE
  // outright). The cull kernel splits its set cleanly:
  //
  //   read-only  (StructuredBuffer,   t#) -- candidates, tiles, groups, cameras
  //   read/write (RWStructuredBuffer, u#) -- indirect commands, counts,
  //   visibility
  //
  // The read-only ones stay host-mapped and ask only for SHADER_RESOURCE; both
  // that and SHADER_RESOURCE_STORAGE map to VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
  // on Vulkan (RIVK.h), so this is a no-op there, and RIProgram picks SRV vs
  // UAV from the reflected register class rather than the descriptor type, so
  // the binding side is unchanged on both backends.
  //
  // The read/write ones must be device-local; they are seeded through the
  // uploader / staged copies instead of direct host writes.
  const auto makeCullBuffer =
      [&](RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS> *segment,
          struct RIBuffer *buffer, uint32_t elements, uint32_t stride,
          uint32_t usage, bool deviceLocal, const char *debugName) {
        if (!buffer->isEmpty())
          return;
        RISegmentAllocDesc segmentDesc = {};
        segmentDesc.numSegments = RI_NUMBER_FRAMES_FLIGHT;
        segmentDesc.elementStride = stride;
        segmentDesc.maxElements = elements;
        *segment = RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS>(&segmentDesc);
        *buffer = detail::CreateBindlessSlotBuffer(&mpGraphics->device,
                                                   elements, stride, usage,
                                                   deviceLocal, debugName);
      };
  makeCullBuffer(&m_occlusionCullTileSegment, &m_occlusionCullTileBuffer,
                 kStandardCullMaxCameras, sizeof(StandardCullTile),
                 RI_BUFFER_USAGE_SHADER_RESOURCE, false,
                 "StandardRenderer.occlusionCullTiles");
  makeCullBuffer(&m_occlusionCullGroupSegment, &m_occlusionCullGroupBuffer,
                 kStandardCullGroupRing, sizeof(StandardCullGroup),
                 RI_BUFFER_USAGE_SHADER_RESOURCE, false,
                 "StandardRenderer.occlusionCullGroups");
  makeCullBuffer(&m_cullCameraSegment, &m_cullCameraBuffer,
                 kStandardCullMaxCameras, sizeof(StandardCullCamera),
                 RI_BUFFER_USAGE_SHADER_RESOURCE, false,
                 "StandardRenderer.cullCameras");
  // Written by the host and rewritten by the kernel, so it takes the staged
  // path rather than makeCullBuffer's single host-mapped allocation.
  {
    RISegmentAllocDesc segmentDesc = {};
    segmentDesc.numSegments = RI_NUMBER_FRAMES_FLIGHT;
    segmentDesc.elementStride = sizeof(VkDrawIndexedIndirectCommand);
    segmentDesc.maxElements = kStandardTranslucentMaxDraws;
    m_translucentCommandSegment =
        RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS>(&segmentDesc);
    // Host-built: instance-mask mode rewrites one word of a command the host
    // already sorted and wrote.
    m_translucentCommandBuffer.Create(
        &mpGraphics->device, kStandardTranslucentMaxDraws,
        sizeof(VkDrawIndexedIndirectCommand), /*hostWritten*/ true,
        "StandardRenderer.translucentCommands");
    m_translucentCommandFirstUse = true;
  }
  makeCullBuffer(&m_translucentCandidateSegment, &m_translucentCandidateBuffer,
                 kStandardTranslucentMaxDraws, sizeof(StandardCullCandidate),
                 RI_BUFFER_USAGE_SHADER_RESOURCE, false,
                 "StandardRenderer.translucentCandidates");
  makeCullBuffer(&m_cameraCandidateSegment, &m_cameraCandidateBuffer,
                 kStandardCameraMaxDraws, sizeof(StandardCullCandidate),
                 RI_BUFFER_USAGE_SHADER_RESOURCE, false,
                 "StandardRenderer.cameraCullCandidates");
  // The shared cull kernel reflects a count buffer in every mode.
  makeCullBuffer(&m_cullDrawCountSegment, &m_cullDrawCountBuffer,
                 kStandardCullMaxCameras, sizeof(uint32_t),
                 RI_BUFFER_USAGE_INDIRECT |
                     RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE,
                 true, "StandardRenderer.cullDrawCounts");
  // Persistent across frames, so no segment allocator. The kernel both reads
  // and writes it (gCullVisibility is an RWStructuredBuffer), so it has to be
  // device-local -- a host-mapped UAV is exactly what D3D12 upload heaps
  // cannot express. Every entry must start "not visible", which makes the
  // first frame after a (re)create draw everything in phase 2 and nothing in
  // phase 1; the RI layer has no fillBuffer, so the seed is staged through the
  // uploader the way cGpuParticleSystem::ClearSlice does.
  if (m_cullVisibilityBuffer.isEmpty()) {
    m_cullVisibilityBuffer = detail::CreateBindlessSlotBuffer(
        &mpGraphics->device, kStandardCullVisibilityKeys, sizeof(uint32_t),
        RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE | RI_BUFFER_USAGE_TRANSFER_DST,
        /*deviceLocalOnly*/ true, "StandardRenderer.cullVisibility");
    ZeroCullVisibility();
  }
}

// Whether this device can express the Hi-Z build's combined read+write state.
// Vulkan always can (VK_IMAGE_LAYOUT_GENERAL); D3D12 needs the enhanced-barrier
// path, which pins a simultaneous-access texture's layout to COMMON.
static bool HiZBarriersUsable(const RIDevice &device) {
#if (DEVICE_IMPL_D3D12)
  if (RIIsTargetSelected(RI_DEVICE_API_D3D12))
    return device.physicalAdapter.isEnchancedBarrierSupported != 0;
#endif
  (void)device;
  return true;
}

bool StagedIndirectBuffer::isEmpty() const {
  if (staged)
    return host.isEmpty() || host.mappedAddress == nullptr || device.isEmpty();
  return host.isEmpty() && device.isEmpty();
}

bool StagedIndirectBuffer::Create(RIDevice *dev, uint64_t elements,
                                  size_t stride, bool hostWritten,
                                  const char *debugName) {
  if (!isEmpty())
    return true;
  const uint32_t commandUsage = RI_BUFFER_USAGE_INDIRECT |
                                RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE |
                                RI_BUFFER_USAGE_TRANSFER_SRC |
                                RI_BUFFER_USAGE_TRANSFER_DST;

  if (!hostWritten) {
    // Kernel-authored commands: nothing maps it, so one device-local buffer
    // serves both backends.
    device =
        detail::CreateBindlessSlotBuffer(dev, elements, stride, commandUsage,
                                         /*deviceLocalOnly*/ true, debugName);
    staged = false;
    return !isEmpty();
  }

  // Only D3D12 needs the split; Vulkan keeps the single host-mapped buffer the
  // renderer has always used, so the shipping backend is untouched.
  staged = false;
#if (DEVICE_IMPL_D3D12)
  staged = RIIsTargetSelected(RI_DEVICE_API_D3D12);
#endif
  // When staged the host side is pure staging: transfer source only, which an
  // upload heap will accept alongside a mapping.
  host = detail::CreateBindlessSlotBuffer(dev, elements, stride,
                                          staged ? RI_BUFFER_USAGE_TRANSFER_SRC
                                                 : commandUsage,
                                          /*deviceLocalOnly*/ false, debugName);
  if (host.isEmpty())
    return false;
  if (staged)
    device =
        detail::CreateBindlessSlotBuffer(dev, elements, stride, commandUsage,
                                         /*deviceLocalOnly*/ true, debugName);
  return !isEmpty();
}

void StagedIndirectBuffer::Defer(cGraphics *graphics) {
  const auto retire = [&](RIBuffer *buffer) {
    if (buffer->isEmpty())
      return;
    graphics->graphicsDefer.push(std::function<void()>(
        [owned = std::move(*buffer), dev = &graphics->device]() mutable {
          owned.dispose(dev);
        }));
    *buffer = {};
  };
  retire(&host);
  retire(&device);
  staged = false;
}

void StagedIndirectBuffer::Flush(RIDevice *dev, RICmd *cmd, uint64_t byteOffset,
                                 uint64_t byteSize, bool firstUse,
                                 bool cullFollows) {
  if (!staged || byteSize == 0 || isEmpty())
    return;
  // A previous frame's draw left the buffer as draw arguments; a freshly
  // created one has no contents worth preserving.
  const uint32_t before = firstUse ? RI_RESOURCE_STATE_UNDEFINED
                                   : RI_RESOURCE_STATE_INDIRECT_ARGUMENT;
  const uint32_t beforeStage =
      firstUse ? RI_STAGE_NONE : RI_STAGE_DRAW_INDIRECT;
  cmd->vk_d3d12_bufferBarrier(RIBufferBarrier(
      &device, before, RI_RESOURCE_STATE_COPY_DST, beforeStage, RI_STAGE_COPY));
  cmd->copyBuffer(dev, &host, byteOffset, &device, byteOffset, byteSize);
  // A cull dispatch rewrites instanceCount next and its own closing barrier
  // declares STORAGE_WRITE as the before-state; without one the draw reads the
  // commands straight from here, so they have to land as arguments instead.
  cmd->vk_d3d12_bufferBarrier(RIBufferBarrier(
      &device, RI_RESOURCE_STATE_COPY_DST,
      cullFollows ? RI_RESOURCE_STATE_STORAGE_WRITE
                  : RI_RESOURCE_STATE_INDIRECT_ARGUMENT,
      RI_STAGE_COPY, cullFollows ? RI_STAGE_COMPUTE : RI_STAGE_DRAW_INDIRECT));
}

// Seeds the whole visibility buffer to zero. Separate from CreateCullBuffers so
// the same path covers a fresh create and any later reset.
void cStandardRenderer::ZeroCullVisibility() {
  if (m_cullVisibilityBuffer.isEmpty())
    return;
  const size_t bytes =
      static_cast<size_t>(kStandardCullVisibilityKeys) * sizeof(uint32_t);

  RIResourceBufferTransaction transaction = {};
  transaction.target = m_cullVisibilityBuffer;
  transaction.size = bytes;
  transaction.offset = 0;
  // Freshly created (or about to be reinterpreted wholesale), so nothing in it
  // needs to survive -- UNDEFINED lets the backend discard rather than
  // preserve.
  transaction.currentState = RI_RESOURCE_STATE_UNDEFINED;
  transaction.currentStages = RI_STAGE_NONE;
  transaction.postState = RI_RESOURCE_STATE_UNORDERED_ACCESS;
  transaction.postStages = RI_STAGE_COMPUTE;
  RI_ResourceBeginCopyBuffer(&mpGraphics->device, &mpGraphics->uploader,
                             &transaction);
  if (!transaction.mapped.data) {
    HPL_Error(
        "Graphics", false,
        "Standard renderer: could not stage the cull visibility seed (%zu "
        "bytes); occlusion culling is off this run",
        bytes);
    return;
  }
  std::memset(transaction.mapped.data, 0, bytes);
  RI_ResourceEndCopyBuffer(&mpGraphics->device, &mpGraphics->uploader,
                           &transaction);
}

// Hands every cull buffer back through the deferral queue. Without this they
// outlive the device: DestroyData used to free only the two indirect-draw
// buffers, so the rest showed up as live VMA allocations at teardown.
void cStandardRenderer::DisposeCullBuffers() {
  if (!mpGraphics)
    return;
  const auto retire = [&](struct RIBuffer *buffer) {
    if (buffer->isEmpty())
      return;
    mpGraphics->graphicsDefer.push(std::function<void()>(
        [owned = std::move(*buffer), device = &mpGraphics->device]() mutable {
          owned.dispose(device);
        }));
    *buffer = {};
  };
  retire(&m_occlusionCullTileBuffer);
  retire(&m_occlusionCullGroupBuffer);
  retire(&m_cullDrawCountBuffer);
  retire(&m_cullCameraBuffer);
  m_translucentCommandBuffer.Defer(mpGraphics);
  retire(&m_translucentCandidateBuffer);
  retire(&m_cameraCandidateBuffer);
  m_cameraCandidateMirror.clear();
  retire(&m_cullVisibilityBuffer);
  for (VisibilityWatchSlot &slot : m_visibilityWatchSlots) {
    retire(&slot.buffer);
    slot.timeline = 0;
  }
}

void cStandardRenderer::HarvestVisibilityWatch() {
  const uint64_t completed =
      mpGraphics->graphicsTimeline.completed(&mpGraphics->device);
  for (VisibilityWatchSlot &slot : m_visibilityWatchSlots) {
    if (!slot.timeline || slot.timeline > completed)
      continue;
    slot.timeline = 0;
    if (slot.frame <= m_visibilityWatchResults.Frame())
      continue;
    slot.buffer.invalidateMappedRange(&mpGraphics->device, 0, 0);
    const auto *counts = static_cast<const uint32_t *>(slot.buffer.mappedAddress);
    if (!counts)
      continue;
    m_visibilityWatchResults.Begin(slot.frame);
    for (const WatchedCommand &command : slot.commands)
      m_visibilityWatchResults.Add(command.cookie, counts[command.word] != 0u);
    m_visibilityWatchOrigin = slot.origin;
    m_visibilityWatchForward = slot.forward;
  }
  // This frame's slot; its previous use has left the GPU.
  VisibilityWatchSlot &slot =
      m_visibilityWatchSlots[mpGraphics->frameIndex % RI_NUMBER_FRAMES_FLIGHT];
  if (slot.frame != mpGraphics->frameIndex) {
    slot.timeline = 0;
    slot.frame = mpGraphics->frameIndex;
    slot.commands.clear();
  }
}

cStandardRenderer::VisibilityWatchSlot *cStandardRenderer::CurrentWatchSlot() {
  VisibilityWatchSlot &slot =
      m_visibilityWatchSlots[mpGraphics->frameIndex % RI_NUMBER_FRAMES_FLIGHT];
  // The watched solids' counts, then the translucent commands.
  if (slot.buffer.isEmpty())
    slot.buffer = RIBuffer::create(
        &mpGraphics->device,
        {kMaxWatchedDraws * sizeof(uint32_t) +
             kStandardTranslucentMaxDraws * sizeof(VkDrawIndexedIndirectCommand),
         RI_BUFFER_USAGE_TRANSFER_DST, RI_MEMORY_HOST_READBACK, 0});
  return slot.buffer.isEmpty() ? nullptr : &slot;
}

void cStandardRenderer::RecordTranslucentVisibility(
    uint32_t firstCommand, uint32_t count,
    const std::vector<WatchedCommand> &commands, cFrustum *frustum) {
  VisibilityWatchSlot *slot = commands.empty() ? nullptr : CurrentWatchSlot();
  if (!slot)
    return;
  RICmd *cmd = &mpGraphics->primary.cmds[0];
  RIBuffer *source = m_translucentCommandBuffer.gpu();
  constexpr uint64_t kStride = sizeof(VkDrawIndexedIndirectCommand);
  cmd->vk_d3d12_bufferBarrier(RIBufferBarrier(
      source, RI_RESOURCE_STATE_INDIRECT_ARGUMENT, RI_RESOURCE_STATE_COPY_SRC,
      RI_STAGE_DRAW_INDIRECT, RI_STAGE_COPY));
  cmd->copyBuffer(&mpGraphics->device, source, firstCommand * kStride,
                  &slot->buffer, kMaxWatchedDraws * sizeof(uint32_t),
                  count * kStride);
  cmd->vk_d3d12_bufferBarrier(RIBufferBarrier(
      source, RI_RESOURCE_STATE_COPY_SRC, RI_RESOURCE_STATE_INDIRECT_ARGUMENT,
      RI_STAGE_COPY, RI_STAGE_DRAW_INDIRECT));
  slot->commands.insert(slot->commands.end(), commands.begin(), commands.end());
  slot->origin = frustum->GetOrigin();
  slot->forward = frustum->GetForward();
  slot->timeline = mpGraphics->graphicsTimeline.pending() + 1;
}

void cStandardRenderer::RecordVisibilityWatch(
    RIBuffer *commands, const std::vector<WatchedDraw> &draws) {
  VisibilityWatchSlot *slot =
      draws.empty() || !commands ? nullptr : CurrentWatchSlot();
  if (!slot)
    return;
  RIDevice *device = &mpGraphics->device;
  RICmd *cmd = &mpGraphics->primary.cmds[0];
  cmd->vk_d3d12_bufferBarrier(RIBufferBarrier(
      commands, RI_RESOURCE_STATE_INDIRECT_ARGUMENT, RI_RESOURCE_STATE_COPY_SRC,
      RI_STAGE_DRAW_INDIRECT, RI_STAGE_COPY));
  for (const WatchedDraw &draw : draws) {
    const uint32_t word = uint32_t(slot->commands.size());
    if (word >= kMaxWatchedDraws)
      break;
    cmd->copyBuffer(device, commands, draw.byteOffset, &slot->buffer,
                    word * sizeof(uint32_t), sizeof(uint32_t));
    slot->commands.push_back({draw.cookie, word});
  }
  cmd->vk_d3d12_bufferBarrier(RIBufferBarrier(
      commands, RI_RESOURCE_STATE_COPY_SRC, RI_RESOURCE_STATE_INDIRECT_ARGUMENT,
      RI_STAGE_COPY, RI_STAGE_DRAW_INDIRECT));
  slot->timeline = mpGraphics->graphicsTimeline.pending() + 1;
}

cStandardRenderer::~cStandardRenderer() { DestroyData(); }

bool cStandardRenderer::LoadData() {
  if (!mpResources || !mpGraphics->globalset) {
    HPL_Error(
        "Graphics", false,
        "Standard renderer: resources or global managed sets are not ready");
    return false;
  }
  auto loadPass = [](bool loaded, const char *name) {
    if (!loaded)
      HPL_Error("Graphics", false, "Standard renderer: %s pass failed to load",
                name);
    return loaded;
  };
  if (!loadPass(m_environment && m_environment->LoadData(), "environment"))
    return false;
  if (!loadPass(m_particles && m_particles->LoadData(), "particle"))
    return false;
  if (!loadPass(m_decals && m_decals->LoadData(), "decal"))
    return false;
  if (!loadPass(m_translucent && m_translucent->LoadData(), "translucent"))
    return false;
  if (!loadPass(m_water && m_water->LoadData(), "water"))
    return false;
  if (!loadPass(m_occlusionCull && m_occlusionCull->LoadData(),
                "occlusion cull"))
    return false;
  // The pyramid is held in a combined SHADER_RESOURCE + UNORDERED_ACCESS state
  // for the whole build, which only a COMMON-pinned simultaneous-access texture
  // admits -- and only the enhanced-barrier path pins it (RID3D12Barrier.cpp).
  // The legacy ResourceBarrier fallback has no equivalent, so the same build
  // would be a genuine state conflict there. Camera occlusion culling degrades
  // to frustum-only rather than reading a corrupt pyramid.
  m_hiZLoaded =
      m_hiZ && HiZBarriersUsable(mpGraphics->device) && m_hiZ->LoadData();
  if (!m_hiZLoaded)
    HPL_Warning("Graphics", false,
                "Standard renderer: HiZ pass unavailable; camera occlusion "
                "culling is off this run");
  // AO is optional: without it the light pass reads a cleared fallback.
  m_ambientOcclusionLoaded =
      m_ambientOcclusion && m_ambientOcclusion->LoadData();
  if (!m_ambientOcclusionLoaded)
    HPL_Warning("Graphics", false,
                "Standard renderer: ambient occlusion pass failed to load; AO "
                "disabled");
  // Depth of field is optional: scripts that turn it on get a sharp image.
  m_depthOfFieldLoaded = m_depthOfField && m_depthOfField->LoadData();
  if (!m_depthOfFieldLoaded)
    HPL_Warning(
        "Graphics", false,
        "Standard renderer: depth of field pass failed to load; depth of "
        "field disabled");
  m_radianceCascadesLoaded =
      m_radianceCascades && m_radianceCascades->LoadData();
  if (m_indirectDrawBuffer.isEmpty()) {
    RISegmentAllocDesc desc = {};
    desc.numSegments = RI_NUMBER_FRAMES_FLIGHT;
    desc.elementStride = sizeof(VkDrawIndirectCommand);
    desc.maxElements = kObjectSlotCapacity;
    m_indirectSegment = RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS>(&desc);
    m_indirectDrawBuffer.Create(
        &mpGraphics->device, kObjectSlotCapacity, sizeof(VkDrawIndirectCommand),
        /*hostWritten*/ true, "StandardRenderer.indirectDraw");
    m_indirectDrawFirstUse = true;
  }
  // DestroyData hands these back, so a hot-reload has to rebuild them before
  // any pass binds them again.
  CreateCullBuffers();
  const RIBindlessLayout external[] = {
      mpGraphics->globalset->m_bindlessSet.layout()};
  auto load = [&](std::shared_ptr<RIProgram> &program, const char *file,
                  const char *name) -> bool {
    auto vertBin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                              file, "vsMain");
    auto fragBin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                              file, "psMain");
    if (vertBin.empty() || fragBin.empty())
      return false;
    auto replacement = std::make_shared<RIProgram>();
    std::array<RIProgram::ModuleStage, 2> stages = {
        RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_VERTEX, vertBin,
                               "vsMain"},
        RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_FRAGMENT, fragBin,
                               "psMain"}};
    replacement->initialize(&mpGraphics->device, stages, external, name);
    auto old = std::move(program);
    program = std::move(replacement);
    if (old) {
      mpGraphics->graphicsDefer.push(std::function<void()>(
          [old = std::move(old), device = &mpGraphics->device]() mutable {
            old->dispose(device);
          }));
    }
    // RIProgram::initialize has no result; shader presence is the established
    // success contract for these prevalidated renderer modules.
    return true;
  };
  auto retire = [&](std::shared_ptr<RIProgram> &program) {
    auto old = std::move(program);
    if (old)
      mpGraphics->graphicsDefer.push(std::function<void()>(
          [old = std::move(old), device = &mpGraphics->device]() mutable {
            old->dispose(device);
          }));
  };
  const bool usePacked = !m_forceFallback &&
                         mpGraphics->device.fragmentShaderBarycentricEnabled &&
                         mpGraphics->device.shaderInt16Enabled &&
                         mpGraphics->device.shaderFloat16Enabled &&
                         mpGraphics->device.geometryShaderEnabled;
  if (usePacked) {
    if (!m_visibilityLoaded)
      m_visibilityLoaded =
          load(m_visibility, "Standard.visibility.3d", "Standard.visibility");
    if (!m_reconstructLoaded)
      m_reconstructLoaded = load(m_reconstruct, "Standard.reconstruct.3d",
                                 "Standard.reconstruct");
  } else {
    if (m_visibility)
      retire(m_visibility);
    m_visibilityLoaded = false;
    if (m_reconstruct)
      retire(m_reconstruct);
    m_reconstructLoaded = false;
  }
  if (!m_fallbackLoaded)
    m_fallbackLoaded =
        load(m_fallback, "Standard.fallback.3d", "Standard.fallback");
  if (!m_lightingLoaded)
    m_lightingLoaded = load(m_lighting, "Standard.light.3d", "Standard.light");
  if (!m_lightingRcLoaded)
    m_lightingRcLoaded =
        load(m_lightingRc, "Standard.lightRc.3d", "Standard.lightRc");
  if (!m_radianceCascadesLoaded || !m_lightingRcLoaded)
    HPL_Warning("Graphics", false,
                "Standard renderer could not load RC lighting. Direct lighting "
                "will be unshadowed, "
                "and the gameplay light sensor is off: darkness, photocells "
                "and enemy glow keep "
                "their startup readings.");
  if (!m_lightGridLoaded) {
    auto bin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                          "LightGridBuildPass.cs", "binLights");
    if (!bin.empty()) {
      auto replacement = std::make_shared<RIProgram>();
      std::array<RIProgram::ModuleStage, 1> stages = {RIProgram::ModuleStage{
          RIProgram::PROGRAM_STAGE_COMPUTE, bin, "binLights"}};
      replacement->initialize(&mpGraphics->device, stages, external,
                              "Standard.lightGrid");
      if (m_lightGrid)
        retire(m_lightGrid);
      m_lightGrid = std::move(replacement);
      m_lightGridLoaded = true;
    }
  }
  // Type="Decal" meshes are optional: without the program the accumulators
  // still clear to identity and the resolve is unchanged.
  if (!m_meshDecalLoaded) {
    // Decal.vert/frag each carry two entry points (vsMain/psMain for this pass,
    // vsOcclusion/psOcclusion for cStandardHaloPass), so the entry name is
    // required: on D3D12 a multi-entry source compiles to a lib_6_8 library
    // that no graphics PSO can consume, and loadShaderStage uses the name to
    // pick the per-entry executable. Vulkan resolves to the same .spv either
    // way.
    auto vert = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                           "Decal.vert", "vsMain");
    auto frag = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                           "Decal.frag", "psMain");
    if (!vert.empty() && !frag.empty()) {
      auto replacement = std::make_shared<RIProgram>();
      std::array<RIProgram::ModuleStage, 2> stages = {
          RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_VERTEX, vert,
                                 "vsMain"},
          RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_FRAGMENT, frag,
                                 "psMain"}};
      replacement->initialize(&mpGraphics->device, stages, external,
                              "Standard.meshDecal");
      if (m_meshDecal)
        retire(m_meshDecal);
      m_meshDecal = std::move(replacement);
      m_meshDecalLoaded = true;
    } else if (!m_meshDecalWarned) {
      HPL_Warning("Graphics", false,
                  "Standard renderer: Decal.vert/frag missing; Type=\"Decal\" "
                  "meshes disabled");
      m_meshDecalWarned = true;
    }
  }
  // Also optional: without it Type="Decal" decals on glass are not drawn.
  if (!m_decalGlassLoaded) {
    auto replacement = std::make_shared<RIProgram>();
    if (LoadDecalGlassProgram(mpGraphics, mpResources, external,
                              *replacement)) {
      if (m_decalGlass)
        retire(m_decalGlass);
      m_decalGlass = std::move(replacement);
      m_decalGlassLoaded = true;
    } else if (!m_decalGlassWarned) {
      HPL_Warning("Graphics", false,
                  "Standard renderer: DecalGlass.3d missing; Type=\"Decal\" "
                  "decals on glass disabled");
      m_decalGlassWarned = true;
    }
  }
  return m_fallback && m_fallbackLoaded && m_lighting && m_lightingLoaded;
}

void cStandardRenderer::DestroyData() {
  if (mpGraphics) {
    mpGraphics->graphicsDefer.push(m_aoFallbackView);
    mpGraphics->graphicsDefer.push(m_aoFallbackTexture);
  }
  m_aoFallbackView = {};
  m_aoFallbackTexture = {};
  if (m_hiZ)
    m_hiZ->DestroyData();
  m_hiZLoaded = false;
  if (m_depthOfField)
    m_depthOfField->DestroyData();
  m_depthOfFieldLoaded = false;
  if (m_radianceCascades)
    m_radianceCascades->DestroyData();
  m_radianceCascadesLoaded = false;
  if (auto lightingRc = std::move(m_lightingRc))
    mpGraphics->graphicsDefer.push(
        std::function<void()>([lightingRc = std::move(lightingRc),
                               device = &mpGraphics->device]() mutable {
          lightingRc->dispose(device);
        }));
  m_lightingRcLoaded = false;
  if (auto lightGrid = std::move(m_lightGrid))
    mpGraphics->graphicsDefer.push(
        std::function<void()>([lightGrid = std::move(lightGrid),
                               device = &mpGraphics->device]() mutable {
          lightGrid->dispose(device);
        }));
  m_lightGridLoaded = false;
  auto visibility = std::move(m_visibility);
  auto fallback = std::move(m_fallback);
  auto reconstruct = std::move(m_reconstruct);
  auto lighting = std::move(m_lighting);
  auto environment = std::move(m_environment);
  auto particles = std::move(m_particles);
  auto decals = std::move(m_decals);
  auto translucent = std::move(m_translucent);
  auto water = std::move(m_water);
  auto meshDecal = std::move(m_meshDecal);
  if (m_halo)
    m_halo->DestroyData();
  m_meshDecalLoaded = false;
  if (meshDecal)
    mpGraphics->graphicsDefer.push(
        std::function<void()>([meshDecal = std::move(meshDecal),
                               device = &mpGraphics->device]() mutable {
          meshDecal->dispose(device);
        }));
  m_decalGlassLoaded = false;
  if (auto decalGlass = std::move(m_decalGlass))
    mpGraphics->graphicsDefer.push(
        std::function<void()>([decalGlass = std::move(decalGlass),
                               device = &mpGraphics->device]() mutable {
          decalGlass->dispose(device);
        }));
  if (visibility || fallback || reconstruct || lighting)
    mpGraphics->graphicsDefer.push(std::function<void()>(
        [visibility = std::move(visibility), fallback = std::move(fallback),
         reconstruct = std::move(reconstruct), lighting = std::move(lighting),
         device = &mpGraphics->device]() mutable {
          if (visibility)
            visibility->dispose(device);
          if (fallback)
            fallback->dispose(device);
          if (reconstruct)
            reconstruct->dispose(device);
          if (lighting)
            lighting->dispose(device);
        }));
  m_indirectDrawBuffer.Defer(mpGraphics);
  DisposeCullBuffers();
  m_visibilityLoaded = false;
  m_fallbackLoaded = false;
  m_reconstructLoaded = false;
  m_lightingLoaded = false;
  if (environment)
    environment->DestroyData();
  m_environment = std::move(environment);
  if (particles)
    particles->DestroyData();
  m_particles = std::move(particles);
  if (decals)
    decals->DestroyData();
  m_decals = std::move(decals);
  if (translucent)
    translucent->DestroyData();
  m_translucent = std::move(translucent);
  if (water)
    water->DestroyData();
  m_water = std::move(water);
}

cViewport::StandardViewportState::~StandardViewportState() {
  cGraphics *graphics = Interface<cGraphics>::Get();
  if (!graphics)
    return;
  for (uint32_t i = 0; i < RI_MAX_SWAPCHAIN_IMAGES; ++i) {
    graphics->graphicsDefer.push(renderTarget[i]);
    graphics->graphicsDefer.push(renderTargetView[i]);
    graphics->graphicsDefer.push(renderTargetAttachmentView[i]);
    graphics->graphicsDefer.push(depthTextures[i]);
    graphics->graphicsDefer.push(depthView[i]);
    graphics->graphicsDefer.push(visibilityTexture[i]);
    graphics->graphicsDefer.push(visibilityView[i]);
    graphics->graphicsDefer.push(visibilityAttachmentView[i]);
    graphics->graphicsDefer.push(positionTexture[i]);
    graphics->graphicsDefer.push(positionView[i]);
    graphics->graphicsDefer.push(positionAttachmentView[i]);
    graphics->graphicsDefer.push(normalTexture[i]);
    graphics->graphicsDefer.push(normalView[i]);
    graphics->graphicsDefer.push(normalAttachmentView[i]);
    graphics->graphicsDefer.push(shadingNormalTexture[i]);
    graphics->graphicsDefer.push(shadingNormalView[i]);
    graphics->graphicsDefer.push(shadingNormalAttachmentView[i]);
    graphics->graphicsDefer.push(surfaceTexture[i]);
    graphics->graphicsDefer.push(surfaceView[i]);
    graphics->graphicsDefer.push(surfaceAttachmentView[i]);
    graphics->graphicsDefer.push(materialColorTexture[i]);
    graphics->graphicsDefer.push(materialColorView[i]);
    graphics->graphicsDefer.push(materialColorAttachmentView[i]);
    graphics->graphicsDefer.push(decalColorTexture[i]);
    graphics->graphicsDefer.push(decalColorView[i]);
    graphics->graphicsDefer.push(decalColorAttachmentView[i]);
    graphics->graphicsDefer.push(decalNormalTexture[i]);
    graphics->graphicsDefer.push(decalNormalView[i]);
    graphics->graphicsDefer.push(decalNormalAttachmentView[i]);
    graphics->graphicsDefer.push(decalSpecularTexture[i]);
    graphics->graphicsDefer.push(decalSpecularView[i]);
    graphics->graphicsDefer.push(decalSpecularAttachmentView[i]);
    graphics->graphicsDefer.push(decalMulTexture[i]);
    graphics->graphicsDefer.push(decalMulView[i]);
    graphics->graphicsDefer.push(decalMulAttachmentView[i]);
    graphics->graphicsDefer.push(decalAddTexture[i]);
    graphics->graphicsDefer.push(decalAddView[i]);
    graphics->graphicsDefer.push(decalAddAttachmentView[i]);
    graphics->graphicsDefer.push(environmentTexture[i]);
    graphics->graphicsDefer.push(environmentView[i]);
    graphics->graphicsDefer.push(environmentAttachmentView[i]);
    graphics->graphicsDefer.push(translucentSceneCopy[i]);
    graphics->graphicsDefer.push(translucentSceneCopyView[i]);
    graphics->graphicsDefer.push(waterReflectionTexture[i]);
    graphics->graphicsDefer.push(waterReflectionView[i]);
    graphics->graphicsDefer.push(waterReflectionAttachmentView[i]);
    graphics->graphicsDefer.push(waterReflectionPositionTexture[i]);
    graphics->graphicsDefer.push(waterReflectionPositionView[i]);
    graphics->graphicsDefer.push(waterReflectionPositionAttachmentView[i]);
    graphics->graphicsDefer.push(waterReflectionOpaqueTexture[i]);
    graphics->graphicsDefer.push(waterReflectionOpaqueView[i]);
    graphics->graphicsDefer.push(waterReflectionOpaqueAttachmentView[i]);
    graphics->graphicsDefer.push(waterReflectionDepthTexture[i]);
    graphics->graphicsDefer.push(waterReflectionDepthView[i]);
    graphics->graphicsDefer.push(waterReflectionDepthSampleView[i]);
    graphics->graphicsDefer.push(waterReflectionDepthAttachmentView[i]);
    graphics->graphicsDefer.push(waterSceneCopy[i]);
    graphics->graphicsDefer.push(waterSceneCopyView[i]);
    graphics->graphicsDefer.push(waterReflectionSceneCopy[i]);
    graphics->graphicsDefer.push(waterReflectionSceneCopyView[i]);
    graphics->graphicsDefer.push(aoPreparedDepthTexture[i]);
    graphics->graphicsDefer.push(aoPreparedDepthStorageView[i]);
    graphics->graphicsDefer.push(aoQuarterTexture[i]);
    graphics->graphicsDefer.push(aoQuarterStorageView[i]);
    graphics->graphicsDefer.push(aoTexture[i]);
    graphics->graphicsDefer.push(aoStorageView[i]);
    graphics->graphicsDefer.push(aoView[i]);
  }
  for (uint32_t i = 0; i < RI_MAX_SWAPCHAIN_IMAGES; ++i) {
    if (!velocityTexture[i].isEmpty())
      graphics->graphicsDefer.push(velocityTexture[i]);
    if (!velocityView[i].isEmpty())
      graphics->graphicsDefer.push(velocityView[i]);
    if (!velocityAttachmentView[i].isEmpty())
      graphics->graphicsDefer.push(velocityAttachmentView[i]);
  }
  DeferDepthSampleViews(graphics, *this);
  hiZ.Defer(graphics);
}

cViewport::StandardViewportState::StandardViewportState(
    StandardViewportState &&rhs) noexcept
    : width(rhs.width), height(rhs.height), hiZ(std::move(rhs.hiZ)) {
  for (uint32_t i = 0; i < RI_MAX_SWAPCHAIN_IMAGES; ++i) {
    renderTarget[i] = std::move(rhs.renderTarget[i]);
    renderTargetView[i] = std::move(rhs.renderTargetView[i]);
    renderTargetAttachmentView[i] =
        std::move(rhs.renderTargetAttachmentView[i]);
    depthTextures[i] = std::move(rhs.depthTextures[i]);
    depthView[i] = std::move(rhs.depthView[i]);
    visibilityTexture[i] = std::move(rhs.visibilityTexture[i]);
    visibilityView[i] = std::move(rhs.visibilityView[i]);
    visibilityAttachmentView[i] = std::move(rhs.visibilityAttachmentView[i]);
    positionTexture[i] = std::move(rhs.positionTexture[i]);
    positionView[i] = std::move(rhs.positionView[i]);
    positionAttachmentView[i] = std::move(rhs.positionAttachmentView[i]);
    normalTexture[i] = std::move(rhs.normalTexture[i]);
    normalView[i] = std::move(rhs.normalView[i]);
    normalAttachmentView[i] = std::move(rhs.normalAttachmentView[i]);
    shadingNormalTexture[i] = std::move(rhs.shadingNormalTexture[i]);
    shadingNormalView[i] = std::move(rhs.shadingNormalView[i]);
    shadingNormalAttachmentView[i] =
        std::move(rhs.shadingNormalAttachmentView[i]);
    surfaceTexture[i] = std::move(rhs.surfaceTexture[i]);
    surfaceView[i] = std::move(rhs.surfaceView[i]);
    surfaceAttachmentView[i] = std::move(rhs.surfaceAttachmentView[i]);
    materialColorTexture[i] = std::move(rhs.materialColorTexture[i]);
    materialColorView[i] = std::move(rhs.materialColorView[i]);
    materialColorAttachmentView[i] =
        std::move(rhs.materialColorAttachmentView[i]);
    decalColorTexture[i] = std::move(rhs.decalColorTexture[i]);
    decalColorView[i] = std::move(rhs.decalColorView[i]);
    decalColorAttachmentView[i] = std::move(rhs.decalColorAttachmentView[i]);
    decalNormalTexture[i] = std::move(rhs.decalNormalTexture[i]);
    decalNormalView[i] = std::move(rhs.decalNormalView[i]);
    decalNormalAttachmentView[i] = std::move(rhs.decalNormalAttachmentView[i]);
    decalSpecularTexture[i] = std::move(rhs.decalSpecularTexture[i]);
    decalSpecularView[i] = std::move(rhs.decalSpecularView[i]);
    decalSpecularAttachmentView[i] =
        std::move(rhs.decalSpecularAttachmentView[i]);
    decalColorInitialized[i] = rhs.decalColorInitialized[i];
    rhs.decalColorInitialized[i] = false;
    decalMulTexture[i] = std::move(rhs.decalMulTexture[i]);
    decalMulView[i] = std::move(rhs.decalMulView[i]);
    decalMulAttachmentView[i] = std::move(rhs.decalMulAttachmentView[i]);
    decalAddTexture[i] = std::move(rhs.decalAddTexture[i]);
    decalAddView[i] = std::move(rhs.decalAddView[i]);
    decalAddAttachmentView[i] = std::move(rhs.decalAddAttachmentView[i]);
    environmentTexture[i] = std::move(rhs.environmentTexture[i]);
    environmentView[i] = std::move(rhs.environmentView[i]);
    environmentAttachmentView[i] = std::move(rhs.environmentAttachmentView[i]);
    translucentSceneCopy[i] = std::move(rhs.translucentSceneCopy[i]);
    translucentSceneCopyView[i] = std::move(rhs.translucentSceneCopyView[i]);
    translucentSceneCopyInitialized[i] = rhs.translucentSceneCopyInitialized[i];
    rhs.translucentSceneCopyInitialized[i] = false;
    waterReflectionTexture[i] = std::move(rhs.waterReflectionTexture[i]);
    waterReflectionView[i] = std::move(rhs.waterReflectionView[i]);
    waterReflectionAttachmentView[i] =
        std::move(rhs.waterReflectionAttachmentView[i]);
    waterReflectionPositionTexture[i] =
        std::move(rhs.waterReflectionPositionTexture[i]);
    waterReflectionPositionView[i] =
        std::move(rhs.waterReflectionPositionView[i]);
    waterReflectionPositionAttachmentView[i] =
        std::move(rhs.waterReflectionPositionAttachmentView[i]);
    waterReflectionOpaqueTexture[i] =
        std::move(rhs.waterReflectionOpaqueTexture[i]);
    waterReflectionOpaqueView[i] = std::move(rhs.waterReflectionOpaqueView[i]);
    waterReflectionOpaqueAttachmentView[i] =
        std::move(rhs.waterReflectionOpaqueAttachmentView[i]);
    waterReflectionDepthTexture[i] =
        std::move(rhs.waterReflectionDepthTexture[i]);
    waterReflectionDepthView[i] = std::move(rhs.waterReflectionDepthView[i]);
    waterReflectionDepthSampleView[i] =
        std::move(rhs.waterReflectionDepthSampleView[i]);
    waterReflectionDepthAttachmentView[i] =
        std::move(rhs.waterReflectionDepthAttachmentView[i]);
    waterSceneCopy[i] = std::move(rhs.waterSceneCopy[i]);
    waterSceneCopyView[i] = std::move(rhs.waterSceneCopyView[i]);
    waterReflectionSceneCopy[i] = std::move(rhs.waterReflectionSceneCopy[i]);
    waterReflectionSceneCopyView[i] =
        std::move(rhs.waterReflectionSceneCopyView[i]);
    waterReflectionInitialized[i] = rhs.waterReflectionInitialized[i];
    waterSceneCopyInitialized[i] = rhs.waterSceneCopyInitialized[i];
    waterReflectionSceneCopyInitialized[i] =
        rhs.waterReflectionSceneCopyInitialized[i];
    rhs.waterReflectionInitialized[i] = rhs.waterSceneCopyInitialized[i] =
        rhs.waterReflectionSceneCopyInitialized[i] = false;
    environmentInitialized[i] = rhs.environmentInitialized[i];
    rhs.environmentInitialized[i] = false;
    aoPreparedDepthTexture[i] = std::move(rhs.aoPreparedDepthTexture[i]);
    aoPreparedDepthStorageView[i] =
        std::move(rhs.aoPreparedDepthStorageView[i]);
    aoQuarterTexture[i] = std::move(rhs.aoQuarterTexture[i]);
    aoQuarterStorageView[i] = std::move(rhs.aoQuarterStorageView[i]);
    aoTexture[i] = std::move(rhs.aoTexture[i]);
    aoStorageView[i] = std::move(rhs.aoStorageView[i]);
    aoView[i] = std::move(rhs.aoView[i]);
    aoInitialized[i] = rhs.aoInitialized[i];
    rhs.aoInitialized[i] = false;
  }
  for (uint32_t i = 0; i < RI_MAX_SWAPCHAIN_IMAGES; ++i) {
    velocityTexture[i] = std::move(rhs.velocityTexture[i]);
    velocityView[i] = std::move(rhs.velocityView[i]);
    velocityAttachmentView[i] = std::move(rhs.velocityAttachmentView[i]);
  }
  waterReflection = std::move(rhs.waterReflection);
  haloQueries = std::move(rhs.haloQueries);
  radianceCascades = std::move(rhs.radianceCascades);
  MoveDepthSampleViews(*this, rhs);
  rhs.width = 0;
  rhs.height = 0;
}

cViewport::StandardViewportState &cViewport::StandardViewportState::operator=(
    StandardViewportState &&rhs) noexcept {
  if (this == &rhs)
    return *this;
  this->~StandardViewportState();
  new (this) StandardViewportState(std::move(rhs));
  return *this;
}

void cViewport::StandardViewportState::Update(cGraphics::FrameContext *cntx,
                                              cVector2l size) {
  (void)cntx;
  cGraphics *graphics = Interface<cGraphics>::Get();
  if (!graphics)
    return;

  if (size.x <= 0 || size.y <= 0) {
    *this = StandardViewportState{};
    return;
  }

  const uint32_t widthValue = static_cast<uint32_t>(size.x);
  const uint32_t heightValue = static_cast<uint32_t>(size.y);
  const uint32_t imageCount =
      graphics->swapchain ? graphics->swapchain->imageCount : 0;
  if (imageCount == 0 || imageCount > RI_MAX_SWAPCHAIN_IMAGES) {
    *this = StandardViewportState{};
    return;
  }
  if (width == widthValue && height == heightValue &&
      HasTargets(*this, imageCount))
    return;

  // Build off to the side. A failed image/view creation resets the old state
  // as well, so stale targets at the previous extent cannot be published as
  // the current render extent.
  StandardViewportState replacement;
  replacement.width = widthValue;
  replacement.height = heightValue;
  bool success = true;
  for (uint32_t i = 0; i < imageCount && success; ++i) {
    auto makeAttachmentView = [&](RISharedPointer<RITexture> &texture,
                                  RI_Format_e format,
                                  RISharedPointer<RITextureView> &out) {
      RITextureViewDesc vd = {};
      vd.viewType = RI_VIEWTYPE_COLOR_ATTACHMENT;
      vd.format = format;
      vd.mipNum = 1;
      vd.layerNum = 1;
      RITextureView av =
          RITextureView::create(&graphics->device, texture.Get(), vd);
      out = RISharedPointer<RITextureView>(&graphics->device, av);
      return !av.isEmpty();
    };
    success = CreateViewportColorTexture(
        &graphics->device, widthValue, heightValue, cGraphics::PogoColorFormat,
        RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE |
            RI_USAGE_TRANSFER_SRC |
            static_cast<decltype(RI_USAGE_TRANSFER_SRC)>(0x40),
        &replacement.renderTarget[i], &replacement.renderTargetView[i],
        "StandardViewportState.renderTarget");
    if (success)
      success = makeAttachmentView(replacement.renderTarget[i],
                                   cGraphics::PogoColorFormat,
                                   replacement.renderTargetAttachmentView[i]);
    success =
        success &&
        CreateViewportAttachmentTexture(
            &graphics->device, widthValue, heightValue, cGraphics::DepthFormat,
            RI_USAGE_DEPTH_STENCIL_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
            RI_VIEWTYPE_DEPTH_STENCIL_ATTACHMENT, &replacement.depthTextures[i],
            &replacement.depthView[i], "StandardViewportState.depth");
    if (success)
      success = CreateDepthSampleView(graphics, i, replacement);
    if (success)
      success = replacement.hiZ.Create(graphics, i, widthValue, heightValue);
    // Five full-resolution material MRT outputs. renderTarget is albedo/final
    // HDR; the other four remain available to lighting, post effects, and
    // diagnostics.
    if (graphics->device.physicalAdapter.colorAttachmentMaxNum < 6 ||
        widthValue > 32767 || heightValue > 32767)
      success = false;
    success =
        success &&
        CreateViewportColorTexture(
            &graphics->device, widthValue, heightValue, RI_FORMAT_RGBA32_SFLOAT,
            RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
            &replacement.positionTexture[i], &replacement.positionView[i],
            "StandardViewportState.position");
    success =
        success && makeAttachmentView(replacement.positionTexture[i],
                                      RI_FORMAT_RGBA32_SFLOAT,
                                      replacement.positionAttachmentView[i]);
    success =
        success &&
        CreateViewportColorTexture(
            &graphics->device, widthValue, heightValue, RI_FORMAT_RGBA32_SFLOAT,
            RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
            &replacement.normalTexture[i], &replacement.normalView[i],
            "StandardViewportState.normal");
    success =
        success && makeAttachmentView(replacement.normalTexture[i],
                                      RI_FORMAT_RGBA32_SFLOAT,
                                      replacement.normalAttachmentView[i]);
    success = success &&
              CreateViewportColorTexture(&graphics->device, widthValue,
                                         heightValue, RI_FORMAT_RGBA32_SFLOAT,
                                         RI_USAGE_COLOR_ATTACHMENT |
                                             RI_USAGE_SHADER_RESOURCE,
                                         &replacement.shadingNormalTexture[i],
                                         &replacement.shadingNormalView[i],
                                         "StandardViewportState.shadingNormal");
    success = success &&
              makeAttachmentView(replacement.shadingNormalTexture[i],
                                 RI_FORMAT_RGBA32_SFLOAT,
                                 replacement.shadingNormalAttachmentView[i]);
    success = success &&
              CreateViewportColorTexture(
                  &graphics->device, widthValue, heightValue,
                  cGraphics::VisibilityFormat,
                  RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
                  &replacement.surfaceTexture[i], &replacement.surfaceView[i],
                  "StandardViewportState.surface");
    success =
        success && makeAttachmentView(replacement.surfaceTexture[i],
                                      cGraphics::VisibilityFormat,
                                      replacement.surfaceAttachmentView[i]);
    success = success &&
              CreateViewportColorTexture(
                  &graphics->device, widthValue, heightValue,
                  cGraphics::VelocityFormat,
                  RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
                  &replacement.velocityTexture[i], &replacement.velocityView[i],
                  "StandardViewportState.velocity");
    success =
        success && makeAttachmentView(replacement.velocityTexture[i],
                                      cGraphics::VelocityFormat,
                                      replacement.velocityAttachmentView[i]);

    success =
        success && CreateViewportColorTexture(
                       &graphics->device, widthValue, heightValue,
                       cGraphics::PogoColorFormat,
                       RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
                       &replacement.materialColorTexture[i],
                       &replacement.materialColorView[i],
                       "StandardViewportState.materialColor");
    success = success &&
              makeAttachmentView(replacement.materialColorTexture[i],
                                 cGraphics::PogoColorFormat,
                                 replacement.materialColorAttachmentView[i]);
    success =
        success &&
        CreateViewportColorTexture(
            &graphics->device, widthValue, heightValue,
            cGraphics::PogoColorFormat,
            RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
            &replacement.decalColorTexture[i], &replacement.decalColorView[i],
            "StandardViewportState.decalColor");
    success =
        success && makeAttachmentView(replacement.decalColorTexture[i],
                                      cGraphics::PogoColorFormat,
                                      replacement.decalColorAttachmentView[i]);
    for (auto target :
         {std::make_tuple(&replacement.decalNormalTexture[i],
                          &replacement.decalNormalView[i],
                          &replacement.decalNormalAttachmentView[i],
                          RI_FORMAT_RGBA32_SFLOAT,
                          "StandardViewportState.decalNormal"),
          std::make_tuple(&replacement.decalSpecularTexture[i],
                          &replacement.decalSpecularView[i],
                          &replacement.decalSpecularAttachmentView[i],
                          cGraphics::PogoColorFormat,
                          "StandardViewportState.decalSpecular")}) {
      success =
          success &&
          CreateViewportColorTexture(
              &graphics->device, widthValue, heightValue, std::get<3>(target),
              RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
              std::get<0>(target), std::get<1>(target), std::get<4>(target));
      success = success &&
                makeAttachmentView(*std::get<0>(target), std::get<3>(target),
                                   *std::get<2>(target));
    }
    for (auto target : {std::make_tuple(&replacement.decalMulTexture[i],
                                        &replacement.decalMulView[i],
                                        &replacement.decalMulAttachmentView[i],
                                        "StandardViewportState.decalMul"),
                        std::make_tuple(&replacement.decalAddTexture[i],
                                        &replacement.decalAddView[i],
                                        &replacement.decalAddAttachmentView[i],
                                        "StandardViewportState.decalAdd")}) {
      success =
          success &&
          CreateViewportColorTexture(
              &graphics->device, widthValue, heightValue,
              cGraphics::PogoColorFormat,
              RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
              std::get<0>(target), std::get<1>(target), std::get<3>(target));
      success = success && makeAttachmentView(*std::get<0>(target),
                                              cGraphics::PogoColorFormat,
                                              *std::get<2>(target));
    }
    replacement.aoInitialized[i] = false;
    success =
        success &&
        CreateViewportColorTexture(
            &graphics->device, widthValue, heightValue,
            cGraphics::PogoColorFormat,
            RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE |
                RI_USAGE_TRANSFER_SRC |
                static_cast<decltype(RI_USAGE_TRANSFER_SRC)>(0x40),
            &replacement.environmentTexture[i], &replacement.environmentView[i],
            "StandardViewportState.environment");
    if (success) {
      RITextureViewDesc vd = {};
      vd.viewType = RI_VIEWTYPE_COLOR_ATTACHMENT;
      vd.format = cGraphics::PogoColorFormat;
      vd.mipNum = 1;
      vd.layerNum = 1;
      RITextureView av = RITextureView::create(
          &graphics->device, replacement.environmentTexture[i].Get(), vd);
      replacement.environmentAttachmentView[i] =
          RISharedPointer<RITextureView>(&graphics->device, av);
      success = !av.isEmpty();
    }
    success =
        success && CreateViewportColorTexture(
                       &graphics->device, widthValue, heightValue,
                       cGraphics::PogoColorFormat,
                       RI_USAGE_SHADER_RESOURCE | RI_USAGE_TRANSFER_DST |
                           static_cast<decltype(RI_USAGE_TRANSFER_DST)>(0x40),
                       &replacement.translucentSceneCopy[i],
                       &replacement.translucentSceneCopyView[i],
                       "StandardViewportState.translucentSceneCopy");

    const uint32_t quarterWidth = (widthValue + 3) / 4;
    const uint32_t quarterHeight = (heightValue + 3) / 4;

    // Ambient occlusion textures are optional. Allocation failure clears only
    // AO members without invalidating the viewport.
    {
      bool aoSuccess = true;

      // Allocate AO resources: aoPreparedDepthTexture, aoQuarterTexture,
      // aoTexture. The two quarter-resolution arrays hold one slice per
      // full-resolution offset in a 4x4 block and are only ever read as storage
      // images.
      static constexpr uint32_t kAOSlices = 16;
      aoSuccess = aoSuccess &&
                  CreateViewportAttachmentTexture(
                      &graphics->device, quarterWidth, quarterHeight,
                      RI_FORMAT_R16_SFLOAT, RI_USAGE_SHADER_RESOURCE_STORAGE,
                      RI_VIEWTYPE_SHADER_RESOURCE_STORAGE_2D_ARRAY,
                      &replacement.aoPreparedDepthTexture[i],
                      &replacement.aoPreparedDepthStorageView[i],
                      "StandardViewportState.aoPreparedDepth", kAOSlices);
      aoSuccess = aoSuccess &&
                  CreateViewportAttachmentTexture(
                      &graphics->device, quarterWidth, quarterHeight,
                      RI_FORMAT_R16_SFLOAT, RI_USAGE_SHADER_RESOURCE_STORAGE,
                      RI_VIEWTYPE_SHADER_RESOURCE_STORAGE_2D_ARRAY,
                      &replacement.aoQuarterTexture[i],
                      &replacement.aoQuarterStorageView[i],
                      "StandardViewportState.aoQuarter", kAOSlices);
      // Written by reinterleave, cleared to 1 first, sampled by the light pass.
      aoSuccess =
          aoSuccess &&
          CreateViewportAttachmentTexture(
              &graphics->device, widthValue, heightValue, RI_FORMAT_R16_SFLOAT,
              RI_USAGE_SHADER_RESOURCE_STORAGE | RI_USAGE_SHADER_RESOURCE |
                  RI_USAGE_TRANSFER_DST,
              RI_VIEWTYPE_SHADER_RESOURCE_STORAGE_2D, &replacement.aoTexture[i],
              &replacement.aoStorageView[i], "StandardViewportState.ao");
      // Create additional shader resource view for aoTexture (optional, doesn't
      // fail AO)
      if (!replacement.aoTexture[i].isEmpty()) {
        RITextureViewDesc aoShaderView = {};
        aoShaderView.viewType = RI_VIEWTYPE_SHADER_RESOURCE_2D;
        aoShaderView.format = RI_FORMAT_R16_SFLOAT;
        aoShaderView.mipNum = 1;
        aoShaderView.layerNum = 1;
        RITextureView aoShaderViewObj = RITextureView::create(
            &graphics->device, replacement.aoTexture[i].Get(), aoShaderView);
        if (!aoShaderViewObj.isEmpty()) {
          replacement.aoView[i] = RISharedPointer<RITextureView>(
              &graphics->device, aoShaderViewObj);
        }
      }

      // If any AO allocation failed, clear all AO members but keep success
      // intact
      if (!aoSuccess) {
        replacement.aoPreparedDepthTexture[i] = {};
        replacement.aoPreparedDepthStorageView[i] = {};
        replacement.aoQuarterTexture[i] = {};
        replacement.aoQuarterStorageView[i] = {};
        replacement.aoTexture[i] = {};
        replacement.aoStorageView[i] = {};
        replacement.aoView[i] = {};
      }
    }

    const uint32_t reflectionWidth = std::max(1u, widthValue / 2u);
    const uint32_t reflectionHeight = std::max(1u, heightValue / 2u);
    success =
        success && CreateViewportColorTexture(
                       &graphics->device, reflectionWidth, reflectionHeight,
                       cGraphics::PogoColorFormat,
                       RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE |
                           RI_USAGE_TRANSFER_SRC,
                       &replacement.waterReflectionTexture[i],
                       &replacement.waterReflectionView[i],
                       "StandardViewportState.waterReflection");
    // Refraction source for translucents drawn inside the capture. Failure is
    // survivable: the capture then draws them without refraction.
    if (success)
      CreateViewportColorTexture(
          &graphics->device, reflectionWidth, reflectionHeight,
          cGraphics::PogoColorFormat,
          RI_USAGE_SHADER_RESOURCE | RI_USAGE_TRANSFER_DST,
          &replacement.waterReflectionSceneCopy[i],
          &replacement.waterReflectionSceneCopyView[i],
          "StandardViewportState.waterReflectionSceneCopy");
    success = success &&
              makeAttachmentView(replacement.waterReflectionTexture[i],
                                 cGraphics::PogoColorFormat,
                                 replacement.waterReflectionAttachmentView[i]);
    success =
        success && CreateViewportColorTexture(
                       &graphics->device, reflectionWidth, reflectionHeight,
                       RI_FORMAT_RGBA32_SFLOAT,
                       RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
                       &replacement.waterReflectionPositionTexture[i],
                       &replacement.waterReflectionPositionView[i],
                       "StandardViewportState.waterReflectionPosition");
    success =
        success && makeAttachmentView(
                       replacement.waterReflectionPositionTexture[i],
                       RI_FORMAT_RGBA32_SFLOAT,
                       replacement.waterReflectionPositionAttachmentView[i]);
    success =
        success && CreateViewportColorTexture(
                       &graphics->device, reflectionWidth, reflectionHeight,
                       cGraphics::PogoColorFormat,
                       RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
                       &replacement.waterReflectionOpaqueTexture[i],
                       &replacement.waterReflectionOpaqueView[i],
                       "StandardViewportState.waterReflectionOpaque");
    success =
        success &&
        makeAttachmentView(replacement.waterReflectionOpaqueTexture[i],
                           cGraphics::PogoColorFormat,
                           replacement.waterReflectionOpaqueAttachmentView[i]);
    success = success &&
              CreateViewportAttachmentTexture(
                  &graphics->device, reflectionWidth, reflectionHeight,
                  cGraphics::DepthFormat,
                  RI_USAGE_DEPTH_STENCIL_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
                  RI_VIEWTYPE_DEPTH_STENCIL_ATTACHMENT,
                  &replacement.waterReflectionDepthTexture[i],
                  &replacement.waterReflectionDepthView[i],
                  "StandardViewportState.waterReflectionDepth");

    if (success) {
      RITextureViewDesc depthSample = {};
      depthSample.viewType = RI_VIEWTYPE_SHADER_RESOURCE_2D;
      depthSample.format = cGraphics::DepthFormat;
      depthSample.mipNum = depthSample.layerNum = 1;
      RITextureView sample = RITextureView::create(
          &graphics->device, replacement.waterReflectionDepthTexture[i].Get(),
          depthSample);
      replacement.waterReflectionDepthSampleView[i] =
          RISharedPointer<RITextureView>(&graphics->device, sample);
      success = !sample.isEmpty();
    }
    if (success) {
      RITextureViewDesc depthAttachment = {};
      depthAttachment.viewType = RI_VIEWTYPE_DEPTH_STENCIL_ATTACHMENT;
      depthAttachment.format = cGraphics::DepthFormat;
      depthAttachment.mipNum = depthAttachment.layerNum = 1;
      RITextureView view = RITextureView::create(
          &graphics->device, replacement.waterReflectionDepthTexture[i].Get(),
          depthAttachment);
      replacement.waterReflectionDepthAttachmentView[i] =
          RISharedPointer<RITextureView>(&graphics->device, view);
      success = !view.isEmpty();
    }
    success =
        success &&
        CreateViewportColorTexture(
            &graphics->device, widthValue, heightValue,
            cGraphics::PogoColorFormat,
            RI_USAGE_SHADER_RESOURCE | RI_USAGE_TRANSFER_DST |
                static_cast<decltype(RI_USAGE_TRANSFER_DST)>(0x40),
            &replacement.waterSceneCopy[i], &replacement.waterSceneCopyView[i],
            "StandardViewportState.waterSceneCopy");
    // Packed visibility is an enhancement, not a prerequisite for the
    // conventional renderer. Devices with only one color attachment, or
    // where the integer attachment cannot be allocated, retain the color and
    // depth targets and use the conventional material path instead.
    if (success && graphics->device.fragmentShaderBarycentricEnabled) {
      if (!CreateViewportAttachmentTexture(
              &graphics->device, widthValue, heightValue,
              cGraphics::VisibilityFormat,
              RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE,
              RI_VIEWTYPE_SHADER_RESOURCE_2D, &replacement.visibilityTexture[i],
              &replacement.visibilityView[i],
              "StandardViewportState.visibility")) {
        replacement.visibilityTexture[i] = {};
        replacement.visibilityView[i] = {};
      } else {
        RITextureViewDesc vd = {};
        vd.viewType = RI_VIEWTYPE_COLOR_ATTACHMENT;
        vd.format = cGraphics::VisibilityFormat;
        vd.mipNum = 1;
        vd.layerNum = 1;
        RITextureView av = RITextureView::create(
            &graphics->device, replacement.visibilityTexture[i].Get(), vd);
        replacement.visibilityAttachmentView[i] =
            RISharedPointer<RITextureView>(&graphics->device, av);
        if (av.isEmpty())
          success = false;
      }
    }
  }

  replacement.temporal.Reset();
  if (!success) {
    *this = StandardViewportState{};
    return;
  }
  *this = std::move(replacement);
}

void cStandardRenderer::Draw(cGraphics::FrameContext *cntx, cViewport *viewport,
                             float afFrameTime, cFrustum *apFrustum,
                             cWorld *apWorld, cRenderSettings *apSettings) {
  ZoneScopedN("StandardRenderer::Draw");
  // Sequential GPU timing sections: opening one closes the previous, and the
  // optional's destructor closes the last on any return path. Passes that own
  // their scopes (AO, RC) run between sections, not inside one.
  std::optional<RIGpuScope> gpuSectionScope;
  const auto gpuSectionEnd = [&]() { gpuSectionScope.reset(); };
  const auto gpuSection = [&](const char *name) {
    gpuSectionScope.reset();
    gpuSectionScope.emplace(&mpGraphics->profiler, &mpGraphics->primary.cmds[0],
                            name);
  };
  if (!m_fallback || !m_fallbackLoaded || !m_lighting || !m_lightingLoaded) {
    static bool sLoggedNotLoaded = false;
    if (!sLoggedNotLoaded) {
      HPL_Error("Graphics", false,
                "Standard renderer: Draw skipped because its shaders are not "
                "loaded");
      sLoggedNotLoaded = true;
    }
    return;
  }
  if (!mpGraphics || !apWorld || !viewport || !apFrustum ||
      m_indirectDrawBuffer.isEmpty())
    return;
  TracyCZoneN(tzRenderList, "Standard: build render list", 1);
  m_rendererList.BeginAndReset(afFrameTime, apFrustum, /*bindlessSolids=*/true);
  auto *dynamicContainer =
      apWorld->GetRenderableSet(eWorldContainerType_Dynamic);
  auto *staticContainer = apWorld->GetRenderableSet(eWorldContainerType_Static);
  if (!dynamicContainer || !staticContainer) {
    TracyCZoneEnd(tzRenderList);
    return;
  }
  {
    ZoneScopedN("Standard: UpdateBeforeRendering");
    dynamicContainer->UpdateBeforeRendering();
    staticContainer->UpdateBeforeRendering();
  }
  // The walker has already applied visibility, suppression and render flags.
  auto add = [&](iRenderable *o) { m_rendererList.AddObject(o); };
  {
    ZoneScopedN("Standard: walk dynamic container");
    rendering::WalkAndPrepareRenderList(dynamicContainer, apFrustum, add,
                                        eRenderableFlag_VisibleInNonReflection);
  }
  {
    ZoneScopedN("Standard: walk static container");
    rendering::WalkAndPrepareRenderList(staticContainer, apFrustum, add,
                                        eRenderableFlag_VisibleInNonReflection);
  }
  {
    ZoneScopedN("Standard: compile render list");
    m_rendererList.End(eRenderListCompileFlag_FogArea |
                       eRenderListCompileFlag_Translucent |
                       eRenderListCompileFlag_Decal);
  }
  auto solids = m_rendererList.GetSolidObjects();
  const bool mainView = !apSettings || !apSettings->mbSecondaryView;
  std::vector<WatchedDraw> watchedSolids;
  // HPL_VISIBILITY_WATCH=0: everything behind walls counts as seen (A/B).
  static const bool kWatchAllowed = [] {
    const char *v = std::getenv("HPL_VISIBILITY_WATCH");
    return !(v && v[0] == '0');
  }();
  if (mainView) {
    HarvestVisibilityWatch();
    const auto markSeen = [&](std::span<iRenderable *> objects) {
      for (iRenderable *o : objects)
        if (o->GetWatchVisibility() &&
            !(kWatchAllowed && m_visibilityWatchResults.IsKnownHidden(
                o->GetUniqueCookie(), mpGraphics->frameIndex,
                RI_NUMBER_FRAMES_FLIGHT + 2)))
          o->SetSeenFrameCount(GetRenderFrameCount());
    };
    markSeen(solids);
    markSeen(m_rendererList.GetTransObjects());
  }
  {
    ZoneScopedN("Standard: vertex buffer SubmitToGPU");
    m_solidDraws.clear();
    m_solidDraws.reserve(solids.size());
    for (iRenderable *o : solids) {
      auto *vb = o->GetVertexBuffer();
      // Particles with a solid material build their quads at submission.
      if (!vb && o->GetRenderType() != eRenderableType_ParticleEmitter)
        continue;
      if (vb)
        vb->SubmitToGPU(&mpGraphics->device);
      if (auto *mat = o->GetMaterial())
        m_solidDraws.push_back({o, vb, mat, UINT32_MAX});
    }
  }
  TracyCZoneValue(tzRenderList, solids.size());
  TracyCZoneEnd(tzRenderList);
  const uint32_t index = mpGraphics->swapchainIndex;
  const uint32_t imageCount =
      mpGraphics->swapchain ? mpGraphics->swapchain->imageCount : 0;
  if (index >= RI_MAX_SWAPCHAIN_IMAGES || index >= imageCount)
    return;

  const cVector2l extent = viewport->GetRenderExtent();
  if (extent.x <= 0 || extent.y <= 0)
    return;
  cViewport::StandardViewportState *state = nullptr;
  {
    ZoneScopedN("Standard: PrepareToRender");
    state = viewport->PrepareToRender<cViewport::StandardViewportState>(cntx,
                                                                        extent);
  }
  if (!state || state->width == 0 || state->height == 0 ||
      state->renderTarget[index].isEmpty() ||
      state->renderTargetView[index].isEmpty() ||
      state->depthView[index].isEmpty())
    return;

  // Publish exactly the matrices used by the raster pass.
  const uint32_t jitterPhaseCount = viewport->GetTemporalJitterPhaseCount();
  const hpl::TemporalJitter pendingJitter =
      jitterPhaseCount == 0
          ? hpl::TemporalJitter{}
          : hpl::TemporalPendingJitter(state->temporal, jitterPhaseCount);

  // TemporalFrameDesc stores raw pointers, so these column-major copies must outlive TemporalBeginFrame.
  const cMatrixf frustumViewMat = apFrustum->GetViewMatrix().GetTranspose();
  const cMatrixf frustumProjMat =
      apFrustum->GetProjectionMatrix().GetTranspose();

  hpl::TemporalFrameDesc temporalDesc = {};
  temporalDesc.viewMat = frustumViewMat.v;
  temporalDesc.unjitteredProjMat = frustumProjMat.v;
  temporalDesc.renderWidth = state->width;
  temporalDesc.renderHeight = state->height;
  temporalDesc.jitterPixels[0] = pendingJitter.x;
  temporalDesc.jitterPixels[1] = pendingJitter.y;
  // Camera cuts / teleports request a history reset on the viewport.
  temporalDesc.forceHistoryReset = viewport->ConsumeTemporalHistoryReset();

  const hpl::TemporalFrameSnapshot temporalFrame =
      hpl::TemporalBeginFrame(state->temporal, temporalDesc);
  // Another view: what the last one could see says nothing about it.
  if (mainView &&
      (temporalFrame.historyReset || temporalFrame.projectionDiscontinuity))
    m_visibilityWatchResults.Clear();

  viewport->PublishRasterCamera(temporalFrame.viewMat, temporalFrame.projMat);
  viewport->PublishRasterTemporalFrame(temporalFrame, afFrameTime * 1000.0f);

  // Hi-Z contains jittered raster depth. Convert the temporal projection to
  // row-major for occlusion while retaining the original frustum planes.
  cMatrixf rasterProjection;
  rasterProjection.FromTranspose(temporalFrame.projMat);
  const cMatrixf occlusionViewProjection =
      cMath::MatrixMul(rasterProjection, apFrustum->GetViewMatrix());
  // Unjittered, for the cull tiles' frustum planes. Row-major, as
  // StandardExtractFrustumPlanes reads it -- not the transposed copy the
  // shaders take.
  const cMatrixf cullViewProjection = cMath::MatrixMul(
      apFrustum->GetProjectionMatrix(), apFrustum->GetViewMatrix());

  uint32_t drawCount = 0;
  RISegmentReq req = {};
  VkDrawIndirectCommand *indirect = nullptr;
  if (!solids.empty() &&
      m_indirectSegment.request(mpGraphics->frameIndex, solids.size(), &req)) {
    indirect = reinterpret_cast<VkDrawIndirectCommand *>(
        static_cast<uint8_t *>(m_indirectDrawBuffer.mapped()) +
        req.elementOffset * sizeof(VkDrawIndirectCommand));
  }

  // Both opaque phases generate complete non-indexed commands on the GPU.
  // Only the no-cull fallback needs a host-written command.
  RISegmentReq phaseTwoReq = {};
  RISegmentReq cameraCandidateReq = {};
  StandardCullCandidate *cameraCandidates = nullptr;
  const bool cameraCullReady =
      indirect != nullptr && m_hiZ && m_hiZLoaded && m_occlusionCull &&
      m_occlusionCull->IsLoaded() && state->hiZ.IsUsable(index) &&
      solids.size() <= kStandardCameraMaxDraws &&
      m_indirectSegment.request(mpGraphics->frameIndex, solids.size(),
                                &phaseTwoReq) &&
      m_cameraCandidateSegment.request(mpGraphics->frameIndex, solids.size(),
                                       &cameraCandidateReq);
  if (cameraCullReady) {
    m_cameraCandidateMirror.resize(kStandardCameraMaxDraws);
    cameraCandidates = reinterpret_cast<StandardCullCandidate *>(
        static_cast<uint8_t *>(m_cameraCandidateBuffer.mappedAddress) +
        cameraCandidateReq.elementOffset * sizeof(StandardCullCandidate));
  }
  // Object slots are shared by the global set. Salt each pane so a second
  // camera cannot overwrite this pane's model/UV/material record mid-frame.
  const uint32_t paneSalt =
      hash_u64(HASH_INITIAL_VALUE, reinterpret_cast<uintptr_t>(viewport));
  // Material ids for the opaque, mesh decal and decal glass submissions. Only
  // reuse within this uninterrupted draw. A new frame must pin textures again,
  // and another viewport may have edited the material.
  struct MaterialCacheEntry {
    cMaterial *material;
    uint32_t generation, id;
  };
  std::array<MaterialCacheEntry, 2048> materialCache{};
  uint32_t materialSubmissions = 0;
  const auto submitMaterialCached = [&](cMaterial *mat) -> uint32_t {
    auto &entry = materialCache[mat->GetUniqueCookie() % materialCache.size()];
    if (entry.material != mat || entry.generation != mat->Generation()) {
      entry = {mat, mat->Generation(),
               mpGraphics->globalset
                   ->submitMaterial(
                       cntx, mat, static_cast<uint32_t>(mpGraphics->frameIndex))
                   .materialId};
      ++materialSubmissions;
    }
    return entry.id;
  };
  TracyCZoneN(tzCommands, "Standard: write draw commands", 1);
  if (indirect && mpGraphics->globalset) {
    const auto frame = static_cast<uint32_t>(mpGraphics->frameIndex);
    {
      ZoneScopedN("Standard: submit opaque materials");
      for (auto &draw : m_solidDraws)
        draw.materialId = submitMaterialCached(draw.material);
      ZoneValue(materialSubmissions);
    }

    ZoneScopedN("Standard: submit opaque objects");
    for (const auto &draw : m_solidDraws) {
      if (draw.materialId == UINT32_MAX)
        continue;
      auto *o = draw.object;
      auto *vb = draw.vertices;
      auto *mat = draw.material;
      const hash_t key = hash_u64(HASH_INITIAL_VALUE, o->GetUniqueCookie());
      const hash_t cookie = hash_u32(key, paneSalt);
      uint32_t slot;
      uint32_t instanceCopies = 0; // both sides of every copy
      uint32_t particleIndexCount = 0;
      if (!vb) {
        const auto geometry =
            static_cast<iParticleEmitter *>(o)->BuildScratchGeometry(
                apFrustum, afFrameTime, /*abWithUv=*/true, /*abTwoSided=*/true);
        if (!geometry.valid)
          continue;
        ObjectSubmitDesc object = BuildStandardObjectDesc(*o, draw.materialId);
        object.uvMatrix = mat->GetUvMatrix();
        object.renderFlags |= kObjectFlagParticle;
        RIBuffer *vertices = mpGraphics->translucentVtxBuffer.Get();
        object.streamRefs.pos = {vertices, geometry.posByteOffset};
        object.streamRefs.color = {vertices, geometry.colByteOffset};
        object.streamRefs.uv0 = {vertices, geometry.uvByteOffset};
        object.streamRefs.index = {mpGraphics->translucentIdxBuffer.Get(),
                                   geometry.idxByteOffset};
        object.streamRefs.set = true;
        particleIndexCount = geometry.indexCount;
        slot = mpGraphics->globalset->submitObject(cookie, frame, nullptr,
                                                   object, kSubmitData);
      } else if (o->GetRenderType() == eRenderableType_SubMesh &&
          !mat->HasUvAnimation() && !mat->HasVertexMotion()) {
        slot = mpGraphics->globalset->submitOpaqueMesh(cookie, frame, vb, *o,
                                                       draw.materialId);
      } else {
        ObjectSubmitDesc object = BuildStandardObjectDesc(*o, draw.materialId);
        object.uvMatrix = mat->GetUvMatrix();
        if (mat->HasVertexMotion())
          apWorld->FillForceFieldData(object, mat, o->GetBoundingVolume());
        instanceCopies = object.instances.mlCount * 2;
        slot = mpGraphics->globalset->submitObject(cookie, frame, vb, object,
                                                   kSubmitData | kSubmitVertex |
                                                       kSubmitIndex);
      }
      if (slot == UINT32_MAX)
        continue;

      const int indexCount = vb ? vb->GetIndexNum() : particleIndexCount;
      const uint32_t vertexCount =
          (indexCount > 0 ? indexCount : vb->GetVertexNum()) *
          (instanceCopies ? instanceCopies : 1u);
      if (cameraCullReady) {
        StandardCullCandidate candidate{};
        if (auto *bounds = o->GetBoundingVolume()) {
          const auto &lo = bounds->GetMin();
          const auto &hi = bounds->GetMax();
          candidate.aabbMinX = lo.x;
          candidate.aabbMinY = lo.y;
          candidate.aabbMinZ = lo.z;
          candidate.aabbMaxX = hi.x;
          candidate.aabbMaxY = hi.y;
          candidate.aabbMaxZ = hi.z;
        } else {
          // Missing bounds must survive both frustum and occlusion tests.
          candidate.aabbMinX = candidate.aabbMinY = candidate.aabbMinZ =
              -3.0e38f;
          candidate.aabbMaxX = candidate.aabbMaxY = candidate.aabbMaxZ =
              3.0e38f;
          candidate.cullFlags = kStandardCullFlagNeverOcclude;
        }
        // Particles move and respawn every frame.
        if (!vb)
          candidate.cullFlags = kStandardCullFlagNeverOcclude;
        candidate.objectSlot = slot;
        candidate.vertexCount = vertexCount;
        // Phase 1 replays last frame's answer, so an object that has just been
        // hidden still counts as drawn for one frame.
        if (mainView && o->GetWatchVisibility())
          for (const uint64_t base : {uint64_t(req.elementOffset), uint64_t(phaseTwoReq.elementOffset)})
            watchedSolids.push_back({(base + drawCount) * sizeof(VkDrawIndirectCommand) +
                                         offsetof(VkDrawIndirectCommand, instanceCount),
                                     o->GetUniqueCookie()});
        candidate.renderFlags = kStandardCullShadowCasterBit |
                                (o->IsStatic() ? kStandardCullStaticBit : 0u);
        candidate.visibilityKey =
            static_cast<uint32_t>(key) % kStandardCullVisibilityKeys;
        // The tile owns the output offset. The read-only candidate can stay
        // resident across ring reuse even when the indirect range moves.
        auto &previous =
            m_cameraCandidateMirror[cameraCandidateReq.elementOffset +
                                    drawCount];
        if (std::memcmp(&previous, &candidate, sizeof(candidate)) != 0) {
          previous = candidate;
          cameraCandidates[drawCount] = candidate;
        }
      }
      if (!cameraCullReady || m_indirectDrawBuffer.staged)
        indirect[drawCount] = {vertexCount, 1, 0, slot};
      ++drawCount;
    }
  }
  TracyCZoneValue(tzCommands, drawCount);
  TracyCZoneEnd(tzCommands);
  // Staged backends retain a fallback copy and transition the buffer for
  // compute. On directly mapped backends the GPU normally owns both ranges.
  if (drawCount && m_indirectDrawBuffer.staged) {
    constexpr uint64_t stride = sizeof(VkDrawIndirectCommand);
    m_indirectDrawBuffer.Flush(&mpGraphics->device,
                               &mpGraphics->primary.cmds[0],
                               req.elementOffset * stride, drawCount * stride,
                               m_indirectDrawFirstUse, cameraCullReady);
    m_indirectDrawFirstUse = false;
  }
  {
    ZoneScopedN("Standard: globalset flushMirrors");
    mpGraphics->globalset->flushMirrors(&mpGraphics->device);
  }

  // Presented extent; equal to the render extent unless a temporal provider is
  // upscaling. Only the material mip bias consumes it, and only a prepared
  // provider earns it: DevRenderScale is a plain stretch with no jittered
  // subpixel accumulation to pay for the vendor formula's -1.0, so it reports
  // no display extent and biases nothing.
  const cVector2l displayExtent = viewport->GetDisplayExtent();
  const bool temporalProviderPrepared = viewport->IsTemporalProviderPrepared();
  const uint32_t biasDisplayExtentX =
      temporalProviderPrepared && displayExtent.x > 0
          ? static_cast<uint32_t>(displayExtent.x)
          : 0u;
  const uint32_t biasDisplayExtentY =
      temporalProviderPrepared && displayExtent.y > 0
          ? static_cast<uint32_t>(displayExtent.y)
          : 0u;

  RIProgram::DescriptorBinding frameBinding;
  bool environmentPrepared = false;
  {
    ZoneScopedN("Standard: environment PrepareFrame");
    environmentPrepared =
        m_environment &&
        m_environment->PrepareFrame(
            cntx, apFrustum, state->width, state->height, GetTimeCount(),
            apWorld, m_rendererList.GetFogAreas(),
            apSettings ? apSettings->mClearColor : cColor(0, 0), &frameBinding,
            &temporalFrame, biasDisplayExtentX, biasDisplayExtentY);
  }
  if (!environmentPrepared)
    return;

  const bool packedVisibility =
      !m_forceFallback && mpGraphics->device.fragmentShaderBarycentricEnabled &&
      mpGraphics->device.shaderInt16Enabled &&
      mpGraphics->device.shaderFloat16Enabled &&
      mpGraphics->device.geometryShaderEnabled && m_visibility &&
      m_visibilityLoaded && m_reconstruct && m_reconstructLoaded &&
      !state->visibilityTexture[index].isEmpty() &&
      !state->visibilityView[index].isEmpty() &&
      !state->visibilityAttachmentView[index].isEmpty();
  // Every discard of a per-frame target below waits for all earlier work: a
  // previous frame may still be reading or writing the same image.
  RITextureBarrier barriers[8] = {};
  barriers[0] =
      RI_PogoAttachmentBarrier(state->renderTarget[index].Get(), true);
  barriers[0].beforeStages = RI_STAGE_ALL_COMMANDS;
  barriers[1].texture = state->depthTextures[index].Get();
  barriers[1].before = RI_RESOURCE_STATE_UNDEFINED;
  barriers[1].after = RI_RESOURCE_STATE_DEPTH_WRITE;
  barriers[1].beforeStages = RI_STAGE_ALL_COMMANDS;
  barriers[1].aspect = RI_BARRIER_ASPECT_DEPTH;
  barriers[1].mipCount = 1;
  barriers[1].layerCount = 1;
  uint32_t barrierCount = 2;
  auto appendColorBarrier = [&](RITexture *texture) {
    RITextureBarrier b(texture, RI_RESOURCE_STATE_UNDEFINED,
                       RI_RESOURCE_STATE_RENDER_TARGET, RI_STAGE_ALL_COMMANDS,
                       RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR);
    b.mipCount = 1;
    b.layerCount = 1;
    HPL_Assert(barrierCount < std::size(barriers));
    barriers[barrierCount++] = b;
  };
  // The MRT images are newly allocated and must be made attachment
  // images before either raster fallback or fullscreen reconstruction uses
  // them.
  if (!packedVisibility) {
    appendColorBarrier(state->materialColorTexture[index].Get());
    appendColorBarrier(state->positionTexture[index].Get());
    appendColorBarrier(state->normalTexture[index].Get());
    appendColorBarrier(state->shadingNormalTexture[index].Get());
    appendColorBarrier(state->surfaceTexture[index].Get());
  }
  // The packed path first writes the material colour in the reconstruct pass,
  // which makes it an attachment itself.
  if (packedVisibility)
    appendColorBarrier(state->visibilityTexture[index].Get());
  appendColorBarrier(state->velocityTexture[index].Get());
  HPL_Assert(barrierCount == (packedVisibility ? 4u : 8u));
  for (uint32_t i = 0; i < barrierCount; ++i)
    HPL_Assert(barriers[i].texture != nullptr);
  mpGraphics->primary.cmds[0].vk_d3d12_textureBarriers<8>(barrierCount,
                                                          barriers);

  const cColor clear = apSettings ? apSettings->mClearColor : cColor(0, 0);

  RIRenderingAttachment depth = {};
  depth.view = *state->depthView[index];
  depth.loadOp = RI_ATTACHMENT_LOAD_OP_CLEAR;
  depth.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
  depth.clearValue.depth = 1.0f;

  RIBeginRenderingDesc begin = {};
  begin.renderArea.width = static_cast<int16_t>(state->width);
  begin.renderArea.height = static_cast<int16_t>(state->height);
  RIRenderingAttachment colors[6] = {};
  if (packedVisibility) {
    RIRenderingAttachment visibility = {};
    visibility.view = *state->visibilityAttachmentView[index];
    visibility.loadOp = RI_ATTACHMENT_LOAD_OP_CLEAR;
    visibility.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
    colors[0] = visibility;
  } else {
    colors[0].view = *state->materialColorAttachmentView[index];
  }
  if (packedVisibility) {
    colors[1].view = *state->velocityAttachmentView[index];
  } else {
    colors[1].view = *state->positionAttachmentView[index];
    colors[2].view = *state->normalAttachmentView[index];
    colors[3].view = *state->shadingNormalAttachmentView[index];
    colors[4].view = *state->surfaceAttachmentView[index];
    colors[5].view = *state->velocityAttachmentView[index];
  }
  begin.colorCount = packedVisibility ? 2 : 6;
  for (uint32_t i = 0; i < begin.colorCount; ++i) {
    colors[i].loadOp = RI_ATTACHMENT_LOAD_OP_CLEAR;
    colors[i].storeOp = RI_ATTACHMENT_STORE_OP_STORE;
  }
  begin.colors = colors;
  begin.depthStencil = &depth;
  gpuSection("Standard.gbuffer.phase1");
  // Phase 1 of the camera cull: mark the commands that were visible last frame.
  // Recorded before the scope opens -- a dispatch cannot run inside one.
  bool cameraCullDispatched = false;
  uint32_t cameraCommandWordDelta = 0;
  RISegmentReq cameraTileReq = {};
  RISegmentReq cameraReq = {};
  RISegmentReq cameraGroupReq = {};
  cStandardShadowCullPass::Buffers cameraCullBuffers{};
  if (cameraCullReady && drawCount > 0) {
    const uint32_t groupCount =
        (drawCount + kStandardCullGroupSize - 1u) / kStandardCullGroupSize;
    if (m_occlusionCullTileSegment.request(mpGraphics->frameIndex, 1,
                                           &cameraTileReq) &&
        m_cullCameraSegment.request(mpGraphics->frameIndex, 1, &cameraReq) &&
        m_occlusionCullGroupSegment.request(mpGraphics->frameIndex, groupCount,
                                            &cameraGroupReq)) {
      auto *cameraSlot = reinterpret_cast<StandardCullCamera *>(
          static_cast<uint8_t *>(m_cullCameraBuffer.mappedAddress) +
          cameraReq.elementOffset * sizeof(StandardCullCamera));
      StandardCullCamera camera{};
      std::memcpy(camera.viewProjection, occlusionViewProjection.v,
                  sizeof(camera.viewProjection));
      camera.hiZWidth = state->hiZ.width;
      camera.hiZHeight = state->hiZ.height;
      camera.hiZMipCount = state->hiZ.mipCount;
      *cameraSlot = camera;

      auto *tileSlot = reinterpret_cast<StandardCullTile *>(
          static_cast<uint8_t *>(m_occlusionCullTileBuffer.mappedAddress) +
          cameraTileReq.elementOffset * sizeof(StandardCullTile));
      StandardCullTile tile{};
      StandardExtractFrustumPlanes(cullViewProjection.v, tile.planes);
      tile.planeCount = 6u;
      tile.variabilityMask =
          kStandardCullVariabilityStatic | kStandardCullVariabilityDynamic;
      tile.candidateBase =
          static_cast<uint32_t>(cameraCandidateReq.elementOffset);
      tile.candidateCount = drawCount;
      tile.indirectBase = req.elementOffset;
      tile.cameraIndex = static_cast<uint32_t>(cameraReq.elementOffset);
      *tileSlot = tile;

      auto *groupSlots = reinterpret_cast<StandardCullGroup *>(
          static_cast<uint8_t *>(m_occlusionCullGroupBuffer.mappedAddress) +
          cameraGroupReq.elementOffset * sizeof(StandardCullGroup));
      for (uint32_t group = 0; group < groupCount; ++group) {
        groupSlots[group].tileIndex =
            static_cast<uint32_t>(cameraTileReq.elementOffset);
        groupSlots[group].candidateOffset = group * kStandardCullGroupSize;
      }

      cameraCullBuffers.candidates = &m_cameraCandidateBuffer;
      cameraCullBuffers.tiles = &m_occlusionCullTileBuffer;
      cameraCullBuffers.groups = &m_occlusionCullGroupBuffer;
      cameraCullBuffers.indirect = m_indirectDrawBuffer.gpu();
      cameraCullBuffers.drawCounts = &m_cullDrawCountBuffer;
      cameraCullBuffers.cameras = &m_cullCameraBuffer;
      cameraCullBuffers.visibility = &m_cullVisibilityBuffer;
      cameraCullBuffers.hiZ = state->hiZ.sampleView[index].Get();
      cameraCullBuffers.candidateCapacity = kStandardCameraMaxDraws;
      cameraCullBuffers.indirectCapacity = kObjectSlotCapacity;
      cameraCullBuffers.indirectWordCapacity =
          kObjectSlotCapacity *
          (sizeof(VkDrawIndirectCommand) / sizeof(uint32_t));
      cameraCullBuffers.tileCapacity = kStandardCullMaxCameras;
      cameraCullBuffers.groupCapacity = kStandardCullGroupRing;
      cameraCullBuffers.drawCountCapacity = kStandardCullMaxCameras;
      cameraCullBuffers.cameraCapacity = kStandardCullMaxCameras;
      cameraCullBuffers.visibilityCapacity = kStandardCullVisibilityKeys;
      // Words from a candidate's phase-1 command to its phase-2 one. Both
      // ranges live in the same ring, so this is just their element distance.
      cameraCommandWordDelta = static_cast<uint32_t>(
          (phaseTwoReq.elementOffset - req.elementOffset) *
          (sizeof(VkDrawIndirectCommand) / sizeof(uint32_t)));

      cameraCullDispatched = m_occlusionCull->Dispatch(
          &mpGraphics->primary.cmds[0], mpGraphics->frameIndex,
          cameraCullBuffers, static_cast<uint32_t>(cameraTileReq.elementOffset),
          1, static_cast<uint32_t>(cameraGroupReq.elementOffset), groupCount,
          kStandardCullModeVisibilityReplay);
    }
  }
  // The tile/group rings can fill after candidate allocation. A failed
  // dispatch still needs a complete, unculled first range.
  if (cameraCullReady && !cameraCullDispatched &&
      !m_indirectDrawBuffer.staged) {
    for (uint32_t i = 0; i < drawCount; ++i) {
      const auto &candidate =
          m_cameraCandidateMirror[cameraCandidateReq.elementOffset + i];
      indirect[i] = {candidate.vertexCount, 1, 0, candidate.objectSlot};
    }
  }
  // The flush above left the commands as a cull's input. Without the replay
  // dispatch nothing hands them to the draw, so do it here.
  if (cameraCullReady && drawCount > 0 && !cameraCullDispatched &&
      m_indirectDrawBuffer.staged)
    mpGraphics->primary.cmds[0].vk_d3d12_bufferBarrier(RIBufferBarrier(
        m_indirectDrawBuffer.gpu(), RI_RESOURCE_STATE_STORAGE_WRITE,
        RI_RESOURCE_STATE_INDIRECT_ARGUMENT, RI_STAGE_COMPUTE,
        RI_STAGE_DRAW_INDIRECT));

  mpGraphics->primary.cmds[0].vk_d3d12_beginRendering(&mpGraphics->device,
                                                      begin);
  mpGraphics->primary.cmds[0].mtl_beginRecording(&mpGraphics->device,
                                                      begin);

  // One opaque phase inside the open G-buffer scope: `commandOffset` is the
  // phase's range in the indirect ring.
  const auto drawGBuffer = [&](RICmd *cmd, uint64_t commandOffset) {
    RIProgram *program = packedVisibility ? m_visibility.get() : m_fallback.get();
    // Matches the begin above: visibility + velocity, or the six fallback
    // targets.
    const RIGraphicsPipelineDesc pd =
        packedVisibility
            ? MakeGBufferMRTPipelineDesc(cGraphics::VisibilityFormat,
                                         cGraphics::VelocityFormat,
                                         cGraphics::DepthFormat)
            : MakeStandardReconstructPipelineDesc(
                  cGraphics::PogoColorFormat, RI_FORMAT_RGBA32_SFLOAT,
                  RI_FORMAT_RGBA32_SFLOAT, RI_FORMAT_RGBA32_SFLOAT,
                  cGraphics::VisibilityFormat, cGraphics::DepthFormat, true,
                  /*writesVelocity=*/true);
    program->bindPipeline(&mpGraphics->device, cmd, HASH_INITIAL_VALUE,
                          packedVisibility ? "Standard.visibility"
                                           : "Standard.fallback",
                          pd);
    program->bindBindlessDescriptorSet(
        cmd, &mpGraphics->globalset->m_bindlessSet, 0);
    program->bindDescriptors(&mpGraphics->device, cmd, mpGraphics->frameIndex,
                             &frameBinding, 1);
    RIViewport vp;
    vp.x = 0;
    vp.y = float(state->height);
    vp.width = float(state->width);
    vp.height = -float(state->height);
    vp.depthMin = 0;
    vp.depthMax = 1;
    RIRect sc;
    sc.x = 0;
    sc.y = 0;
    sc.width = int16_t(state->width);
    sc.height = int16_t(state->height);
    cmd->setViewport(&mpGraphics->device, vp);
    cmd->setScissor(&mpGraphics->device, sc);
    cmd->drawIndirect(&mpGraphics->device, m_indirectDrawBuffer.gpu(),
                      commandOffset * sizeof(VkDrawIndirectCommand), drawCount,
                      sizeof(VkDrawIndirectCommand));
  };
  if (drawCount)
    drawGBuffer(&mpGraphics->primary.cmds[0], req.elementOffset);

  mpGraphics->primary.cmds[0].vk_d3d12_endRendering(&mpGraphics->device);
  mpGraphics->primary.cmds[0].mtl_endRecording(&mpGraphics->device);

  gpuSection("Standard.gbuffer.phase2");
  // ---------------------------------------------------------------------
  // Phase 2 of the camera cull.
  //
  // What phase 1 just drew is a superset of last frame's visible set, which is
  // enough to build a pyramid from. Test every candidate against it, draw the
  // ones that are visible now but were not drawn above, and record the answer
  // for next frame's phase 1.
  //
  // The scope has to close and reopen around this: the pyramid build and the
  // cull are compute dispatches, and neither can run inside a render pass. The
  // second scope loads every attachment instead of clearing, so phase 1's
  // output survives.
  // ---------------------------------------------------------------------
  if (cameraCullDispatched) {
    RICmd *cameraCmd = &mpGraphics->primary.cmds[0];
    cameraCmd->vk_d3d12_textureBarrier(RITextureBarrier(
        state->depthTextures[index].Get(), RI_RESOURCE_STATE_DEPTH_WRITE,
        RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT, RI_STAGE_COMPUTE,
        RI_BARRIER_ASPECT_DEPTH));
    const bool built = m_hiZ->Build(
        cameraCmd, mpGraphics->frameIndex, state->hiZ, index, state->width,
        state->height, state->depthSampleView[index].Get());
    cameraCmd->vk_d3d12_textureBarrier(RITextureBarrier(
        state->depthTextures[index].Get(), RI_RESOURCE_STATE_SHADER_RESOURCE,
        RI_RESOURCE_STATE_DEPTH_WRITE, RI_STAGE_COMPUTE, RI_STAGE_FRAGMENT,
        RI_BARRIER_ASPECT_DEPTH));

    const uint32_t groupCount =
        (drawCount + kStandardCullGroupSize - 1u) / kStandardCullGroupSize;
    const bool culled =
        built &&
        m_occlusionCull->Dispatch(
            cameraCmd, mpGraphics->frameIndex, cameraCullBuffers,
            static_cast<uint32_t>(cameraTileReq.elementOffset), 1,
            static_cast<uint32_t>(cameraGroupReq.elementOffset), groupCount,
            kStandardCullModeVisibilityUpdate, cameraCommandWordDelta);

    if (culled) {
      // Cover every color attachment, including the fallback G-buffer's MRTs.
      cameraCmd->vk_d3d12_memoryBarrier({RI_RESOURCE_STATE_RENDER_TARGET,
                                         RI_RESOURCE_STATE_RENDER_TARGET_READ});
      for (uint32_t i = 0; i < begin.colorCount; ++i) {
        colors[i].loadOp = RI_ATTACHMENT_LOAD_OP_LOAD;
        colors[i].storeOp = RI_ATTACHMENT_STORE_OP_STORE;
      }
      depth.loadOp = RI_ATTACHMENT_LOAD_OP_LOAD;
      cameraCmd->vk_d3d12_beginRendering(&mpGraphics->device, begin);
      cameraCmd->mtl_beginRecording(&mpGraphics->device, begin);
      drawGBuffer(cameraCmd, phaseTwoReq.elementOffset);
      cameraCmd->vk_d3d12_endRendering(&mpGraphics->device);
      cameraCmd->mtl_endRecording(&mpGraphics->device);
      if (mainView)
        RecordVisibilityWatch(m_indirectDrawBuffer.gpu(), watchedSolids);
    }
  }
  gpuSection("Standard.reconstruct");
  if (!packedVisibility) {
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(
        RI_PogoShaderBarrier(state->materialColorTexture[index].Get(), false));
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->positionTexture[index].Get(), RI_RESOURCE_STATE_RENDER_TARGET,
        RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
        RI_STAGE_FRAGMENT | RI_STAGE_COMPUTE, RI_BARRIER_ASPECT_COLOR));
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->normalTexture[index].Get(), RI_RESOURCE_STATE_RENDER_TARGET,
        RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
        RI_STAGE_FRAGMENT | RI_STAGE_COMPUTE, RI_BARRIER_ASPECT_COLOR));
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->shadingNormalTexture[index].Get(),
        RI_RESOURCE_STATE_RENDER_TARGET, RI_RESOURCE_STATE_SHADER_RESOURCE,
        RI_STAGE_FRAGMENT, RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR));
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->surfaceTexture[index].Get(), RI_RESOURCE_STATE_RENDER_TARGET,
        RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
        RI_STAGE_FRAGMENT | RI_STAGE_COMPUTE, RI_BARRIER_ASPECT_COLOR));
  }
  if (packedVisibility)
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->visibilityTexture[index].Get(), RI_RESOURCE_STATE_RENDER_TARGET,
        RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT, RI_STAGE_FRAGMENT,
        RI_BARRIER_ASPECT_COLOR));
  mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
      state->velocityTexture[index].Get(), RI_RESOURCE_STATE_RENDER_TARGET,
      RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
      RI_STAGE_FRAGMENT | RI_STAGE_COMPUTE, RI_BARRIER_ASPECT_COLOR));

  if (!packedVisibility)
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->depthTextures[index].Get(), RI_RESOURCE_STATE_DEPTH_WRITE,
        RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT, RI_STAGE_FRAGMENT,
        RI_BARRIER_ASPECT_DEPTH));

  // Decode the packed hit with a fullscreen graphics pass. All material
  // G-buffer outputs are written at native extent, so downstream geometric
  // normal consumers and lighting have real surfaces in the barycentric path.
  if (packedVisibility && m_reconstruct && m_reconstructLoaded) {
    // The hit image is already shader-readable (barrier above).
    RITextureBarrier reconOutputs[5] = {};
    auto makeReconOutputBarrier = [](RITexture *texture,
                                     RIResourceState_e before,
                                     RIStageBits_e beforeStage) {
      return RITextureBarrier(texture, before, RI_RESOURCE_STATE_RENDER_TARGET,
                              beforeStage, RI_STAGE_FRAGMENT,
                              RI_BARRIER_ASPECT_COLOR);
    };
    reconOutputs[0] = makeReconOutputBarrier(
        state->materialColorTexture[index].Get(), RI_RESOURCE_STATE_UNDEFINED,
        RI_STAGE_ALL_COMMANDS);
    reconOutputs[1] = makeReconOutputBarrier(state->positionTexture[index].Get(),
                                            RI_RESOURCE_STATE_UNDEFINED,
                                            RI_STAGE_ALL_COMMANDS);
    reconOutputs[2] = makeReconOutputBarrier(state->normalTexture[index].Get(),
                                            RI_RESOURCE_STATE_UNDEFINED,
                                            RI_STAGE_ALL_COMMANDS);
    reconOutputs[3] = makeReconOutputBarrier(
        state->shadingNormalTexture[index].Get(), RI_RESOURCE_STATE_UNDEFINED,
        RI_STAGE_ALL_COMMANDS);
    reconOutputs[4] = makeReconOutputBarrier(state->surfaceTexture[index].Get(),
                                            RI_RESOURCE_STATE_UNDEFINED,
                                            RI_STAGE_ALL_COMMANDS);
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarriers<5>(5, reconOutputs);
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->depthTextures[index].Get(), RI_RESOURCE_STATE_DEPTH_WRITE,
        RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT, RI_STAGE_FRAGMENT,
        RI_BARRIER_ASPECT_DEPTH));
    RIRenderingAttachment mrt[5] = {};
    RISharedPointer<RITextureView> *views[5] = {
        &state->materialColorAttachmentView[index],
        &state->positionAttachmentView[index],
        &state->normalAttachmentView[index],
        &state->shadingNormalAttachmentView[index],
        &state->surfaceAttachmentView[index]};
    for (uint32_t i = 0; i < 5; ++i) {
      mrt[i].view = **views[i];
      mrt[i].loadOp = RI_ATTACHMENT_LOAD_OP_CLEAR;
      mrt[i].storeOp = RI_ATTACHMENT_STORE_OP_STORE;
    }
    mrt[0].clearValue.color[0] = clear.r;
    mrt[0].clearValue.color[1] = clear.g;
    mrt[0].clearValue.color[2] = clear.b;
    mrt[0].clearValue.color[3] = clear.a;
    RIBeginRenderingDesc reconBegin = {};
    reconBegin.renderArea.width = static_cast<int16_t>(state->width);
    reconBegin.renderArea.height = static_cast<int16_t>(state->height);
    reconBegin.colorCount = 5;
    reconBegin.colors = mrt;
    reconBegin.depthStencil = nullptr;
    mpGraphics->primary.cmds[0].vk_d3d12_beginRendering(&mpGraphics->device,
                                                        reconBegin);
    mpGraphics->primary.cmds[0].mtl_beginRecording(&mpGraphics->device,
                                                        reconBegin);
    const RIGraphicsPipelineDesc pd = MakeStandardReconstructPipelineDesc(
        cGraphics::PogoColorFormat, RI_FORMAT_RGBA32_SFLOAT,
        RI_FORMAT_RGBA32_SFLOAT, RI_FORMAT_RGBA32_SFLOAT,
        cGraphics::VisibilityFormat, cGraphics::DepthFormat, false);
    m_reconstruct->bindPipeline(&mpGraphics->device,
                                &mpGraphics->primary.cmds[0],
                                HASH_INITIAL_VALUE, "Standard.reconstruct", pd);
    m_reconstruct->bindBindlessDescriptorSet(
        &mpGraphics->primary.cmds[0], &mpGraphics->globalset->m_bindlessSet, 0);
    RIProgram::DescriptorBinding inputs[2];
    inputs[0].handle = DescriptorBindingID::Create("visibilityInput");
    inputs[0].descriptor = RIDescriptor::sampledImage(
        &mpGraphics->device, state->visibilityView[index].Get());
    inputs[1].handle = DescriptorBindingID::Create("depthInput");
    inputs[1].descriptor = RIDescriptor::sampledImage(
        &mpGraphics->device, state->depthSampleView[index].Get());
    RIProgram::DescriptorBinding reconBindings[3] = {frameBinding, inputs[0],
                                                     inputs[1]};
    m_reconstruct->bindDescriptors(&mpGraphics->device,
                                   &mpGraphics->primary.cmds[0],
                                   mpGraphics->frameIndex, reconBindings, 3);
    RIViewport vp;
    vp.x = 0;
    vp.y = float(state->height);
    vp.width = float(state->width);
    vp.height = -float(state->height);
    vp.depthMin = 0;
    vp.depthMax = 1;
    RIRect sc;
    sc.x = 0;
    sc.y = 0;
    sc.width = int16_t(state->width);
    sc.height = int16_t(state->height);
    mpGraphics->primary.cmds[0].setViewport(&mpGraphics->device, vp);
    mpGraphics->primary.cmds[0].setScissor(&mpGraphics->device, sc);
    mpGraphics->primary.cmds[0].draw(&mpGraphics->device, 3, 1, 0, 0);
    mpGraphics->primary.cmds[0].vk_d3d12_endRendering(&mpGraphics->device);
    mpGraphics->primary.cmds[0].mtl_endRecording(&mpGraphics->device);
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(
        RI_PogoShaderBarrier(state->materialColorTexture[index].Get(), false));
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->positionTexture[index].Get(), RI_RESOURCE_STATE_RENDER_TARGET,
        RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
        RI_STAGE_FRAGMENT | RI_STAGE_COMPUTE, RI_BARRIER_ASPECT_COLOR));
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->normalTexture[index].Get(), RI_RESOURCE_STATE_RENDER_TARGET,
        RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
        RI_STAGE_FRAGMENT | RI_STAGE_COMPUTE, RI_BARRIER_ASPECT_COLOR));
    {
      // RC's indirect pass (compute) reads the shading normal too.
      RITextureBarrier shadingNormal =
          RI_PogoShaderBarrier(state->shadingNormalTexture[index].Get(), false);
      shadingNormal.afterStages |= RI_STAGE_COMPUTE;
      mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(shadingNormal);
    }
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->surfaceTexture[index].Get(), RI_RESOURCE_STATE_RENDER_TARGET,
        RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
        RI_STAGE_FRAGMENT | RI_STAGE_COMPUTE, RI_BARRIER_ASPECT_COLOR));
  }

  gpuSection("Standard.decals");
  // Project clustered decals after reconstruction/fallback and before
  // lighting. The pass writes an independent target, so a failed/empty pass
  // cannot corrupt the identity material color input.
  bool decalsRendered = false;
  if (m_decals && m_decals->IsLoaded() && apWorld->GetDecalCount() > 0 &&
      !state->decalColorTexture[index].isEmpty()) {
    // The three decal targets share one lifecycle (decalColorInitialized).
    RITexture *decalTargets[] = {state->decalColorTexture[index].Get(),
                                 state->decalNormalTexture[index].Get(),
                                 state->decalSpecularTexture[index].Get()};
    for (RITexture *target : decalTargets)
      mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
          target,
          state->decalColorInitialized[index]
              ? RI_RESOURCE_STATE_SHADER_RESOURCE
              : RI_RESOURCE_STATE_UNDEFINED,
          RI_RESOURCE_STATE_RENDER_TARGET,
          state->decalColorInitialized[index] ? RI_STAGE_FRAGMENT
                                              : RI_STAGE_NONE,
          RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR));
    decalsRendered = m_decals->Render(
        cntx, &mpGraphics->primary.cmds[0], mpGraphics->frameIndex,
        state->width, state->height, state->materialColorView[index].Get(),
        state->positionView[index].Get(), state->normalView[index].Get(),
        state->shadingNormalView[index].Get(), state->surfaceView[index].Get(),
        state->decalColorAttachmentView[index].Get(),
        state->decalNormalAttachmentView[index].Get(),
        state->decalSpecularAttachmentView[index].Get(), apWorld,
        &frameBinding);
    // Render validates everything before recording, so a failure leaves the
    // targets as attachments; either way hand them back to shader-read (the
    // resolve then samples the identity material path).
    for (RITexture *target : decalTargets) {
      // The decal normal also feeds RC's indirect pass (compute).
      RITextureBarrier toRead = RI_PogoShaderBarrier(target, false);
      toRead.afterStages |= RI_STAGE_COMPUTE;
      mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(toRead);
    }
    state->decalColorInitialized[index] = true;
  }

  gpuSection("Standard.decalMeshes");
  // Type="Decal" meshes (dirt_floor / moist_wall / trails). The legacy
  // deferred renderer drew them into its albedo target (RendererDeferred.cpp
  // cmdBuildPrimaryGBuffer). Standard rasterizes them into multiply/add
  // accumulators the light resolve folds into albedo. Empty lists use the identity in the resolve.
  uint32_t meshDecalMask = 0;
  {
    std::vector<iRenderable *> mulDecals, addDecals;
    for (iRenderable *o :
         m_rendererList.GetRenderableItems(eRenderListType_Decal)) {
      if (!m_meshDecalLoaded || !o || !o->GetMaterial() ||
          !o->GetVertexBuffer() || o->GetVertexBuffer()->GetIndexNum() <= 0)
        continue;
      switch (o->GetMaterial()->GetBlendMode()) {
      case eMaterialBlendMode_Mul:
      case eMaterialBlendMode_MulX2:
        mulDecals.push_back(o);
        break;
      case eMaterialBlendMode_Add:
        addDecals.push_back(o);
        break;
      default:
        break; // Type="Decal" content is Mul/MulX2/Add only.
      }
    }
    struct MeshDecalDraw {
      cVertexBuffer *vb;
      eMaterialBlendMode blend;
      uint32_t slot;
    };
    auto submitDecals = [&](const std::vector<iRenderable *> &list) {
      std::vector<MeshDecalDraw> draws;
      for (iRenderable *o : list) {
        cMaterial *mat = o->GetMaterial();
        auto *vb = static_cast<cVertexBuffer *>(o->GetVertexBuffer());
        vb->SubmitToGPU(&mpGraphics->device);
        const uint32_t materialId = submitMaterialCached(mat);
        if (materialId == UINT32_MAX)
          continue;
        ObjectSubmitDesc object;
        object.modelMatrix = o->GetModelMatrix(apFrustum);
        object.uvMatrix = mat->GetUvMatrix();
        object.materialId = materialId;
        object.dissolveAmount = o->GetCoverageAmount();
        object.renderFlags = o->GetRenderFlags();
        apWorld->FillForceFieldData(object, mat, o->GetBoundingVolume());
        const hash_t cookie = hash_u32(
            hash_u64(HASH_INITIAL_VALUE, o->GetUniqueCookie()), paneSalt);
        const uint32_t slot = mpGraphics->globalset->submitObject(
            cookie, static_cast<uint32_t>(mpGraphics->frameIndex), vb, object,
            kSubmitData | kSubmitVertex | kSubmitIndex);
        if (slot != UINT32_MAX)
          draws.push_back({vb, mat->GetBlendMode(), slot});
      }
      return draws;
    };
    const std::vector<MeshDecalDraw> mulDraws = submitDecals(mulDecals);
    const std::vector<MeshDecalDraw> addDraws = submitDecals(addDecals);
    meshDecalMask = (mulDraws.empty() ? 0u : 1u) | (addDraws.empty() ? 0u : 2u);
    // Type="Decal" world decals on glass tint the albedo behind the pane.
    std::vector<DecalGlassDraw> glassDraws;
    if (m_decalGlassLoaded && apWorld->GetDecalBuffer() &&
        apWorld->GetDecalObjectIndexBuffer()) {
      for (iRenderable *o :
           m_rendererList.GetRenderableItems(eRenderListType_Translucent)) {
        if (!IsDecalGlassReceiver(o, *apWorld) ||
            !o->UpdateGraphicsForViewport(apFrustum, 0.0f))
          continue;
        cMaterial *mat = o->GetMaterial();
        auto *vb = static_cast<cVertexBuffer *>(o->GetVertexBuffer());
        vb->SubmitToGPU(&mpGraphics->device);
        const uint32_t materialId = submitMaterialCached(mat);
        if (materialId == UINT32_MAX)
          continue;
        // Same slot and record as cStandardTranslucentPass, which submits this
        // object again later in the frame.
        ObjectSubmitDesc object;
        object.modelMatrix = o->GetModelMatrix(apFrustum);
        object.uvMatrix = mat->GetUvMatrix();
        object.materialId = materialId;
        object.dissolveAmount = o->GetCoverageAmount();
        object.illuminationAmount = o->GetIlluminationAmount();
        object.colorMul = o->GetColorMul();
        object.renderFlags = o->GetRenderFlags();
        object.decalList = PackDecalList(*o);
        apWorld->FillForceFieldData(object, mat, o->GetBoundingVolume());
        const hash_t cookie = hash_u32(
            hash_u64(HASH_INITIAL_VALUE, o->GetUniqueCookie()), paneSalt);
        const uint32_t slot = mpGraphics->globalset->submitObject(
            cookie, static_cast<uint32_t>(mpGraphics->frameIndex), vb, object);
        if (slot != UINT32_MAX)
          glassDraws.push_back({vb, slot});
      }
    }
    RICmd *cmd = &mpGraphics->primary.cmds[0];
    auto accumulate = [&](RITexture *texture, RITextureView *attachment,
                          float clear,
                          const std::vector<MeshDecalDraw> &draws) {
      cmd->vk_d3d12_textureBarrier(RITextureBarrier(
          texture, RI_RESOURCE_STATE_UNDEFINED, RI_RESOURCE_STATE_RENDER_TARGET,
          RI_STAGE_ALL_COMMANDS, RI_STAGE_NONE, RI_BARRIER_ASPECT_COLOR));
      RIRenderingAttachment color = {};
      color.view = *attachment;
      color.loadOp = RI_ATTACHMENT_LOAD_OP_CLEAR;
      color.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
      for (int c = 0; c < 4; ++c)
        color.clearValue.color[c] = clear;
      RIRenderingAttachment depth = {};
      depth.view = *state->depthView[index];
      depth.loadOp = RI_ATTACHMENT_LOAD_OP_LOAD;
      depth.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
      depth.readOnly = true;
      RIBeginRenderingDesc begin = {};
      begin.renderArea.width = static_cast<int16_t>(state->width);
      begin.renderArea.height = static_cast<int16_t>(state->height);
      begin.colorCount = 1;
      begin.colors = &color;
      begin.depthStencil = &depth;
      cmd->vk_d3d12_beginRendering(&mpGraphics->device, begin);
      cmd->mtl_beginRecording(&mpGraphics->device, begin);
      RIViewport vp;
      vp.x = 0;
      vp.y = float(state->height);
      vp.width = float(state->width);
      vp.height = -float(state->height);
      vp.depthMin = 0;
      vp.depthMax = 1;
      RIRect sc;
      sc.x = 0;
      sc.y = 0;
      sc.width = int16_t(state->width);
      sc.height = int16_t(state->height);
      cmd->setViewport(&mpGraphics->device, vp);
      cmd->setScissor(&mpGraphics->device, sc);
      m_meshDecal->bindBindlessDescriptorSet(
          cmd, &mpGraphics->globalset->m_bindlessSet, 0);
      m_meshDecal->bindDescriptors(&mpGraphics->device, cmd,
                                   mpGraphics->frameIndex, &frameBinding, 1);
      for (const MeshDecalDraw &draw : draws) {
        uint32_t presentMask = 0;
        if (!BindMeshDecalStreams(cmd, mpGraphics, draw.vb, &presentMask))
          continue;
        m_meshDecal->bindPipeline(
            &mpGraphics->device, cmd, HASH_INITIAL_VALUE, "Standard.meshDecal",
            MakeDecalPipelineDesc(cGraphics::PogoColorFormat,
                                  cGraphics::DepthFormat,
                                  MeshDecalBlend(draw.blend), presentMask));
        cmd->drawIndexed(&mpGraphics->device,
                         static_cast<uint32_t>(draw.vb->GetIndexNum()), 1u, 0u,
                         0, draw.slot);
      }
      cmd->vk_d3d12_endRendering(&mpGraphics->device);
      cmd->mtl_endRecording(&mpGraphics->device);
      cmd->vk_d3d12_textureBarrier(RI_PogoShaderBarrier(texture, false));
    };
    if (meshDecalMask || !glassDraws.empty()) {
      mpGraphics->globalset->flushMirrors(&mpGraphics->device);
      cmd->vk_d3d12_textureBarrier(RITextureBarrier(
          state->depthTextures[index].Get(), RI_RESOURCE_STATE_SHADER_RESOURCE,
          RI_RESOURCE_STATE_DEPTH_READ, RI_STAGE_FRAGMENT, RI_STAGE_NONE,
          RI_BARRIER_ASPECT_DEPTH));
      if (!mulDraws.empty())
        accumulate(state->decalMulTexture[index].Get(),
                   state->decalMulAttachmentView[index].Get(), 1.0f, mulDraws);
      if (!addDraws.empty())
        accumulate(state->decalAddTexture[index].Get(),
                   state->decalAddAttachmentView[index].Get(), 0.0f, addDraws);
      if (!glassDraws.empty()) {
        RITexture *targets[] = {state->decalMulTexture[index].Get(),
                                state->decalAddTexture[index].Get()};
        for (uint32_t t = 0; t < 2; ++t) {
          const bool written = (meshDecalMask & (1u << t)) != 0;
          cmd->vk_d3d12_textureBarrier(RITextureBarrier(
              targets[t],
              written ? RI_RESOURCE_STATE_SHADER_RESOURCE
                      : RI_RESOURCE_STATE_UNDEFINED,
              RI_RESOURCE_STATE_RENDER_TARGET, RI_STAGE_ALL_COMMANDS,
              RI_STAGE_NONE, RI_BARRIER_ASPECT_COLOR));
        }
        RecordDecalGlass(
            mpGraphics, cmd, *m_decalGlass, apWorld, frameBinding,
            *state->decalMulAttachmentView[index], (meshDecalMask & 1u) == 0,
            *state->decalAddAttachmentView[index], (meshDecalMask & 2u) == 0,
            *state->depthView[index], state->width, state->height, glassDraws);
        for (RITexture *target : targets)
          cmd->vk_d3d12_textureBarrier(RI_PogoShaderBarrier(target, false));
        meshDecalMask = 3u;
      }
      cmd->vk_d3d12_textureBarrier(RITextureBarrier(
          state->depthTextures[index].Get(), RI_RESOURCE_STATE_DEPTH_READ,
          RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_NONE, RI_STAGE_FRAGMENT,
          RI_BARRIER_ASPECT_DEPTH));
    }
  }

  gpuSection("Standard.halo");
  // Legacy RendererDeferred billboard halos: occluded-texel counts of each
  // halo's source box fade its glow (cStandardHaloPass). Resolved before the
  // particle pass so this frame draws the newest alpha.
  if (m_halo) {
    if (!state->haloQueries) {
      state->haloQueries = std::make_shared<StandardHaloQueryState>();
      state->haloQueries->graphics = mpGraphics;
    }
    const std::span<iRenderable *> haloCandidates =
        m_rendererList.GetRenderableItems(eRenderListType_Translucent);
    m_halo->Resolve(*state->haloQueries, haloCandidates, apFrustum);
    m_halo->Record(cntx, *state->haloQueries, haloCandidates,
                   state->depthTextures[index].Get(),
                   state->depthView[index].Get(), state->width, state->height,
                   frameBinding, paneSalt);
  }

  gpuSectionEnd();
  // One copy for the frame.
  cSettings::cGraphicsSettings userSettings = Interface<cSettings>::Get()->graphics;
  if (apSettings && apSettings->mQualityCap)
    userSettings.quality = userSettings.quality.CappedBy(*apSettings->mQualityCap);
  bool aoRendered = false;
  if (apSettings && apSettings->mbSSAOActive &&
      userSettings.quality.ambientOcclusion > 0 && m_ambientOcclusion &&
      m_ambientOcclusionLoaded) {
    aoRendered = m_ambientOcclusion->Render(
        cntx, &mpGraphics->primary.cmds[0], mpGraphics->frameIndex, state,
        index, apFrustum, &frameBinding, userSettings.quality.ambientOcclusion,
        userSettings.ambientOcclusionStrength);
  }
  // From here on the render depth sits in SHADER_RESOURCE. Every exit must hand
  // it back in DEPTH_ATTACHMENT_OPTIMAL: the viewport's post-translucence handlers
  // (LuxEffectRenderer) load it as a writable attachment, and temporal
  // presentation takes DEPTH_WRITE as its entry state.
  auto handBackDepth = [&]() {
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
        state->depthTextures[index].Get(), RI_RESOURCE_STATE_SHADER_RESOURCE,
        RI_RESOURCE_STATE_DEPTH_WRITE, RI_STAGE_FRAGMENT, RI_STAGE_NONE,
        RI_BARRIER_ASPECT_DEPTH));
  };

  // The light pass multiplies surface colour by AO, so whatever it samples must
  // read 1 where AO did not run. Record the fallback clear here, outside the
  // resolve render pass; the shader clamps its Load to the texture size.
  gpuSection("Standard.aoFallback");
  const bool useAoFallback = !aoRendered || state->aoView[index].isEmpty();
  // Created and cleared once, then only ever read.
  if (useAoFallback && m_aoFallbackView.isEmpty()) {
    RITextureDesc td{};
    td.type = RI_TEXTURE_2D;
    td.format = RI_FORMAT_R16_SFLOAT;
    td.width = 1;
    td.height = 1;
    td.depth = 1;
    td.layerNum = 1;
    td.mipNum = 1;
    td.sampleCount = 1;
    td.usage = RI_USAGE_SHADER_RESOURCE | RI_USAGE_SHADER_RESOURCE_STORAGE |
               RI_USAGE_TRANSFER_DST;
    RITexture t = RITexture::create(&mpGraphics->device, td);
    RISharedPointer<RITexture> texture(&mpGraphics->device, t);
    if (!texture.isEmpty()) {
      NameStandardImage(mpGraphics, *texture, "StandardRenderer.aoFallback");
      RITextureViewDesc vd{};
      vd.viewType = RI_VIEWTYPE_SHADER_RESOURCE_2D;
      vd.format = RI_FORMAT_R16_SFLOAT;
      vd.mipNum = 1;
      vd.layerNum = 1;
      RITextureView v =
          RITextureView::create(&mpGraphics->device, texture.Get(), vd);
      RISharedPointer<RITextureView> view(&mpGraphics->device, v);
      if (!view.isEmpty()) {
        RICmd &cmd = mpGraphics->primary.cmds[0];
        RITextureBarrier toClear(texture.Get(), RI_RESOURCE_STATE_UNDEFINED,
                                 RI_RESOURCE_STATE_CLEAR_STORAGE);
        cmd.vk_d3d12_resourceBarrier<0, 0, 1>(0, nullptr, 0, nullptr, 1,
                                              &toClear);
        const float unoccluded[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        cmd.clearStorageImage(&mpGraphics->device, texture.Get(), unoccluded);
        RITextureBarrier toRead(texture.Get(), RI_RESOURCE_STATE_CLEAR_STORAGE,
                                RI_RESOURCE_STATE_SHADER_RESOURCE);
        cmd.vk_d3d12_resourceBarrier<0, 0, 1>(0, nullptr, 0, nullptr, 1,
                                              &toRead);
        m_aoFallbackTexture = std::move(texture);
        m_aoFallbackView = std::move(view);
      } else {
        mpGraphics->graphicsDefer.push(texture);
      }
    }
  }

  bool radianceCascadesRecorded = false;
  gpuSectionEnd();
  // RC also traces direct visibility, so it runs even at GI quality zero.
  const bool useRc = m_radianceCascadesLoaded && m_lightingRcLoaded;
  // Collect the gameplay light sensor's finished answers. Every frame, even
  // one that records no cascades: an answer may still be in flight.
  if (mpGraphics->lightProbe)
    mpGraphics->lightProbe->Poll(
        &mpGraphics->device,
        mpGraphics->graphicsTimeline.completed(&mpGraphics->device));
  if (useRc) {
    if (!state->radianceCascades)
      state->radianceCascades =
          std::make_shared<StandardRadianceCascadeTargets>();
    m_radianceCascades->SetSettings(
        cStandardRadianceCascades::SettingsForQuality(
            std::clamp(userSettings.quality.globalIllumination - 1, 0, 2)));
    cStandardRadianceCascades::Inputs rcInputs;
    rcInputs.position = state->positionView[index].Get();
    rcInputs.normal = state->normalView[index].Get();
    rcInputs.surface = state->surfaceView[index].Get();
    // The same shading normal the resolve lights with (decals may replace it).
    rcInputs.shadingNormal = decalsRendered
                                 ? state->decalNormalView[index].Get()
                                 : state->shadingNormalView[index].Get();
    rcInputs.velocity = state->velocityView[index].Get();
    // Not projectionDiscontinuity: probes live in world space and the motion
    // vectors carry the old projection, so an FOV change keeps its history.
    rcInputs.reset = temporalFrame.historyReset;
    rcInputs.context = cntx;
    rcInputs.frustum = apFrustum;
    rcInputs.world = apWorld;
    rcInputs.frameBinding = frameBinding;
    rcInputs.quality = userSettings.quality;
    rcInputs.gameplayProbes = mainView;
    radianceCascadesRecorded = m_radianceCascades->Record(
        &mpGraphics->primary.cmds[0], mpGraphics->frameIndex,
        *state->radianceCascades, state->width, state->height, rcInputs);
  }
  // PrepareFrame has already built this frame's TLAS. Request the next
  // one after recording so enabling RC cannot reuse a stale structure.
  apWorld->SetRasterTlasRequested(useRc && m_radianceCascades->WantsTlas());
  RIProgram *lightingProgram =
      radianceCascadesRecorded ? m_lightingRc.get() : m_lighting.get();

  // The cascades list the lights around this camera for their own rays; the
  // resolve and the translucents read the same lists. Otherwise bin this frame's
  // local lights into the world light grid. The resolve walks the pixel's cell
  // instead of every light; a grid that failed to build leaves
  // the resolve on its full-loop path (counts read 0 is NOT that path, so only
  // dispatch when the program exists and tell the shader through the counts).
  eStandardLightGrid lightGrid =
      radianceCascadesRecorded && state->radianceCascades->cacheValid
          ? eStandardLightGrid_Cascades
          : eStandardLightGrid_None;
  // The resolve shades every local light itself, with or without the cascades
  // (they only supply the lights' shadows).
  if (lightGrid == eStandardLightGrid_None && m_lightGridLoaded && m_lightGrid) {
    gpuSection("Standard.lightGrid");
    RICmd *cmd = &mpGraphics->primary.cmds[0];
    const hash_t kHash = hash_u32(HASH_INITIAL_VALUE, /*variant=*/0u);
    m_lightGrid->bindComputePipeline(&mpGraphics->device, cmd, kHash,
                                     "LightGridBuildPass.cs:binLights");
    m_lightGrid->bindBindlessDescriptorSet(
        cmd, &mpGraphics->globalset->m_bindlessSet, uint32_t(0),
        VK_PIPELINE_BIND_POINT_COMPUTE);
    std::vector<RIProgram::DescriptorBinding> gridBindings = {frameBinding};
    AppendWorldLightBindings(gridBindings, apWorld);
    m_lightGrid->bindDescriptors(
        &mpGraphics->device, cmd, mpGraphics->frameIndex, gridBindings.data(),
        gridBindings.size(), VK_PIPELINE_BIND_POINT_COMPUTE);
    cmd->dispatch(&mpGraphics->device, (kLightGridCellCount + 63u) / 64u, 1u,
                  1u);
    // binLights writes are read by the resolve and the particles' vertex shader.
    cmd->vk_d3d12_memoryBarrier({RI_RESOURCE_STATE_STORAGE_WRITE,
                                 RI_RESOURCE_STATE_STORAGE_READ,
                                 RI_STAGE_COMPUTE, RI_STAGE_ALL_GRAPHICS});
    lightGrid = eStandardLightGrid_World;
  }

  gpuSection("Standard.lighting");
  // Resolve the reconstructed material inputs into the final HDR target.
  // The light buffers are immutable for this draw and are retired only after
  // the frame completes, allowing multiple panes and in-flight frames.
  // The environment composite reads the resolve and writes the HDR target, so
  // the resolve lands in the environment image when that pass will run; no
  // copy back is needed. Without it the resolve writes the HDR target itself.
  const bool environmentReady = m_environment && m_environment->LoadData() &&
                                !state->environmentTexture[index].isEmpty();
  RITexture *resolveTarget = environmentReady
                                 ? state->environmentTexture[index].Get()
                                 : state->renderTarget[index].Get();
  {
    // Fully rewritten every frame, so the old contents are discarded.
    if (environmentReady)
      mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(RITextureBarrier(
          resolveTarget, RI_RESOURCE_STATE_UNDEFINED,
          RI_RESOURCE_STATE_RENDER_TARGET, RI_STAGE_ALL_COMMANDS,
          RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR));
    RIRenderingAttachment output = {};
    output.view = environmentReady
                      ? *state->environmentAttachmentView[index]
                      : *state->renderTargetAttachmentView[index];
    // A full-screen triangle that writes every pixel.
    output.loadOp = RI_ATTACHMENT_LOAD_OP_DONT_CARE;
    output.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
    RIBeginRenderingDesc resolveBegin = {};
    resolveBegin.renderArea.width = static_cast<int16_t>(state->width);
    resolveBegin.renderArea.height = static_cast<int16_t>(state->height);
    resolveBegin.colorCount = 1;
    resolveBegin.colors = &output;
    mpGraphics->primary.cmds[0].vk_d3d12_beginRendering(&mpGraphics->device,
                                                        resolveBegin);
    mpGraphics->primary.cmds[0].mtl_beginRecording(&mpGraphics->device,
                                                        resolveBegin);
    const RIGraphicsPipelineDesc pd =
        MakeStandardResolvePipelineDesc(cGraphics::PogoColorFormat);
    lightingProgram->bindPipeline(
        &mpGraphics->device, &mpGraphics->primary.cmds[0], HASH_INITIAL_VALUE,
        radianceCascadesRecorded ? "Standard.lightRc" : "Standard.light", pd);
    lightingProgram->bindBindlessDescriptorSet(
        &mpGraphics->primary.cmds[0], &mpGraphics->globalset->m_bindlessSet, 0);
    RIProgram::DescriptorBinding bindings[6] = {};
    bindings[0] = frameBinding;
    bindings[1] = RIProgram::DescriptorBinding(
        "standardColorInput",
        RIDescriptor::sampledImage(
            &mpGraphics->device,
            (decalsRendered ? state->decalColorView[index].Get()
                            : state->materialColorView[index].Get())));
    bindings[2] = RIProgram::DescriptorBinding(
        "standardPositionInput",
        RIDescriptor::sampledImage(&mpGraphics->device,
                                   state->positionView[index].Get()));
    bindings[3] = RIProgram::DescriptorBinding(
        "standardNormalInput",
        RIDescriptor::sampledImage(&mpGraphics->device,
                                   state->normalView[index].Get()));
    bindings[4] = RIProgram::DescriptorBinding(
        "standardShadingNormalInput",
        RIDescriptor::sampledImage(
            &mpGraphics->device,
            (decalsRendered ? state->decalNormalView[index].Get()
                            : state->shadingNormalView[index].Get())));
    bindings[5] = RIProgram::DescriptorBinding(
        "standardSurfaceInput",
        RIDescriptor::sampledImage(&mpGraphics->device,
                                   state->surfaceView[index].Get()));
    RIProgram::DescriptorBinding countBinding("standardLightCounts",
                                              RIDescriptor(), 0, false);
    StandardLightCounts counts{};
    counts.specularIntensity = std::isfinite(m_specularIntensity)
                                   ? std::max(m_specularIntensity, 0.0f)
                                   : 1.0f;
    counts.decalSurface = decalsRendered ? 1u : 0u;
    counts.useLightGrid = lightGrid;
    counts.meshDecalMask = meshDecalMask;
    mpGraphics->UpdateFrameUBO(&countBinding.descriptor, &counts,
                               sizeof(counts));
    RITextureView *aoInput =
        !useAoFallback ? state->aoView[index].Get() : m_aoFallbackView.Get();
    if (!aoInput) {
      // Fallback allocation failed: never substitute an unrelated image. Skip
      // this frame's resolve rather than multiplying lighting by garbage.
      mpGraphics->primary.cmds[0].vk_d3d12_endRendering(&mpGraphics->device);
      mpGraphics->primary.cmds[0].mtl_endRecording(&mpGraphics->device);
      mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(
          RI_PogoShaderBarrier(state->renderTarget[index].Get(), false));
      handBackDepth();
      return;
    }
    RIProgram::DescriptorBinding aoBinding(
        "standardAmbientOcclusionInput",
        RIDescriptor::sampledImage(&mpGraphics->device, aoInput));

    std::vector<RIProgram::DescriptorBinding> resolveBindings = {
        bindings[0], bindings[1], bindings[2],  bindings[3],
        bindings[4], bindings[5], countBinding, aoBinding};
    resolveBindings.emplace_back(
        "standardDecalMulInput",
        RIDescriptor::sampledImage(&mpGraphics->device,
                                   (meshDecalMask & 1u)
                                       ? state->decalMulView[index].Get()
                                       : state->normalView[index].Get()));
    resolveBindings.emplace_back(
        "standardDecalAddInput",
        RIDescriptor::sampledImage(&mpGraphics->device,
                                   (meshDecalMask & 2u)
                                       ? state->decalAddView[index].Get()
                                       : state->normalView[index].Get()));
    // Without this frame's decal pass the shader ignores this input
    // (counts.decalSurface = 0); bind a shader-readable stand-in.
    resolveBindings.emplace_back(
        "standardDecalSpecularInput",
        RIDescriptor::sampledImage(&mpGraphics->device,
                                   (decalsRendered
                                        ? state->decalSpecularView[index].Get()
                                        : state->normalView[index].Get())));
    AppendWorldLightBindings(resolveBindings, apWorld);
    if (radianceCascadesRecorded)
      m_radianceCascades->AppendResolveBindings(*state->radianceCascades,
                                                resolveBindings);
    lightingProgram->bindDescriptors(
        &mpGraphics->device, &mpGraphics->primary.cmds[0],
        mpGraphics->frameIndex, resolveBindings.data(), resolveBindings.size());
    RIViewport vp;
    vp.x = 0;
    vp.y = float(state->height);
    vp.width = float(state->width);
    vp.height = -float(state->height);
    vp.depthMin = 0;
    vp.depthMax = 1;
    RIRect sc;
    sc.x = 0;
    sc.y = 0;
    sc.width = int16_t(state->width);
    sc.height = int16_t(state->height);
    mpGraphics->primary.cmds[0].setViewport(&mpGraphics->device, vp);
    mpGraphics->primary.cmds[0].setScissor(&mpGraphics->device, sc);
    mpGraphics->primary.cmds[0].draw(&mpGraphics->device, 3, 1, 0, 0);
    mpGraphics->primary.cmds[0].vk_d3d12_endRendering(&mpGraphics->device);
    mpGraphics->primary.cmds[0].mtl_endRecording(&mpGraphics->device);
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(
        RI_PogoShaderBarrier(resolveTarget, false));
  }

  gpuSection("Standard.environment");
  if (environmentReady) {
    // The HDR target has been an attachment since the frame's first barrier.
    const bool environmentRendered = m_environment->Render(
        cntx, &mpGraphics->primary.cmds[0], mpGraphics->frameIndex,
        state->width, state->height, state->environmentTexture[index].Get(),
        state->environmentView[index].Get(), state->positionView[index].Get(),
        state->renderTargetAttachmentView[index].Get(), apWorld,
        &frameBinding);
    mpGraphics->primary.cmds[0].vk_d3d12_textureBarrier(
        RI_PogoShaderBarrier(state->renderTarget[index].Get(), false));
    if (!environmentRendered) {
      // Render returns before recording on failure, so the HDR target holds
      // nothing this frame; it is still handed on in its shader-read state.
      handBackDepth();
      return;
    }
  }

  if (cTemporalReactiveMask *reactiveMask =
          viewport->GetTemporalReactiveMask()) {
    TemporalReactiveMaskSnapshotDesc snapshot = {};
    snapshot.cmd = &mpGraphics->primary.cmds[0];
    snapshot.sceneColor = state->renderTarget[index].Get();
    snapshot.sceneColorFormat = cGraphics::PogoColorFormat;
    snapshot.extent = {state->width, state->height};
    snapshot.frameIndex = mpGraphics->frameIndex;
    snapshot.viewportCookie = viewport;
    snapshot.sceneColorEntryState = RI_RESOURCE_STATE_SHADER_RESOURCE;
    snapshot.sceneColorExitState = RI_RESOURCE_STATE_SHADER_RESOURCE;
    snapshot.sceneColorEntryStage = RI_STAGE_FRAGMENT;
    snapshot.sceneColorExitStage = RI_STAGE_FRAGMENT;
    reactiveMask->RecordOpaqueSnapshot(snapshot);
  }

  gpuSection("Standard.translucent");
  // Environment is now the completed opaque Standard scene. Walk the sorted
  // translucent list once, in order, as the legacy deferred renderer did:
  // contiguous mesh runs go to the translucent pass, contiguous particle /
  // billboard / beam runs to the particle pass, and each water surface is
  // recorded in place (preserving LargeSurface placement). A particle behind
  // glass or water therefore stays behind it.
  {
    std::vector<RIProgram::DescriptorBinding> fogBindings;
    if (m_environment)
      m_environment->AppendFogBindings(apWorld, fogBindings);
    const bool translucentReady = m_translucent && m_translucent->LoadData();
    const bool particlesReady =
        m_particles && !fogBindings.empty() && m_particles->LoadData();
    const bool waterReady =
        m_water && !fogBindings.empty() && m_water->LoadData();
    if (m_water) {
      m_water->SetWorldReflectionEnabled(
          userSettings.quality.waterReflections &&
          (!apSettings || apSettings->mbRenderWorldReflection));
      m_water->SetClipReflectionScreenRect(
          !apSettings || apSettings->mbClipReflectionScreenRect);
      // The capture draws its reflected translucents through the renderer's
      // own pass, once it is loaded; a second instance would duplicate the
      // program and pipeline cache.
      m_water->SetTranslucentPass(translucentReady ? m_translucent.get()
                                                   : nullptr);
    }
    auto *giForPasses =
        radianceCascadesRecorded ? state->radianceCascades.get() : nullptr;
    if (m_translucent) {
      m_translucent->SetIndirectLighting(giForPasses);
      m_translucent->SetLightGrid(lightGrid);
    }
    if (m_particles) {
      m_particles->SetIndirectLighting(giForPasses);
      m_particles->SetLightGrid(lightGrid);
    }
    if (m_water)
      m_water->SetIndirectLighting(giForPasses);
    const uint32_t particleSalt =
        hash_u64(HASH_INITIAL_VALUE, reinterpret_cast<uintptr_t>(viewport));
    // Set by the pyramid build below, before any segment is drawn. A pyramid
    // that was never built is still UNDEFINED, so the cull must not bind it.
    bool hiZBuilt = false;

    // One cull covers the translucents of the whole frame: a tile, a camera and
    // contiguous command and candidate ranges, which the runs fill in order.
    struct TranslucentCull {
      cStandardShadowCullPass::Buffers buffers{};
      uint32_t commandBase = 0;
      uint32_t capacity = 0; // 0: nothing reserved, everything draws directly
      uint32_t used = 0;
      uint32_t tileBase = 0;
      uint32_t groupBase = 0;
      StandardCullTile *tileSlot = nullptr;
      StandardCullGroup *groupSlots = nullptr;
      StandardCullCandidate *candidateSlots = nullptr;
    } batch;
    // Whose visibility to read back, and where in the watch slot's buffer.
    std::vector<WatchedCommand> watchedTranslucents;
    auto watchWord = [](uint32_t slot) {
      return kMaxWatchedDraws + slot * 5u + 1u; // instanceCount
    };
    auto reserveCull = [&](uint32_t worstCase) {
      // One request per ring, never one per run: RISegmentAlloc restarts at 0
      // when a request does not fit the tail, so separate requests could split
      // the list across the wrap and the tile's candidateBase could not
      // describe it.
      const uint32_t worstCaseGroups =
          (worstCase + kStandardCullGroupSize - 1u) / kStandardCullGroupSize;
      RISegmentReq candidateReq = {};
      RISegmentReq commandReq = {};
      RISegmentReq tileReq = {};
      RISegmentReq cameraReq = {};
      RISegmentReq groupReq = {};
      const bool reserved =
          hiZBuilt && m_occlusionCull && m_occlusionCull->IsLoaded() &&
          worstCase > 0 && worstCase <= kStandardTranslucentMaxDraws &&
          m_translucentCandidateSegment.request(mpGraphics->frameIndex,
                                                worstCase, &candidateReq) &&
          m_translucentCommandSegment.request(mpGraphics->frameIndex, worstCase,
                                              &commandReq) &&
          m_occlusionCullTileSegment.request(mpGraphics->frameIndex, 1,
                                             &tileReq) &&
          m_cullCameraSegment.request(mpGraphics->frameIndex, 1, &cameraReq) &&
          m_occlusionCullGroupSegment.request(mpGraphics->frameIndex,
                                              worstCaseGroups, &groupReq);
      if (!reserved)
        return;
      auto *cameraSlot = reinterpret_cast<StandardCullCamera *>(
          static_cast<uint8_t *>(m_cullCameraBuffer.mappedAddress) +
          cameraReq.elementOffset * sizeof(StandardCullCamera));
      StandardCullCamera camera{};
      std::memcpy(camera.viewProjection, occlusionViewProjection.v,
                  sizeof(camera.viewProjection));
      camera.hiZWidth = state->hiZ.width;
      camera.hiZHeight = state->hiZ.height;
      camera.hiZMipCount = state->hiZ.mipCount;
      *cameraSlot = camera;

      auto *tileSlot = reinterpret_cast<StandardCullTile *>(
          static_cast<uint8_t *>(m_occlusionCullTileBuffer.mappedAddress) +
          tileReq.elementOffset * sizeof(StandardCullTile));
      StandardCullTile tile{};
      StandardExtractFrustumPlanes(cullViewProjection.v, tile.planes);
      tile.planeCount = 6u;
      // A camera tile keeps everything the frustum keeps; the variability
      // gate exists for lights, which choose which casters they accept.
      tile.variabilityMask =
          kStandardCullVariabilityStatic | kStandardCullVariabilityDynamic;
      tile.cameraIndex = static_cast<uint32_t>(cameraReq.elementOffset);
      *tileSlot = tile;

      batch.buffers.candidates = &m_translucentCandidateBuffer;
      batch.buffers.tiles = &m_occlusionCullTileBuffer;
      batch.buffers.groups = &m_occlusionCullGroupBuffer;
      batch.buffers.indirect = m_translucentCommandBuffer.gpu();
      batch.buffers.drawCounts = &m_cullDrawCountBuffer;
      batch.buffers.cameras = &m_cullCameraBuffer;
      batch.buffers.hiZ = state->hiZ.sampleView[index].Get();
      batch.buffers.candidateCapacity = kStandardTranslucentMaxDraws;
      batch.buffers.indirectCapacity = kStandardTranslucentMaxDraws;
      batch.buffers.indirectWordCapacity =
          kStandardTranslucentMaxDraws *
          (sizeof(VkDrawIndexedIndirectCommand) / sizeof(uint32_t));
      batch.buffers.tileCapacity = kStandardCullMaxCameras;
      batch.buffers.groupCapacity = kStandardCullGroupRing;
      batch.buffers.drawCountCapacity = kStandardCullMaxCameras;
      batch.buffers.cameraCapacity = kStandardCullMaxCameras;
      batch.buffers.visibility = &m_cullVisibilityBuffer;
      batch.buffers.visibilityCapacity = kStandardCullVisibilityKeys;
      tileSlot->candidateBase =
          static_cast<uint32_t>(candidateReq.elementOffset);
      batch.commandBase = static_cast<uint32_t>(commandReq.elementOffset);
      batch.capacity = worstCase;
      batch.tileBase = static_cast<uint32_t>(tileReq.elementOffset);
      batch.groupBase = static_cast<uint32_t>(groupReq.elementOffset);
      batch.tileSlot = tileSlot;
      batch.groupSlots = reinterpret_cast<StandardCullGroup *>(
          static_cast<uint8_t *>(m_occlusionCullGroupBuffer.mappedAddress) +
          groupReq.elementOffset * sizeof(StandardCullGroup));
      batch.candidateSlots = reinterpret_cast<StandardCullCandidate *>(
          static_cast<uint8_t *>(m_translucentCandidateBuffer.mappedAddress) +
          candidateReq.elementOffset * sizeof(StandardCullCandidate));
    };

    // CPU half of a mesh run: submit its objects and write its commands and
    // candidates into the next slots of the batch. Records nothing inside a
    // rendering scope; the draws are recorded later by Record, inside the
    // shared scope.
    auto prepareOrdinary = [&](std::span<iRenderable *> segment, float focusScale,
                               cStandardTranslucentPass::Prepared &out) -> bool {
      if (segment.empty() || !translucentReady)
        return false;
      cStandardTranslucentPass::OcclusionCull cull{};
      if (batch.capacity > batch.used) {
        cull.indirect = m_translucentCommandBuffer.gpu();
        cull.commandBase = batch.commandBase + batch.used;
        cull.capacity = batch.capacity - batch.used;
        cull.candidateSlots = batch.candidateSlots + batch.used;
        cull.commandWords =
            reinterpret_cast<uint32_t *>(m_translucentCommandBuffer.mapped());
      }
      cStandardTranslucentPass::Targets targets;
      if (!cStandardTranslucentPass::MakeTargets(state, index, targets))
        return false;
      targets.focusEnd = apWorld->GetDepthOfFieldFocusEnd();
      targets.focusScale = focusScale;
      if (mainView && kWatchAllowed)
        targets.visibility = &m_visibilityWatchResults;
      if (!m_translucent->Prepare(cntx, targets, segment, apFrustum, apWorld,
                                  &cull, out))
        return false;
      batch.used += out.commandCount;
      return true;
    };

    // Water runs its own passes, which the CPU has to record: a scene copy, a
    // reflection and the surface. Its slot in the batch only answers whether
    // it is visible, for the frames to come; nothing draws the command.
    auto prepareWater = [&](iRenderable *object) {
      cBoundingVolume *bounds = object->GetBoundingVolume();
      if (!bounds || batch.used >= batch.capacity)
        return;
      const uint32_t slot = batch.used++;
      const size_t wordBase = size_t(batch.commandBase + slot) * 5u;
      uint32_t *words =
          reinterpret_cast<uint32_t *>(m_translucentCommandBuffer.mapped()) +
          wordBase;
      std::fill(words, words + 5, 0u);
      words[1] = 1u;
      // Room for the waves, and for the camera to move until the next results.
      float margin = kWaterWatchMove;
      if (const auto *water =
              std::get_if<MaterialWater>(&object->GetMaterial()->Data());
          water && water->m_hasVertexWaves)
        margin += 3.5f * std::abs(water->m_vertexWaveAmplitude); // waterVertexWaveOffset
      const cVector3f boundsMin = bounds->GetMin() - cVector3f(margin);
      const cVector3f boundsMax = bounds->GetMax() + cVector3f(margin);
      StandardCullCandidate candidate{};
      candidate.aabbMinX = boundsMin.x;
      candidate.aabbMinY = boundsMin.y;
      candidate.aabbMinZ = boundsMin.z;
      candidate.aabbMaxX = boundsMax.x;
      candidate.aabbMaxY = boundsMax.y;
      candidate.aabbMaxZ = boundsMax.z;
      candidate.renderFlags =
          kStandardCullShadowCasterBit |
          (object->IsStatic() ? kStandardCullStaticBit : 0u);
      candidate.commandWordOffset = static_cast<uint32_t>(wordBase) + 1u;
      batch.candidateSlots[slot] = candidate;
      watchedTranslucents.push_back({object->GetUniqueCookie(), watchWord(slot)});
    };
    // Hidden for several results in a row, seen from about where the camera is
    // now: a surface left out by mistake is missing until the next results.
    const cVector3f watchMove = apFrustum->GetOrigin() - m_visibilityWatchOrigin;
    const bool waterMayHide =
        mainView && kWatchAllowed &&
        cMath::Vector3Dot(watchMove, watchMove) <
            kWaterWatchMove * kWaterWatchMove &&
        cMath::Vector3Dot(apFrustum->GetForward(), m_visibilityWatchForward) >
            kWaterWatchTurnCos;
    auto waterHidden = [&](iRenderable *object) {
      constexpr uint32_t kHiddenFrames = 3;
      return waterMayHide && m_visibilityWatchResults.IsKnownHidden(
                                 object->GetUniqueCookie(),
                                 mpGraphics->frameIndex,
                                 RI_NUMBER_FRAMES_FLIGHT + 2, kHiddenFrames);
    };
    // Billboard and beam streams are copied into this frame's scratch ring,
    // keeping every viewport independent.
    // shared: the translucent scope is already open (openShared below); the
    // pass draws into it and leaves it open.
    // focusScale: the depth of field layer to draw, zero for the whole object.
    cStandardParticlePass::SubmittedDraws submittedParticles;
    // One scene copy serves every mesh and particle run below.
    RefractionCopyTracker sceneCopyTracker;
    auto drawParticles = [&](std::span<iRenderable *> segment,
                             bool environment, float focusScale, bool shared) {
      RIGpuScope _gsSegment(&mpGraphics->profiler, &mpGraphics->primary.cmds[0],
                            "Standard.translucent.particles");
      if (segment.empty() || !particlesReady)
        return;
      RICmd *cmd = &mpGraphics->primary.cmds[0];
      // Blending reads the existing scene color while writing the particle
      // result.  RENDER_TARGET is write-only and is not a valid dependency
      // for that read; retain the color-attachment layout with read|write
      // access for the rendering scope.
      if (!shared) {
        cmd->vk_d3d12_textureBarrier(RITextureBarrier(
            state->renderTarget[index].Get(), RI_RESOURCE_STATE_SHADER_RESOURCE,
            RI_RESOURCE_STATE_RENDER_TARGET_READ, RI_STAGE_FRAGMENT,
            RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR));
        cmd->vk_d3d12_textureBarrier(RITextureBarrier(
            state->depthTextures[index].Get(), RI_RESOURCE_STATE_SHADER_RESOURCE,
            RI_RESOURCE_STATE_DEPTH_READ | RI_RESOURCE_STATE_SHADER_RESOURCE,
            RI_STAGE_FRAGMENT, RI_STAGE_ALL_GRAPHICS, RI_BARRIER_ASPECT_DEPTH));
      }
      // The pass opens and closes this scope itself: a refractive emitter
      // closes it to copy the scene, then reopens it.
      cStandardParticlePass::Scope scope;
      scope.environment = environment;
      scope.submitted = focusScale != 0.f ? &submittedParticles : nullptr;
      scope.focusEnd = apWorld->GetDepthOfFieldFocusEnd();
      scope.focusScale = focusScale;
      scope.begin = [&]() {
        RIRenderingAttachment color = {};
        // renderTargetView is the SHADER_RESOURCE_2D view; D3D12 needs the
        // COLOR_ATTACHMENT view to build an RTV.
        color.view = *state->renderTargetAttachmentView[index];
        color.loadOp = RI_ATTACHMENT_LOAD_OP_LOAD;
        color.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
        RIRenderingAttachment depth = {};
        depth.view = *state->depthView[index];
        depth.loadOp = RI_ATTACHMENT_LOAD_OP_LOAD;
        depth.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
        depth.readOnly = true;
        RIBeginRenderingDesc begin = {};
        begin.renderArea.width = static_cast<int16_t>(state->width);
        begin.renderArea.height = static_cast<int16_t>(state->height);
        begin.colorCount = 1;
        begin.colors = &color;
        begin.depthStencil = &depth;
        cmd->vk_d3d12_beginRendering(&mpGraphics->device, begin);
        cmd->mtl_beginRecording(&mpGraphics->device, begin);
        RIViewport vp = {};
        vp.width = static_cast<float>(state->width);
        vp.height = -static_cast<float>(state->height);
        vp.y = static_cast<float>(state->height);
        vp.depthMax = 1.0f;
        RIRect sc = {};
        sc.width = static_cast<int16_t>(state->width);
        sc.height = static_cast<int16_t>(state->height);
        cmd->setViewport(&mpGraphics->device, vp);
        cmd->setScissor(&mpGraphics->device, sc);
      };
      scope.end = [&]() { cmd->vk_d3d12_endRendering(&mpGraphics->device); cmd->mtl_endRecording(&mpGraphics->device); };
      // Shared with the mesh translucent pass, which copies into it the same
      // way before each refractive draw.
      scope.sceneCopy = state->translucentSceneCopy[index].Get();
      scope.sceneCopyView = state->translucentSceneCopyView[index].Get();
      scope.sceneCopyInitialized =
          &state->translucentSceneCopyInitialized[index];
      scope.shared = shared;
      scope.copyTracker = &sceneCopyTracker;
      m_particles->Render(cntx, cmd, mpGraphics->frameIndex, state->width,
                          state->height, state->renderTarget[index].Get(),
                          state->renderTargetView[index].Get(),
                          state->depthSampleView[index].Get(), apFrustum,
                          afFrameTime, segment, apWorld, particleSalt,
                          &frameBinding, fogBindings.front(), scope);
      if (shared)
        return;
      cmd->vk_d3d12_textureBarrier(
          RITextureBarrier(state->renderTarget[index].Get(),
                           RI_RESOURCE_STATE_RENDER_TARGET_READ,
                           RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
                           RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR));
      cmd->vk_d3d12_textureBarrier(RITextureBarrier(
          state->depthTextures[index].Get(),
          RI_RESOURCE_STATE_DEPTH_READ | RI_RESOURCE_STATE_SHADER_RESOURCE,
          RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_ALL_GRAPHICS,
          RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_DEPTH));
    };
    auto isParticleRun = [](iRenderable *object) {
      if (!object)
        return false;
      const eRenderableType type = object->GetRenderType();
      return type == eRenderableType_ParticleEmitter ||
             type == eRenderableType_Billboard || type == eRenderableType_Beam;
    };
    // The sorted list is cut into runs (mesh, particles, water). Runs are
    // collected first and recorded afterwards so that every mesh run's
    // submission and cull happen before any translucent rendering, and all
    // mesh and particle runs then share ONE rendering scope. Per-run scopes
    // cost a full colour+depth load/store each on tile GPUs (Apple), and a
    // compute cull between them drains the GPU.
    struct TranslucentRun {
      enum Kind { Mesh, Particles, Water, DepthOfField } kind;
      std::span<iRenderable *> objects;
      iRenderable *water = nullptr;
      float focusScale = 0.f;
      size_t prepared = SIZE_MAX; // index into `preparedRuns`
    };
    std::vector<TranslucentRun> runs;

    // Script depth of field (cWorld::SetDepthOfField*). A translucent leaves no
    // depth for the blur to read, so it is split around it as in retail
    // RenderTranslucent: the part beyond the focus range is drawn first and
    // blurred with the scene behind it, the rest is drawn on top afterwards.
    const bool dof = m_depthOfFieldLoaded && apWorld->IsDepthOfFieldActive();
    float focusScale = 0.f;
    if (dof) {
      const float width = apWorld->GetDepthOfFieldFocusEnd() -
                          apWorld->GetDepthOfFieldFocusStart();
      focusScale = 2.f * std::max(apWorld->GetDepthOfFieldFalloff(), 1e-15f) /
                   std::max(width, 1e-5f);
    }

    // A camera-following field has no useful translucent sort depth. Retail
    // places it before the sorted list and splits off a near layer under DoF.
    auto *field = apWorld->GetEnvironmentParticles(0);
    iRenderable *fieldDraw[] = {field};
    const bool fieldVisible = field && particlesReady &&
                              apWorld->GetEnvironmentParticlesActive() &&
                              field->IsVisible();
    if (fieldVisible)
      drawParticles(fieldDraw, /*environment*/ true, focusScale,
                    /*shared*/ false);

    auto translucent =
        m_rendererList.GetRenderableItems(eRenderListType_Translucent);
    auto isWater = [](iRenderable *object) {
      return object && object->GetMaterial() &&
             object->GetMaterial()->GetMaterialID() == MaterialID::Water;
    };
    auto appendRuns = [&](std::span<iRenderable *> list, float layerScale) {
      size_t begin = 0;
      bool currentParticleRun = false;
      auto flush = [&](size_t end) {
        if (end > begin)
          runs.push_back({currentParticleRun ? TranslucentRun::Particles
                                             : TranslucentRun::Mesh,
                          list.subspan(begin, end - begin), nullptr,
                          layerScale});
      };
      for (size_t i = 0; i < list.size(); ++i) {
        iRenderable *object = list[i];
        if (field && object == field) {
          flush(i);
          begin = i + 1;
          continue;
        }
        if (isWater(object)) {
          flush(i);
          runs.push_back({TranslucentRun::Water, {}, object});
          begin = i + 1;
          continue;
        }
        const bool particleRun = isParticleRun(object);
        if (particleRun != currentParticleRun) {
          flush(i);
          begin = i;
          currentParticleRun = particleRun;
        }
      }
      flush(list.size());
    };
    // Outlive `runs`, which holds spans into them.
    std::vector<iRenderable *> beforeBlur, afterBlur;
    if (dof) {
      // Retail iRenderer::GetDepthOfFieldForObject, from the bounding sphere:
      // an object is in both layers only while it overlaps the transition.
      const cMatrixf &view = apFrustum->GetViewMatrix();
      const float focusEnd = apWorld->GetDepthOfFieldFocusEnd();
      for (iRenderable *object : translucent) {
        bool before = true, after = true;
        if (cBoundingVolume *bounds =
                object ? object->GetBoundingVolume() : nullptr) {
          const float distance =
              -cMath::MatrixMul(view, bounds->GetWorldCenter()).z;
          const float radius = bounds->GetRadius();
          before = (distance + radius - focusEnd) * focusScale > 0.f;
          after = (distance - radius - focusEnd) * focusScale < 1.f;
        }
        cMaterial *material = object ? object->GetMaterial() : nullptr;
        if (const auto *data = material ? std::get_if<MaterialTranslucent>(&material->Data())
                                        : nullptr;
            data && !data->m_affectedByDepthOfField) {
          before = false; // sharp at any distance (cRenderList::AddObject)
          after = true;
        }
        // Water runs its own passes and cannot be split.
        if (isWater(object))
          before = !after;
        if (before)
          beforeBlur.push_back(object);
        if (after)
          afterBlur.push_back(object);
      }
      appendRuns(beforeBlur, focusScale);
      runs.push_back({TranslucentRun::DepthOfField, {}});
      appendRuns(afterBlur, -focusScale);
    } else {
      appendRuns(translucent, 0.f);
    }

    // CPU submission and cull of every mesh run, outside any rendering scope.
    size_t meshRunCount = 0;
    for (const TranslucentRun &run : runs)
      meshRunCount += run.kind == TranslucentRun::Mesh ? 1 : 0;
    mpGraphics->translucentCounts.meshRuns += uint32_t(meshRunCount);
    if (mainView) {
      mpGraphics->translucentCounts.renderWidth = state->width;
      mpGraphics->translucentCounts.renderHeight = state->height;
    }
    // Depth pyramid for the camera occlusion cull. Built here, after the
    // opaque pass has finished writing depth and before any translucent mesh
    // is recorded, so the pyramid the cull tests against is THIS frame's final
    // opaque depth -- exact, with none of the temporal error a two-phase
    // opaque cull has to carry.
    //
    // Depth is in SHADER_RESOURCE at this point (the barrier above leaves it
    // there), which is what the build reads it as.
    //
    // Only the mesh runs' cull reads it, so a frame without one skips the
    // build.
    if (meshRunCount > 0 && translucentReady && m_hiZ && m_hiZLoaded &&
        !state->depthSampleView[index].isEmpty()) {
      hiZBuilt =
          m_hiZ->Build(&mpGraphics->primary.cmds[0], mpGraphics->frameIndex,
                       state->hiZ, index, state->width, state->height,
                       state->depthSampleView[index].Get());
    }

    // The worst case: two commands per mesh, the base draw plus the cube-map
    // reflection draw, and one per water surface.
    if (hiZBuilt) {
      size_t worstCase = 0;
      for (const TranslucentRun &run : runs)
        worstCase += run.kind == TranslucentRun::Mesh    ? run.objects.size() * 2u
                     : run.kind == TranslucentRun::Water ? 1u
                                                         : 0u;
      reserveCull(static_cast<uint32_t>(worstCase));
    }
    // Sized once: Prepared holds pointers that must not move.
    std::vector<cStandardTranslucentPass::Prepared> preparedRuns(meshRunCount);
    {
      size_t next = 0;
      for (TranslucentRun &run : runs) {
        if (run.kind == TranslucentRun::Water && waterReady)
          prepareWater(run.water);
        if (run.kind != TranslucentRun::Mesh)
          continue;
        const size_t at = next++;
        const uint32_t firstSlot = batch.used;
        if (!prepareOrdinary(run.objects, run.focusScale, preparedRuns[at]))
          continue;
        run.prepared = at;
        for (auto &item : preparedRuns[at].items) {
          const uint64_t cookie = item.object->GetUniqueCookie();
          if (item.commandSlot != cStandardTranslucentPass::kNoCommand)
            watchedTranslucents.push_back(
                {cookie, watchWord(firstSlot + item.commandSlot)});
        }
      }
    }
    if (meshRunCount > 0) {
      // submitObject writes staged global records; publish them before any
      // draw scope begins so no descriptors are submitted mid-render.
      mpGraphics->globalset->flushMirrors(&mpGraphics->device);
      RIGpuScope _gsCull(&mpGraphics->profiler, &mpGraphics->primary.cmds[0],
                         "Standard.translucent.cull");
      if (batch.used > 0) {
        const uint32_t groupCount =
            (batch.used + kStandardCullGroupSize - 1u) / kStandardCullGroupSize;
        batch.tileSlot->candidateCount = batch.used;
        for (uint32_t group = 0; group < groupCount; ++group) {
          batch.groupSlots[group].tileIndex = batch.tileBase;
          batch.groupSlots[group].candidateOffset =
              group * kStandardCullGroupSize;
        }
        // Publish the command words before the kernel rewrites their
        // instanceCount. Flush and dispatch stay paired: the flush hands the
        // buffer to the kernel and the kernel hands it to the draw.
        constexpr uint64_t kSlotBytes = sizeof(VkDrawIndexedIndirectCommand);
        m_translucentCommandBuffer.Flush(
            &mpGraphics->device, &mpGraphics->primary.cmds[0],
            uint64_t(batch.commandBase) * kSlotBytes,
            uint64_t(batch.used) * kSlotBytes, m_translucentCommandFirstUse,
            /*cullFollows*/ true);
        m_translucentCommandFirstUse = false;
        const bool dispatched = m_occlusionCull->Dispatch(
            &mpGraphics->primary.cmds[0], mpGraphics->frameIndex, batch.buffers,
            batch.tileBase, 1, batch.groupBase, groupCount,
            kStandardCullModeInstanceMask);
        for (auto &prepared : preparedRuns)
          prepared.cullDispatched = dispatched && prepared.commandCount > 0;
        if (dispatched && mainView)
          RecordTranslucentVisibility(batch.commandBase, batch.used,
                                      watchedTranslucents, apFrustum);
      }
    }

    // The shared scope: HDR target (read|write for blending) and read-only
    // depth, opened lazily and closed only where a pass needs it closed.
    RICmd *sharedCmd = &mpGraphics->primary.cmds[0];
    bool sharedOpen = false;
    auto beginSharedRendering = [&]() {
      RIRenderingAttachment color = {};
      color.view = *state->renderTargetAttachmentView[index];
      color.loadOp = RI_ATTACHMENT_LOAD_OP_LOAD;
      color.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
      RIRenderingAttachment depth = {};
      depth.view = *state->depthView[index];
      depth.loadOp = RI_ATTACHMENT_LOAD_OP_LOAD;
      depth.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
      depth.readOnly = true;
      RIBeginRenderingDesc desc = {};
      desc.renderArea.width = static_cast<int16_t>(state->width);
      desc.renderArea.height = static_cast<int16_t>(state->height);
      desc.colorCount = 1;
      desc.colors = &color;
      desc.depthStencil = &depth;
      sharedCmd->vk_d3d12_beginRendering(&mpGraphics->device, desc);
      sharedCmd->mtl_beginRecording(&mpGraphics->device, desc);
      RIViewport vp = {};
      vp.width = static_cast<float>(state->width);
      vp.height = -static_cast<float>(state->height);
      vp.y = static_cast<float>(state->height);
      vp.depthMax = 1.0f;
      RIRect sc = {};
      sc.width = static_cast<int16_t>(state->width);
      sc.height = static_cast<int16_t>(state->height);
      sharedCmd->setViewport(&mpGraphics->device, vp);
      sharedCmd->setScissor(&mpGraphics->device, sc);
    };
    auto endSharedRendering = [&]() {
      sharedCmd->vk_d3d12_endRendering(&mpGraphics->device);
      sharedCmd->mtl_endRecording(&mpGraphics->device);
    };
    auto openShared = [&]() {
      if (sharedOpen)
        return;
      // Every draw in the scope binds the scene copy; give a never-written
      // one a defined layout before the scope opens.
      bool &copyReady = state->translucentSceneCopyInitialized[index];
      if (!copyReady && !state->translucentSceneCopy[index].isEmpty()) {
        sharedCmd->vk_d3d12_textureBarrier(RITextureBarrier(
            state->translucentSceneCopy[index].Get(),
            RI_RESOURCE_STATE_UNDEFINED, RI_RESOURCE_STATE_SHADER_RESOURCE,
            RI_STAGE_NONE, RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR));
        copyReady = true;
      }
      sharedCmd->vk_d3d12_textureBarrier(RITextureBarrier(
          state->renderTarget[index].Get(), RI_RESOURCE_STATE_SHADER_RESOURCE,
          RI_RESOURCE_STATE_RENDER_TARGET_READ, RI_STAGE_FRAGMENT,
          RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR));
      sharedCmd->vk_d3d12_textureBarrier(RITextureBarrier(
          state->depthTextures[index].Get(), RI_RESOURCE_STATE_SHADER_RESOURCE,
          RI_RESOURCE_STATE_DEPTH_READ | RI_RESOURCE_STATE_SHADER_RESOURCE,
          RI_STAGE_FRAGMENT, RI_STAGE_ALL_GRAPHICS, RI_BARRIER_ASPECT_DEPTH));
      beginSharedRendering();
      sharedOpen = true;
    };
    auto closeShared = [&]() {
      if (!sharedOpen)
        return;
      endSharedRendering();
      sharedCmd->vk_d3d12_textureBarrier(RITextureBarrier(
          state->renderTarget[index].Get(), RI_RESOURCE_STATE_RENDER_TARGET_READ,
          RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
          RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR));
      sharedCmd->vk_d3d12_textureBarrier(RITextureBarrier(
          state->depthTextures[index].Get(),
          RI_RESOURCE_STATE_DEPTH_READ | RI_RESOURCE_STATE_SHADER_RESOURCE,
          RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_ALL_GRAPHICS,
          RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_DEPTH));
      sharedOpen = false;
    };

    // Record every run in sorted order.
    for (TranslucentRun &run : runs) {
      if (run.kind == TranslucentRun::Mesh) {
        if (run.prepared == SIZE_MAX ||
            preparedRuns[run.prepared].items.empty())
          continue;
        openShared();
        RIGpuScope _gsSegment(&mpGraphics->profiler, sharedCmd,
                              "Standard.translucent.mesh");
        m_translucent->Record(preparedRuns[run.prepared], apWorld,
                              &frameBinding,
                              fogBindings.empty() ? nullptr
                                                  : &fogBindings.front(),
                              beginSharedRendering, endSharedRendering,
                              sceneCopyTracker);
      } else if (run.kind == TranslucentRun::Particles) {
        if (!particlesReady)
          continue;
        openShared();
        drawParticles(run.objects, /*environment*/ false, run.focusScale,
                      /*shared*/ true);
      } else if (run.kind == TranslucentRun::DepthOfField) {
        // Reads the scene and depth in compute.
        closeShared();
        m_depthOfField->Render(sharedCmd, mpGraphics->frameIndex, state, index,
                               apFrustum, apWorld);
        sceneCopyTracker.Invalidate();
      } else if (waterReady) {
        if (waterHidden(run.water)) {
          ++mpGraphics->translucentCounts.waterSkipped;
          continue;
        }
        // The water surface runs its own passes.
        closeShared();
        ++mpGraphics->translucentCounts.water;
        RIGpuScope _gsWater(&mpGraphics->profiler, sharedCmd,
                            "Standard.translucent.water");
        m_water->RecordSurface(cntx, state, index, run.water, apFrustum,
                               apWorld, &frameBinding, &fogBindings.front(),
                               m_rendererList.GetFogAreas());
        sceneCopyTracker.Invalidate();
      }
    }
    closeShared();
    if (fieldVisible && dof)
      drawParticles(fieldDraw, /*environment*/ true, -focusScale,
                    /*shared*/ false);
  }

  // Every Standard pass above leaves the render depth in SHADER_RESOURCE.
  handBackDepth();

  // The DebugDraw overlay is flushed by cViewport::Evaluate after the post
  // chain, in display space — drawing it here would tonemap it with the scene.
}

} // namespace hpl
