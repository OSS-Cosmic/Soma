/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 */

#ifndef HPL_RENDERER_STANDARD_H
#define HPL_RENDERER_STANDARD_H

#include "graphics/Renderer.h"
#include "graphics/RenderList.h"
#include "graphics/RIProgram.h"
#include "graphics/RISegmentAlloc.h"
#include "graphics/RISharedPointer.h"
#include "graphics/RITypes.h"
#include "graphics/StandardLightData.h"
#include "graphics/StandardParticlePass.h"
#include "graphics/StandardHiZPass.h"
#include "graphics/StandardRadianceCascades.h"
#include "graphics/StandardShadowCullPass.h"
#include "graphics/StandardHaloPass.h"
#include "graphics/StandardWaterPass.h"
#include "graphics/VisibilityWatch.h"
#include <memory>
#include <unordered_map>
#include <vector>

namespace hpl {
class cStandardEnvironmentPass;
class cStandardDecalPass;
class cStandardTranslucentPass;
class cStandardAmbientOcclusionPass;
class cStandardDepthOfFieldPass;
class cVertexBuffer;

// Independent opaque raster backend. It records a packed TriangleHit target
// when available and always keeps a conventional interpolated material path
// available for devices/tools that force it.
class cStandardRenderer : public iRenderer {
public:
  cStandardRenderer(cGraphics *apGraphics, cResources *apResources);
  ~cStandardRenderer() override;

  bool LoadData() override;
  void DestroyData() override;

  void Draw(cGraphics::FrameContext *cntx, cViewport *viewport,
            float afFrameTime, cFrustum *apFrustum, cWorld *apWorld,
            cRenderSettings *apSettings) override;

