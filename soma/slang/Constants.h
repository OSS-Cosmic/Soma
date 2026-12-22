#pragma once

#include "HostDefinitions.h"

// Shared host/shader constants: bindless descriptor-set binding numbers, pool
// capacities, material/blend flag bits, and the renderer's tuning knobs
// (light grid, direct-lighting denoiser, path tracer, water).
// (Moved out of SceneTypes.slang.)

// -----------------------------------------------------------------------------
// Standard-BSDF diffuse lobe (Falcor BSDFConfig.slangh analogue). Selects the
// demodulated diffuse weight evaluated by Brdf.slang's diffuseLobeWeight():
//   Lambert   — flat 1 (the old look, modulo the now-explicit 1/π)
//   Disney    — Burley 2012 retro-reflection (fd90 = 0.5 + 2·LdotH²·rough)
//   Frostbite — Disney + Lagarde energy renormalization (Falcor's default)
// Pure preprocessor defines, so they live OUTSIDE the shared-const guard
// below: Brdf.slang's raw #include must see them (an undefined kDiffuseBrdf
// would silently #if-select Lambert).
// -----------------------------------------------------------------------------
#define kDiffuseBrdfLambert   0
#define kDiffuseBrdfDisney    1
#define kDiffuseBrdfFrostbite 2
#ifndef kDiffuseBrdf
#define kDiffuseBrdf kDiffuseBrdfFrostbite 
#endif

// The typed constants below are emitted in:
//   - every C++ TU (`static const` at namespace scope = internal linkage, no ODR worry), and
//   - exactly one Slang module: SceneTypes, gated by HPL_DEFINE_SHARED_CONSTS.
// Other Slang modules access them via `import SceneTypes` rather than
// re-emitting copies, which would collide at import sites that pull in
// both SceneTypes and (e.g.) Bindless.resource.
#if defined(__cplusplus) || defined(HPL_DEFINE_SHARED_CONSTS)

HOST_NAMESPACE_BEGIN

// -----------------------------------------------------------------------------
// Engine-owned bindless descriptor set (set 0). Slang accepts a `static const
// uint` reference inside `[vk::binding(N, 0)]` so these can live as typed
// constants rather than preprocessor macros — same name lookup on the C++
// side when populating VkDescriptorSetLayoutBinding.
// -----------------------------------------------------------------------------
SHARED_CONST uint kBindingTextures2D                 = 0u;
SHARED_CONST uint kBindingTexturesCube               = 1u;
SHARED_CONST uint kBindingTextures2DArray           = 2u;  // Texture2DArray[] — animated images (one slot, frame = layer)
// DXIL geometry pull table. Vulkan uses the same logical stream handles as
// buffer device addresses; D3D12 uses the registered raw-SRV descriptor index.
SHARED_CONST uint kBindingGeometryBuffers            = 4u;
SHARED_CONST uint kGeometryBufferCapacity            = 32768u;
// Bindings 3..8 were the gOpaque*Handles BDA arrays, folded into UniformObject.
// Slot 3 is reused for the animated-texture record table; slot 4 is the HLSL
// geometry ByteAddressBuffer[] stream boundary; 5..8 stay free.
SHARED_CONST uint kBindingAnimTex                    = 3u;  // StructuredBuffer<AnimTexRec> — per-2D-array-slot animation params
SHARED_CONST uint kBindingMaterialSampler            = 9u;
// Slots 10..19 held the retired surfel-cache SSBOs (counter, surfel, geometry,
// valid, dirty, free, recycle, rayResult, cellInfo, cellToSurfel) and are free.
// Numbering of the survivors is unchanged.
SHARED_CONST uint kBindingSceneObjects               = 20u;  // UniformObject[]
SHARED_CONST uint kBindingMaterials                  = 21u;  // MaterialDataBlob[] flat material table
// Slots 22/23 (formerly kBindingPointLights / kBindingAreaLights on set 0) and
// 29 (kBindingSpotLights) / 42 (kBindingFogAreas) are now free — the per-world
// light/fog SSBOs moved to the dedicated per-world set kWorldSet. See
// kBindingWorld* below.
// 24/25/26 were the translucent/water/decal typed material SSBOs — folded into
// the single MaterialDataBlob table, leaving these slots free.
// Slots 27/28 held the retired surfel ref-counter / per-cell reservation SSBOs
// and are free.
SHARED_CONST uint kBindingPackedHitInfo             = 31u;  // RGBA32UI storage image
// Slots 33/34/35 held the retired surfel depth atlas (storage image / sampled
// image / its sampler) and 37 its SurfelBounds cull record — all free.
SHARED_CONST uint kBindingTlas                        = 36u;  // RaytracingAccelerationStructure
SHARED_CONST uint kBindingBindlessSlotGeneration      = 38u;  // per object slot: reuse generation (kObjectSlotCapacity)
// Slot 39 held the retired per-surfel captured anchor generation and is free.
SHARED_CONST uint kBindingLightGridCount              = 40u;  // RWStructuredBuffer<uint> (kLightGridCellCount) — world-space light grid
SHARED_CONST uint kBindingLightGridList               = 41u;  // RWStructuredBuffer<uint> (kLightGridCellCount * kLightsPerCellMax)
SHARED_CONST uint kBindingLightGridWeight             = 45u;  // RWStructuredBuffer<float> (kLightGridCellCount * kLightsPerCellMax) — per-cell sampling CDF, parallel to the list
// Slot 42 (formerly kBindingFogAreas on set 0) is now free — fog moved to kWorldSet.
// Slots 43/44 were the refracted / reflected per-bounce V-buffers; nothing
// binds or declares them any more (water refraction clobbers gPackedHitInfo
// like glass, water reflection moved to the raster water pass).
SHARED_CONST uint kBindingPackedRefractionHitInfo     = 43u;  // RGBA32UI storage image — unused
SHARED_CONST uint kBindingPackedReflectionHitInfo     = 44u;  // RGBA32UI storage image — unused
// Slot 45 (formerly kBindingAttenuationLut, the light falloff LUT) is now the
// light-grid sampling CDF — see kBindingLightGridWeight above. Lighting itself
// stays fully analytic (windowed inverse-square radial + smoothstep spot cone).
// Slots 46/47 (formerly kBindingDecals / kBindingObjectDecalIndices on set 0)
// are now free — decal data moved to the per-world set kWorldSet, baked
// static by cWorld::Compile. See kBindingWorldDecals below.
SHARED_CONST uint kBindingDissolveMap                 = 48u;  // immutable core_dissolve noise (128px), UV-sampled by the shared alphaTest dissolve fade
// set 1: depth-aspect SRV of the scene depth buffer (opaque geometry), bound
// per-frame by the particle pass for the soft-particle depth fade. Reflected
// per-program (like gPerFrame / the other set-1 images), not a fixed layout.
SHARED_CONST uint kBindingSceneDepth                  = 49u;  // Texture2D<float> scene depth (soft particles)

