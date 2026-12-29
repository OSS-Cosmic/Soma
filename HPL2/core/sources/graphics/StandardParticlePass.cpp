#include "graphics/StandardParticlePass.h"
#include "system/Trace.h"

#include "graphics/ParticlePipelineDesc.h"
#include "graphics/RefractionCopyTracker.h"
#include "graphics/RIVK.h"
#include "graphics/VertexBuffer.h"
#include "graphics/Material.h"
#include "graphics/StandardRadianceCascades.h"
#include "graphics/WorldLightBindings.h"
#include "graphics/GlobalManagedSets.h"
#include "scene/EnvironmentParticles.h"
#include "scene/ParticleEmitter.h"
#include "scene/World.h"
#include "graphics/Renderable.h"
#include "graphics/Renderer.h"
#include "resources/Resources.h"
#include "math/Frustum.h"
#include "math/Math.h"
#include "system/Hasher.h"

#include <algorithm>
#include <cstring>

#include <tracy/Tracy.hpp>

namespace hpl {
namespace {
struct PushBlock {
  uint32_t blendMode;
  float sceneAlpha;
  // RefractionBlend; nonzero is drawn with psRefract. Kept in lockstep with
  // the slang push block.
  uint32_t refractive;
  uint32_t environment;
  float focusEnd;
  float focusScale;
  float centre[3];       // where the emitter's light level is measured
  uint32_t lightGrid;    // eStandardLightGrid
  uint32_t measureLight; // nonzero: light level read from the cascades
};

static void transition(RICmd *cmd, RITexture *texture, uint32_t before,
                       uint32_t after, RIStageBits_e srcStage,
                       RIStageBits_e dstStage) {
  cmd->vk_d3d12_textureBarrier(RITextureBarrier(
      texture, before, after, srcStage, dstStage, RI_BARRIER_ASPECT_COLOR));
}

static ParticlePipelineDesc::BlendMode remapBlend(eMaterialBlendMode mode) {
  switch (mode) {
  case eMaterialBlendMode_Mul:
    return ParticlePipelineDesc::BLEND_MUL;
  case eMaterialBlendMode_MulX2:
    return ParticlePipelineDesc::BLEND_MULX2;
  case eMaterialBlendMode_Alpha:
    return ParticlePipelineDesc::BLEND_ALPHA;
  case eMaterialBlendMode_PremulAlpha:
    return ParticlePipelineDesc::BLEND_PREMUL_ALPHA;
  case eMaterialBlendMode_Add:
  default:
    return ParticlePipelineDesc::BLEND_ADD;
  }
}

struct ScratchGeometry {
  bool valid = false;
  uint32_t indexCount = 0;
  size_t pos = 0, color = 0, uv = 0, index = 0;
};

static ScratchGeometry copyVertexBuffer(cGraphics *graphics,
                                        cGraphics::FrameContext *frame,
                                        cVertexBuffer *vb) {
  ScratchGeometry out;
  if (!vb || vb->GetVertexNum() <= 0 || vb->GetIndexNum() <= 0 ||
      !vb->GetIndices())
    return out;
  const uint32_t vertices = static_cast<uint32_t>(vb->GetVertexNum());
  RISegmentReq vr = {}, ir = {};
  if (!graphics->RequestTranslucentVtx(frame, vertices * 11u, &vr) ||
      !graphics->RequestTranslucentIdx(frame, vb->GetIndexNum(), &ir))
    return out;

  auto *dst =
      reinterpret_cast<float *>(graphics->translucentVtxBuffer->mappedAddress) +
      vr.elementOffset;
  auto copy = [&](eVertexBufferElement element, float *where, size_t bytes) {
    const auto *source = vb->GetElement(element);
    if (source && source->Data().size() >= bytes)
      std::memcpy(where, source->Data().data(), bytes);
    else
      std::memset(where, 0, bytes);
  };
  copy(eVertexBufferElement_Position, dst, vertices * 4u * sizeof(float));
  copy(eVertexBufferElement_Color0, dst + vertices * 4u,
       vertices * 4u * sizeof(float));
  copy(eVertexBufferElement_Texture0, dst + vertices * 8u,
       vertices * 3u * sizeof(float));
  std::memcpy(reinterpret_cast<uint32_t *>(
                  graphics->translucentIdxBuffer->mappedAddress) +
                  ir.elementOffset,
              vb->GetIndices(), vb->GetIndexNum() * sizeof(uint32_t));
  out.valid = true;
  out.indexCount = static_cast<uint32_t>(vb->GetIndexNum());
  out.pos = vr.elementOffset * sizeof(float);
  out.color = out.pos + vertices * 4u * sizeof(float);
  out.uv = out.pos + vertices * 8u * sizeof(float);
  out.index = ir.elementOffset * sizeof(uint32_t);
  return out;
}
} // namespace

cStandardParticlePass::cStandardParticlePass(cGraphics *graphics,
                                             cResources *resources)
    : mpGraphics(graphics), mpResources(resources) {}
cStandardParticlePass::~cStandardParticlePass() { DestroyData(); }

bool cStandardParticlePass::LoadData() {
  // Draw() calls LoadData() because the standard renderer can be reloaded
  // while a frame is being assembled.  Keep the fast path truly idempotent:
  // replacing this program every draw invalidates the pipeline cache and
  // defers a live shader module unnecessarily.
  if (m_loaded && m_program)
    return true;
  if (!mpGraphics || !mpResources || !mpGraphics->globalset)
    return false;
  auto load = [&](const char *entry, const char *debugName) {
    std::shared_ptr<RIProgram> program;
    auto vertBin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                              "Standard.particle.3d", "vsMain");
    auto fragBin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                              "Standard.particle.3d", entry);
    if (vertBin.empty() || fragBin.empty())
      return program;
    program = std::make_shared<RIProgram>();
    std::array<RIProgram::ModuleStage, 2> stages = {
        RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_VERTEX, vertBin, "vsMain"},
        RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_FRAGMENT, fragBin, entry}};
    const RIBindlessLayout external[] = {
        mpGraphics->globalset->m_bindlessSet.layout()};
    program->initialize(&mpGraphics->device, stages, external, debugName);
    return program;
  };
  auto program = load("psMain", "Standard.particle");
  auto refractProgram = load("psRefract", "Standard.particle.refract");
  if (!program || !refractProgram) {
    for (auto &loaded : {program, refractProgram})
      if (loaded)
        loaded->dispose(&mpGraphics->device);
    return false;
  }
  DestroyData();
  m_program = std::move(program);
  m_refractProgram = std::move(refractProgram);
  m_loaded = true;
  return true;
}

