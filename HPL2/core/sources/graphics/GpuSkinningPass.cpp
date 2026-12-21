#include "graphics/GpuSkinningPass.h"

#include "graphics/GlobalManagedSets.h"
#include "graphics/Graphics.h"
#include "graphics/Mesh.h"
#include "graphics/RIGpuProfiler.h"
#include "graphics/RIResourceUploader.h"
#include "graphics/RIVK.h"
#include "graphics/Skeleton.h"
#include "graphics/SubMesh.h"
#include "graphics/VertexBuffer.h"
#include "resources/Resources.h"
#include "scene/MeshEntity.h"
#include "scene/SubMeshEntity.h"
#include "scene/World.h"
#include "system/LowLevelSystem.h"

#include <tracy/Tracy.hpp>

#include <array>
#include <cstring>
#include <iterator>
#include <optional>

namespace hpl {

namespace {

// Matches SkinPC in Standard.skin.cs.slang.
struct SkinPushBlock {
  uint32_t vertexCount;
  uint32_t boneCount;
  uint32_t posStride;
  uint32_t normalStride;
  uint32_t tangentStride;
  uint32_t flags;
  uint32_t pad0;
  uint32_t pad1;
};

constexpr uint32_t kSkinHasNormal = 1u;
constexpr uint32_t kSkinHasTangent = 2u;
constexpr uint32_t kSkinGroupSize = 64u;
constexpr uint32_t kInfluenceStride = 20u; // uint packed bones + float4 weights
constexpr uint32_t kBoneStride = 48u;      // 3 x float4 rows

void UploadToBuffer(cGraphics *apGraphics, RIBuffer *apTarget, size_t alSize,
                    const void *apData) {
  RIResourceBufferTransaction trans = {};
  trans.target = *apTarget;
  trans.size = alSize;
  trans.offset = 0;
  // The previous frame's skin dispatch may still be reading this buffer: order
  // the copy after it (a fresh buffer has no prior reader; the wait is free).
  trans.currentState = RI_RESOURCE_STATE_SHADER_RESOURCE;
  trans.currentStages = RI_STAGE_COMPUTE;
  trans.postState = RI_RESOURCE_STATE_SHADER_RESOURCE;
  trans.postStages = RI_STAGE_COMPUTE;
  RI_ResourceBeginCopyBuffer(&apGraphics->device, &apGraphics->uploader, &trans);
  std::memcpy(trans.mapped.data, apData, alSize);
  RI_ResourceEndCopyBuffer(&apGraphics->device, &apGraphics->uploader, &trans);
}

RISharedPointer<RIBuffer> CreateStorageBuffer(cGraphics *apGraphics,
                                              size_t alSize,
                                              const char *asName) {
  RIBuffer buf = RIBuffer::create(
      &apGraphics->device,
      {(uint64_t)alSize,
       RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE | RI_BUFFER_USAGE_TRANSFER_DST,
       RI_MEMORY_DEVICE, 0});
  if (buf.isEmpty())
    return {};
  buf.setDebugObjectName(&apGraphics->device, asName);
  return RISharedPointer<RIBuffer>(&apGraphics->device, buf);
}

RIDescriptor RawBuffer(cGraphics *apGraphics, RIBuffer *apBuffer,
                       uint64_t alRange) {
  return RIDescriptor::storageBuffer(&apGraphics->device, apBuffer, 0, alRange,
                                     /*stride=*/0, /*raw=*/true);
}

} // namespace

//-----------------------------------------------------------------------

cGpuSkinningPass::cGpuSkinningPass(cGraphics *apGraphics,
                                   cResources *apResources)
    : mpGraphics(apGraphics), mpResources(apResources) {}

cGpuSkinningPass::~cGpuSkinningPass() { DestroyData(); }

//-----------------------------------------------------------------------

bool cGpuSkinningPass::EnsureLoaded() {
  if (m_program)
    return true;
  if (m_loadFailed || !mpGraphics || !mpResources || !mpGraphics->globalset)
    return false;

  const char *kName = "Standard.skin.cs";
  auto bin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(), kName);
  if (bin.empty()) {
    HPL_Error("Graphics", false, "cGpuSkinningPass: %s missing, skinned meshes cannot animate.", kName);
    m_loadFailed = true;
    return false;
  }
  const RIBindlessLayout external[] = {
      mpGraphics->globalset->m_bindlessSet.layout()};
  auto program = std::make_shared<RIProgram>();
  std::array<RIProgram::ModuleStage, 1> stages = {RIProgram::ModuleStage{
      RIProgram::PROGRAM_STAGE_COMPUTE, bin, "csMain"}};
  program->initialize(&mpGraphics->device, stages, external, kName);
  m_program = std::move(program);
  return true;
}