// Per-world light/fog SSBOs. These are cWorld-owned persistent per-world buffers,
// so they ride their OWN dedicated set (kWorldSet = 3, otherwise unused) rather
// than the engine-global bindless set 0. Every pass that reads lights/fog binds
// this set via RIProgram::bindDescriptors (program-managed + cached: the same
// world buffers hash to a cache hit, so the descriptor set is written once and
// reused until a re-bake swaps a buffer). Counts still come from SceneConstants
// on set 1. cWorld just uploads buffer CONTENTS each frame; it no longer writes
// any descriptor set.
SHARED_CONST uint kWorldSet                           = 3u;
SHARED_CONST uint kBindingWorldPointLights            = 0u;  // RWStructuredBuffer<PointLight>
SHARED_CONST uint kBindingWorldSpotLights             = 1u;  // RWStructuredBuffer<SpotLight>
SHARED_CONST uint kBindingWorldAreaLights             = 2u;  // RWStructuredBuffer<RectLight>
SHARED_CONST uint kBindingWorldFogAreas               = 3u;  // RWStructuredBuffer<FogAreaParams>
SHARED_CONST uint kBindingWorldDirectionalLights      = 4u;  // RWStructuredBuffer<DirectionalLight>
// Static decals baked by cWorld::Compile. On the world set so every pass that
// shades a surface (Standard decal pass, and every Hybrid pass through
// prepareDiffuseShading) can query the receiver's decals.
SHARED_CONST uint kBindingWorldDecals                 = 5u;  // StructuredBuffer<GpuDecal>  — baked OOB decals
SHARED_CONST uint kBindingWorldObjectDecalIndices     = 6u;  // StructuredBuffer<uint>      — flat per-object decal-index pool
// Light exclusion boxes (LightExclude areas), pooled per light: each light's
// excludeList packs (offset << 8) | count into this buffer. See LightExclude.h.
SHARED_CONST uint kBindingWorldLightExcludeBoxes      = 7u;  // StructuredBuffer<LightExcludeBox>
SHARED_CONST uint kLightExcludeShadow                 = 1u;  // the light's shadow rays ignore geometry in the box
SHARED_CONST uint kLightExcludeBounce                 = 2u;  // surfaces in the box get none of the light in GI bounce
SHARED_CONST uint kLightExcludeEmissivePatch          = 16u; // glowIndex is a primitive lookup, lobeIndex is its first triangle
SHARED_CONST uint kLightExcludeFixture                = 4u;  // the light's own fixture box, with its glass emission maps
SHARED_CONST uint kLightExcludeMaxPerLight            = 255u; // excludeList count is 8 bits

// -----------------------------------------------------------------------------
// Bindless pool capacities + sentinel.
//   kObjectSlotCapacity:  total scene-object slots the bindless allocator
//                         hands out (set 0, kBindingSceneObjects).
//   k{Texture,Material}SlotCapacity: upper bound on bindless textures /
//                         materials per frame; the host sizes
//                         m_diffuseBindless from kObjectSlotCapacity.
//   k{Point,Spot,Box}SlotLightCapacity: per-frame light SSBO sizing.
//   kInvalidTextureIndex: sentinel returned by the texture slot allocator
//                         when a slot is missing or the pool is exhausted.
// -----------------------------------------------------------------------------
SHARED_CONST uint kObjectSlotCapacity        = 32768u;  // 16384 * 2
SHARED_CONST uint kTextureSlotCapacity       = 16384u;
// Materials live in one flat table (gMaterials, kBindingMaterials) of fixed-size
// MaterialDataBlobs indexed directly by UniformObject.materialID — Falcor's
// MaterialSystem model. The blob's first 8 bytes are a MaterialHeader (type +
// materialConfig); shaders read the type to dispatch and reinterpret<T> the blob
// into the concrete material struct (DiffuseMaterial / TranslucentMaterial /
// WaterMaterial). Adding a material type only needs a new enum value + struct +
// IMaterial conformance — no new buffer/binding/range. kMaterialBlobUints must be
// >= the largest material struct in uints (TerrainMaterial is currently 101 →
// 404B; DiffuseMaterial is 36).
SHARED_CONST uint kMaterialCapacity          = 4096u;   // material table slot count
SHARED_CONST uint kMaterialBlobUints         = 104u;    // uint32s per blob (416B; >= largest material struct)
SHARED_CONST uint kPointSlotLightCapacity    = 256u;
SHARED_CONST uint kSpotSlotLightCapacity     = 256u;
SHARED_CONST uint kAreaSlotLightCapacity     = 64u;     // rectangular area lights (rarer than point/spot)
SHARED_CONST uint kFogAreaCapacity           = 32u;
SHARED_CONST uint kMaxDecals                  = 4096u;  // gDecals[] capacity (clustered OOB decals)
SHARED_CONST uint kInvalidTextureIndex       = 0xffffffffu;