void cStandardParticlePass::DestroyData() {
  for (auto *program : {&m_program, &m_refractProgram}) {
    auto old = std::move(*program);
    if (old)
      mpGraphics->graphicsDefer.push(std::function<void()>(
          [old = std::move(old), device = &mpGraphics->device]() mutable {
            old->dispose(device);
          }));
  }
  m_loaded = false;
}

bool cStandardParticlePass::Render(
    cGraphics::FrameContext *frame, RICmd *cmd, uint32_t frameIndex,
    uint32_t width, uint32_t height, RITexture *target,
    RITextureView *targetView, RITextureView *depthSampleView,
    cFrustum *frustum, float frameTime, std::span<iRenderable *> translucents,
    cWorld *world, uint32_t viewportSalt,
    RIProgram::DescriptorBinding *frameBinding,
    const RIProgram::DescriptorBinding &fogBinding, const Scope &scope) {
  ZoneScopedN("cStandardParticlePass::Render");
  if (!m_loaded || !m_program || !cmd || !target || !targetView ||
      !depthSampleView || !frustum || !frameBinding || !scope.begin ||
      !scope.end || !scope.sceneCopy || !scope.sceneCopyView)
    return false;
  auto sceneColorSampler = mpGraphics->resolve_filter_descriptor(
      eTextureWrap_ClampToEdge, eTextureWrap_ClampToEdge,
      eTextureWrap_ClampToEdge, eTextureFilter_Bilinear);
  if (!sceneColorSampler)
    return false;
  // The vertex shader takes light levels from the cascades: one for an emitter,
  // one per particle for the environment field.

  std::vector<RIProgram::DescriptorBinding> bindings;
  bindings.push_back(*frameBinding);
  // The same image is bound as a read-only depth attachment and sampled by
  // the soft-particle shader during this scope.  Keep both access classes in
  // the descriptor state; the barrier selects DEPTH_READ_ONLY_OPTIMAL while
  // still making the shader read visible.
  bindings.emplace_back(
      "standardSceneDepth",
      RIDescriptor::sampledImage(
          &mpGraphics->device, depthSampleView,
          static_cast<RIResourceState_e>(RI_RESOURCE_STATE_DEPTH_READ |
                                         RI_RESOURCE_STATE_SHADER_RESOURCE)));
  bindings.push_back(fogBinding);
  bindings.emplace_back(
      "sceneColorInput",
      RIDescriptor::sampledImage(&mpGraphics->device, scope.sceneCopyView,
                                 RI_RESOURCE_STATE_SHADER_RESOURCE));
  bindings.emplace_back("sceneColorSampler", *sceneColorSampler);
  AppendWorldLightBindings(bindings, world);
  if (!cStandardRadianceCascades::AppendSampleBindings(mpGraphics, m_rcTargets, bindings))
    return false;

  // The copy is bound for every draw; give a never-written copy a defined
  // layout before the scope opens.
  if (!scope.shared && scope.sceneCopyInitialized && !*scope.sceneCopyInitialized) {
    transition(cmd, scope.sceneCopy, RI_RESOURCE_STATE_UNDEFINED,
               RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_NONE,
               RI_STAGE_FRAGMENT);
    *scope.sceneCopyInitialized = true;
  }
  if (!scope.shared)
    scope.begin();

  // Row-major, for the footprints given to scope.copyTracker.
  const cMatrixf viewProj = cMath::MatrixMul(frustum->GetProjectionMatrix(),
                                             frustum->GetViewMatrix());
  for (iRenderable *object : translucents) {
    if (!object)
      continue;
    // Some beam implementations dereference their material while updating
    // their dynamic geometry.  Reject an incomplete renderable before any
    // type-specific update/build work.
    cMaterial *material = object->GetMaterial();
    if (!material || material->GetBlendMode() == eMaterialBlendMode_None ||
        material->GetBlendMode() >= eMaterialBlendMode_LastEnum)
      continue;
    uint32_t slot, indexCount;
    const auto known = scope.submitted ? scope.submitted->find(object)
                                       : SubmittedDraws::iterator{};
    if (scope.submitted && known != scope.submitted->end()) {
      slot = known->second.slot;
      indexCount = known->second.indexCount;
    } else {
      ScratchGeometry geometry;
      if (object->GetRenderType() == eRenderableType_ParticleEmitter) {
        const auto particle =
            static_cast<iParticleEmitter *>(object)->BuildScratchGeometry(
                frustum, frameTime, true);
        geometry.valid = particle.valid;
        geometry.indexCount = particle.indexCount;
        geometry.pos = particle.posByteOffset;
        geometry.color = particle.colByteOffset;
        geometry.uv = particle.uvByteOffset;
        geometry.index = particle.idxByteOffset;
      } else if (object->GetRenderType() == eRenderableType_Billboard ||
                 object->GetRenderType() == eRenderableType_Beam) {
        object->UpdateGraphicsForFrame(frameTime);
        if (!object->UpdateGraphicsForViewport(frustum, frameTime))
          continue;
        geometry = copyVertexBuffer(mpGraphics, frame, object->GetVertexBuffer());
      } else
        continue;
      if (!geometry.valid)
        continue;
      const uint32_t materialId =
          mpGraphics->globalset->submitMaterial(frame, material, frameIndex)
              .materialId;
      if (materialId == UINT32_MAX)
        continue;
      ObjectSubmitDesc objectData;
      objectData.modelMatrix = object->GetModelMatrix(frustum);
      objectData.uvMatrix = material->GetUvMatrix();
      objectData.materialId = materialId;
      // Backend-neutral buffer references: submitObject resolves them to Vulkan
      // device addresses or D3D12 raw-SRV geometry handles. (Packed
      // streamHandles are Vulkan-only and rejected on D3D12.)
      objectData.streamRefs.pos = {mpGraphics->translucentVtxBuffer.Get(),
                                   geometry.pos};
      objectData.streamRefs.color = {mpGraphics->translucentVtxBuffer.Get(),
                                     geometry.color};
      objectData.streamRefs.uv0 = {mpGraphics->translucentVtxBuffer.Get(),
                                   geometry.uv};
      objectData.streamRefs.index = {mpGraphics->translucentIdxBuffer.Get(),
                                     geometry.index};
      objectData.streamRefs.set = true;
      const hash_t cookie = hash_u32(
          hash_u64(HASH_INITIAL_VALUE, object->GetUniqueCookie()), viewportSalt);
      slot = mpGraphics->globalset->submitObject(
          cookie, frameIndex, nullptr, objectData, kSubmitData);
      if (slot == UINT32_MAX) {
        static bool warned = false;
        if (!warned) {
          warned = true;
          HPL_Warning("Graphics", false, "Standard particle pass: object submit rejected (slot pool "
                  "exhausted or stream reference invalid); particle skipped");
        }
        continue;
      }
      indexCount = geometry.indexCount;
      if (scope.submitted)
        (*scope.submitted)[object] = {slot, indexCount};
    }
    const auto mode = remapBlend(material->GetBlendMode());
    // Legacy RendererDeferred keys particle pipelines by material DepthTest.
    const bool depthTest = material->GetDepthTest();
    // An emitter's quads overlap each other within one draw, where the copy
    // cannot be refreshed. Billboards and beams are single surfaces.
    const bool refractive = material->HasRefraction();
    const RefractionBlend refraction =
        !refractive ? RefractionBlend::None
        : object->GetRenderType() == eRenderableType_ParticleEmitter
            ? RefractionBlend::Replace
            : RefractionBlend::Compose;
    TranslucentFootprint footprint;
    if (cBoundingVolume *bounds = object->GetBoundingVolume();
        bounds && !scope.environment)
      footprint = ProjectTranslucentBounds(viewProj.v, bounds->GetMin().v,
                                           bounds->GetMax().v, width, height);
    // translucentDebugMask bit 4 takes a copy for every refractive draw.
    if (refractive &&
        (!scope.copyTracker || scope.copyTracker->NeedsCopy(footprint, refraction) ||
         (mpGraphics->translucentDebugMask & (1u << 4)) != 0u)) {
      scope.end();
      transition(cmd, target, RI_RESOURCE_STATE_RENDER_TARGET_READ,
                 RI_RESOURCE_STATE_COPY_SRC, RI_STAGE_FRAGMENT, RI_STAGE_COPY);
      transition(cmd, scope.sceneCopy, RI_RESOURCE_STATE_SHADER_RESOURCE,
                 RI_RESOURCE_STATE_COPY_DST, RI_STAGE_FRAGMENT, RI_STAGE_COPY);
      RIImageCopyDesc image = {};
      image.width = width;
      image.height = height;
      image.depth = 1;
      cmd->copyImage(&mpGraphics->device, target, scope.sceneCopy, image);
      if (scope.copyTracker)
        scope.copyTracker->Copied();
      ++mpGraphics->translucentCounts.refractionCopies;
      transition(cmd, scope.sceneCopy, RI_RESOURCE_STATE_COPY_DST,
                 RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_COPY,
                 RI_STAGE_FRAGMENT);
      transition(cmd, target, RI_RESOURCE_STATE_COPY_SRC,
                 RI_RESOURCE_STATE_RENDER_TARGET_READ, RI_STAGE_COPY,
                 RI_STAGE_FRAGMENT);
      scope.begin();
    }
    RIProgram *program = refractive ? m_refractProgram.get() : m_program.get();
    program->bindPipeline(
        &mpGraphics->device, cmd, HASH_INITIAL_VALUE, "Standard.particle",
        MakeParticlePipelineDesc(
            cGraphics::PogoColorFormat, cGraphics::DepthFormat,
            refractive ? ParticlePipelineDesc::BLEND_REFRACT : mode,
            depthTest));
    program->bindBindlessDescriptorSet(
        cmd, &mpGraphics->globalset->m_bindlessSet, 0);
    program->bindDescriptors(&mpGraphics->device, cmd, frameIndex,
                             bindings.data(),
                             static_cast<uint32_t>(bindings.size()));
    const MaterialTranslucent *translucentData =
        std::get_if<MaterialTranslucent>(&material->Data());
    const bool affected =
        scope.environment
            ? static_cast<cEnvironmentParticles *>(object)->IsAffectedByLight()
            : translucentData && translucentData->m_isAffectedByLightLevel &&
                  object->GetBoundingVolume();
    const cVector3f centre = affected && !scope.environment ? object->GetBoundingVolume()->GetWorldCenter() : cVector3f(0);
    PushBlock push{static_cast<uint32_t>(mode), 1.0f,
                   static_cast<uint32_t>(refraction), scope.environment ? 1u : 0u,
                   scope.focusEnd, scope.focusScale,
                   {centre.x, centre.y, centre.z}, static_cast<uint32_t>(m_lightGrid),
                   affected ? 1u : 0u};
    cmd->vk_d3d12_setPushConstants(&mpGraphics->device, *program, 0,
                                   sizeof(push), &push);
    cmd->draw(&mpGraphics->device, indexCount, 1, 0, slot);
    if (scope.copyTracker)
      scope.copyTracker->Drew(footprint, refraction);
  }
  if (!scope.shared)
    scope.end();
  return true;
}
} // namespace hpl
