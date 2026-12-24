#include "graphics/StandardTranslucentPass.h"
#include "graphics/WorldLightBindings.h"
#include "graphics/StandardRadianceCascades.h"
#include "graphics/StandardLightLevelProbes.h"

#include "graphics/GlobalManagedSets.h"
#include "graphics/Material.h"
#include "graphics/RIVK.h"
#include "graphics/StandardLightData.h"
#include "graphics/VertexBuffer.h"
#include "math/Frustum.h"
#include "graphics/Renderable.h"
#include "graphics/Renderer.h"
#include "scene/World.h"
#include "scene/Light.h"
#include "math/BoundingVolume.h"
#include "math/Math.h"
#include "resources/Resources.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

#include <tracy/Tracy.hpp>

namespace hpl {
namespace {

static TranslucentMeshPipelineDesc::BlendMode
remapBlend(eMaterialBlendMode mode) {
  switch (mode) {
  case eMaterialBlendMode_Mul:
    return TranslucentMeshPipelineDesc::BLEND_MUL;
  case eMaterialBlendMode_MulX2:
    return TranslucentMeshPipelineDesc::BLEND_MULX2;
  case eMaterialBlendMode_Alpha:
    return TranslucentMeshPipelineDesc::BLEND_ALPHA;
  case eMaterialBlendMode_PremulAlpha:
    return TranslucentMeshPipelineDesc::BLEND_PREMUL_ALPHA;
  case eMaterialBlendMode_Add:
  default:
    return TranslucentMeshPipelineDesc::BLEND_ADD;
  }
}

using PixelRect = TranslucentPixelRect;

// The pixels a world AABB can touch on a w x h target. False when it cannot
// be bounded (a corner on or behind the eye plane); the caller then treats the
// whole target as touched.
//
// Conservative on purpose: padded for TAA jitter and rasterization rounding,
// and united with its own vertical mirror, so the result holds whichever way
// up the backend stores rows (top-down or bottom-up).
static bool projectBoundsToPixels(const cMatrixf &viewProj,
                                  const cVector3f &mn, const cVector3f &mx,
                                  uint32_t w, uint32_t h, PixelRect &out) {
  float nx0 = 1e30f, ny0 = 1e30f, nx1 = -1e30f, ny1 = -1e30f;
  for (uint32_t c = 0; c < 8; ++c) {
    const float p[3] = {(c & 1) ? mx.x : mn.x, (c & 2) ? mx.y : mn.y,
                        (c & 4) ? mx.z : mn.z};
    float clip[4];
    for (int r = 0; r < 4; ++r)
      clip[r] = viewProj.m[r][0] * p[0] + viewProj.m[r][1] * p[1] +
                viewProj.m[r][2] * p[2] + viewProj.m[r][3];
    if (!(clip[3] > 1.0e-4f))
      return false;
    const float x = clip[0] / clip[3], y = clip[1] / clip[3];
    if (!std::isfinite(x) || !std::isfinite(y))
      return false;
    nx0 = std::min(nx0, x);
    nx1 = std::max(nx1, x);
    ny0 = std::min(ny0, y);
    ny1 = std::max(ny1, y);
  }
  constexpr int32_t kPad = 2;
  const float fw = float(w), fh = float(h);
  auto clampi = [](float v, int32_t lo, int32_t hi) {
    return v < float(lo) ? lo : (v > float(hi) ? hi : int32_t(v));
  };
  out.x0 = clampi(std::floor((nx0 * 0.5f + 0.5f) * fw) - kPad, 0, int32_t(w));
  out.x1 = clampi(std::ceil((nx1 * 0.5f + 0.5f) * fw) + kPad, 0, int32_t(w));
  // Top-down rows: NDC +1 is row 0.
  const int32_t ya = clampi(std::floor((0.5f - ny1 * 0.5f) * fh) - kPad, 0, int32_t(h));
  const int32_t yb = clampi(std::ceil((0.5f - ny0 * 0.5f) * fh) + kPad, 0, int32_t(h));
  // Its mirror, for bottom-up storage.
  const int32_t ma = int32_t(h) - yb, mb = int32_t(h) - ya;
  out.y0 = std::min(ya, ma);
  out.y1 = std::max(yb, mb);
  return true;
}

// Every translucent indirect command occupies a VkDrawIndexedIndirectCommand
// sized slot, indexed or not, so one uniform stride covers both layouts. Each
// draw is its own drawCount-1 indirect call, so Vulkan reads only the offset.
static constexpr uint64_t kStandardTranslucentCommandStride =
    sizeof(VkDrawIndexedIndirectCommand);

static bool bindVertexStreams(cGraphics *graphics, RICmd *cmd,
                              cVertexBuffer *vb, uint32_t *mask,
                              bool *indexed) {
  auto buffer = [vb](eVertexBufferElement element) -> RIBuffer * {
    const auto *data = vb->GetElement(element);
    return data ? data->GetBuffer() : nullptr;
  };
  RIBuffer *position = buffer(eVertexBufferElement_Position);
  RIBuffer *index = vb->GetIndexRIBuffer();
  if (!position)
    return false;
  RIBuffer *normal = buffer(eVertexBufferElement_Normal);
  RIBuffer *tangent = buffer(eVertexBufferElement_Texture1Tangent);
  RIBuffer *color = buffer(eVertexBufferElement_Color0);
  RIBuffer *uv = buffer(eVertexBufferElement_Texture0);
  uint32_t present = eVertexElementFlag_Position;
  if (normal)
    present |= eVertexElementFlag_Normal;
  if (tangent)
    present |= eVertexElementFlag_Texture1;
  if (color)
    present |= eVertexElementFlag_Color0;
  if (uv)
    present |= eVertexElementFlag_Texture0;
  RIBuffer *streams[5] = {position,
                          normal ? normal : &graphics->fallbackNormalVertex,
                          tangent ? tangent : &graphics->fallbackTangentVertex,
                          color ? color : &graphics->fallbackColorVertex,
                          uv ? uv : &graphics->fallbackUv0Vertex};
  cmd->bindVertexBuffers<5>(0, 5, streams);
  if (index) {
    cmd->bindIndexBuffer(&graphics->device, index, 0, RI_INDEX_TYPE_32);
    if (indexed)
      *indexed = true;
  } else if (indexed) {
    *indexed = false;
  }
  if (mask)
    *mask = present;
  return true;
}

static void transition(cGraphics *graphics, RITexture *texture, uint32_t before,
                       uint32_t after, RIStageBits_e srcStage,
                       RIStageBits_e dstStage, RIBarrierAspect_e aspect) {
  graphics->primary.cmds[0].vk_d3d12_textureBarrier(
      RITextureBarrier(texture, before, after, srcStage, dstStage, aspect));
}

} // namespace

cStandardTranslucentPass::cStandardTranslucentPass(cGraphics *graphics,
                                                   cResources *resources)
    : mpGraphics(graphics), mpResources(resources) {}

cStandardTranslucentPass::~cStandardTranslucentPass() { DestroyData(); }

bool cStandardTranslucentPass::LoadData() {
  if (m_loaded)
    return true;
  if (!mpGraphics || !mpResources || !mpGraphics->globalset)
    return false;
  auto vertBin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                            "Standard.translucent.3d", "vsMain");
  auto fragBin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                            "Standard.translucent.3d", "psMain");
  if (vertBin.empty() || fragBin.empty())
    return false;
  auto program = std::make_shared<RIProgram>();
  std::array<RIProgram::ModuleStage, 2> stages = {
      RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_VERTEX, vertBin, "vsMain"},
      RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_FRAGMENT, fragBin,
                             "psMain"}};
  const RIBindlessLayout external[] = {
      mpGraphics->globalset->m_bindlessSet.layout()};
  program->initialize(&mpGraphics->device, stages, external,
                      "Standard.translucent");
  auto old = std::move(m_program);
  m_program = std::move(program);
  if (old)
    mpGraphics->graphicsDefer.push(std::function<void()>(
        [old = std::move(old), device = &mpGraphics->device]() mutable {
          old->dispose(device);
        }));
  m_loaded = true;
  return true;
}