// -----------------------------------------------------------------------------
// GPU-driven particles.
//   kGpuParticleCapacity: slots in the single persistent GpuParticle pool
//                         (gParticleState). Every live emitter owns a fixed
//                         contiguous slice of it sized by its authored
//                         MaxParticleNum. The shipped game's worst case is the
//                         sum of every .ps MaxParticleNum == 14,056, so this is
//                         ~4x oversized for custom stories.
//   kGpuEmitterCapacity:  live emitter INSTANCES in a frame (gParticleEmitters).
//   kGpuEmitterParamCapacity: distinct authored emitter DATAS
//                         (gParticleEmitterParams), one per <ParticleEmitter>
//                         element across every loaded .ps.
//   kGpuParticleGroupSize: sim/expand workgroup width. One thread per particle
//                         SLOT (not per live particle) so a thread can spawn
//                         into its own dead slot without an allocator.
// -----------------------------------------------------------------------------
SHARED_CONST uint kGpuParticleCapacity       = 65536u;  // 64 B each = 4 MB
SHARED_CONST uint kGpuEmitterCapacity        = 1024u;
SHARED_CONST uint kGpuEmitterParamCapacity   = 1024u;
SHARED_CONST uint kGpuParticleGroupSize      = 64u;

// Animated textures: each animated Image is one Texture2DArray (N frames = N
// layers) at a single bindless slot in gTextures2DArray[] (kBindingTextures2DArray).
// The slot id is stored in a material/gobo texture index with kAnimatedTextureBit
// set; the shader strips the bit, reads gAnimTex[slot] for {frameCount, frameTime,
// mode}, and samples layer = animFrame(gPerFrame.afT). Mode values match the host
// eTextureAnimMode enum (1 = Loop, 2 = Oscillate).
SHARED_CONST uint kTexture2DArrayCapacity    = 1024u;       // animated images are few
SHARED_CONST uint kAnimatedTextureBit        = 0x80000000u; // texture-index high bit ⇒ 2D-array slot
SHARED_CONST uint kAnimModeLoop              = 1u;
SHARED_CONST uint kAnimModeOscillate         = 2u;

// Metal (slangc -target metal -DMETAL) bindless set 0. Metal has no unbounded
// descriptor arrays, so bindless.slang declares set 0 as ONE argument buffer
// (`ParameterBlock<BindlessSet0> gBindless`) whose texture arrays have these
// fixed sizes. They equal the Vulkan descriptor counts GlobalManagedSets
// allocates for kBindingTextures2D / kBindingTexturesCube /
// kBindingTextures2DArray, so a bindless slot index is valid on every backend.
SHARED_CONST uint kMetalMaxTextures2D        = kTextureSlotCapacity;     // gBindless.textures2D[]
SHARED_CONST uint kMetalMaxTexturesCube      = kTextureSlotCapacity;     // gBindless.texturesCube[]
SHARED_CONST uint kMetalMaxTextures2DArray   = kTexture2DArrayCapacity;  // gBindless.textures2DArray[]

// -----------------------------------------------------------------------------
// TLAS instance-mask categories. Each TLAS instance picks one (or more) of
// these bits; each TraceRay / TraceRayInline passes a cull mask of the
// categories it wants to hit. instance.mask & ray.cullMask must be non-zero
// for a hit to be considered. Only refractive translucents (glass / water)
// carry kRayMaskTranslucent. The path tracer's scatter rays include it and
// dispatch on the material type: a translucent/water hit continues through a
// specular transmission lobe (PathTracer/Transmission.slang) instead of being
// shaded as a DiffuseMaterial, whose layout it does not share. Shadow and
// reflection queries still exclude it, so glass casts no shadow.
SHARED_CONST uint kRayMaskOpaque             = 0x01u;
SHARED_CONST uint kRayMaskTranslucent        = 0x02u;
// Shadow queries always use this bit. The TLAS applies allLightsCastShadows
// or the authored caster flag, excludes meshes with replacement hulls, and
// includes shadow-only hulls without exposing them to primary/GI/reflection rays.
SHARED_CONST uint kRayMaskShadow             = 0x04u;
// Analytic light emitters (sphere / capsule / rect): one procedural AABB
// instance per light (World.cpp BuildTlas), intersected exactly by the
// emitter intersection shader (PathTraceCommon.slang emitterIntersect). Only
// the path tracer and water reflection scatter rays include it; shadow and reflection queries do not, so lights never
// occlude anything.
SHARED_CONST uint kRayMaskEmitter           = 0x08u;
// What a light probe sees: the opaque / shadow instances without the models
// held in front of the camera (hands, tools). A held object's probe sits inside
// the grip, and all lights cast shadows by default, so the fingers would switch
// whole lights on and off as the player turns.
SHARED_CONST uint kRayMaskProbeOpaque       = 0x10u;
SHARED_CONST uint kRayMaskProbeShadow       = 0x20u;
SHARED_CONST uint kRayMaskAll                = 0xffu;
// Emitter instance custom index: (light type << shift) | slot (24 bits total).
SHARED_CONST uint kEmitterInstanceTypeShift = 22u;
// HitKind reported by the emitter intersection shader (triangles report 0xFE/0xFF).
SHARED_CONST uint kEmitterHitKind           = 1u;