void cGpuSkinningPass::DestroyData() {
  auto old = std::move(m_program);
  if (old && mpGraphics)
    mpGraphics->graphicsDefer.push(std::function<void()>(
        [old = std::move(old), device = &mpGraphics->device]() mutable {
          old->dispose(device);
        }));
  m_loadFailed = false;
}

//-----------------------------------------------------------------------

RIBuffer *cGpuSkinningPass::EnsureInfluenceBuffer(cSubMesh *apSubMesh,
                                                  uint32_t alVtxNum) {
  if (!apSubMesh->m_skinInfluences.isEmpty())
    return apSubMesh->m_skinInfluences.Get();
  if (apSubMesh->mvVertexWeights.size() < size_t(alVtxNum) * 4 ||
      apSubMesh->mvVertexBones.size() < size_t(alVtxNum) * 4)
    return nullptr;

  std::vector<uint8_t> data(size_t(alVtxNum) * kInfluenceStride);
  for (uint32_t v = 0; v < alVtxNum; ++v) {
    const unsigned char *bones = &apSubMesh->mvVertexBones[size_t(v) * 4];
    const uint32_t packed = uint32_t(bones[0]) | (uint32_t(bones[1]) << 8) |
                            (uint32_t(bones[2]) << 16) |
                            (uint32_t(bones[3]) << 24);
    uint8_t *dst = data.data() + size_t(v) * kInfluenceStride;
    std::memcpy(dst, &packed, 4);
    std::memcpy(dst + 4, &apSubMesh->mvVertexWeights[size_t(v) * 4],
                4 * sizeof(float));
  }

  apSubMesh->m_skinInfluences =
      CreateStorageBuffer(mpGraphics, data.size(), "SkinInfluences");
  if (apSubMesh->m_skinInfluences.isEmpty())
    return nullptr;
  UploadToBuffer(mpGraphics, apSubMesh->m_skinInfluences.Get(), data.size(),
                 data.data());
  return apSubMesh->m_skinInfluences.Get();
}

RIBuffer *cGpuSkinningPass::UploadBones(cMeshEntity *apMesh) {
  const size_t boneNum = apMesh->mvBoneMatrices.size();
  if (boneNum == 0)
    return nullptr;
  const size_t bytes = boneNum * kBoneStride;

  if (apMesh->m_gpuBones.isEmpty() || apMesh->m_gpuBonesCapacity < bytes) {
    if (!apMesh->m_gpuBones.isEmpty())
      mpGraphics->graphicsDefer.push(apMesh->m_gpuBones);
    apMesh->m_gpuBones = CreateStorageBuffer(mpGraphics, bytes, "SkinBones");
    apMesh->m_gpuBonesCapacity = apMesh->m_gpuBones.isEmpty() ? 0 : bytes;
    apMesh->mlGpuBonesUploadedVersion = apMesh->mlBoneMatricesVersion - 1u;
    if (apMesh->m_gpuBones.isEmpty())
      return nullptr;
  }

  if (apMesh->mlGpuBonesUploadedVersion != apMesh->mlBoneMatricesVersion) {
    m_boneScratch.resize(boneNum * 12);
    float *dst = m_boneScratch.data();
    for (size_t b = 0; b < boneNum; ++b) {
      const cMatrixf &m = apMesh->mvBoneMatrices[b];
      for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c)
          *dst++ = m.m[r][c];
    }
    UploadToBuffer(mpGraphics, apMesh->m_gpuBones.Get(), bytes,
                   m_boneScratch.data());
    apMesh->mlGpuBonesUploadedVersion = apMesh->mlBoneMatricesVersion;
  }
  return apMesh->m_gpuBones.Get();
}