void cStandardTranslucentPass::DestroyData() {
  auto old = std::move(m_program);
  if (old)
    mpGraphics->graphicsDefer.push(std::function<void()>(
        [old = std::move(old), device = &mpGraphics->device]() mutable {
          old->dispose(device);
        }));
  m_loaded = false;
}

bool cStandardTranslucentPass::MakeTargets(
    cViewport::StandardViewportState *state, uint32_t imageIndex, Targets &out) {
  if (!state || imageIndex >= RI_MAX_SWAPCHAIN_IMAGES ||
      state->renderTarget[imageIndex].isEmpty() ||
      state->renderTargetAttachmentView[imageIndex].isEmpty() ||
      state->depthTextures[imageIndex].isEmpty() ||
      state->depthView[imageIndex].isEmpty() ||
      state->depthSampleView[imageIndex].isEmpty() ||
      state->translucentSceneCopy[imageIndex].isEmpty() ||
      state->translucentSceneCopyView[imageIndex].isEmpty())
    return false;
  out.color = state->renderTarget[imageIndex].Get();
  out.colorAttachmentView =
      state->renderTargetAttachmentView[imageIndex].Get();
  out.depth = state->depthTextures[imageIndex].Get();
  out.depthAttachmentView = state->depthView[imageIndex].Get();
  out.depthSampleView = state->depthSampleView[imageIndex].Get();
  out.sceneCopy = state->translucentSceneCopy[imageIndex].Get();
  out.sceneCopyView = state->translucentSceneCopyView[imageIndex].Get();
  out.sceneCopyInitialized =
      &state->translucentSceneCopyInitialized[imageIndex];
  out.width = state->width;
  out.height = state->height;
  out.slotSalt =
      hash_u64(HASH_INITIAL_VALUE, reinterpret_cast<uintptr_t>(state));
  return true;
}