// -----------------------------------------------------------------------------
// Material-config flag bits packed into DiffuseMaterial.materialConfig by the
// host (submitMaterial in GlobalManagedSets.cpp). Single source of
// truth shared with C++ via the SHARED_CONST macro — there is no separate
// enum on the host side; the host packs these directly.
// Shaders gate optional shading (e.g. the GGX specular lobe) on these; e.g.
// `(m.materialConfig & kMaterialFlagEnableSpecular) != 0u`.
// -----------------------------------------------------------------------------
SHARED_CONST uint kMaterialFlagEnableDiffuse            = 1u << 0;
SHARED_CONST uint kMaterialFlagEnableNormal             = 1u << 1;
SHARED_CONST uint kMaterialFlagEnableSpecular           = 1u << 2;
SHARED_CONST uint kMaterialFlagEnableAlpha              = 1u << 3;
SHARED_CONST uint kMaterialFlagEnableHeight             = 1u << 4;
SHARED_CONST uint kMaterialFlagEnableIllumination       = 1u << 5;
SHARED_CONST uint kMaterialFlagEnableCubeMap            = 1u << 6;
SHARED_CONST uint kMaterialFlagEnableDissolveAlpha      = 1u << 7;
SHARED_CONST uint kMaterialFlagEnableCubeMapAlpha       = 1u << 8;
SHARED_CONST uint kMaterialFlagIsHeightMapSingleChannel = 1u << 9;   // parallax samples .r vs .a
SHARED_CONST uint kMaterialFlagIsAlphaSingleChannel     = 1u << 10;
// The CubeMapAlpha mask (tex[7]) is a one-channel texture (SOMA ships most of
// them as 8-bit luminance DDS, uploaded as R8): the mask is in .r, not .a.
SHARED_CONST uint kMaterialFlagIsCubeMapAlphaSingleChannel = 1u << 30;
// Water surface — drives the V-buffer RT wave-animated refraction +
// reflection bounce and the GIRenderPass refraction swap (water also sets
// HasRefraction). Not a texture-presence flag; set host-side per MaterialID.
SHARED_CONST uint kMaterialFlagIsWater                  = 1u << 11;
// Translucent shaders also test dissolve flags. Keep this distinct from
// refraction normals so ordinary translucent halos do not dither their alpha.
SHARED_CONST uint kMaterialFlagUseDissolveFilter        = 1u << 12;
SHARED_CONST uint kMaterialFlagUseRefractionNormals     = 1u << 14;
SHARED_CONST uint kMaterialFlagUseRefractionEdgeCheck   = 1u << 15;
SHARED_CONST uint kMaterialFlagHasRefraction            = 1u << 16;
// Translucent "AffectedByLightLevel" material var: the shader dims the
// translucent/particle color by the surrounding light level. Ray-traced mesh
// draws use physical object probes; particles retain the analytic estimate.
SHARED_CONST uint kMaterialFlagAffectedByLightLevel     = 1u << 17;
SHARED_CONST uint kMaterialFlagDiffuseIsMask            = 1u << 18;
SHARED_CONST uint kMaterialFlagSmoothHalo               = 1u << 19;
SHARED_CONST uint kMaterialFlagLitDiffuse               = 1u << 20;
// Normal map (tex[1]) is two-channel BC5 (SOMA 'ATI2'/'BC5U'): texel holds Y in
// .r and X in .g, no Z. decodeNormalMap (NormalMap.slang) swizzles and rebuilds Z.
SHARED_CONST uint kMaterialFlagNormalMapBC5            = 1u << 21;
// Same, for the SOMA detail normal map (DiffuseMaterial.detailNormalTex).
SHARED_CONST uint kMaterialFlagDetailNormalMapBC5      = 1u << 22;
// SOMA projectedUV: DiffuseMaterial is sampled with world-space triplanar
// projection (MaterialProjected.slang) instead of the mesh UV.
SHARED_CONST uint kMaterialFlagProjectedUV             = 1u << 23;
// BC5 flags for the projectedUV top / bottom normal maps. Bits 24..26 hold the
// translucent blend mode, which never coexists with projectedUV.
SHARED_CONST uint kMaterialFlagProjTopNormalMapBC5     = 1u << 27;
SHARED_CONST uint kMaterialFlagProjBottomNormalMapBC5  = 1u << 28;
// SOMA translucent: per-material soft fade against scene depth
// (TranslucentMaterial.soft*) and edge-on fade (AngleFadeActive).
SHARED_CONST uint kMaterialFlagSoftParticle            = 1u << 13;
SHARED_CONST uint kMaterialFlagAngleFade               = 1u << 29;
// Translucent only: raw eMaterialBlendMode (kMaterialBlendMode*) packed in
// bits 24..26 so ray-traced consumers, which have no per-draw push constant,
// can pick a transmission tint.
SHARED_CONST uint kMaterialBlendModeShift               = 24u;
SHARED_CONST uint kMaterialBlendModeMask                = 0x7u;

#ifdef __cplusplus
static_assert(((kMaterialFlagEnableDissolveAlpha | kMaterialFlagUseDissolveFilter) &
               (kMaterialFlagUseRefractionNormals | kMaterialFlagUseRefractionEdgeCheck |
                kMaterialFlagHasRefraction |
                (kMaterialBlendModeMask << kMaterialBlendModeShift))) == 0u,
              "Dissolve flags must not overlap refraction or blend-mode bits");
#endif

