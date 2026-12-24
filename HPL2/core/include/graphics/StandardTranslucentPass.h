#pragma once

#include "graphics/RIProgram.h"
#include "graphics/StandardShadowCullPass.h"
#include "graphics/TranslucentMeshPipelineDesc.h"
#include "graphics/Graphics.h"
#include "scene/Viewport.h"
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace hpl {
class cGraphics;
class cResources;
class cWorld;
class cFrustum;
class cViewport;
class iRenderable;
class cFogArea;

// Pixel rectangle, half-open: [x0,x1) x [y0,y1). Empty when x0 >= x1.
struct TranslucentPixelRect {
  int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  bool empty() const { return x0 >= x1 || y0 >= y1; }
  void unite(const TranslucentPixelRect &o) {
    if (o.empty())
      return;
    if (empty()) {
      *this = o;
      return;
    }
    x0 = x0 < o.x0 ? x0 : o.x0;
    y0 = y0 < o.y0 ? y0 : o.y0;
    x1 = x1 > o.x1 ? x1 : o.x1;
    y1 = y1 > o.y1 ? y1 : o.y1;
  }
};

// Forward-only, RT-free mesh translucency for the Standard renderer.  The
// caller owns the frame/light bindings and the viewport targets; this keeps
// the pass composable with alternate Standard composites.
class cStandardTranslucentPass {
public:
  // GPU occlusion cull for this Draw. Entirely optional: with `pass` null, or
  // a reservation too small for the draws this call turns out to need, the
  // pass records ordinary draws exactly as it did before.
  //
  // The caller reserves the ranges because it owns the rings; it sizes them to
  // the worst case (TWO commands per renderable -- the base draw plus the
  // cube-map reflection draw) since only this pass knows how many draws each
  // item really produces.
  //
  // Commands are 5-word slots, the size of VkDrawIndexedIndirectCommand, for
  // indexed and non-indexed draws alike. Each draw is its own
  // drawIndirect/drawIndexedIndirect with drawCount 1, so the slot stride is
  // never read by Vulkan -- only the offset is -- and a uniform stride keeps
  // the word arithmetic the kernel does trivial.
  struct OcclusionCull {
    cStandardShadowCullPass *pass = nullptr;
    cStandardShadowCullPass::Buffers buffers{};
    // Absolute element indices handed out by the caller's ring allocators.
    uint32_t candidateBase = 0;
    uint32_t commandBase = 0;   // in 5-word slots
    uint32_t capacity = 0;      // slots and candidates available
    uint32_t tileBase = 0;      // absolute index of the tile record
    uint32_t groupBase = 0;
    uint32_t groupCapacity = 0;
    // Host-mapped writable pointers into those same rings.
    StandardCullCandidate *candidateSlots = nullptr;
    uint32_t *commandWords = nullptr;   // 5 per slot, starting at commandBase
    StandardCullTile *tileSlot = nullptr;
    StandardCullGroup *groupSlots = nullptr;
    // Called once the pass has written every command word and before the cull
    // dispatch reads them, with the byte range touched relative to the command
    // buffer's start. The owner uses it to copy host staging into the
    // device-local command buffer on backends that cannot map a UAV; it is
    // unset (and unnecessary) where `commandWords` points at the buffer the
    // kernel reads directly.
    std::function<void(uint64_t byteOffset, uint64_t byteSize)> flushCommands;
    bool IsUsable() const {
      return pass != nullptr && capacity > 0 && candidateSlots != nullptr &&
             commandWords != nullptr && tileSlot != nullptr &&
             groupSlots != nullptr;
    }
  };

  // Everything the pass used to read straight off StandardViewportState.
  // The main viewport builds one of these through the compatibility overload
  // below; the planar water reflection builds one pointing at its own
  // half-resolution targets.
  struct Targets {
    RITexture *color = nullptr;                    // enters/leaves SHADER_RESOURCE
    RITextureView *colorAttachmentView = nullptr;
    RITexture *depth = nullptr;                    // enters/leaves SHADER_RESOURCE
    RITextureView *depthAttachmentView = nullptr;  // bound read-only
    RITextureView *depthSampleView = nullptr;      // sceneDepthInput
    // Refraction source. Null disables refraction for this Draw: materials
    // fall back to their authored blend instead of the shader-side compose.
    RITexture *sceneCopy = nullptr;
    RITextureView *sceneCopyView = nullptr;
    bool *sceneCopyInitialized = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    // Degenerate (zero width or height) means the full target.
    RIRect scissor{};
    // Half-space the fragment shader keeps, dot(n,p) + d >= 0. A zero normal
    // disables the test, which is what the main viewport passes.
    cPlanef clipPlane{};
    // Depth of field split: a positive scale draws only the part beyond
    // focusEnd (before the blur), a negative one the rest (after it). Zero
    // draws everything, which is what the reflection passes.
    float focusEnd = 0;
    float focusScale = 0;
    // Folded into the object-slot cookie, and it MUST differ per view context:
    // the same renderable submitted from two views carries two different model
    // matrices and would otherwise share a slot.
    hash_t slotSalt = 0;
  };

  struct DrawItem {
    iRenderable *object = nullptr;
    class cMaterial *material = nullptr;
    uint32_t materialId = 0;
    uint32_t slot = 0;
    bool refractive = false;
    // cStandardLightLevelProbes index, or one of its kNoSensor / kPending.
    uint32_t lightProbeIndex = 0;
    // Command slot claimed by the cull; kNoCommand draws directly.
    uint32_t commandSlot = UINT32_MAX;
    bool indexed = false;
    // Pixels this item can write; rectValid false means "assume all of them".
    TranslucentPixelRect rect;
    bool rectValid = false;
  };
  static constexpr uint32_t kNoCommand = UINT32_MAX;

  // One sorted run of translucent meshes, submitted and cull-ready, waiting
  // to be recorded. Lets the renderer do every run's CPU submission and cull
  // before it opens a rendering scope, then record all runs (and the particle
  // runs between them) inside one scope.
  struct Prepared {
    Targets targets;
    std::vector<DrawItem> items;
    OcclusionCull cull;
    uint32_t commandCount = 0;
    uint32_t groupCount = 0;
    bool cullWritten = false;    // command words + candidates written
    bool cullDispatched = false; // kernel recorded; draws go indirect
  };

  cStandardTranslucentPass(cGraphics *, cResources *);
  ~cStandardTranslucentPass();
  bool LoadData();
  void DestroyData();
  // Inputs are already sorted by the caller. On success, target and depth
  // leave this pass shader-readable; on validation/submission failure no
  // attachment transitions are recorded.
  bool Draw(cGraphics::FrameContext *, const Targets &,
            std::span<iRenderable *>, cFrustum *, cWorld *,
            RIProgram::DescriptorBinding *frameBinding,
            RIProgram::DescriptorBinding *fogBinding,
            const OcclusionCull *cull = nullptr);
  // The main viewport's targets, from its state. False when incomplete.
  static bool MakeTargets(cViewport::StandardViewportState *, uint32_t imageIndex,
                          Targets &out);
  // Split form of Draw. Prepare: filter, upload, submit objects and write the
  // cull commands; records nothing inside a rendering scope (it may record
  // uploads and the scene copy's first layout change). The caller then
  // publishes the global set (GlobalManagedSets::flushMirrors) and calls Cull,
  // both outside any rendering scope.
  bool Prepare(cGraphics::FrameContext *, const Targets &,
               std::span<iRenderable *>, cFrustum *, cWorld *,
               const OcclusionCull *cull, Prepared &out);
  void Cull(Prepared &);
  // Records the draws into a rendering scope on targets.color/depth that is
  // already open, with the target in RENDER_TARGET_READ and depth in
  // DEPTH_READ|SHADER_RESOURCE, and leaves it open. A refractive draw closes
  // it with `endScope`, refreshes the scene copy and reopens it with
  // `beginScope`.
  bool Record(Prepared &, cWorld *, RIProgram::DescriptorBinding *frameBinding,
              RIProgram::DescriptorBinding *fogBinding,
              const std::function<void()> &beginScope,
              const std::function<void()> &endScope);
  // Main-viewport call shape, unchanged for existing callers.
  bool Draw(cGraphics::FrameContext *, cViewport::StandardViewportState *,
            uint32_t imageIndex, std::span<iRenderable *>, cFrustum *, cWorld *,
            RIProgram::DescriptorBinding *, RIProgram::DescriptorBinding *,
            const OcclusionCull *cull = nullptr);
  // Borrowed from the renderer: lit translucents add its indirect diffuse.
  // Null leaves them direct-lit only. Its sampling bindings are required by
  // the shader, so the renderer only hands over a loaded instance.
  void SetIndirectLighting(struct StandardRadianceCascadeTargets *gi) { m_rcTargets = gi; }
  // Borrowed from the renderer: the light level of AffectedByLightLevel
  // materials. Null draws them at full level.
  void SetLightLevelProbes(class cStandardLightLevelProbes *probes) { m_lightLevelProbes = probes; }
  // Set each frame by the renderer: true when LightGridBuildPass filled the
  // world light grid, so lit translucents walk only the lights of their cell
  // instead of every light in the world.
  void SetLightGridBuilt(bool built) { m_lightGridBuilt = built; }
private:
  bool BuildBindings(const Targets &, cWorld *,
                     RIProgram::DescriptorBinding *frameBinding,
                     RIProgram::DescriptorBinding *fogBinding,
                     std::vector<RIProgram::DescriptorBinding> &out);
  bool m_lightGridBuilt = false;
  struct StandardRadianceCascadeTargets *m_rcTargets = nullptr;
  class cStandardLightLevelProbes *m_lightLevelProbes = nullptr;
  cGraphics *mpGraphics;
  cResources *mpResources;
  std::shared_ptr<RIProgram> m_program;
  bool m_loaded = false;
};
}