bool cStandardTranslucentPass::Draw(
    cGraphics::FrameContext *frame, cViewport::StandardViewportState *state,
    uint32_t imageIndex, std::span<iRenderable *> renderables,
    cFrustum *frustum, cWorld *world,
    RIProgram::DescriptorBinding *frameBinding,
    RIProgram::DescriptorBinding *fogBinding,
    const OcclusionCull *cullInput) {
  Targets targets;
  if (!MakeTargets(state, imageIndex, targets))
    return false;
  return Draw(frame, targets, renderables, frustum, world, frameBinding,
              fogBinding, cullInput);
}

bool cStandardTranslucentPass::Prepare(
    cGraphics::FrameContext *frame, const Targets &targets,
    std::span<iRenderable *> renderables, cFrustum *frustum, cWorld *world,
    const OcclusionCull *cullInput, Prepared &out) {
  ZoneScopedN("cStandardTranslucentPass::Prepare");
  out = Prepared{};
  out.targets = targets;
  if (!m_loaded || !m_program || !frame || !frustum || !world ||
      targets.width == 0 || targets.height == 0 || targets.width > 32767 ||
      targets.height > 32767 || !targets.color ||
      !targets.colorAttachmentView || !targets.depth ||
      !targets.depthAttachmentView || !targets.depthSampleView ||
      !targets.sceneCopyView || targets.slotSalt == 0)
    return false;

  // The renderer supplies the already sorted m_rendererList.GetRenderableItems(eRenderListType_Translucent)
  // span; this pass intentionally does not rebuild or resort that list.
  // The filter keeps required GetVertexBuffer() and GetMaterial() checks together.
  std::vector<iRenderable *> meshes;
  for (iRenderable *object : renderables) {
    // Standard owns ordinary sub-meshes only. Other translucent producers have
    // dedicated passes (or deliberately remain unsupported here).
    if (!object || object->GetRenderType() != eRenderableType_SubMesh ||
        !object->GetVertexBuffer() ||
        (object->GetVertexBuffer()->GetIndexNum() <= 0 &&
         object->GetVertexBuffer()->GetVertexNum() <= 0))
      continue;
    cMaterial *material = object->GetMaterial();
    if (!material || material->GetMaterialID() != MaterialID::Translucent ||
        material->GetBlendMode() == eMaterialBlendMode_None ||
        material->GetBlendMode() >= eMaterialBlendMode_LastEnum)
      continue;
    meshes.push_back(object);
  }
  if (meshes.empty())
    return true;

  RITexture *copy = targets.sceneCopy;

  // Fixed-function vertex input reads the uploaded VB buffers. Upload before
  // submitObject publishes handles and before any rendering scope binds them.
  for (iRenderable *object : meshes) {
    auto *vb = static_cast<cVertexBuffer *>(object->GetVertexBuffer());
    if (vb)
      vb->SubmitToGPU(&mpGraphics->device);
  }

  const hash_t paneSalt = targets.slotSalt;
  const cMatrixf viewProj =
      cMath::MatrixMul(frustum->GetProjectionMatrix(), frustum->GetViewMatrix());
  for (iRenderable *object : meshes) {
    // Legacy RendererDeferred skips a translucent whose viewport update fails.
    if (!object->UpdateGraphicsForViewport(frustum, 0.0f))
      continue;
    cMaterial *material = object->GetMaterial();
    const uint32_t materialId =
        mpGraphics->globalset
            ->submitMaterial(frame, material,
                             static_cast<uint32_t>(mpGraphics->frameIndex))
            .materialId;
    if (materialId == UINT32_MAX)
      continue;
    ObjectSubmitDesc objectData;
    objectData.modelMatrix = object->GetModelMatrix(frustum);
    objectData.uvMatrix = material->GetUvMatrix();
    objectData.materialId = materialId;
    objectData.dissolveAmount = object->GetCoverageAmount();
    objectData.illuminationAmount = object->GetIlluminationAmount();
    objectData.renderFlags = object->GetRenderFlags();
    // World decals on glass are composed in the translucent shader, which
    // walks this list; without it the count is 0 and no decal shows.
    objectData.decalList = (uint32_t(object->GetDecalListOffset()) << 8) |
                           (uint32_t(object->GetDecalListCount()) & 0xffu);
    world->FillForceFieldData(objectData,material,object->GetBoundingVolume());
    const hash_t cookie = hash_u32(
        hash_u64(HASH_INITIAL_VALUE, object->GetUniqueCookie()), paneSalt);
    const uint32_t slot = mpGraphics->globalset->submitObject(
        cookie, static_cast<uint32_t>(mpGraphics->frameIndex),
        static_cast<cVertexBuffer *>(object->GetVertexBuffer()), objectData);
    if (slot == UINT32_MAX)
      continue;
    const MaterialTranslucent *translucentData =
        std::get_if<MaterialTranslucent>(&material->Data());
    // One probe per object, shared by every pane that draws it.
    uint32_t lightProbeIndex = cStandardLightLevelProbes::kNoSensor;
    if (m_lightLevelProbes && translucentData && translucentData->m_isAffectedByLightLevel &&
        object->GetBoundingVolume()) {
      cBoundingVolume *bounds = object->GetBoundingVolume();
      // The scripts clear both flags on what the player holds (World.cpp BuildTlas).
      const bool held = (object->GetRenderFlags() & (eRenderableFlag_ShadowCaster |
                                                     eRenderableFlag_VisibleInReflection)) == 0;
      lightProbeIndex = m_lightLevelProbes->Acquire(
          object->GetUniqueCookie(), bounds->GetWorldCenter(),
          (bounds->GetMax() - bounds->GetMin()) * 0.5f, held);
    }
    // Honour the global refraction setting, as the legacy renderer did.
    const bool refractive = copy != nullptr &&
                            iRenderer::GetRefractionEnabled() &&
                            material->HasRefraction();
    DrawItem item{object, material, materialId, slot, refractive,
                  lightProbeIndex};
    // A force field displaces vertices in the vertex shader, outside the
    // bounds, so such an item is never given a footprint.
    if (cBoundingVolume *bounds = object->GetBoundingVolume();
        bounds && objectData.forceFieldConfig.z <= 0.0f)
      item.rectValid = projectBoundsToPixels(viewProj, bounds->GetMin(),
                                             bounds->GetMax(), targets.width,
                                             targets.height, item.rect);
    out.items.push_back(item);
  }
  if (out.items.empty())
    return true;

  // ---------------------------------------------------------------------
  // GPU occlusion cull.
  //
  // One 5-word command slot per draw this pass is about to record, written
  // here with instanceCount = 1; the kernel rewrites that one word to 0 for
  // anything it can prove is hidden behind the depth pyramid. The slots are
  // visited below in the caller's back-to-front order and every per-item bind
  // still happens on the CPU, so nothing about ordering or per-item state
  // changes -- a culled draw simply rasterizes nothing.
  //
  // All or nothing: if the reservation cannot hold every draw, the whole pass
  // falls back to direct draws rather than culling part of the list.
  // ---------------------------------------------------------------------
  uint32_t commandCount = 0;
  const OcclusionCull emptyCull{};
  const OcclusionCull &cull = cullInput ? *cullInput : emptyCull;
  if (cull.IsUsable()) {
    bool fits = true;
    for (DrawItem &item : out.items) {
      auto *vb = static_cast<cVertexBuffer *>(item.object->GetVertexBuffer());
      // Exactly what bindVertexStreams decides below, from the same source.
      item.indexed = vb->GetIndexRIBuffer() != nullptr;
      const uint32_t elementCount =
          item.indexed ? static_cast<uint32_t>(vb->GetIndexNum())
                       : static_cast<uint32_t>(vb->GetVertexNum());
      // The cube-map reflection variant is a second draw of the same mesh.
      const uint32_t draws =
          (!item.refractive && item.material->GetImage(eMaterialTexture_CubeMap))
              ? 2u
              : 1u;
      if (commandCount + draws > cull.capacity) {
        fits = false;
        break;
      }
      cBoundingVolume *bounds = item.object->GetBoundingVolume();
      if (!bounds) {
        fits = false;
        break;
      }
      const cVector3f boundsMin = bounds->GetMin();
      const cVector3f boundsMax = bounds->GetMax();

      item.commandSlot = commandCount;
      for (uint32_t draw = 0; draw < draws; ++draw) {
        const uint32_t slot = commandCount + draw;
        const size_t wordBase = static_cast<size_t>(cull.commandBase + slot) * 5u;
        uint32_t *words = cull.commandWords + wordBase;
        if (item.indexed) {
          // VkDrawIndexedIndirectCommand
          words[0] = elementCount;
          words[1] = 1u;
          words[2] = 0u;
          words[3] = 0u;
          words[4] = item.slot;
        } else {
          // VkDrawIndirectCommand, in the first four words of the slot.
          words[0] = elementCount;
          words[1] = 1u;
          words[2] = 0u;
          words[3] = item.slot;
          words[4] = 0u;
        }

        // One candidate per DRAW, not per item: a candidate owns exactly one
        // instanceCount word, and the reflection variant has its own.
        StandardCullCandidate &candidate = cull.candidateSlots[slot];
        candidate = StandardCullCandidate{};
        candidate.aabbMinX = boundsMin.x;
        candidate.aabbMinY = boundsMin.y;
        candidate.aabbMinZ = boundsMin.z;
        candidate.aabbMaxX = boundsMax.x;
        candidate.aabbMaxY = boundsMax.y;
        candidate.aabbMaxZ = boundsMax.z;
        candidate.objectSlot = item.slot;
        candidate.vertexCount = elementCount;
        // The shared predicate gates on the shadow-caster bit and the
        // static/dynamic variability mask before it ever reaches the frustum
        // or occlusion test. Neither gate means anything for a camera tile, so
        // the host sets the bits that let every candidate through and the tile
        // (filled by the caller) accepts both variabilities.
        candidate.renderFlags =
            kStandardCullShadowCasterBit |
            (item.object->IsStatic() ? kStandardCullStaticBit : 0u);
        // A refractive draw ends the render scope and copies the whole target
        // whether or not it draws, so culling it saves the cheap half and
        // keeps the expensive half. Leave it visible until that copy can be
        // skipped too.
        candidate.cullFlags =
            item.refractive ? kStandardCullFlagNeverOcclude : 0u;
        candidate.commandWordOffset =
            static_cast<uint32_t>(wordBase) + 1u;  // instanceCount
      }
      commandCount += draws;
    }

    const uint32_t groupCount =
        (commandCount + kStandardCullGroupSize - 1u) / kStandardCullGroupSize;
    if (fits && commandCount > 0 && groupCount <= cull.groupCapacity) {
      // The caller filled the tile's planes, camera and masks; only the
      // candidate range depends on what this pass produced.
      cull.tileSlot->candidateBase = cull.candidateBase;
      cull.tileSlot->candidateCount = commandCount;
      for (uint32_t group = 0; group < groupCount; ++group) {
        cull.groupSlots[group].tileIndex = cull.tileBase;
        cull.groupSlots[group].candidateOffset = group * kStandardCullGroupSize;
      }
      out.cull = cull;
      out.commandCount = commandCount;
      out.groupCount = groupCount;
      out.cullWritten = true;
    }
  }
  if (!out.cullWritten)
    for (DrawItem &item : out.items)
      item.commandSlot = kNoCommand;

  // The copy is bound for every draw; give a never-written copy a defined
  // layout now, while no rendering scope is open.
  if (copy && targets.sceneCopyInitialized &&
      !*targets.sceneCopyInitialized) {
    transition(mpGraphics, copy, RI_RESOURCE_STATE_UNDEFINED,
               RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_NONE,
               RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR);
    *targets.sceneCopyInitialized = true;
  }
  return true;
}