// Decal alpha rejection, from the original RendererDeferred::RenderDecals
// (SetAlphaMode(Trans) + SetAlphaLimit(0.01) around every decal draw: a
// fixed-function alpha test on texture * vertex colour).
// The Mul/MulX2/Add blends never read alpha, so this test is the only thing
// that cuts a decal's shape: retail dirt_coal.dds is uniformly dark RGB with
// the stain in alpha and reads as a dark square without it. Shared by the
// mesh-decal raster (Decal.frag) and both clustered projections
// (Decal/DecalSurface.slang decalRejected, both renderers).
SHARED_CONST float kDecalAlphaReject = 0.01f;
// GpuDecal.decalConfig: the decal's material is a translucent type. HPL3 drew
// those in the translucent pass, unlit; on a translucent receiver they stay
// unlit, the solid and decal types are lit like the G-buffer decals they were.
SHARED_CONST uint kDecalConfigUnlit = 1u << 31;
// GpuDecal.decalConfig: the material is Type="Decal". HPL3 drew those into the
// G-buffer albedo before lighting, without depth writes, so on glass they tint
// the opaque surface behind the pane (Decal/DecalGlass.3d.slang).
SHARED_CONST uint kDecalConfigGBuffer = 1u << 30;

// Blend-mode value families (see BlendModes.slang for the shared math).
// Two DIFFERENT encodings of the same modes — do not mix them up:
//   1. kBlendMode*: the push-constant / pipeline scheme. Mirrors the
//      BlendMode enums in Decal/Particle/TranslucentMeshPipelineDesc.h and
//      the remapBlend writes at the HybridRenderer.cpp draw sites.
//   2. kMaterialBlendMode*: raw hpl::eMaterialBlendMode (GraphicsTypes.h,
//      None first), stored verbatim into GpuDecal.blendMode and consumed by
//      the composite's exact decal blend.
SHARED_CONST uint kBlendModeAdd         = 0u;
SHARED_CONST uint kBlendModeMul         = 1u;
SHARED_CONST uint kBlendModeMulX2       = 2u;
SHARED_CONST uint kBlendModeAlpha       = 3u;
SHARED_CONST uint kBlendModePremulAlpha = 4u;

SHARED_CONST uint kMaterialBlendModeNone        = 0u;
SHARED_CONST uint kMaterialBlendModeAdd         = 1u;
SHARED_CONST uint kMaterialBlendModeMul         = 2u;
SHARED_CONST uint kMaterialBlendModeMulX2       = 3u;
SHARED_CONST uint kMaterialBlendModeAlpha       = 4u;
SHARED_CONST uint kMaterialBlendModePremulAlpha = 5u;

SHARED_CONST uint2 kTileSize            = uint2(16, 16);

// World-space light grid (coarse, camera-centered) for NEE importance
// sampling. kLightGridExtent sets the per-axis world coverage; kLightGridUnit
// is derived from it. Built each frame by LightGridBuildPass; read by the
// direct pass and the path tracer's getCellLights.
//
// Reach is ±kLightGridExtent/2 around the camera: a surface outside the grid
// gets no cell and so no direct light at all. Widening the extent at a fixed
// kLightGridDim costs nothing in memory or dispatch, but coarsens the cells,
// so more lights compete for each cell's kLightsPerCellMax slots.
SHARED_CONST uint  kLightGridDim       = 32u;
SHARED_CONST float kLightGridExtent    = 125.0f;  // ±62.5m, ~3.9m cells
SHARED_CONST float kLightGridUnit      = kLightGridExtent / float(kLightGridDim);
SHARED_CONST uint  kLightGridCellCount = kLightGridDim * kLightGridDim * kLightGridDim;  // 32768
// Per-cell light-list cap. binLights keeps the TOP-K lights by estimated
// contribution at the cell centre (not the first K by index) and writes a
// parallel sampling CDF, so the NEE pick is importance-weighted rather than
// uniform. K is therefore a quality knob, not a correctness cliff: the lights
// dropped are by construction the dimmest ones at that cell. Cost is
// kLightGridCellCount·K·4B per buffer, for the id list and the CDF each.
SHARED_CONST uint  kLightsPerCellMax   = 32u; // candle-heavy rooms put >8 lights in one ~3.9m cell; Standard sums them all

// Gameplay light probe (LightProbePass.cs) — an off-screen, world-space
// illumination sensor read back on the CPU. Each probe uses one workgroup to
// gather surrounding one-bounce lighting. Shared by every gameplay sensor: the
// player (five probes), enemies, photocells, scripts, the particle field.
SHARED_CONST uint kMaxLightProbes        = 64u;
// LightProbeRequest.excludeId when the probe sees every light.
SHARED_CONST uint kLightProbeNoExclude   = 0xffffffffu;
// Standard translucent / particle push constant in place of a light level
// probe index (cStandardLightLevelProbes): nothing measures the object, so it
// draws at full level; or its first answer arrives next frame, so it draws dark.
SHARED_CONST uint kLightLevelProbeNone    = 0xffffffffu;
// LightProbeRequest.flags: the probe of a model the player holds.
SHARED_CONST uint kLightProbeFlagHeld     = 1u;
SHARED_CONST uint kLightLevelProbePending = 0xfffffffeu;
// Must be a power of two for the shared-memory reduction.
SHARED_CONST uint kLightProbeSampleCount = 64u;

// Decals use a precomputed per-object decal list (UniformObject.decalList →
// gObjectDecalIndices), not a spatial grid — see SceneTypes.UniformObject and
// World::Compile. kMaxObjectDecalIndices caps the flat association pool.
SHARED_CONST uint  kMaxObjectDecalIndices = 1u << 20;   // 1M (offset is 24-bit; cap well under that)

// -----------------------------------------------------------------------------
// GI bounce-albedo boost — art-directed, applied in the GI RAY PATH only
// (path-tracer NEE + bounce throughput); the direct pass and the composite's
// albedo multiply stay physically correct. Amnesia's diffuse sets are dark
// (measured mean GI-hit albedo ≈ 0.04 linear), so a physically-correct bounce
// keeps ~4% of the light's energy and indirect reads as black. Bounce albedo
// becomes pow(albedo, exp): 1.0 = physically correct, 0.5 (sqrt) lifts 0.04 →
// 0.2 (~5× indirect on this content) — the same knob as Lumen's Diffuse Color
// Boost. Per-channel pow slightly desaturates dark hues; expected.
// -----------------------------------------------------------------------------
SHARED_CONST float kGIAlbedoBoostExp = 1.0f;