//-----------------------------------------------------------------------

void cGpuSkinningPass::SkinMeshEntity(RICmd *apCmd, cMeshEntity *apMesh,
                                      float afFrameTime,
                                      bool &abBarrierIssued) {
  cMesh *pMesh = apMesh->GetMesh();
  if (!pMesh || !pMesh->GetSkeleton())
    return;
  if (!apMesh->IsActive() || !apMesh->IsVisible())
    return;

  // Bone matrices only; a no-op unless the pose or transform moved.
  apMesh->UpdateGraphicsForFrame(afFrameTime);
  const uint32_t version = apMesh->mlBoneMatricesVersion;

  RIDevice *device = &mpGraphics->device;
  RIBuffer *bones = nullptr;

  for (int i = 0; i < apMesh->GetSubMeshEntityNum(); ++i) {
    cSubMeshEntity *pSub = apMesh->GetSubMeshEntity(i);
    if (!pSub || !pSub->mpDynVtxBuffer || !pSub->IsVisible())
      continue;
    cVertexBuffer *pBind = pSub->mpSubMesh->GetVertexBuffer();
    cVertexBuffer *pDyn = pSub->mpDynVtxBuffer;
    if (!pBind)
      continue;

    if (pSub->mlGpuSkinnedVersion == version &&
        pSub->mlSkinBindGeneration == pBind->GeometryGeneration() &&
        pSub->mlSkinOutputGeneration == pDyn->GeometryGeneration() &&
        pSub->mlSkinOutputAllocation == pDyn->StreamAllocationVersion()) {
      ++m_reusedCount;
      continue;
    }

    // Allocates on first use (uploading the bind-pose copy), then a no-op.
    pBind->SubmitToGPU(device);
    pDyn->SubmitToGPU(device);

    const auto *bindPos = pBind->GetElement(eVertexBufferElement_Position);
    const auto *dynPos = pDyn->GetElement(eVertexBufferElement_Position);
    if (!bindPos || !dynPos || !bindPos->GetBuffer() || !dynPos->GetBuffer())
      continue;

    const uint32_t vtxNum = (uint32_t)pDyn->GetVertexNum();
    if (vtxNum == 0 || (uint32_t)pBind->GetVertexNum() != vtxNum ||
        bindPos->Stride() != dynPos->Stride() || bindPos->num < 3 ||
        bindPos->format != eVertexBufferElementFormat_Float)
      continue;

    RIBuffer *influences = EnsureInfluenceBuffer(pSub->mpSubMesh, vtxNum);
    if (!influences)
      continue;
    if (!bones) {
      bones = UploadBones(apMesh);
      if (!bones)
        return;
    }

    const auto *bindNrm = pBind->GetElement(eVertexBufferElement_Normal);
    const auto *dynNrm = pDyn->GetElement(eVertexBufferElement_Normal);
    const auto *bindTan = pBind->GetElement(eVertexBufferElement_Texture1Tangent);
    const auto *dynTan = pDyn->GetElement(eVertexBufferElement_Texture1Tangent);
    const bool hasNormal = bindNrm && dynNrm && bindNrm->GetBuffer() &&
                           dynNrm->GetBuffer() && bindNrm->num >= 3 &&
                           bindNrm->Stride() == dynNrm->Stride();
    const bool hasTangent = bindTan && dynTan && bindTan->GetBuffer() &&
                            dynTan->GetBuffer() && bindTan->num >= 4 &&
                            bindTan->Stride() == dynTan->Stride();

    if (!abBarrierIssued) {
      // Last frame's raster / AS-build reads of the outputs, and this frame's
      // uploads of the bone and influence buffers, before the skin writes.
      uint32_t before = RI_RESOURCE_STATE_SHADER_RESOURCE |
                        RI_RESOURCE_STATE_VERTEX_BUFFER |
                        RI_RESOURCE_STATE_UNORDERED_ACCESS;
      uint32_t beforeStages = RI_STAGE_ALL_SHADER;
      if (device->accelerationStructureEnabled) {
        before |= RI_RESOURCE_STATE_ACCEL_BUILD_INPUT;
        beforeStages |= RI_STAGE_ACCEL_BUILD;
      }
      apCmd->vk_d3d12_memoryBarrier({before, RI_RESOURCE_STATE_UNORDERED_ACCESS,
                                     beforeStages, RI_STAGE_COMPUTE});

      const hash_t kHash = hash_u32(HASH_INITIAL_VALUE, /*variant=*/0u);
      m_program->bindComputePipeline(device, apCmd, kHash, "Standard.skin");
      m_program->bindBindlessDescriptorSet(
          apCmd, &mpGraphics->globalset->m_bindlessSet, 0,
          VK_PIPELINE_BIND_POINT_COMPUTE);
      abBarrierIssued = true;
    }

    const uint64_t posBytes = uint64_t(vtxNum) * bindPos->Stride();
    const uint64_t nrmBytes =
        hasNormal ? uint64_t(vtxNum) * bindNrm->Stride() : posBytes;
    const uint64_t tanBytes =
        hasTangent ? uint64_t(vtxNum) * bindTan->Stride() : posBytes;
    // Missing streams get the position buffers as placeholders: a reflected
    // binding must be written, and the flags keep the shader off them.
    RIBuffer *bindNrmBuf = hasNormal ? bindNrm->GetBuffer() : bindPos->GetBuffer();
    RIBuffer *bindTanBuf = hasTangent ? bindTan->GetBuffer() : bindPos->GetBuffer();
    RIBuffer *dynNrmBuf = hasNormal ? dynNrm->GetBuffer() : dynPos->GetBuffer();
    RIBuffer *dynTanBuf = hasTangent ? dynTan->GetBuffer() : dynPos->GetBuffer();

    RIProgram::DescriptorBinding bindings[] = {
        RIProgram::DescriptorBinding("gSkinBindPos", RawBuffer(mpGraphics, bindPos->GetBuffer(), posBytes)),
        RIProgram::DescriptorBinding("gSkinBindNormal", RawBuffer(mpGraphics, bindNrmBuf, nrmBytes)),
        RIProgram::DescriptorBinding("gSkinBindTangent", RawBuffer(mpGraphics, bindTanBuf, tanBytes)),
        RIProgram::DescriptorBinding("gSkinInfluences",
         RawBuffer(mpGraphics, influences, uint64_t(vtxNum) * kInfluenceStride)),
        RIProgram::DescriptorBinding("gSkinBones",
         RawBuffer(mpGraphics, bones,
                   uint64_t(apMesh->mvBoneMatrices.size()) * kBoneStride)),
        RIProgram::DescriptorBinding("gSkinOutPos", RawBuffer(mpGraphics, dynPos->GetBuffer(), posBytes)),
        RIProgram::DescriptorBinding("gSkinOutNormal", RawBuffer(mpGraphics, dynNrmBuf, nrmBytes)),
        RIProgram::DescriptorBinding("gSkinOutTangent", RawBuffer(mpGraphics, dynTanBuf, tanBytes)),
    };
    m_program->bindDescriptors(device, apCmd,
                               mpGraphics->frameIndex % RI_NUMBER_FRAMES_FLIGHT,
                               bindings, (uint32_t)std::size(bindings),
                               VK_PIPELINE_BIND_POINT_COMPUTE);

    SkinPushBlock push = {};
    push.vertexCount = vtxNum;
    push.boneCount = (uint32_t)apMesh->mvBoneMatrices.size();
    push.posStride = (uint32_t)bindPos->Stride();
    push.normalStride = hasNormal ? (uint32_t)bindNrm->Stride() : 0u;
    push.tangentStride = hasTangent ? (uint32_t)bindTan->Stride() : 0u;
    push.flags = (hasNormal ? kSkinHasNormal : 0u) |
                 (hasTangent ? kSkinHasTangent : 0u);
    apCmd->vk_d3d12_setPushConstants(device, *m_program, 0, sizeof(push),
                                     &push);
    apCmd->dispatch(device, (vtxNum + kSkinGroupSize - 1u) / kSkinGroupSize,
                    1u, 1u);
    ++m_dispatchCount;

    tVertexElementFlag written = eVertexElementFlag_Position;
    if (hasNormal)
      written |= eVertexElementFlag_Normal;
    if (hasTangent)
      written |= eVertexElementFlag_Texture1;
    pDyn->MarkGpuWritten(written);
    pSub->mlGpuSkinnedVersion = version;
    pSub->mlSkinBindGeneration = pBind->GeometryGeneration();
    pSub->mlSkinOutputGeneration = pDyn->GeometryGeneration();
    pSub->mlSkinOutputAllocation = pDyn->StreamAllocationVersion();
  }
}