  // Global scale on the opaque resolve's specular (lights' highlights and RC
  // indirect specular). 1 = as authored; per-light amounts still apply.
  void SetSpecularIntensity(float intensity) { m_specularIntensity = intensity; }
  float GetSpecularIntensity() const { return m_specularIntensity; }

private:
  // Allocate / hand back every GPU cull buffer. Creation is idempotent so the
  // constructor and a post-DestroyData LoadData share one path.
  void CreateCullBuffers();
  void DisposeCullBuffers();
  // Seeds the device-local visibility buffer to "nothing visible" through the
  // uploader. The RI layer has no fillBuffer, so this is a staged copy.
  void ZeroCullVisibility();
  cRenderList2 m_rendererList;
  struct SolidDraw {
    iRenderable *object;
    cVertexBuffer *vertices;
    cMaterial *material;
    uint32_t materialId;
  };
  std::vector<SolidDraw> m_solidDraws;
  // The GPU only reads these ring entries. Keep a CPU copy to avoid
  // reading write-combined memory when checking for unchanged records.
  std::vector<StandardCullCandidate> m_cameraCandidateMirror;
  RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS> m_indirectSegment;
  StagedIndirectBuffer m_indirectDrawBuffer;
  // Set once per (re)create: true until each staged buffer has been copied at
  // least once, so the first Flush transitions from UNDEFINED rather than
  // claiming a draw left it in INDIRECT_ARGUMENT.
  bool m_indirectDrawFirstUse = true;
  bool m_translucentCommandFirstUse = true;
  // Shared camera and translucent occlusion cull inputs.
  RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS> m_occlusionCullTileSegment;
  struct RIBuffer m_occlusionCullTileBuffer = {};
  RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS> m_occlusionCullGroupSegment;
  struct RIBuffer m_occlusionCullGroupBuffer = {};
  // Required by the shared culling shader layout.
  RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS> m_cullDrawCountSegment;
  struct RIBuffer m_cullDrawCountBuffer = {};
  // Camera occlusion parameters, one record per tile that occlusion-tests.
  RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS> m_cullCameraSegment;
  struct RIBuffer m_cullCameraBuffer = {};
  // Translucent occlusion cull. Commands get their own ring because their slot
  // is VkDrawIndexedIndirectCommand sized for indexed and non-indexed draws
  // alike, which the opaque command ring cannot express.
  RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS> m_translucentCommandSegment;
  StagedIndirectBuffer m_translucentCommandBuffer;
  RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS> m_translucentCandidateSegment;
  struct RIBuffer m_translucentCandidateBuffer = {};
  // Opaque two-phase camera cull. The candidate ring is per frame; the
  // visibility table deliberately is NOT -- phase 1 of this frame reads what
  // phase 2 of the last one wrote.
  RISegmentAlloc<RI_NUMBER_FRAME_SEGMENTS> m_cameraCandidateSegment;
  struct RIBuffer m_cameraCandidateBuffer = {};
  struct RIBuffer m_cullVisibilityBuffer = {};
  // Read back for iRenderable::SetWatchVisibility: the instance count the
  // occlusion cull gave each draw command of the main view's watched objects.
  static constexpr uint32_t kMaxWatchedDraws = 16;
  struct WatchedCommand {
    uint64_t cookie;
    uint32_t word; // its instance count in the slot's buffer
  };
  struct VisibilityWatchSlot {
    struct RIBuffer buffer = {};
    uint64_t timeline = 0; // 0 = nothing to read
    uint64_t frame = 0;
    std::vector<WatchedCommand> commands;
    // The camera the cull used.
    cVector3f origin = 0;
    cVector3f forward = 0;
  };
  // A watched object's draw: where its instance count is, and its unique cookie.
  struct WatchedDraw {
    uint64_t byteOffset;
    uint64_t cookie;
  };
  void HarvestVisibilityWatch();
  VisibilityWatchSlot *CurrentWatchSlot(); // null without a buffer
  // Outside a render pass, with the culled commands in INDIRECT_ARGUMENT.
  void RecordVisibilityWatch(struct RIBuffer *commands, const std::vector<WatchedDraw> &draws);
  // The same for one range of 5-word translucent commands, in a single copy.
  void RecordTranslucentVisibility(uint32_t firstCommand, uint32_t count,
                                   const std::vector<WatchedCommand> &commands,
                                   cFrustum *frustum);
  VisibilityWatchSlot m_visibilityWatchSlots[RI_NUMBER_FRAMES_FLIGHT];
  cVisibilityWatchResults m_visibilityWatchResults;
  cVector3f m_visibilityWatchOrigin = 0;
  cVector3f m_visibilityWatchForward = 0;
  std::shared_ptr<RIProgram> m_visibility;
  std::shared_ptr<RIProgram> m_fallback;
  std::shared_ptr<RIProgram> m_reconstruct;
  std::shared_ptr<RIProgram> m_lighting;
  // Direct lighting alone uses the base program when RC is inactive.
  std::shared_ptr<RIProgram> m_lightingRc;
  // LightGridBuildPass.cs:binLights: bins local lights into
  // the camera-centred world grid the resolve walks instead of every light.
  std::shared_ptr<RIProgram> m_lightGrid;
  bool m_lightGridLoaded = false;
  // Type="Decal" meshes (Decal.vert/frag).
  std::shared_ptr<RIProgram> m_meshDecal;
  // Type="Decal" world decals on glass (StandardDecalGlass.h).
  std::shared_ptr<RIProgram> m_decalGlass;
  std::unique_ptr<cStandardEnvironmentPass> m_environment;
  std::unique_ptr<cStandardParticlePass> m_particles;
  std::unique_ptr<cStandardShadowCullPass> m_occlusionCull;
  std::unique_ptr<cStandardHiZPass> m_hiZ;
  std::unique_ptr<cStandardHaloPass> m_halo;
  std::unique_ptr<cStandardDecalPass> m_decals;
  std::unique_ptr<cStandardTranslucentPass> m_translucent;
  // Light level of AffectedByLightLevel translucents and particles.
  std::unique_ptr<class cStandardLightLevelProbes> m_lightLevelProbes;
  std::unique_ptr<cStandardWaterPass> m_water;
  std::unique_ptr<cStandardAmbientOcclusionPass> m_ambientOcclusion;
  std::unique_ptr<cStandardDepthOfFieldPass> m_depthOfField;
  bool m_depthOfFieldLoaded = false;
  // 1x1 "unoccluded" stand-in the resolve samples when AO did not run.
  RISharedPointer<RITexture> m_aoFallbackTexture;
  RISharedPointer<RITextureView> m_aoFallbackView;
  // Shadows and indirect diffuse from radiance cascades
  std::unique_ptr<cStandardRadianceCascades> m_radianceCascades;
  bool m_forceFallback = false;
  float m_specularIntensity = 1.0f;
  bool m_visibilityLoaded = false;
  bool m_fallbackLoaded = false;
  bool m_reconstructLoaded = false;
  bool m_lightingLoaded = false;
  bool m_meshDecalLoaded = false;
  bool m_meshDecalWarned = false;
  bool m_decalGlassLoaded = false;
  bool m_decalGlassWarned = false;
  bool m_hiZLoaded = false;
  bool m_ambientOcclusionLoaded = false;
  bool m_lightingRcLoaded = false;
  bool m_radianceCascadesLoaded = false;
};

} // namespace hpl

#endif // HPL_RENDERER_STANDARD_H
