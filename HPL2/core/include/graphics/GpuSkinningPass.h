#pragma once

#include "graphics/RIProgram.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hpl {

class cGraphics;
class cResources;
class cWorld;
class cMeshEntity;
class cSubMeshEntity;
class cSubMesh;

// Compute linear-blend skinning (Standard.skin.cs).
//
// Replaces the per-vertex CPU loop in cSubMeshEntity::UpdateGraphicsForFrame.
// Once per world per frame, cWorld::PrepareFrame hands the pass its mesh
// entities; for every visible skinned one whose bone matrices changed since
// its last dispatch, the CPU computes the matrices (cMeshEntity::
// UpdateGraphicsForFrame), uploads them, and the pass records one dispatch per
// submesh that writes Position / Normal / Texture1Tangent of the entity's own
// vertex-buffer copy on the GPU. The copy's CPU shadow data stays at the bind
// pose; cVertexBuffer::MarkGpuWritten bumps its generation so the BLAS refits.
//
// Recorded into blasSubmit when acceleration structures are enabled, so the
// skin lands before this frame's BLAS refit (cWorld::BuildTlas), otherwise
// into primary ahead of every viewport.
//
// Owned by cGraphics (like gpuParticles). HPL_CPU_SKINNING=1 forces the legacy
// CPU path, as does a shader that fails to load.
class cGpuSkinningPass {
public:
  cGpuSkinningPass(cGraphics *apGraphics, cResources *apResources);
  ~cGpuSkinningPass();

  cGpuSkinningPass(const cGpuSkinningPass &) = delete;
  cGpuSkinningPass &operator=(const cGpuSkinningPass &) = delete;

  // True when skinning runs on the GPU this frame. cSubMeshEntity checks this
  // to skip its CPU loop. Settles on the first Run (lazy shader load).
  bool IsActive() const { return m_enabled && m_program != nullptr; }

  // Drops the program; the next Run reloads it (shader hot-reload).
  void DestroyData();

  // Skins every visible, animated skinned mesh entity in the world.
  void Run(cWorld *apWorld, float afFrameTime);

private:
  bool EnsureLoaded();
  void SkinMeshEntity(struct RICmd *apCmd, cMeshEntity *apMesh,
                      float afFrameTime, bool &abBarrierIssued);
  RIBuffer *EnsureInfluenceBuffer(cSubMesh *apSubMesh, uint32_t alVtxNum);
  RIBuffer *UploadBones(cMeshEntity *apMesh);

  cGraphics *mpGraphics = nullptr;
  cResources *mpResources = nullptr;
  std::shared_ptr<RIProgram> m_program;
  bool m_enabled = true;
  bool m_loadFailed = false;
  std::vector<float> m_boneScratch;
  uint32_t m_dispatchCount = 0;
};

} // namespace hpl
