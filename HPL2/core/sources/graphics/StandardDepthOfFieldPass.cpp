#include "graphics/StandardDepthOfFieldPass.h"
#include "graphics/Graphics.h"
#include "graphics/RIProgram.h"
#include "graphics/RITexture.h"
#include "graphics/RITextureView.h"

#include "graphics/GlobalManagedSets.h"
#include "graphics/RIBarrier.h"
#include "graphics/RIDescriptor.h"
#include "graphics/RIGpuProfiler.h"
#include "graphics/RIRenderer.h"
#include "math/Frustum.h"
#include "resources/Resources.h"
#include "scene/World.h"
#include "system/Hasher.h"

#include <algorithm>
#include <array>
#include <vector>

#include <tracy/Tracy.hpp>

namespace hpl {

namespace {
// Mirrors StandardDofPC in Standard.dof.cs.slang.
struct DofPushConstants {
  float focusStartEnd[4];
  uint32_t extent[2];
  int32_t axis[2];
  float zNear;
  float zFar;
  uint32_t keepSceneAlpha;
  uint32_t pad0;
};

constexpr RI_Format_e kDofFormat = RI_FORMAT_RGBA16_SFLOAT;
} // namespace

cStandardDepthOfFieldPass::cStandardDepthOfFieldPass(cGraphics *graphics, cResources *resources)
    : mpGraphics(graphics), mpResources(resources) {}

cStandardDepthOfFieldPass::~cStandardDepthOfFieldPass() { DestroyData(); }

bool cStandardDepthOfFieldPass::LoadData() {
  if (IsLoaded())
    return true;
  if (!mpGraphics || !mpResources || !mpGraphics->globalset)
    return false;

  const RIBindlessLayout external[] = {mpGraphics->globalset->m_bindlessSet.layout()};
  auto load = [&](std::shared_ptr<RIProgram> &out, const char *entryPoint) {
    auto bin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(), "Standard.dof.cs", entryPoint);
    if (bin.empty())
      return false;
    auto program = std::make_shared<RIProgram>();
    std::array<RIProgram::ModuleStage, 1> stages = {
        RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_COMPUTE, bin, entryPoint}};
    program->initialize(&mpGraphics->device, stages, external, "Standard.dof.cs");
    out = std::move(program);
    return true;
  };
  if (!load(m_coc, "dofCoc") || !load(m_blur, "dofBlur")) {
    DestroyData();
    return false;
  }
  m_loaded = true;
  return true;
}

void cStandardDepthOfFieldPass::DeferTargets() {
  if (!mpGraphics)
    return;
  for (int i = 0; i < 2; ++i) {
    mpGraphics->graphicsDefer.push(m_target[i]);
    mpGraphics->graphicsDefer.push(m_targetView[i]);
    m_target[i] = {};
    m_targetView[i] = {};
  }
  m_width = m_height = 0;
}

void cStandardDepthOfFieldPass::DestroyData() {
  for (auto *program : {&m_coc, &m_blur}) {
    auto old = std::move(*program);
    if (old && mpGraphics) {
      mpGraphics->graphicsDefer.push(std::function<void()>(
          [old = std::move(old), device = &mpGraphics->device]() mutable { old->dispose(device); }));
    }
    program->reset();
  }
  DeferTargets();
  m_loaded = false;
}

bool cStandardDepthOfFieldPass::EnsureTargets(uint32_t width, uint32_t height) {
  if (m_width == width && m_height == height && !m_target[0].isEmpty() && !m_target[1].isEmpty())
    return true;
  DeferTargets();
  for (int i = 0; i < 2; ++i) {
    if (!CreateViewportAttachmentTexture(&mpGraphics->device, width, height, kDofFormat,
                                         RI_USAGE_SHADER_RESOURCE_STORAGE | RI_USAGE_TRANSFER_SRC,
                                         RI_VIEWTYPE_SHADER_RESOURCE_STORAGE_2D, &m_target[i],
                                         &m_targetView[i], i == 0 ? "StandardDof.a" : "StandardDof.b")) {
      DeferTargets();
      return false;
    }
  }
  m_width = width;
  m_height = height;
  return true;
}

