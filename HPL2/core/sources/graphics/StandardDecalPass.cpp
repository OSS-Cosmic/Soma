#include "graphics/StandardDecalPass.h"

#include "graphics/GlobalManagedSets.h"
#include "graphics/RIRenderer.h"
#include "graphics/RIVK.h"
#include "resources/Resources.h"
#include "scene/World.h"

#include <array>
#include <algorithm>
#include <cstdint>
#include <functional>

#include <tracy/Tracy.hpp>

namespace hpl {
namespace {
// Use the same shared record definition as World's upload allocation.
constexpr uint64_t kGpuDecalByteSize = sizeof(GpuDecal);
} // namespace

cStandardDecalPass::cStandardDecalPass(cGraphics *graphics,
                                       cResources *resources)
    : mpGraphics(graphics), mpResources(resources) {}

cStandardDecalPass::~cStandardDecalPass() { DestroyData(); }

bool cStandardDecalPass::LoadData() {
  if (m_loaded)
    return IsLoaded();
  if (!mpGraphics || !mpResources || !mpGraphics->globalset)
    return false;
  auto vertBin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                            "Standard.decal.3d", "vsMain");
  auto fragBin = RIProgram::loadShaderStage(mpResources->GetFileSearcher(),
                                            "Standard.decal.3d", "psMain");
  if (vertBin.empty() || fragBin.empty())
    return false;
  m_program = std::make_shared<RIProgram>();
  const RIBindlessLayout external[] = {
      mpGraphics->globalset->m_bindlessSet.layout()};
  std::array<RIProgram::ModuleStage, 2> stages = {
      RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_VERTEX, vertBin, "vsMain"},
      RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_FRAGMENT, fragBin, "psMain"}};
  m_program->initialize(&mpGraphics->device, stages, external,
                        "Standard.decal");
  m_loaded = true;
  return true;
}

void cStandardDecalPass::DestroyData() {
  auto old = std::move(m_program);
  if (old && mpGraphics)
    mpGraphics->graphicsDefer.push(std::function<void()>(
        [old = std::move(old), device = &mpGraphics->device]() mutable {
          old->dispose(device);
        }));
  m_loaded = false;
}

bool cStandardDecalPass::Render(cGraphics::FrameContext *, RICmd *cmd,
                                uint32_t frameIndex, uint32_t width,
                                uint32_t height, RITextureView *colorInput,
                                RITextureView *positionInput,
                                RITextureView *normalInput,
                                RITextureView *shadingNormalInput,
                                RITextureView *surfaceInput,
                                RITextureView *output,
                                RITextureView *normalOutput,
                                RITextureView *specularOutput, cWorld *world,
                                RIProgram::DescriptorBinding *frameBinding) {
  ZoneScopedN("cStandardDecalPass::Render");
  if (!IsLoaded() || !cmd || !colorInput || !positionInput || !normalInput ||
      !shadingNormalInput || !surfaceInput || !output || !normalOutput ||
      !specularOutput || !world || !frameBinding ||
      !world->GetDecalBuffer() || !world->GetDecalObjectIndexBuffer() ||
      world->GetDecalCount() == 0)
    return false;

  // Fullscreen decal composite: no vertex input, no depth, three opaque
  // targets (albedo, shading normal, decal specular), each fully written.
  // Everything else is the RI desc's default.
  RIGraphicsPipelineDesc pipelineDesc = {};
  pipelineDesc.blendCount = 3;
  pipelineDesc.renderTarget.colorCount = 3;
  pipelineDesc.renderTarget.colorFormats[0] = cGraphics::PogoColorFormat;
  pipelineDesc.renderTarget.colorFormats[1] = RI_FORMAT_RGBA32_SFLOAT;
  pipelineDesc.renderTarget.colorFormats[2] = cGraphics::PogoColorFormat;

  std::array<RIRenderingAttachment, 3> attachments = {};
  RITextureView *outputs[] = {output, normalOutput, specularOutput};
  for (size_t i = 0; i < attachments.size(); ++i) {
    attachments[i].view = *outputs[i];
    attachments[i].loadOp = RI_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[i].storeOp = RI_ATTACHMENT_STORE_OP_STORE;
  }
  RIBeginRenderingDesc begin = {};
  begin.renderArea.width = (int16_t)width;
  begin.renderArea.height = (int16_t)height;
  begin.colorCount = (uint32_t)attachments.size();
  begin.colors = attachments.data();
  cmd->vk_d3d12_beginRendering(&mpGraphics->device, begin);
  cmd->mtl_beginRecording(&mpGraphics->device, begin);
  m_program->bindPipeline(&mpGraphics->device, cmd, HASH_INITIAL_VALUE,
                          "Standard.decal", pipelineDesc);
  m_program->bindBindlessDescriptorSet(
      cmd, &mpGraphics->globalset->m_bindlessSet, 0);

  std::array<RIProgram::DescriptorBinding, 8> bindings = {
      *frameBinding,
      RIProgram::DescriptorBinding(
          "standardColorInput",
          RIDescriptor::sampledImage(&mpGraphics->device, colorInput)),
      RIProgram::DescriptorBinding(
          "standardPositionInput",
          RIDescriptor::sampledImage(&mpGraphics->device, positionInput)),
      RIProgram::DescriptorBinding(
          "standardNormalInput",
          RIDescriptor::sampledImage(&mpGraphics->device, normalInput)),
      RIProgram::DescriptorBinding(
          "standardShadingNormalInput",
          RIDescriptor::sampledImage(&mpGraphics->device, shadingNormalInput)),
      RIProgram::DescriptorBinding(
          "standardSurfaceInput",
          RIDescriptor::sampledImage(&mpGraphics->device, surfaceInput)),
      RIProgram::DescriptorBinding(
          "gDecals", RIDescriptor::storageBuffer(
                         &mpGraphics->device, world->GetDecalBuffer(), 0,
                         std::max<uint64_t>(1, world->GetDecalCount()) *
                             kGpuDecalByteSize)),
      RIProgram::DescriptorBinding(
          "gObjectDecalIndices",
          RIDescriptor::storageBuffer(
              &mpGraphics->device, world->GetDecalObjectIndexBuffer(), 0,
              std::max<size_t>(1, world->GetDecalObjectIndices().size()) *
                  sizeof(uint32_t)))};
  m_program->bindDescriptors(&mpGraphics->device, cmd, frameIndex,
                             bindings.data(), bindings.size());
  RIViewport viewport;
  viewport.x = 0;
  viewport.y = (float)height;
  viewport.width = (float)width;
  viewport.height = -(float)height;
  viewport.depthMin = 0;
  viewport.depthMax = 1;
  RIRect scissor;
  scissor.x = 0;
  scissor.y = 0;
  scissor.width = (int16_t)width;
  scissor.height = (int16_t)height;
  cmd->setViewport(&mpGraphics->device, viewport);
  cmd->setScissor(&mpGraphics->device, scissor);
  cmd->draw(&mpGraphics->device, 3, 1, 0, 0);
  cmd->vk_d3d12_endRendering(&mpGraphics->device);
  cmd->mtl_endRecording(&mpGraphics->device);
  return true;
}
} // namespace hpl