void cStandardTranslucentPass::Cull(Prepared &p) {
  if (p.cullWritten) {
    RICmd *cmd = &mpGraphics->primary.cmds[0];
    // Publish the command words just written before the kernel rewrites
    // their instanceCount. Slots are 5 words and start at commandBase.
    // Flush and dispatch stay paired: the flush hands the buffer to the
    // kernel and the kernel hands it to the draw.
    if (p.cull.flushCommands) {
      constexpr uint64_t kSlotBytes = sizeof(VkDrawIndexedIndirectCommand);
      p.cull.flushCommands(uint64_t(p.cull.commandBase) * kSlotBytes,
                           uint64_t(p.commandCount) * kSlotBytes);
    }
    p.cullDispatched = p.cull.pass->Dispatch(
        cmd, mpGraphics->frameIndex, p.cull.buffers, p.cull.tileBase, 1,
        p.cull.groupBase, p.groupCount, kStandardCullModeInstanceMask);
  }
  if (!p.cullDispatched)
    for (DrawItem &item : p.items)
      item.commandSlot = kNoCommand;
}

bool cStandardTranslucentPass::BuildBindings(
    const Targets &targets, cWorld *world,
    RIProgram::DescriptorBinding *frameBinding,
    RIProgram::DescriptorBinding *fogBinding,
    std::vector<RIProgram::DescriptorBinding> &out) {
  out.clear();
  if (!frameBinding || frameBinding->descriptor.isEmpty() || !fogBinding ||
      fogBinding->descriptor.isEmpty() || !targets.sceneCopyView ||
      !targets.depthSampleView)
    return false;
  auto sceneColorSampler = mpGraphics->resolve_filter_descriptor(
      eTextureWrap_ClampToEdge, eTextureWrap_ClampToEdge,
      eTextureWrap_ClampToEdge, eTextureFilter_Bilinear);
  if (!sceneColorSampler)
    return false;
  RIProgram::DescriptorBinding sceneBinding(
      "sceneColorInput",
      RIDescriptor::sampledImage(&mpGraphics->device, targets.sceneCopyView,
                                 RI_RESOURCE_STATE_SHADER_RESOURCE));
  // The descriptor must declare the state the barrier below actually
  // establishes (DEPTH_READ | SHADER_RESOURCE). DEPTH_READ alone still selects
  // DEPTH_READ_ONLY_OPTIMAL on Vulkan, but on D3D12 a resource is only
  // samplable with the shader-resource bit, so the bare state makes
  // bindDescriptors reject this binding and skip the whole set.
  RIProgram::DescriptorBinding sceneDepthBinding(
      "sceneDepthInput",
      RIDescriptor::sampledImage(
          &mpGraphics->device, targets.depthSampleView,
          static_cast<RIResourceState_e>(RI_RESOURCE_STATE_DEPTH_READ |
                                         RI_RESOURCE_STATE_SHADER_RESOURCE)));
  out.reserve(11);
  out.push_back(*frameBinding);
  if (fogBinding)
    out.push_back(*fogBinding);
  out.push_back(sceneBinding);
  out.push_back(sceneDepthBinding);
  out.emplace_back("sceneColorSampler", *sceneColorSampler);

  // All descriptors are resolved before recording attachment transitions. The
  // copy is sampled by every translucent draw, including the first
  // non-refractive one; refractive draws overwrite it only between scopes.
  for (const auto &binding : out)
    if (binding.descriptor.isEmpty())
      return false;
  // One lighting model: lit translucents shade the world's light buffers.
  // Appended after the check above, whose empty-descriptor rule they opt out of.
  AppendWorldLightBindings(out, world);
  if (!cStandardRadianceCascades::AppendSampleBindings(mpGraphics, m_rcTargets, out)) return false;
  if (m_lightLevelProbes)
    m_lightLevelProbes->AppendBinding(out);
  else
    cStandardLightLevelProbes(mpGraphics).AppendBinding(out);
  return true;
}