bool cStandardDepthOfFieldPass::Render(RICmd *cmd, uint32_t frameIndex, cViewport::StandardViewportState *state,
                                       uint32_t image, cFrustum *frustum, cWorld *world) {
  ZoneScopedN("cStandardDepthOfFieldPass::Render");
  if (!world || !world->IsDepthOfFieldActive())
    return false;
  if (!IsLoaded() || !cmd || !state || !frustum || state->width == 0 || state->height == 0)
    return false;
  if (state->renderTarget[image].isEmpty() || state->renderTargetView[image].isEmpty() ||
      state->depthSampleView[image].isEmpty())
    return false;
  if (!EnsureTargets(state->width, state->height))
    return false;

  RIGpuScope _gs(&mpGraphics->profiler, cmd, "Standard.dof");

  // Retail cRendererDeferred::RenderDOF focus constants: near blur is full at
  // x and gone at y, far blur starts at z and is full at w.
  const float fNearPlane = frustum->GetNearPlane();
  const float fFarPlane = frustum->GetFarPlane();
  const float fStart = world->GetDepthOfFieldFocusStart();
  const float fEnd = world->GetDepthOfFieldFocusEnd();
  const float fRange = 0.5f * (fEnd - fStart) / std::max(1e-15f, world->GetDepthOfFieldFalloff());

  DofPushConstants pc{};
  pc.focusStartEnd[0] = fNearPlane + 0.5f * fStart;
  pc.focusStartEnd[1] = fNearPlane + fStart;
  pc.focusStartEnd[2] = fEnd;
  pc.focusStartEnd[3] = fEnd + fRange;
  pc.extent[0] = state->width;
  pc.extent[1] = state->height;
  pc.zNear = fNearPlane;
  pc.zFar = fFarPlane;

  RITexture *pTarget[2] = {m_target[0].Get(), m_target[1].Get()};
  RITexture *pScene = state->renderTarget[image].Get();
  const uint32_t groupsX = (state->width + 7u) / 8u;
  const uint32_t groupsY = (state->height + 7u) / 8u;

  // Scratch contents are rebuilt every use; wait on the last use (compute
  // writes, then the copy back) before discarding them.
  for (RITexture *t : pTarget)
    cmd->vk_d3d12_textureBarrier(RITextureBarrier(t, RI_RESOURCE_STATE_UNDEFINED, RI_RESOURCE_STATE_UNORDERED_ACCESS,
                                                  RI_STAGE_COMPUTE | RI_STAGE_COPY, RI_STAGE_COMPUTE));
  // Scene and depth were last made readable for fragment shaders.
  cmd->vk_d3d12_textureBarrier(RITextureBarrier(pScene, RI_RESOURCE_STATE_SHADER_RESOURCE,
                                                RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT,
                                                RI_STAGE_COMPUTE));

  const RIDescriptor sceneDesc = RIDescriptor::sampledImage(&mpGraphics->device, state->renderTargetView[image].Get(),
                                                            RI_RESOURCE_STATE_SHADER_RESOURCE);
  const RIDescriptor depthDesc = RIDescriptor::sampledImage(&mpGraphics->device, state->depthSampleView[image].Get());
  auto storage = [&](int i) { return RIDescriptor::storageImage(&mpGraphics->device, m_targetView[i].Get()); };
  const hash_t hash = hash_u32(HASH_INITIAL_VALUE, /*variant=*/0u);

  auto dispatch = [&](RIProgram &program, const char *label, std::vector<RIProgram::DescriptorBinding> &bindings) {
    program.bindComputePipeline(&mpGraphics->device, cmd, hash, label);
    program.bindBindlessDescriptorSet(cmd, &mpGraphics->globalset->m_bindlessSet, 0, VK_PIPELINE_BIND_POINT_COMPUTE);
    program.bindDescriptors(&mpGraphics->device, cmd, frameIndex, bindings.data(), bindings.size(),
                            VK_PIPELINE_BIND_POINT_COMPUTE);
    cmd->vk_d3d12_setPushConstants(&mpGraphics->device, program, 0, sizeof(pc), &pc);
    cmd->dispatch(&mpGraphics->device, groupsX, groupsY, 1);
  };
  auto storageHazard = [&](RITexture *t) {
    cmd->vk_d3d12_textureBarrier(RITextureBarrier(t, RI_RESOURCE_STATE_UNORDERED_ACCESS,
                                                  RI_RESOURCE_STATE_UNORDERED_ACCESS, RI_STAGE_COMPUTE,
                                                  RI_STAGE_COMPUTE));
  };

  std::vector<RIProgram::DescriptorBinding> bindings;
  // Circle of confusion: scene + depth -> A.
  bindings = {RIProgram::DescriptorBinding("gDofScene", sceneDesc),
              RIProgram::DescriptorBinding("gDofDepth", depthDesc),
              RIProgram::DescriptorBinding("gDofTarget", storage(0))};
  dispatch(*m_coc, "Standard.dof.cs:dofCoc", bindings);
  storageHazard(pTarget[0]);

  // Horizontal blur: A -> B.
  pc.axis[0] = 1;
  pc.axis[1] = 0;
  pc.keepSceneAlpha = 0;
  bindings = {RIProgram::DescriptorBinding("gDofScene", sceneDesc),
              RIProgram::DescriptorBinding("gDofSource", storage(0)),
              RIProgram::DescriptorBinding("gDofTarget", storage(1))};
  dispatch(*m_blur, "Standard.dof.cs:dofBlur", bindings);
  storageHazard(pTarget[0]);
  storageHazard(pTarget[1]);

  // Vertical blur: B -> A, with the scene alpha restored.
  pc.axis[0] = 0;
  pc.axis[1] = 1;
  pc.keepSceneAlpha = 1;
  bindings = {RIProgram::DescriptorBinding("gDofScene", sceneDesc),
              RIProgram::DescriptorBinding("gDofSource", storage(1)),
              RIProgram::DescriptorBinding("gDofTarget", storage(0))};
  dispatch(*m_blur, "Standard.dof.cs:dofBlur", bindings);

  // Copy A back over the scene.
  cmd->vk_d3d12_textureBarrier(RITextureBarrier(pTarget[0], RI_RESOURCE_STATE_UNORDERED_ACCESS,
                                                RI_RESOURCE_STATE_COPY_SRC, RI_STAGE_COMPUTE, RI_STAGE_COPY));
  cmd->vk_d3d12_textureBarrier(RITextureBarrier(pScene, RI_RESOURCE_STATE_SHADER_RESOURCE,
                                                RI_RESOURCE_STATE_COPY_DST, RI_STAGE_COMPUTE, RI_STAGE_COPY));
  RIImageCopyDesc copy = {};
  copy.width = state->width;
  copy.height = state->height;
  copy.depth = 1;
  cmd->copyImage(&mpGraphics->device, pTarget[0], pScene, copy);
  cmd->vk_d3d12_textureBarrier(RITextureBarrier(pScene, RI_RESOURCE_STATE_COPY_DST,
                                                RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_COPY,
                                                RI_STAGE_FRAGMENT));
  return true;
}

} // namespace hpl