// Reference per-pixel path tracer (PathTracePass.rt.slang).
SHARED_CONST uint  kPathTraceMaxBounces        = 3u;   // path vertices after the primary hit
SHARED_CONST uint  kPathTraceSamplesPerPixel   = 1u;   // rays per pixel per frame; temporal accumulation does the rest
SHARED_CONST uint  kPathTraceMaxTransmissions  = 4u;   // glass/water crossings per path; not counted against kPathTraceMaxBounces

// determins the strenght of the wave intensity
SHARED_CONST float kWaterRefractionIntensity = 0.6f;

// Glass IOR = 1 + kGlassRefractionIorBoost * refractionScale (Transmission.slang).
// Authored scales (~0.1) were screen-space offsets; 5 maps 0.1 to ior 1.5
// (real glass). Water is not boosted.
SHARED_CONST float kGlassRefractionIorBoost = 1000.0f;

// Brightness multiplier for the water refraction/reflection bounce radiance.
// The RT bounces are re-shaded (NEE direct + indirect + emission), which
// reads dimmer than the base game's fully-lit framebuffer/cubemap sample; this
// lifts them back toward that brightness. 1.0 = raw re-shade.
SHARED_CONST float kWaterReflectionExposure = 1.0f;
SHARED_CONST float kWaterRefractionExposure = 1.0f; // Neutral water preserves background radiance.

// Scene radiance unit. An unlit authored colour c (skybox, illumination,
// additive/alpha translucents, particles, fog) is written to the HDR scene
// buffer as sRGBToLinear(c) / kSceneRadianceUnit, on the same scale as the
// physical lights (radiance = color * intensity / (d^2 + sourceRadiusSq)),
// whose legacy intensities (3-5) were calibrated against this value.
// HPL3 does the same with its x8 buffer scale: unlit colour and light
// accumulation share one linear space, and only the tone map leaves it.
SHARED_CONST float kSceneRadianceUnit = 2.5f;

// SOMA (HPL3) tone map, posteffect_tonemapping_frag.hpsl, applied once in
// posteffect_tonemap.frag.slang (shared by both backends):
//   v   = radiance * kToneMapRadianceScale * Key * 2^Exposure
//   out = U(v) * 2 / U(2 * WhiteCut * Key),  U = Uncharted 2 curve
//   then sRGB, user gamma, colour grading LUT.
// HPL3 multiplies its x8 buffer by 1.5/8, so an unlit colour of 1 reaches the
// curve as 1.5 * Key. kToneMapRadianceScale keeps that exact relation:
// radiance 1/kSceneRadianceUnit -> 1.5. (Mid grey, radiance 0.18/2.5, lands
// at display ~0.43 with the defaults, the old Standard look gave 0.46.)
SHARED_CONST float kToneMapRadianceScale = kSceneRadianceUnit * 1.5f;

// GlobalSettings/PostEffects defaults, used by HPL2 maps, menus and editors.
// Retail maps: Key 0.5 almost everywhere, WhiteCut 2-5, Exposure 0-1.5 stops.
SHARED_CONST float kDefaultToneMapKey = 0.5f;
SHARED_CONST float kDefaultToneMapWhiteCut = 3.5f;

// Display-gamma lift the ray-traced tonemap used to apply on screen.
// The gameplay light probe (LuxLightProbeBrightness.h) keeps applying it so the
// darkness / sanity thresholds stay exactly as tuned; it no longer affects the
// screen.
SHARED_CONST float kLightProbeBaseGammaBias = 0.2f;

// Extra display-gamma bias for the gameplay light probe ONLY, on top of
// kLightProbeBaseGammaBias (LuxLightProbeBrightness.h); this extra
// makes darkness a little more forgiving without brightening the screen.
// 0 = probe matches the screen exactly.
SHARED_CONST float kLightProbeGammaBias = 2.0f;

// How much wave turbulence the REFLECTION bounce normal keeps (the refraction
// bounce always uses the full wave normal). The RT reflection is a sharp mirror
// trace; blending its normal back toward the flat surface normal calms the
// ripples so it reads more like a mirror and less turbulent. 0 = perfect
// mirror, 1 = full wave distortion.
// AMFP's original water_surface_frag.glsl reflected with the full wave normal.
SHARED_CONST float kWaterReflectionTurbulence = 0.65f;

// Continuation gain for the reduced-resolution water reflection producer.
// WaterReflection.rt.slang keeps the first reflected vertex at full strength and
// scales only the second-vertex continuation radiance with this art-direction
// knob: firstVertexRadiance + continuation * kWaterReflectionIndirectIntensity.
SHARED_CONST float kWaterReflectionIndirectIntensity = 1.0f;

// Evaluation / composite overlay modes. Mode 0 is indirect lighting (the
// default), and mode 6 is the shadow-flag visualisation. Values 1..5 are
// historical reserved slots from the retired Surfel diagnostics and have no
// shader implementation.
// The numbering is retained for compatibility with the host overlay API and
// the editor's lower toolbar (HPL2/tools/editors/common/EditorWindowLowerToolbar.cpp,
// which still selects between kOverlayModeShadowFlag and
// kOverlayModeIndirectLighting), not with any in-game debug combo box.
// kDefaultOverlayMode is the initial value for the runtime overlay-mode push
// constant. The host may change the active mode at runtime without
// recompiling the shader.
SHARED_CONST uint  kOverlayModeIndirectLighting = 0u;
SHARED_CONST uint  kOverlayModeShadowFlag       = 6u;
SHARED_CONST uint  kDefaultOverlayMode          = kOverlayModeIndirectLighting;