bool cStandardTranslucentPass::Record(
    Prepared &p, cWorld *world, RIProgram::DescriptorBinding *frameBinding,
    RIProgram::DescriptorBinding *fogBinding,
    const std::function<void()> &beginScope,
    const std::function<void()> &endScope) {
  ZoneScopedN("cStandardTranslucentPass::Record");
  if (p.items.empty())
    return true;
  const Targets &targets = p.targets;
  std::vector<RIProgram::DescriptorBinding> bindings;
  if (!BuildBindings(targets, world, frameBinding, fogBinding, bindings))
    return false;
  RICmd *cmd = &mpGraphics->primary.cmds[0];
  RITexture *target = targets.color;
  RITexture *copy = targets.sceneCopy;
  const OcclusionCull &cull = p.cull;
  // Push `reflectionOnly` word: bit 0 reflection-only draw, bits 1..7 the
  // debug-window mask, bit 8 the light grid is valid this frame.
  constexpr uint32_t kPushLightGrid = 1u << 8;
  // translucentDebugMask bit 4: always copy the whole target (A/B check of the
  // dirty-rect copy below).
  constexpr uint32_t kDebugFullRefractionCopy = 1u << 4;
  const uint32_t pushFlags =
      (mpGraphics->translucentDebugMask << 1) |
      (m_lightGridBuilt ? kPushLightGrid : 0u);
  const bool forceFullCopy =
      (mpGraphics->translucentDebugMask & kDebugFullRefractionCopy) != 0u;
  RIGpuProfiler *profiler = &mpGraphics->profiler;

  // Everything this pass needs in an open scope it may share with others:
  // viewport, scissor and its descriptor sets.
  auto bindState = [&]() {
    RIViewport viewport = {};
    viewport.x = 0.0f;
    viewport.y = static_cast<float>(targets.height);
    viewport.width = static_cast<float>(targets.width);
    viewport.height = -static_cast<float>(targets.height);
    viewport.depthMin = 0.0f;
    viewport.depthMax = 1.0f;
    RIRect scissor = {};
    if (targets.scissor.width > 0 && targets.scissor.height > 0) {
      scissor = targets.scissor;
    } else {
      scissor.x = 0;
      scissor.y = 0;
      scissor.width = static_cast<int16_t>(targets.width);
      scissor.height = static_cast<int16_t>(targets.height);
    }
    cmd->setViewport(&mpGraphics->device, viewport);
    cmd->setScissor(&mpGraphics->device, scissor);
    m_program->bindBindlessDescriptorSet(
        cmd, &mpGraphics->globalset->m_bindlessSet, 0);
    m_program->bindDescriptors(&mpGraphics->device, cmd, mpGraphics->frameIndex,
                               bindings.data(), bindings.size());
    profiler->beginScope(cmd, "translucent.draws");
  };
  bindState();

  // The scene copy holds the target exactly, except inside `dirty`: the union
  // of what was drawn since the last copy. Each refractive draw needs the copy
  // current, so only that region has to be refreshed. Whatever was in the copy
  // when this pass started is stale, so the first refresh is the full target.
  bool copyCurrent = false;
  bool dirtyAll = false;
  PixelRect dirty;
  uint32_t copiesFull = 0, copiesRect = 0, copiesSkipped = 0;
  uint64_t copiedPixels = 0;

  uint32_t recordedDraw = 0;
  for (const DrawItem &item : p.items) {
    iRenderable *object = item.object;
    cMaterial *material = item.material;
    const bool refractive = item.refractive;
    const bool needCopy = refractive && (!copyCurrent || dirtyAll ||
                                         !dirty.empty() || forceFullCopy);
    if (refractive && !needCopy)
      ++copiesSkipped;
    if (needCopy) {
      // The active rendering scope must be closed before the image copy. The
      // copy is taken after all earlier sorted meshes, so overlap sees the
      // exact preceding composite rather than a frame-global stale snapshot.
      profiler->endScope(cmd);
      endScope();
      profiler->beginScope(cmd, "translucent.refractionCopy");
      transition(mpGraphics, target, RI_RESOURCE_STATE_RENDER_TARGET_READ,
                 RI_RESOURCE_STATE_COPY_SRC, RI_STAGE_FRAGMENT, RI_STAGE_COPY,
                 RI_BARRIER_ASPECT_COLOR);
      transition(mpGraphics, copy, RI_RESOURCE_STATE_SHADER_RESOURCE,
                 RI_RESOURCE_STATE_COPY_DST, RI_STAGE_FRAGMENT, RI_STAGE_COPY,
                 RI_BARRIER_ASPECT_COLOR);
      RIImageCopyDesc image = {};
      image.width = targets.width;
      image.height = targets.height;
      image.depth = 1;
      if (copyCurrent && !dirtyAll && !forceFullCopy) {
        image.srcX = image.dstX = dirty.x0;
        image.srcY = image.dstY = dirty.y0;
        image.width = uint32_t(dirty.x1 - dirty.x0);
        image.height = uint32_t(dirty.y1 - dirty.y0);
        ++copiesRect;
      } else {
        ++copiesFull;
      }
      copiedPixels += uint64_t(image.width) * image.height;
      cmd->copyImage(&mpGraphics->device, target, copy, image);
      copyCurrent = true;
      dirtyAll = false;
      dirty = PixelRect{};
      transition(mpGraphics, copy, RI_RESOURCE_STATE_COPY_DST,
                 RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_COPY,
                 RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR);
      transition(mpGraphics, target, RI_RESOURCE_STATE_COPY_SRC,
                 RI_RESOURCE_STATE_RENDER_TARGET_READ, RI_STAGE_COPY,
                 RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR);
      profiler->endScope(cmd);
      beginScope();
      bindState();
    }

    recordedDraw = 0;
    uint32_t vertexMask = 0;
    bool indexed = false;
    if (!bindVertexStreams(
            mpGraphics, cmd,
            static_cast<cVertexBuffer *>(object->GetVertexBuffer()),
            &vertexMask, &indexed))
      continue;
    // This item writes its footprint (or, without one, possibly anything).
    if (item.rectValid)
      dirty.unite(item.rect);
    else
      dirtyAll = true;
    struct Push {
      uint32_t blendMode;
      float sceneAlpha;
      uint32_t refractive;
      uint32_t lightProbeIndex;
      uint32_t reflectionOnly;
      // Appended, never reordered: the slang Push must match field for field.
      float clipPlane[4];
    };
    // A draw goes through the cull only when the pre-pass claimed a slot for
    // it AND bindVertexStreams agrees about indexing. The second half is a
    // guard, not an expectation: the command's layout is chosen from `indexed`
    // and a disagreement would submit the wrong five words.
    const bool culled =
        p.cullDispatched && item.commandSlot != kNoCommand && item.indexed == indexed;
    auto drawWith = [&](eMaterialBlendMode blendMode, bool reflectionOnly) {
      // Refractive surfaces blend in the shader against the scene copy, as
      // the legacy renderer's eMaterialBlendMode_None refraction draw did.
      m_program->bindPipeline(
          &mpGraphics->device, cmd, HASH_INITIAL_VALUE, "Standard.translucent",
          MakeTranslucentMeshPipelineDesc(
              cGraphics::PogoColorFormat, cGraphics::DepthFormat,
              refractive && !reflectionOnly
                  ? TranslucentMeshPipelineDesc::BLEND_REPLACE
                  : remapBlend(blendMode),
              vertexMask, material->GetDepthTest()));
      Push push{static_cast<uint32_t>(remapBlend(blendMode)),
                1.0f,
                refractive ? 1u : 0u,
                item.lightProbeIndex,
                (reflectionOnly ? 1u : 0u) | pushFlags,
                {targets.clipPlane.a, targets.clipPlane.b, targets.clipPlane.c,
                 targets.clipPlane.d}};
      cmd->vk_d3d12_setPushConstants(&mpGraphics->device, *m_program, 0,
                                     sizeof(push), &push);
      if (culled) {
        // drawCount is 1, so Vulkan never reads the stride and the uniform
        // 5-word slot serves both command layouts.
        const uint64_t offset =
            static_cast<uint64_t>(cull.commandBase + item.commandSlot +
                                  recordedDraw) *
            kStandardTranslucentCommandStride;
        if (indexed)
          cmd->drawIndexedIndirect(&mpGraphics->device, cull.buffers.indirect,
                                   offset, 1, kStandardTranslucentCommandStride);
        else
          cmd->drawIndirect(&mpGraphics->device, cull.buffers.indirect, offset,
                            1, kStandardTranslucentCommandStride);
      } else if (indexed) {
        cmd->drawIndexed(
            &mpGraphics->device,
            static_cast<uint32_t>(object->GetVertexBuffer()->GetIndexNum()), 1,
            0, 0, item.slot);
      } else {
        cmd->draw(
            &mpGraphics->device,
            static_cast<uint32_t>(object->GetVertexBuffer()->GetVertexNum()), 1,
            0, item.slot);
      }
      ++recordedDraw;
    };
    drawWith(material->GetBlendMode(), false);
    // Legacy RendererDeferred repeats a non-refractive cube-mapped translucent
    // with additive blending (UseIlluminationTrans) so the reflection is added
    // on top of the blended surface.
    if (!refractive && material->GetImage(eMaterialTexture_CubeMap))
      drawWith(eMaterialBlendMode_Add, true);
  }
  profiler->endScope(cmd);
  TracyPlot("translucent.items", int64_t(p.items.size()));
  TracyPlot("translucent.copiesFull", int64_t(copiesFull));
  TracyPlot("translucent.copiesRect", int64_t(copiesRect));
  TracyPlot("translucent.copiesSkipped", int64_t(copiesSkipped));
  TracyPlot("translucent.copiedMPixels", double(copiedPixels) * 1.0e-6);
  (void)copiesSkipped;
  (void)copiedPixels;
  return true;
}

