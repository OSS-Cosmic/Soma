#pragma once

#include "graphics/GlobalManagedSets.h"
#include "graphics/Renderable.h"
#include "graphics/VertexBuffer.h"

namespace hpl {

// Both the ordinary submission and a resident mesh cache miss must build
// the same object data. AddObject resolved the matrix for this viewport,
// including null for world-space geometry such as ropes.
inline ObjectSubmitDesc BuildStandardObjectDesc(const iRenderable &object,
                                                 uint32_t materialId) {
  ObjectSubmitDesc desc;
  desc.modelMatrix = object.GetModelMatrixPtr();
  desc.materialId = materialId;
  desc.dissolveAmount = object.GetCoverageAmount();
  desc.illuminationAmount = object.GetIlluminationAmount();
  desc.colorMul = object.GetColorMul();
  desc.illumColor = object.GetIllumColor();
  desc.renderFlags = object.GetRenderFlags() | (object.IsStatic() ? kObjectFlagStatic : 0u);
  desc.decalList = (uint32_t(object.GetDecalListOffset()) << 8) |
                   (uint32_t(object.GetDecalListCount()) & 0xffu);
  object.GetInstanceDraw(desc.instances);
  return desc;
}

// The first submission owns curModelMat even when a later draw in the
// same frame publishes a different transform. Both must settle before reuse.
inline bool OpaqueMotionSettled(const GlobalManagedSets::ObjectSlotState &state) {
  return std::memcmp(state.prevModelMat, state.curModelMat, sizeof(state.curModelMat)) == 0 &&
         std::memcmp(state.lastPayload.modelMat, state.curModelMat, sizeof(state.curModelMat)) == 0;
}

inline bool CanReuseOpaqueMesh(const GlobalManagedSets::ObjectSlotState &state,
                               iRenderable &mesh, cVertexBuffer &vb, uint32_t materialId) {
  return state.meshReusable && state.transformRevision == mesh.GetTransformUpdateCount() &&
         state.drawRevision == mesh.GetDrawRevision() && state.meshMaterial == materialId &&
         state.vertexBuffer == &vb && state.onDestroy.IsConnected() &&
         state.streamVersion == vb.StreamAllocationVersion() &&
         state.indexCount == static_cast<uint32_t>(vb.GetIndexNum());
}

} // namespace hpl