// Per-object render flag bits mirrored from GraphicsTypes.h for shader-side
// diagnostics. UniformObject.renderFlags stores the raw iRenderable flags.
SHARED_CONST uint  kObjectFlagShadowCaster      = 0x00000001u;
SHARED_CONST uint  kObjectFlagGiIgnoreIllumBrightness = 0x00000100u; // eRenderableFlag_GiIgnoreIllumBrightness
// GPU-only (no iRenderable flag): the object is static geometry
// (iRenderable::IsStatic), set by cWorld::SubmitRenderableObject. The RC
// voxel cache (RC/RcVoxel.h) only caches lighting on static surfaces.
SHARED_CONST uint  kObjectFlagStatic            = 0x80000000u;

// Per-component lighting toggles. 0 = skip that term, 1 = add it. The host
// used to drive these via a per-pass CB; they were always set to 1 there, so
// they live here as static defaults. Flip in source + recompile.
//
// Direct and indirect remain separate until the composite, so these toggles
// can isolate either contribution there.
SHARED_CONST uint  kDefaultRenderDirectLighting    = 1u;
SHARED_CONST uint  kDefaultRenderIndirectLighting  = 1u;
// Geometry rejection for ReSTIR DI reuse: reproject/compare the surface key
// (view depth + normal) and reject a neighbour or the previous frame's
// reservoir when the surface differs. Used by DirectLightingPass (temporal
// reservoir reprojection) and DirectSpatialReusePass (spatial neighbour
// rejection). NRD uses its own disocclusion tests.
SHARED_CONST float kReprojZRelTol                  = 0.05f;   // ≤5% view-depth difference accepted
SHARED_CONST float kReprojNormalCos                = 0.9f;    // ≈25° normal tolerance

// NRD v4.17 Reblur hit-distance normalization parameters (A, B, C). The
// vendored NRD removed the historical D member in v4.17; keep this vector in
// the shared header so the shader and C++ nrd::ReblurSettings setup cannot
// drift. The C++ integration MUST read hpl::kNrdHitDistanceParameters
// and copy its components into ReblurSettings::hitDistanceParameters.{A,B,C}.
SHARED_CONST float3 kNrdHitDistanceParameters    = float3(3.0f, 0.1f, 20.0f);

// ReSTIR DI (Bitterli 2020, biased reuse). The direct pass keeps a per-pixel
// light-selection reservoir instead of a radiance running-mean: a streaming RIS
// build over the cell lights, then temporal reuse (reproject + merge previous
// frame's reservoir) and spatial reuse (merge a few same-surface neighbours).
// Effective candidate count grows into the hundreds at one shadow ray/pixel/
// frame, which is the root-cause fix for many-light noise.
//   kReservoirMClamp — cap the reprojected previous M at N× the current build M
//     so stale lighting can't dominate (responsiveness vs. variance).
//   kSpatialSamples / kSpatialRadius — neighbour count + pixel search radius for
//     the spatial-reuse pass; neighbours are geometry-rejected on the depth/
//     normal key (kReproj* tolerances) to stop light leaking across surfaces.
SHARED_CONST float kReservoirMClamp                = 30.0f;   // temporal staleness cap (× current M)
// Fraction of a grid cell's lighting that must change in one frame (LightChange.h)
// before the temporal cap drops all the way to 1× current M; smaller changes
// scale it linearly between kReservoirMClamp and 1. Lower = snappier flicker,
// more noise while any light in the cell fades.
SHARED_CONST float kLightChangeFullReset           = 0.5f;
// Same idea for the NRD denoisers (IN_DIFF/SPEC_CONFIDENCE, LightChange.h):
// history confidence falls from 1 to kLightChangeConfidenceMin as the cell's
// change fraction reaches kLightChangeConfidenceFullReset. One texture feeds
// both RELAX (direct) and REBLUR (indirect). The floor stays above 0 so a
// changed cell restarts from a frame or two of history rather than raw noise.
SHARED_CONST float kLightChangeConfidenceFullReset = 0.5f;
SHARED_CONST float kLightChangeConfidenceMin       = 0.1f;
SHARED_CONST int   kSpatialSamples                 = 6;       // spatial neighbours resampled
SHARED_CONST float kSpatialRadius                  = 16.0f;   // spatial search radius (px)

// Scales the tone map bloom (posteffect_tonemap.frag.slang) on top of the
// retail BrightPass / BloomWidth / tint. 1 = retail strength.
SHARED_CONST float kToneMapBloomIntensity = 0.5f;