bool cStandardTranslucentPass::Draw(
    cGraphics::FrameContext *frame, const Targets &targets,
    std::span<iRenderable *> renderables, cFrustum *frustum, cWorld *world,
    RIProgram::DescriptorBinding *frameBinding,
    RIProgram::DescriptorBinding *fogBinding,
    const OcclusionCull *cullInput) {
  ZoneScopedN("cStandardTranslucentPass::Draw");
  if (!frameBinding)
    return false;
  Prepared prepared;
  if (!Prepare(frame, targets, renderables, frustum, world, cullInput, prepared))
    return false;
  if (prepared.items.empty())
    return true;
  // Resolve every descriptor before recording any transition. A failed pass
  // must leave both attachments in the caller's readable state.
  {
    std::vector<RIProgram::DescriptorBinding> check;
    if (!BuildBindings(targets, world, frameBinding, fogBinding, check))
      return false;
  }
  // submitObject writes staged global records; publish them before any draw
  // scope begins so the translucent pass never submits descriptors mid-render.
  mpGraphics->globalset->flushMirrors(&mpGraphics->device);
  {
    RIGpuScope _gsCull(&mpGraphics->profiler, &mpGraphics->primary.cmds[0],
                       "translucent.cull");
    Cull(prepared);
  }

  RICmd *cmd = &mpGraphics->primary.cmds[0];
  transition(mpGraphics, targets.color, RI_RESOURCE_STATE_SHADER_RESOURCE,
             RI_RESOURCE_STATE_RENDER_TARGET_READ, RI_STAGE_FRAGMENT,
             RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR);
  transition(mpGraphics, targets.depth, RI_RESOURCE_STATE_SHADER_RESOURCE,
             (RI_RESOURCE_STATE_DEPTH_READ | RI_RESOURCE_STATE_SHADER_RESOURCE),
             RI_STAGE_FRAGMENT, RI_STAGE_ALL_GRAPHICS, RI_BARRIER_ASPECT_DEPTH);
  auto begin = [&]() {
    RIRenderingAttachment color = {};
    color.view = *targets.colorAttachmentView;
    color.loadOp = RI_ATTACHMENT_LOAD_OP_LOAD;
    color.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
    RIRenderingAttachment depth = {};
    depth.view = *targets.depthAttachmentView;
    depth.loadOp = RI_ATTACHMENT_LOAD_OP_LOAD;
    depth.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
    depth.readOnly = true;
    RIBeginRenderingDesc desc = {};
    desc.renderArea.width = static_cast<int16_t>(targets.width);
    desc.renderArea.height = static_cast<int16_t>(targets.height);
    desc.colorCount = 1;
    desc.colors = &color;
    desc.depthStencil = &depth;
    cmd->vk_d3d12_beginRendering(&mpGraphics->device, desc);
    cmd->mtl_beginRecording(&mpGraphics->device, desc);
  };
  auto end = [&]() {
    cmd->vk_d3d12_endRendering(&mpGraphics->device);
    cmd->mtl_endRecording(&mpGraphics->device);
  };
  begin();
  Record(prepared, world, frameBinding, fogBinding, begin, end);
  end();
  transition(mpGraphics, targets.color, RI_RESOURCE_STATE_RENDER_TARGET_READ,
             RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
             RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_COLOR);
  transition(mpGraphics, targets.depth,
             (RI_RESOURCE_STATE_DEPTH_READ | RI_RESOURCE_STATE_SHADER_RESOURCE),
             RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_ALL_GRAPHICS,
             RI_STAGE_FRAGMENT, RI_BARRIER_ASPECT_DEPTH);
  return true;
}

} // namespace hpl