//-----------------------------------------------------------------------

void cGpuSkinningPass::Run(cWorld *apWorld, float afFrameTime) {
  if (!apWorld)
    return;
  if (!EnsureLoaded())
    return;
  ZoneScopedN("GpuSkinning");

  RIDevice *device = &mpGraphics->device;
  // With acceleration structures the skin must land before this frame's BLAS
  // refits, which are recorded into blasSubmit (submitted ahead of primary).
  RICmd *cmd = device->accelerationStructureEnabled
                   ? &mpGraphics->blasSubmit.cmds[0]
                   : &mpGraphics->primary.cmds[0];
  m_dispatchCount = 0;
  m_reusedCount = 0;
  bool issued = false;

  // GPU timing only on primary: blasSubmit is timed as a whole by the
  // profiler's aux slot (lastBlasMs), which then includes the skin.
  std::optional<RIGpuScope> scope;
  if (!device->accelerationStructureEnabled)
    scope.emplace(&mpGraphics->profiler, cmd, "GpuSkinning");

  auto walk = [&](const tMeshEntityList &meshes) {
    for (auto *mesh : meshes)
      SkinMeshEntity(cmd, mesh, afFrameTime, issued);
  };
  walk(apWorld->GetDynamicMeshEntities());
  walk(apWorld->GetStaticMeshEntities());

  if (issued) {
    uint32_t after = RI_RESOURCE_STATE_SHADER_RESOURCE |
                     RI_RESOURCE_STATE_VERTEX_BUFFER;
    uint32_t afterStages = RI_STAGE_ALL_SHADER;
    if (device->accelerationStructureEnabled) {
      after |= RI_RESOURCE_STATE_ACCEL_BUILD_INPUT;
      afterStages |= RI_STAGE_ACCEL_BUILD;
    }
    cmd->vk_d3d12_memoryBarrier(
        {RI_RESOURCE_STATE_STORAGE_WRITE, after, RI_STAGE_COMPUTE, afterStages});
  }
  ZoneValue(m_dispatchCount);
  TracyPlot("GPU skin dispatches", (int64_t)m_dispatchCount);
  TracyPlot("GPU skins reused", (int64_t)m_reusedCount);
}

} // namespace hpl