// PBR point/spot-light falloff — Falcor LightData semantics, no scale knobs:
// `intensity` IS the light's radiance (the host uploads the authored engine
// radius verbatim for both point and spot — one unit for every analytic light,
// so direct and the GI NEE agree by construction). The shader emits
// radiance = color · intensity · window(d, reach) / (d² + sourceRadius²) — a
// softened inverse-square that goes HDR (>1) near the source so lights cross the
// bloom white point, times a window that reaches exactly zero at the bin reach.
// Brightness tuning is an AUTHORING concern (light radius / color), not a
// constant.
//
// The window is what makes `reach` a real quantity: shading and grid binning now
// cut off at the SAME distance, so a light leaving a cell contributes ~0 at that
// moment. Before the window, shading was a bare 1/d² with no cutoff and the grid
// was the only bound, which forced the reach to be enormous to hide the seam.
//
// LightGridBuildPass bins each light out to `reach`, derived in
// LightParameters.cpp as the distance where its brightest channel dims to
// kLightRadianceFloor, CLAMPED to kLightReachMaxScale × the authored radius:
//   reach = min(sqrt(maxChannel(color) · intensity / kLightRadianceFloor − sourceRadius²),
//               kLightReachMaxScale · intensity)
// reach ≤ 0 (peak below the floor) drops the light entirely.
//
// The CLAMP, not the floor, is what bounds grid occupancy. The floor alone gave
// a radius-3 white light a 24.5-unit reach — a sphere covering ~8000 of the
// 32768 cells — so every cell in a room held nearly every light in it and the
// binning culled almost nothing. NOTE: bin reach also governs indirect/GI spread,
// since the GI NEE only samples lights binned into a hit's cell; raising the
// scale widens and brightens GI and crowds the per-cell top-K.
SHARED_CONST float kLightRadianceFloor         = 0.005f;    // min per-channel radiance (linear) worth binning
SHARED_CONST float kLightReachMaxScale         = 3.0f;      // hard cap on bin reach as a multiple of the authored radius (= `intensity`); the knob that actually bounds per-cell light count
// Point/spot light model, retail SOMA (HPL3) (ILight.slang pointLightAtten):
//   deferred_light_frag: out = albedo * C * Brightness * NdotL * pow(1 - d/R, 2*FalloffPow)
// The repo diffuse BRDF carries 1/pi and the tone map scales radiance by
// kToneMapRadianceScale, so radiance = C * Brightness * atten * pi / kSceneRadianceUnit
// reaches the curve at 1.5 * albedo * C * atten, exactly as retail.
SHARED_CONST float kLegacyLightRadianceScale  = 3.14159265f / kSceneRadianceUnit;
// Physical lights (gPerFrame.physicalLights) keep the retail light's energy:
// a point/spot of retail intensity I, reach R, falloff f shades as a physical
// intensity J = I * physicalIntensityScale(R, f) (ILight.slang), chosen so that
// integral of radiance * 4 pi d^2 over the reach matches the retail curve.
// This is the reach window's integral, int_0^1 (1 - x^4)^2 dx = 1 - 2/5 + 1/9.
SHARED_CONST float kPhysicalReachWindowIntegral = 32.0f / 45.0f;
SHARED_CONST float kPointLightSourceRadiusSq   = 0.25f;  // soft source radius² (0.5m) — near-field softening + on-source peak cap (caps on-lamp radiance at color·intensity/this instead of 1/d²→∞; raise to soften lamp hotspots further)
// Default soft-shadow source radius when a light authors none (GetSourceRadius()==0):
// a fraction of the authored reach radius, so the penumbra scales with the lamp and
// lights are soft by default instead of hard. Host-only fallback in the point-light
// upload; an explicitly authored sourceRadius always wins.
SHARED_CONST float kPointLightDefaultSourceRadiusFrac = 0.05f;  // 5% of authored radius (e.g. 5m reach ⇒ 0.25m penumbra disk)
// Physical emitters (ILight.slang): every point/spot/tube light is a sphere /
// capsule of sourceRadius that path-tracer bounce rays can hit. A light with no
// authored source size gets the default fraction above, clamped to this range
// (cLight upload, World.cpp), so no emitter is ever a zero-area point.
// PointLight.shape: emitter shape tag (bits 0-3) and flags.
SHARED_CONST uint  kPointShapeSphere   = 0u;
SHARED_CONST uint  kPointShapeCapsule  = 1u;
SHARED_CONST uint  kPointShapeBox      = 2u;
SHARED_CONST uint  kPointShapeKindMask = 0xFu;
SHARED_CONST uint  kPointShapeCapEnds  = 0x10u; // capsule: unlit beyond its end planes
SHARED_CONST uint  kPointShapeEmissivePatch = 0x80u; // box: emissionProfileIndex is an unfiltered triangle lookup
SHARED_CONST uint  kPointShapeProfile2D = 0x20u; // capsule: emissionProfileIndex is a 2D capsule map (tubeProfileUV), not a cube
// Capsule-map far field: a receiver `dist` from the tube sees a stretch of it
// about this fraction of `dist` long, so the map is blurred along the tube by
// that much. The blur stops while the map still has this many azimuth texels.
SHARED_CONST float kTubeProfileFarBlur        = 0.5f;
SHARED_CONST float kTubeProfileMinAzimuthTexels = 8.0f;
SHARED_CONST float kLightMinSourceRadius     = 0.01f;   // 1 cm
SHARED_CONST float kLightMaxDefaultSourceRadius = 0.25f; // 25 cm cap on the derived default
// Path-tracer light estimator (PerFrame.ptLightEstimator, env HPL_PT_LIGHT_ESTIMATOR).
// MIS combines NEE and BSDF-sampled emitter hits; NEE / BSDF run one alone (debug:
// all three must converge to the same image).
SHARED_CONST uint  kPtLightEstimatorMis  = 0u;
SHARED_CONST uint  kPtLightEstimatorNee  = 1u;
SHARED_CONST uint  kPtLightEstimatorBsdf = 2u;

// Directional lights have no position or reach. This stands in for both: the
// uploaded `radius` of a lit directional light (0 still means skip) and the
// shadow-ray length toward it, so it must outrun any map. Retail AMFP maps
// span a few hundred units at most.
SHARED_CONST float kDirectionalLightReach = 2000.0f;

SHARED_CONST float kParalaxScale = 0.4f;


// Diffuse-lobe roughness for materials without a specular map (no gloss
// channel to decode): fully rough = matte with the strongest grazing
// retro-reflection. Materials with a spec map decode their roughness from
// tex[3].y (Brdf.slang decodeMaterialRoughness).
SHARED_CONST float kDefaultDiffuseRoughness = 1.0f;


HOST_NAMESPACE_END

#endif // __cplusplus || HPL_DEFINE_SHARED_CONSTS
