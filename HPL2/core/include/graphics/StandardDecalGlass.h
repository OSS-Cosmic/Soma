#pragma once

#include "graphics/DecalPipelineDesc.h"
#include "graphics/Graphics.h"
#include "graphics/Material.h"
#include "graphics/RICommand.h"
#include "graphics/RIProgram.h"
#include "graphics/Renderable.h"
#include "graphics/StandardMeshDecalStreams.h"
#include "graphics/VertexBuffer.h"
#include "graphics/WorldLightBindings.h"
#include "resources/Resources.h"
#include "scene/Decal.h"
#include "scene/World.h"

#include <array>
#include <cstdint>
#include <span>
#include <variant>
#include <vector>

namespace hpl {

// Type="Decal" world decals on translucent receivers, drawn into the mesh-decal
// accumulators before lighting (see Decal/DecalGlass.3d.slang). Shared by the
// Standard and Hybrid renderers.

struct DecalGlassDraw {
  cVertexBuffer *vb;
  uint32_t slot;
};

inline uint32_t PackDecalList(const iRenderable &object) {
  return (uint32_t(object.GetDecalListOffset()) << 8) |
         (uint32_t(object.GetDecalListCount()) & 0xffu);
}

// Whether `object` is a translucent receiver with a Type="Decal" decal on it.
inline bool IsDecalGlassReceiver(iRenderable *object, const cWorld &world) {
  if (!object || object->GetRenderType() != eRenderableType_SubMesh ||
      object->GetDecalListCount() <= 0 || !object->GetVertexBuffer() ||
      object->GetVertexBuffer()->GetIndexNum() <= 0)
    return false;
  cMaterial *material = object->GetMaterial();
  if (!material || material->GetMaterialID() != MaterialID::Translucent)
    return false;
  const auto &indices = world.GetDecalObjectIndices();
  const auto &decals = world.GetDecals();
  const size_t begin = static_cast<size_t>(object->GetDecalListOffset());
  const size_t end = begin + static_cast<size_t>(object->GetDecalListCount());
  for (size_t i = begin; i < end && i < indices.size(); ++i) {
    cDecal *decal = indices[i] < decals.size() ? decals[indices[i]] : nullptr;
    cMaterial *decalMaterial = decal ? decal->GetMaterial() : nullptr;
    if (decalMaterial && std::get_if<MaterialDecal>(&decalMaterial->Data()))
      return true;
  }
  return false;
}

inline bool LoadDecalGlassProgram(cGraphics *graphics, cResources *resources,
                                  std::span<const RIBindlessLayout> external,
                                  RIProgram &program) {
  auto vert = RIProgram::loadShaderStage(resources->GetFileSearcher(),
                                         "DecalGlass.3d", "vsMain");
  auto frag = RIProgram::loadShaderStage(resources->GetFileSearcher(),
                                         "DecalGlass.3d", "psMain");
  if (vert.empty() || frag.empty())
    return false;
  std::array<RIProgram::ModuleStage, 2> stages = {
      RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_VERTEX, vert, "vsMain"},
      RIProgram::ModuleStage{RIProgram::PROGRAM_STAGE_FRAGMENT, frag, "psMain"}};
  program.initialize(&graphics->device, stages, external, "decalGlass");
  return true;
}

// Both accumulators must be in RENDER_TARGET and the depth buffer in a
// read-only depth state. `clear*` starts that accumulator from its identity;
// otherwise the pass blends over what mesh decals left there.
inline void RecordDecalGlass(cGraphics *graphics, RICmd *cmd, RIProgram &program,
                             cWorld *world,
                             const RIProgram::DescriptorBinding &frameBinding,
                             const RITextureView &mulView, bool clearMul,
                             const RITextureView &addView, bool clearAdd,
                             const RITextureView &depthView, uint32_t width,
                             uint32_t height,
                             std::span<const DecalGlassDraw> draws) {
  std::array<RIRenderingAttachment, 2> colors = {};
  colors[0].view = mulView;
  colors[0].loadOp =
      clearMul ? RI_ATTACHMENT_LOAD_OP_CLEAR : RI_ATTACHMENT_LOAD_OP_LOAD;
  colors[1].view = addView;
  colors[1].loadOp =
      clearAdd ? RI_ATTACHMENT_LOAD_OP_CLEAR : RI_ATTACHMENT_LOAD_OP_LOAD;
  for (int c = 0; c < 4; ++c) {
    colors[0].clearValue.color[c] = 1.0f;
    colors[1].clearValue.color[c] = 0.0f;
  }
  for (auto &color : colors)
    color.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
  RIRenderingAttachment depth = {};
  depth.view = depthView;
  depth.loadOp = RI_ATTACHMENT_LOAD_OP_LOAD;
  depth.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
  depth.readOnly = true;
  RIBeginRenderingDesc begin = {};
  begin.renderArea.width = static_cast<int16_t>(width);
  begin.renderArea.height = static_cast<int16_t>(height);
  begin.colorCount = static_cast<uint32_t>(colors.size());
  begin.colors = colors.data();
  begin.depthStencil = &depth;
  cmd->vk_d3d12_beginRendering(&graphics->device, begin);
  cmd->mtl_beginRecording(&graphics->device, begin);
  RIViewport viewport = {};
  viewport.y = static_cast<float>(height);
  viewport.width = static_cast<float>(width);
  viewport.height = -static_cast<float>(height);
  viewport.depthMax = 1.0f;
  RIRect scissor = {};
  scissor.width = static_cast<int16_t>(width);
  scissor.height = static_cast<int16_t>(height);
  cmd->setViewport(&graphics->device, viewport);
  cmd->setScissor(&graphics->device, scissor);
  program.bindBindlessDescriptorSet(cmd, &graphics->globalset->m_bindlessSet, 0);
  std::vector<RIProgram::DescriptorBinding> bindings = {frameBinding};
  AppendWorldLightBindings(bindings, world);
  program.bindDescriptors(&graphics->device, cmd, graphics->frameIndex,
                          bindings.data(), bindings.size());
  for (const DecalGlassDraw &draw : draws) {
    uint32_t presentMask = 0;
    if (!BindMeshDecalStreams(cmd, graphics, draw.vb, &presentMask))
      continue;
    program.bindPipeline(&graphics->device, cmd, HASH_INITIAL_VALUE,
                         "decalGlass",
                         MakeDecalGlassPipelineDesc(cGraphics::PogoColorFormat,
                                                    cGraphics::DepthFormat,
                                                    presentMask));
    cmd->drawIndexed(&graphics->device,
                     static_cast<uint32_t>(draw.vb->GetIndexNum()), 1u, 0u, 0,
                     draw.slot);
  }
  cmd->vk_d3d12_endRendering(&graphics->device);
  cmd->mtl_endRecording(&graphics->device);
}

} // namespace hpl
