#include "graphics/GlobalManagedSets.h"

#include "graphics/Image.h"
#include "graphics/Material.h"
#include "graphics/StandardOpaqueDraw.h"
#include "graphics/Graphics.h"
#include "graphics/RIResourceUploader.h"
#include "graphics/RIVK.h"
#include "graphics/VertexBuffer.h"
#include "math/Math.h"
#include "resources/Resources.h"
#include "resources/TextureManager.h"
#include "system/LowLevelSystem.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <span>
#include <tracy/Tracy.hpp>

namespace hpl {

// Set-0 structured buffers are viewed with their element size as the D3D12
// StructureByteStride, which must be a non-zero multiple of 4 and at most
// 2048 bytes.
static_assert(sizeof(UniformObject) % 4 == 0 && sizeof(UniformObject) <= 2048);

// SOMA authored its object tints in display space (HPL3 shaded there), while
// the albedo and emission the shaders scale are linear: multiplying a linear
// texel by decode(tint) equals multiplying the display texel by tint. Values
// above 1 (overbright illumination) keep that relation via the power curve.
static float DecodeDisplayChannel(float afX) {
  if (!(afX > 0.0f)) return 0.0f;
  if (afX <= 0.04045f) return afX / 12.92f;
  return std::pow((afX + 0.055f) / 1.055f, 2.4f);
}

static float4 DecodeDisplayTint(const cColor &aColor) {
  return float4{DecodeDisplayChannel(aColor.r), DecodeDisplayChannel(aColor.g),
                DecodeDisplayChannel(aColor.b), aColor.a};
}
// Illumination colour: rgb = display tint, a = brightness. Decodes to the
// linear tint plus a linear brightness scale k, so rgb * k equals the old
// decode(tint * brightness) on the brightest channel (and closely on the
// rest), while rgb alone keeps the hue when the brightness is 0 (GI uses it,
// see eRenderableFlag_GiIgnoreIllumBrightness). a = 1 gives k = 1 exactly.
static float4 DecodeDisplayIllum(const cColor &aColor) {
  const float fMax = std::max(aColor.r, std::max(aColor.g, aColor.b));
  const float fBase = DecodeDisplayChannel(fMax);
  float fScale = 0.0f;
  if (aColor.a == 1.0f)
    fScale = 1.0f;
  else if (fBase > 0.0f && aColor.a > 0.0f)
    fScale = DecodeDisplayChannel(fMax * aColor.a) / fBase;
  return float4{DecodeDisplayChannel(aColor.r), DecodeDisplayChannel(aColor.g),
                DecodeDisplayChannel(aColor.b), fScale};
}
static_assert(sizeof(MaterialDataBlob) % 4 == 0 &&
              sizeof(MaterialDataBlob) <= 2048);
static_assert(sizeof(AnimTexRec) % 4 == 0 && sizeof(AnimTexRec) <= 2048);

namespace {

bool resolveExplicitStreamRef(RIDevice *device,
                              const ObjectSubmitDesc::StreamRefs::Ref &ref,
                              uint64_t &outHandle) {
  outHandle = 0;
  if (!ref.buffer)
    return ref.byteOffset == 0;
  if (ref.byteOffset > std::numeric_limits<uint32_t>::max() ||
      (ref.byteOffset & 3u) != 0 || ref.buffer->isEmpty())
    return false;

  if (RIIsTargetSelected(RI_DEVICE_API_VK)) {
#if (DEVICE_IMPL_VULKAN)
    const uint64_t base = ref.buffer->GetDeviceHandle(device);
    if (base == 0 ||
        base > std::numeric_limits<uint64_t>::max() - ref.byteOffset)
      return false;
    VkMemoryRequirements requirements = {};
    vkGetBufferMemoryRequirements(device->vk.device, ref.buffer->vk.buffer,
                                  &requirements);
    if (requirements.size < sizeof(uint32_t) ||
        ref.byteOffset > requirements.size - sizeof(uint32_t))
      return false;
    outHandle = base + ref.byteOffset;
    return true;
#else
    HPL_Error("Graphics", false, "Vulkan implementation not available");
#endif
  }
#if (DEVICE_IMPL_MTL)
  if (RIIsTargetSelected(RI_DEVICE_API_MTL)) {
    const uint64_t base = ref.buffer->GetDeviceHandle(device);
    const uint64_t length =
        mtlc_buffer_is_nil(ref.buffer->mtl.buffer)
            ? 0
            : mtlc_buffer_length(ref.buffer->mtl.buffer);
    if (base == 0 || length < sizeof(uint32_t) ||
        ref.byteOffset > length - sizeof(uint32_t))
      return false;
    outHandle = base + ref.byteOffset;
    return true;
  }
#endif
  if (RIIsTargetSelected(RI_DEVICE_API_D3D12)) {
#if (DEVICE_IMPL_D3D12)
    const uint64_t base = ref.buffer->GetShaderResourceHandle(device);
    if (base == 0 || (base >> 32) == 0 ||
        ref.buffer->d3d12.requestedSize < sizeof(uint32_t) ||
        ref.byteOffset > ref.buffer->d3d12.requestedSize - sizeof(uint32_t))
      return false;
    outHandle = base | uint64_t(static_cast<uint32_t>(ref.byteOffset));
    return true;
#else
    HPL_Error("Graphics", false, "D3D12 implementation not available");
#endif
  }
  return false;
}

} // namespace

GlobalManagedSets::GlobalManagedSets()
    : m_objectSlots(kObjectSlotCapacity, /*frameInFlight*/ 0),
      m_materialBindless(kMaterialCapacity, RI_NUMBER_FRAMES_FLIGHT) {}

// Out-of-line so the SharedResourceHandle<Image> members release here, where
// Image is complete.
GlobalManagedSets::~GlobalManagedSets() = default;

bool GlobalManagedSets::initialize(RIDevice *device, cResources *resources) {
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  {
    std::vector<RIBindlessDescriptorSet::Binding> bindings = {};
    // RT stages (raygen/any-hit/closest-hit/miss) all need bindless
    // texture + vertex access for alpha test, camera rays and material shading.
    const VkShaderStageFlags kSharedStages = VK_SHADER_STAGE_VERTEX_BIT |
                                             VK_SHADER_STAGE_FRAGMENT_BIT |
                                             VK_SHADER_STAGE_COMPUTE_BIT;
    const VkShaderStageFlags kRtStages =
        VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR |
        VK_SHADER_STAGE_ANY_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR;
    const VkShaderStageFlags kRtSharedStages =
        kSharedStages | (device->rayTracingPipelineEnabled ? kRtStages : 0);
    // textures_2d[] — gbuffer, composite, RT any-hit alpha test + closest-hit
    // albedo.
    bindings.push_back(RIBindlessDescriptorSet::Binding{
        kBindingTextures2D, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
        kTextureSlotCapacity, kRtSharedStages,
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
            VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT});
    // textures_cube[] — point-light gobos + env maps (also RT miss shader).
    bindings.push_back(RIBindlessDescriptorSet::Binding{
        kBindingTexturesCube, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
        kTextureSlotCapacity, kRtSharedStages,
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
            VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT});
    // textures_2d_array[] — one Texture2DArray per animated image (frame =
    // layer); cTextureManager writes each slot's descriptor once at load.
    bindings.push_back(RIBindlessDescriptorSet::Binding{
        kBindingTextures2DArray, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
        kTexture2DArrayCapacity, kRtSharedStages,
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
            VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT});
    // gAnimTex — per-2D-array-slot animation record (frameCount/frameTime/mode)
    // read by the bindless sample helper.
    bindings.push_back(RIBindlessDescriptorSet::Binding{
        kBindingAnimTex, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kRtSharedStages,
        0});
    // Bindings 3..8 are unused/reserved (per-stream BDAs live in UniformObject).
    // materialSampler — paired with textures_2d at every sample site.
    bindings.push_back(RIBindlessDescriptorSet::Binding{
        kBindingMaterialSampler, VK_DESCRIPTOR_TYPE_SAMPLER, 1, kRtSharedStages,
        0});
    // Slot-generation + light-grid SSBOs. LightGridBuildPass writes the grid;
    // the direct pass, path tracer and object-slot consumers read.
    const uint32_t kGridSlotBindings[] = {
        kBindingBindlessSlotGeneration,
        kBindingLightGridCount,
        kBindingLightGridList,
        kBindingLightGridWeight,
    };
    const VkShaderStageFlags kGridSlotStageFlags =
        kSharedStages | (device->rayTracingPipelineEnabled ? kRtStages : 0);
    for (uint32_t b : kGridSlotBindings) {
      bindings.push_back(RIBindlessDescriptorSet::Binding{
          b, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kGridSlotStageFlags, 0});
    }
    // Scene-object + flat material table.
    const uint32_t kSceneTableBindings[] = {
        kBindingSceneObjects,
        kBindingMaterials,
    };
    for (uint32_t b : kSceneTableBindings) {
      bindings.push_back(RIBindlessDescriptorSet::Binding{
          b, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kRtSharedStages, 0});
    }
    // Lights and fog live on kWorldSet, not here (see StandardEnvironmentPass.cpp);
    // set 0 is engine state only.

    // core_dissolve noise — immutable image written once at init, sampled by
    // SceneMaterials.alphaTest in every alpha-testing context.
    bindings.push_back(RIBindlessDescriptorSet::Binding{
        kBindingDissolveMap, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1,
        kSharedStages | (device->rayTracingPipelineEnabled ? kRtStages : 0),
        0});

    VkDescriptorPoolSize poolSizes[3] = {};
    // Sampled-image budget covers textures_2d[] + textures_cube[] +
    // textures_2d_array[] + the dissolve noise map.
    poolSizes[0] = VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                                        kTextureSlotCapacity * 2 +
                                            kTexture2DArrayCapacity + 2};
    // Storage-buffer budget: 4 grid/slot-generation + 2 scene/material + 1
    // animTex = 7 bound; 16 leaves slack for future set-0 SSBOs.
    poolSizes[1] = VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 16};
    // One sampler: gMaterialSampler.
    poolSizes[2] = VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_SAMPLER, 1};

    if (RIIsTargetSelected(RI_DEVICE_API_MTL)) {
#if (DEVICE_IMPL_MTL)
      // One argument buffer, laid out by binding order (RIMTLProgram.cpp).
      m_bindlessSet.initialize(device, bindings, poolSizes);
      if (!m_bindlessSet.mtl.state)
        return false;
#endif
    } else if (RIIsTargetSelected(RI_DEVICE_API_D3D12)) {
#if (DEVICE_IMPL_D3D12)
      std::vector<RIBindlessDescriptorSet::BackendBinding> d3d12Bindings;
      d3d12Bindings.reserve(bindings.size() + 1);
      for (const auto &binding : bindings) {
        RIBindlessDescriptorSet::BackendBinding converted{};
        if (!RIBindlessDescriptorSet::convertBinding(binding, converted))
          return false;
        // Production bindless resources each occupy a dedicated D3D12
        // register space. This lets RIProgram expose every unbounded array as
        // its own root table while the Vulkan set/binding contract stays
        // unchanged. Keep this formula in sync with bindless.slang.
        converted.registerIndex = 0;
        converted.registerSpace = 32u + binding.binding;
        // Vulkan storage buffers cover both read-only and read/write access.
        // DXIL reflects StructuredBuffer as an SRV and RWStructuredBuffer as
        // a UAV, so preserve that distinction in the external-table contract.
        if (binding.binding == kBindingAnimTex ||
            binding.binding == kBindingMaterials)
          converted.registerClass = RIBindlessRegisterClass::SRV;
        if (binding.binding == kBindingTexturesCube)
          converted.srvDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        else if (binding.binding == kBindingTextures2DArray)
          converted.srvDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        d3d12Bindings.push_back(converted);
      }
      // This is metadata for the program's dedicated geometry table.  The
      // descriptor count is intentionally skipped by the D3D12 allocator.
      d3d12Bindings.push_back(
          {4, RIBindlessRegisterClass::SRV, UINT_MAX, 0, 36, 0,
           VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, D3D12_SRV_DIMENSION_BUFFER,
           D3D12_UAV_DIMENSION_BUFFER, DXGI_FORMAT_R32_TYPELESS, true});
      RIBindlessD3D12Layout layout{};
      layout.geometryRangeCount = UINT_MAX;
      layout.geometryRangeOffset = 0;
      if (!m_bindlessSet.initialize(device, d3d12Bindings, layout))
        return false;
#else
      HPL_Error("Graphics", false, "D3D12 implementation not available");
      return false;
#endif
    } else {
#if (DEVICE_IMPL_VULKAN)
      m_bindlessSet.initialize(device, bindings, poolSizes);
#else
      HPL_Error("Graphics", false, "Vulkan implementation not available");
      return false;
#endif
    }
  }

  const uint32_t kStorage = RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE |
                            RI_BUFFER_USAGE_TRANSFER_DST |
                            RI_BUFFER_USAGE_TRANSFER_SRC;
  m_objectBuffer = detail::CreateBindlessSlotBuffer(
      device, kObjectSlotCapacity, sizeof(UniformObject), kStorage,
      /*deviceLocalOnly*/ true);

  // Per-2D-array-slot animation records (gAnimTex). cTextureManager fills them
  // via uploader copies when an animated image gets its slot.
  m_animTexBuffer = detail::CreateBindlessSlotBuffer(
      device, kTexture2DArrayCapacity, sizeof(AnimTexRec), kStorage,
      /*deviceLocalOnly*/ true);

  // Coarse world-space light grid. GPU-only: zeroed each frame and refilled by
  // LightGridBuildPass before the ray trace.
  m_lightGridCountBuffer = detail::CreateBindlessSlotBuffer(
      device, kLightGridCellCount, sizeof(uint32_t), kStorage,
      /*deviceLocalOnly*/ true);
  const uint64_t lightGridListSlots =
      uint64_t(kLightGridCellCount) * uint64_t(kLightsPerCellMax);
  m_lightGridListBuffer = detail::CreateBindlessSlotBuffer(
      device, lightGridListSlots, sizeof(uint32_t), kStorage,
      /*deviceLocalOnly*/ true);
  // Per-cell sampling CDF, parallel to the list, so single-sample NEE draws
  // lights proportional to contribution. Written by binLights with the ids.
  m_lightGridWeightBuffer = detail::CreateBindlessSlotBuffer(
      device, lightGridListSlots, sizeof(float), kStorage,
      /*deviceLocalOnly*/ true);

  // Slot-reuse generation buffer. Starts at 0; the host bumps a slot's
  // generation to a unique nonzero value on first assignment, so 0 never
  // aliases a live slot.
  m_bindlessSlotGenerationBuffer = detail::CreateBindlessSlotBuffer(
      device, kObjectSlotCapacity, sizeof(uint32_t), kStorage,
      /*deviceLocalOnly*/ true);

  // CPU shadow of the device-local generation buffer. Host writes land here;
  // flushMirrors() stages the dirty range once per frame. markAllDirty() makes
  // the first flush seed the device buffer to zero before any consumer reads it.
  m_bindlessSlotGenerationMirror.init(kObjectSlotCapacity, sizeof(uint32_t));
  m_bindlessSlotGenerationMirror.markAllDirty();

  // One flat material table (Falcor MaterialSystem model): a fixed-size
  // MaterialDataBlob per slot, indexed by materialID. One LRU pool.
  m_materialBindless.reset(kMaterialCapacity);
  m_materialBuffer = detail::CreateBindlessSlotBuffer(
      device, kMaterialCapacity, sizeof(MaterialDataBlob), kStorage,
      /*deviceLocalOnly*/ true);

  // Default trilinear/wrap sampler for all bindless texture fetches.
  m_materialSampler = pGraphics->resolve_filter_descriptor(
      eTextureWrap_Repeat, eTextureWrap_Repeat, eTextureWrap_Repeat,
      eTextureFilter_Trilinear);

  {
    // Views carry the element stride: D3D12 needs it to build a structured
    // SRV/UAV (stride-less becomes RAW and mismatches bindless.slang). Vulkan
    // ignores it.
    const struct {
      uint32_t binding;
      RIBuffer *buffer;
      VkDeviceSize range;
      uint32_t stride;
    } ssbos[] = {
        {kBindingBindlessSlotGeneration, &m_bindlessSlotGenerationBuffer,
         kObjectSlotCapacity * sizeof(uint32_t), sizeof(uint32_t)},
        {kBindingLightGridCount, &m_lightGridCountBuffer,
         kLightGridCellCount * sizeof(uint32_t), sizeof(uint32_t)},
        {kBindingLightGridList, &m_lightGridListBuffer,
         uint64_t(kLightGridCellCount) * uint64_t(kLightsPerCellMax) *
             sizeof(uint32_t),
         sizeof(uint32_t)},
        {kBindingLightGridWeight, &m_lightGridWeightBuffer,
         uint64_t(kLightGridCellCount) * uint64_t(kLightsPerCellMax) *
             sizeof(float),
         sizeof(float)},
        {kBindingSceneObjects, &m_objectBuffer,
         kObjectSlotCapacity * sizeof(UniformObject), sizeof(UniformObject)},
        {kBindingMaterials, &m_materialBuffer,
         kMaterialCapacity * sizeof(MaterialDataBlob),
         sizeof(MaterialDataBlob)},
        {kBindingAnimTex, &m_animTexBuffer,
         kTexture2DArrayCapacity * sizeof(AnimTexRec), sizeof(AnimTexRec)},
    };

    RIBindlessDescriptorSet::WriteBinding writes[std::size(ssbos) + 4] = {};
    size_t count = 0;
    for (uint32_t i = 0; i < std::size(ssbos); ++i) {
      writes[count].binding = ssbos[i].binding;
      writes[count].arrayElement = 0;
      writes[count].descriptor = RIDescriptor::storageBuffer(
          device, ssbos[i].buffer, 0, ssbos[i].range, ssbos[i].stride,
          /*raw*/ false, /*structured*/ true);
      count++;
    }
    writes[count].binding = kBindingMaterialSampler;
    writes[count].arrayElement = 0;
    writes[count].descriptor = *m_materialSampler;
    count++;
    // gDissolveMap — legacy 128×128 dissolve noise (solid_z.frag.fsl).
    m_dissolveMap = resources->GetTextureManager()->Create2DImage(
        "core_dissolve.tga", false);
    if (auto disTex = m_dissolveMap ? m_dissolveMap->GetTexture() : nullptr) {
      writes[count].binding = kBindingDissolveMap;
      writes[count].arrayElement = 0;
      writes[count].descriptor = disTex->descriptor();
      count++;
    } else {
      HPL_Warning("Graphics", false, "Failed to load core_dissolve.tga; dissolve fade unbound");
    }
    // One write per call: the D3D12 writer is all-or-nothing per batch, so one
    // rejected descriptor must not null every other slot.
    for (size_t i = 0; i < count; ++i) {
      if (!m_bindlessSet.writeDescriptors(device, {&writes[i], 1}))
        HPL_Warning("Graphics", false, "GlobalManagedSets: set-0 descriptor write failed (binding %u)",
            writes[i].binding);
    }
  }

  const RIBuffer *ownedBuffers[] = {
      &m_objectBuffer,          &m_bindlessSlotGenerationBuffer,
      &m_lightGridCountBuffer,  &m_lightGridListBuffer,
      &m_lightGridWeightBuffer, &m_materialBuffer,
      &m_animTexBuffer};
  for (const RIBuffer *buffer : ownedBuffers) {
    if (buffer->isEmpty()) {
      HPL_Warning("Graphics", false, "GlobalManagedSets initialization failed: scene buffer creation "
              "failed");
      destroy(device);
      return false;
    }
  }
  return true;
}

GlobalManagedSets::MaterialSubmitResult
GlobalManagedSets::submitMaterial(cGraphics::FrameContext *cntx, cMaterial *mat,
                                  uint32_t frameIndex) {
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  if (m_pinFrame != frameIndex) {
    m_pinnedImages.clear();
    m_pinFrame = frameIndex;
  }
  // Read the Image's bindless slot (stamped by cTextureManager at load) and pin
  // the Image for this frame. Materials reference textures purely by slot, so an
  // entity destroyed mid-frame would otherwise free the image view while the
  // GPU's bindless set still references it (VUID-vkDestroyImageView-imageView-01026).
  // The pin parks the Image in graphicsDefer until the GPU passes this frame.
  auto slotForImage = [&](Image *img) -> uint32_t {
    if (!img)
      return kInvalidTextureIndex;
    if (m_pinnedImages.insert(img).second)
      pGraphics->graphicsDefer.push(PinResource(img));
    return img->GetBindlessSlot();
  };
  auto slotFor = [&](eMaterialTexture type) -> uint32_t {
    return slotForImage(mat->GetImage(type));
  };

  // tex[] order must match the DiffuseMaterial struct in SceneTypes.slang.
  DiffuseMaterial gpu = {};
  gpu.type = MATERIAL_TYPE_DIFFUSE;
  gpu.tex[0] = slotFor(eMaterialTexture_Diffuse);
  gpu.tex[1] = slotFor(eMaterialTexture_NMap);
  gpu.tex[2] = slotFor(eMaterialTexture_Alpha);
  gpu.tex[3] = slotFor(eMaterialTexture_Specular);
  gpu.tex[4] = slotFor(eMaterialTexture_Height);
  gpu.tex[5] = slotFor(eMaterialTexture_Illumination);
  gpu.tex[6] = slotFor(eMaterialTexture_DissolveAlpha);
  gpu.tex[7] = slotFor(eMaterialTexture_CubeMapAlpha);
  // Reflection cube map indexes textures_cube[], so it is stored outside tex[].
  gpu.cubeMapTextureIndex = slotFor(eMaterialTexture_CubeMap);
  // SOMA detail layer. Weights stay 0 unless the SolidDiffuse branch fills
  // them, so other material kinds never read the detail slots.
  gpu.detailDiffuseTex = slotFor(eMaterialTexture_DetailDiffuse);
  gpu.detailNormalTex = slotFor(eMaterialTexture_DetailNMap);
  gpu.illuminationMul = 1.0f;
  gpu.projTopDiffuseTex = slotFor(eMaterialTexture_DiffuseTop);
  gpu.projTopNormalTex = slotFor(eMaterialTexture_NMapTop);
  gpu.projTopSpecularTex = slotFor(eMaterialTexture_SpecularTop);
  gpu.projBottomDiffuseTex = slotFor(eMaterialTexture_DiffuseBottom);
  gpu.projBottomNormalTex = slotFor(eMaterialTexture_NMapBottom);
  gpu.projBottomSpecularTex = slotFor(eMaterialTexture_SpecularBottom);
  gpu.translucencyTex = slotFor(eMaterialTexture_Translucency);
  gpu.projScaleSide = gpu.projScaleTop = gpu.projScaleBottom = 1.0f;

  auto isSingleChannel = [](const Image *image) {
    if (!image) {
      return false;
    }
    const auto texture = image->GetTexture();
    return texture && RIFormatChannelCount(texture->format) == 1;
  };
  // SOMA ships tangent normal maps as two-channel BC5; the shader rebuilds Z.
  auto isBC5 = [](const Image *image) {
    if (!image) {
      return false;
    }
    const auto texture = image->GetTexture();
    return texture && texture->format == RI_FORMAT_BC5_RG_UNORM;
  };
  gpu.translucencyInRed = isSingleChannel(mat->GetImage(eMaterialTexture_Translucency)) ? 1u : 0u;
  const Image *alphaImage = mat->GetImage(eMaterialTexture_Alpha);
  const Image *heightImage = mat->GetImage(eMaterialTexture_Height);
  gpu.materialConfig =
      (mat->GetImage(eMaterialTexture_Diffuse) ? kMaterialFlagEnableDiffuse
                                               : 0) |
      (mat->GetImage(eMaterialTexture_NMap) ? kMaterialFlagEnableNormal : 0) |
      (isBC5(mat->GetImage(eMaterialTexture_NMap)) ? kMaterialFlagNormalMapBC5
                                                    : 0) |
      (isBC5(mat->GetImage(eMaterialTexture_DetailNMap))
           ? kMaterialFlagDetailNormalMapBC5
           : 0) |
      (isBC5(mat->GetImage(eMaterialTexture_NMapTop))
           ? kMaterialFlagProjTopNormalMapBC5
           : 0) |
      (isBC5(mat->GetImage(eMaterialTexture_NMapBottom))
           ? kMaterialFlagProjBottomNormalMapBC5
           : 0) |
      (mat->GetImage(eMaterialTexture_Specular) ? kMaterialFlagEnableSpecular
                                                : 0) |
      (alphaImage ? kMaterialFlagEnableAlpha : 0) |
      (isSingleChannel(alphaImage) ? kMaterialFlagIsAlphaSingleChannel : 0) |
      // A swaying material's height map is its sway weight, not a height.
      (heightImage ? (mat->GetSway().mbActive ? kMaterialFlagSwayMap
                                              : kMaterialFlagEnableHeight)
                   : 0) |
      (isSingleChannel(heightImage) ? kMaterialFlagIsHeightMapSingleChannel
                                    : 0) |
      (mat->GetImage(eMaterialTexture_Illumination)
           ? kMaterialFlagEnableIllumination
           : 0) |
      (mat->GetImage(eMaterialTexture_CubeMap) ? kMaterialFlagEnableCubeMap
                                               : 0) |
      (mat->GetImage(eMaterialTexture_DissolveAlpha)
           ? kMaterialFlagEnableDissolveAlpha
           : 0) |
      (mat->GetImage(eMaterialTexture_CubeMapAlpha)
           ? kMaterialFlagEnableCubeMapAlpha
           : 0) |
      (isSingleChannel(mat->GetImage(eMaterialTexture_CubeMapAlpha))
           ? kMaterialFlagIsCubeMapAlphaSingleChannel
           : 0);

  // Each alternative builds its typed GPU struct and packs it into a fixed-size
  // MaterialDataBlob (type tag in the header); the blob is uploaded to the flat
  // material table and the shader reinterprets it via the tag.
  return std::visit(
      [&](const auto &data) -> MaterialSubmitResult {
        using T = std::decay_t<decltype(data)>;

        static_assert(
            sizeof(MaterialDataBlob) >= sizeof(DiffuseMaterial) &&
                sizeof(MaterialDataBlob) >= sizeof(TranslucentMaterial) &&
                sizeof(MaterialDataBlob) >= sizeof(WaterMaterial),
            "MaterialDataBlob must hold the largest typed material struct");
        MaterialDataBlob blob = {};

        if constexpr (std::is_same_v<T, MaterialTranslucent>) {
          gpu.materialConfig |=
              (data.m_refractionNormals ? kMaterialFlagUseRefractionNormals
                                        : 0) |
              (mat->HasRefraction() && data.m_refractionEdgeCheck
                   ? kMaterialFlagUseRefractionEdgeCheck
                   : 0) |
              (mat->HasRefraction() ? kMaterialFlagHasRefraction : 0) |
              (data.m_isAffectedByLightLevel ? kMaterialFlagAffectedByLightLevel
                                             : 0) |
              (data.m_selfLitDiffuse ? kMaterialFlagSelfLitDiffuse : 0) |
              (data.m_diffuseIsMask ? kMaterialFlagDiffuseIsMask : 0) |
              (data.m_smoothHalo ? kMaterialFlagSmoothHalo : 0) |
              (data.m_litDiffuse ? kMaterialFlagLitDiffuse : 0) |
              (data.m_softParticle ? kMaterialFlagSoftParticle : 0) |
              (data.m_angleFade ? kMaterialFlagAngleFade : 0) |
              (data.m_refractionAlphaBlend ? kMaterialFlagRefractionAlphaBlend : 0) |
              (data.m_affectedByDepthOfField ? 0 : kMaterialFlagIgnoresDepthOfField) |
              ((static_cast<uint32_t>(mat->GetBlendMode()) &
                kMaterialBlendModeMask)
               << kMaterialBlendModeShift);
          TranslucentMaterial trans = {};
          trans.type = MATERIAL_TYPE_TRANSLUCENT;
          // Typed tables share the leading layout (type, materialConfig,
          // tex[8]); copy the resolved config + texture slots from `gpu`.
          trans.materialConfig = gpu.materialConfig;
          std::memcpy(trans.tex, gpu.tex, sizeof(gpu.tex));
          trans.cubeMapTextureIndex = gpu.cubeMapTextureIndex;
          trans.refractionScale = data.m_refractionScale;
          trans.frenselBias = data.m_frenselBias;
          trans.frenselPow = data.m_frenselPow;
          trans.rimLightMul = data.m_rimLightMul;
          trans.rimLightPow = data.m_rimLightPow;
          trans.particleOpacityScale = data.m_particleOpacityScale;
          trans.particleBrightnessScale = data.m_particleBrightnessScale;
          trans.litDiffuseScale = data.m_litDiffuseScale;
          trans.softThickness = std::max(data.m_softThickness, 0.0f);
          trans.softAlphaThickness = std::max(data.m_softAlphaThickness, 0.0f);
          trans.softDepthBias = data.m_softDepthBias;
          trans.fogWeight = std::max(data.m_fogWeight, 0.0f);
          std::memcpy(blob.data, &trans, sizeof(trans));
        } else if constexpr (std::is_same_v<T, MaterialWater>) {
          // Water always refracts in the raster pass. HasRefraction also
          // admits it into the TLAS for secondary path-traced transmission.
          gpu.materialConfig |=
              kMaterialFlagIsWater | kMaterialFlagHasRefraction;
          WaterMaterial water = {};
          water.type = MATERIAL_TYPE_WATER;
          water.materialConfig = gpu.materialConfig;
          std::memcpy(water.tex, gpu.tex, sizeof(gpu.tex));
          water.refractionScale = data.m_refractionScale;
          water.frenselBias = data.m_frenselBias;
          water.frenselPow = data.m_frenselPow;
          water.reflectionFadeStart = data.m_reflectionFadeStart;
          water.reflectionFadeEnd = data.m_reflectionFadeEnd;
          water.waveSpeed = data.m_waveSpeed;
          water.waveAmplitude = data.m_waveAmplitude;
          water.waveFreq = data.m_waveFreq;
          water.invFadeWhenShallowMul = data.m_fadeWhenShallowMul > 0.0f
                                            ? 1.0f / data.m_fadeWhenShallowMul
                                            : 0.0f;
          water.fadeWhenShallowPow = data.m_fadeWhenShallowPow;
          water.vertexWaveSpeed = data.m_vertexWaveSpeed;
          water.vertexWaveAmplitude =
              data.m_hasVertexWaves ? data.m_vertexWaveAmplitude : 0.0f;
          water.vertexWaveFreq = data.m_vertexWaveFreq;
          std::memcpy(blob.data, &water, sizeof(water));
        } else {
          // SolidDiffuse, Decal and the blank/unknown (monostate) material all
          // use the DiffuseMaterial layout.
          if constexpr (std::is_same_v<T, MaterialDiffuseSolid>) {
            gpu.materialConfig |=
                (data.m_alphaDissolveFilter ? kMaterialFlagUseDissolveFilter
                                            : 0);
            gpu.heightMapScale = data.m_heightMapScale;
            gpu.heightMapBias = data.m_heightMapBias;
            gpu.frenselBias = data.m_frenselBias;
            gpu.frenselPow = data.m_frenselPow;
            gpu.illuminationMul = data.m_illuminationBrightness;
            gpu.detailUvMulX = data.m_detailUvMulX;
            gpu.detailUvMulY = data.m_detailUvMulY;
            gpu.detailWeightDiffuse = data.m_detailWeightDiffuse;
            gpu.detailWeightSpecular = data.m_detailWeightSpecular;
            gpu.detailWeightNormal = data.m_detailWeightNormal;
            gpu.detailFadeStart = data.m_detailFadeStart;
            gpu.detailFadeLength = data.m_detailFadeEnd - data.m_detailFadeStart;
            if (data.m_projectedUV) {
              gpu.materialConfig |= kMaterialFlagProjectedUV;
              // Guard against a zero / negative authored scale (divides in the shader).
              auto safeScale = [](float s) { return std::fabs(s) > 1.0e-4f ? s : 1.0f; };
              gpu.projScaleSide = safeScale(data.m_projScaleSide);
              gpu.projScaleTop = safeScale(data.m_projScaleTop);
              gpu.projScaleBottom = safeScale(data.m_projScaleBottom);
              // Retail shader: w = max(0, w - max(w) * hardness). The editor
              // exposes the inverse as BlendSmoothness.
              gpu.projBlendHardness =
                  std::clamp(1.0f - data.m_projBlendSmoothness, 0.0f, 0.99f);
              gpu.projNormalMapBlendImpact =
                  std::clamp(data.m_projNormalMapBlendImpact, 0.0f, 1.0f);
            }
            if (data.m_terrain) {
              // SOMA terrain composite: base = this material's DiffuseMaterial
              // view (base layer textures), then the painted layer blend.
              const MaterialTerrainData &terrain = *data.m_terrain;
              auto packLayer = [&](const cVector3f &amount, const Image *nmap) {
                auto unorm8 = [](float v) {
                  return (uint32_t)std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f);
                };
                return unorm8(amount.x) | (unorm8(amount.y) << 8) |
                       (unorm8(amount.z) << 16) | (isBC5(nmap) ? (1u << 24) : 0u);
              };
              TerrainMaterial t = {};
              t.base = gpu;
              t.base.type = MATERIAL_TYPE_TERRAIN;
              t.baseTile = terrain.m_baseTile;
              t.basePacked = packLayer(terrain.m_baseDetailAmount,
                                       mat->GetImage(eMaterialTexture_NMap));
              for (int i = 0; i < 2; ++i)
                t.blendTex[i] = slotForImage(terrain.m_blend[i].Get());
              t.blendUvScaleX = terrain.m_blendUvScale[0];
              t.blendUvScaleZ = terrain.m_blendUvScale[1];
              t.blendUvOffsetX = terrain.m_blendUvOffset[0];
              t.blendUvOffsetZ = terrain.m_blendUvOffset[1];
              t.layerSlotCount = (uint32_t)std::min<size_t>(terrain.m_layers.size(),
                                                            kTerrainMaxLayers);
              for (int i = 0; i < 3; ++i) {
                t.detailTex[i] = slotForImage(terrain.m_detail[i].Get());
                t.detailScale[i] = terrain.m_detailScale[i];
              }
              t.detailFadeStart = terrain.m_detailFadeStart;
              t.detailFadeLength = terrain.m_detailFadeEnd - terrain.m_detailFadeStart;
              t.cliffDiffuseTex = slotForImage(terrain.m_cliffDiffuse.Get());
              t.cliffNormalTex = slotForImage(terrain.m_cliffNmap.Get());
              t.cliffNormalIsBC5 = isBC5(terrain.m_cliffNmap.Get()) ? 1u : 0u;
              t.cliffScale = terrain.m_cliffScale;
              t.cliffAngleMul = terrain.m_cliffAngleMul;
              for (uint32_t i = 0; i < t.layerSlotCount; ++i) {
                const MaterialTerrainLayer &layer = terrain.m_layers[i];
                TerrainLayer &g = t.layers[i];
                g.diffuseTex = slotForImage(layer.m_diffuse.Get());
                g.normalTex = slotForImage(layer.m_nmap.Get());
                g.specularTex = slotForImage(layer.m_specular.Get());
                g.tile = layer.m_tile;
                g.oneMinusFadeStart = 1.0f - std::clamp(layer.m_fadeStart, 0.0f, 0.999f);
                g.packed = packLayer(layer.m_detailAmount, layer.m_nmap.Get());
              }
              for (uint32_t i = t.layerSlotCount; i < kTerrainMaxLayers; ++i) {
                t.layers[i].diffuseTex = t.layers[i].normalTex =
                    t.layers[i].specularTex = kInvalidTextureIndex;
              }
              static_assert(sizeof(MaterialDataBlob) >= sizeof(TerrainMaterial),
                            "MaterialDataBlob must hold TerrainMaterial");
              std::memcpy(blob.data, &t, sizeof(t));
            } else {
              std::memcpy(blob.data, &gpu, sizeof(gpu));
            }
          } else {
            std::memcpy(blob.data, &gpu, sizeof(gpu));
          }
        }

        // Keyed by a cookie over the blob plus material generation, so edits
        // re-upload; an unchanged blob reuses its slot.
        hash_t cookie = hash_u64(HASH_INITIAL_VALUE, mat->GetUniqueCookie());
        cookie = hash_u64(cookie, (uint64_t)mat->Generation());
        cookie = hash_data(cookie, &blob, sizeof(blob));

        auto req = m_materialBindless.request(cookie, frameIndex);
        if (req.exhausted)
          return {UINT32_MAX};
        if (req.found)
          return {req.id};

        RIResourceBufferTransaction trans = {};
        trans.target = m_materialBuffer;
        trans.size = sizeof(MaterialDataBlob);
        trans.offset = (size_t)req.id * sizeof(MaterialDataBlob);
        trans.currentState = RI_RESOURCE_STATE_UNORDERED_ACCESS;
        trans.currentStages = RI_STAGE_ALL_SHADER;
        trans.postState = RI_RESOURCE_STATE_UNORDERED_ACCESS;
        trans.postStages = RI_STAGE_ALL_SHADER;
        RI_ResourceBeginCopyBuffer(&pGraphics->device, &pGraphics->uploader,
                                   &trans);
        std::memcpy(trans.mapped.data, &blob, sizeof(blob));
        RI_ResourceEndCopyBuffer(&pGraphics->device, &pGraphics->uploader,
                                 &trans);
        return {req.id};
      },
      mat->Data());
}

uint32_t GlobalManagedSets::submitObject(uint64_t objectCookie,
                                         uint32_t frameIndex, cVertexBuffer *vb,
                                         const ObjectSubmitDesc &desc,
                                         uint32_t flags) {
  cGraphics *pGraphics = Interface<cGraphics>::Get();
#if (DEVICE_IMPL_D3D12)
  if (desc.streamHandles.set && RIIsTargetSelected(RI_DEVICE_API_D3D12))
    return UINT32_MAX;
#endif
  uint64_t explicitHandles[6] = {};
  if (desc.streamRefs.set) {
    const ObjectSubmitDesc::StreamRefs::Ref refs[6] = {
        desc.streamRefs.pos, desc.streamRefs.normal, desc.streamRefs.tangent,
        desc.streamRefs.uv0, desc.streamRefs.color,  desc.streamRefs.index};
    for (size_t i = 0; i < std::size(refs); ++i) {
      if (!resolveExplicitStreamRef(&pGraphics->device, refs[i],
                                    explicitHandles[i]))
        return UINT32_MAX;
    }
  }
  // Stable slot per object, keyed on the cookie only so a moving object keeps
  // its slot. Exhausted only if every slot is taken this frame.
  return submitToSlot(m_objectSlots.request(objectCookie, frameIndex), frameIndex,
                      vb, desc, flags, explicitHandles);
}

uint32_t GlobalManagedSets::submitOpaqueMesh(uint64_t cookie, uint32_t frame,
                                              cVertexBuffer *vb, iRenderable &mesh,
                                              uint32_t materialId) {
  struct Context {
    iRenderable &mesh;
    uint32_t materialId;
  } context{mesh, materialId};
  return submitMesh(
      cookie, frame, vb, mesh, materialId, 0,
      [](void *p) {
        auto &c = *static_cast<Context *>(p);
        return BuildStandardObjectDesc(c.mesh, c.materialId);
      },
      &context);
}

uint32_t GlobalManagedSets::submitMesh(uint64_t cookie, uint32_t frame,
                                       cVertexBuffer *vb, iRenderable &mesh,
                                       uint32_t materialId, uint32_t extraKey,
                                       MeshDescBuilder build, void *context) {
  // A hit must still touch the LRU or another draw could evict the slot.
  auto req = m_objectSlots.request(cookie, frame);
  if (req.exhausted) return UINT32_MAX;
  auto &state = *req.state;
  if (req.found && state.meshExtraKey == extraKey &&
      CanReuseOpaqueMesh(state, mesh, *vb, materialId)) {
    state.lastSubmitFrame = frame;
    ++m_payloadReuses;
    return req.id;
  }

  const ObjectSubmitDesc desc = build(context);
  submitToSlot(req, frame, vb, desc, kSubmitData | kSubmitVertex | kSubmitIndex, nullptr);
  state.transformRevision = mesh.GetTransformUpdateCount();
  state.drawRevision = mesh.GetDrawRevision();
  state.meshMaterial = materialId;
  state.meshExtraKey = extraKey;
  state.meshReusable = OpaqueMotionSettled(state);
  return req.id;
}

uint32_t GlobalManagedSets::submitToSlot(ObjectSlots::Req req, uint32_t frameIndex,
                                         cVertexBuffer *vb, const ObjectSubmitDesc &desc,
                                         uint32_t flags, const uint64_t *explicitHandles) {
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  if (req.exhausted)
    return UINT32_MAX;
  const uint32_t slot = req.id;

  // Bump the slot generation (invalidating cached references) on a fresh
  // occupant or an index-count change. Index count is the only geometry edit
  // that must invalidate (primitiveIndex >= triangleCount faults); a same-count
  // realloc just refreshes the BDA.
  const uint32_t indexCount = vb ? (uint32_t)vb->GetIndexNum() : 0u;
  auto &state = *req.state;
  state.meshReusable = false;
  const bool bufferChanged = !req.found || state.vertexBuffer != vb ||
                             (vb && !state.onDestroy.IsConnected());
  if (bufferChanged) {
    state.onDestroy.Disconnect();
    state.vertexBuffer = vb;
    state.hasDerivedStreams = false;
  }
  if (bufferChanged && vb) {
    // On VB destroy, bump this slot's generation so cached references go stale
    // before dereferencing the freed BDA. Writes the CPU shadow only (may fire
    // off-frame); flushMirrors() stages it next frame.
    req.state->onDestroy = EventHandler<>([this, slot]() {
      m_bindlessSlotGenerationMirror.write<uint32_t>(slot,
                                                     ++m_nextSlotGeneration);
    });
    req.state->onDestroy.Connect(vb->OnDestroyed());
  }
  const bool bumpGeneration = bufferChanged || req.state->indexCount != indexCount;
  req.state->indexCount = indexCount;
  if (bumpGeneration)
    m_bindlessSlotGenerationMirror.write<uint32_t>(slot,
                                                   ++m_nextSlotGeneration);

  // kSubmitData: build the GPU payload from the descriptor and stage it into
  // m_objectBuffer[slot].
  if (flags & kSubmitData) {
    UniformObject payload{};
    for(int i=0;i<4;++i) { payload.forceFieldPositions[i]=desc.forceFieldPositions[i]; payload.forceFieldProperties[i]=desc.forceFieldProperties[i]; }
    payload.forceFieldConfig=desc.forceFieldConfig;
    payload.swayProperties = desc.swayProperties;
    payload.swayOctaves = desc.swayOctaves;
    payload.swayDirection = desc.swayDirection;
    payload.swaySampleDirection = desc.swaySampleDirection;
    if (desc.instances.mlCount) {
      payload.instanceHandle = desc.instances.mlHandle;
      payload.instanceVertexCount = indexCount;
      payload.instanceParams =
          float4{desc.instances.mfSubDivX, desc.instances.mfSubDivY,
                 desc.instances.mfFadeStart, desc.instances.mfFadeEnd};
    }
    payload.dissolveAmount = desc.dissolveAmount;
    payload.materialID = desc.materialId;
    payload.illuminationAmount = desc.illuminationAmount;
    const auto &last = state.lastPayload;
    payload.colorMul = req.found && state.displayTint == desc.colorMul
                           ? last.colorMul : DecodeDisplayTint(desc.colorMul);
    payload.illumColor = req.found && state.displayIllum == desc.illumColor
                             ? last.illumColor : DecodeDisplayIllum(desc.illumColor);
    state.displayTint = desc.colorMul;
    state.displayIllum = desc.illumColor;
    payload.decalList = desc.decalList;
    payload.renderFlags = desc.renderFlags;
    payload.emitterOwnerId = desc.emitterOwnerId;
    payload.emitterSubMesh = desc.emitterSubMesh;
    payload.giEmissionMul = desc.giEmissionMul;
    payload.boundsCenterW =
        float4{desc.boundsCenter.x, desc.boundsCenter.y, desc.boundsCenter.z,
               desc.boundsCenterSet ? 1.0f : 0.0f};
    const cMatrixf &modelMtx =
        desc.modelMatrix ? *desc.modelMatrix : cMatrixf::Identity;
    const cMatrixf modelF4 = modelMtx.GetTranspose();
    std::memcpy(payload.modelMat, modelF4.v, sizeof(payload.modelMat));
    if (req.found && std::memcmp(last.modelMat, modelF4.v, sizeof(last.modelMat)) == 0) {
      std::memcpy(payload.invModelMat, last.invModelMat, sizeof(last.invModelMat));
    } else {
      const cMatrixf invF4 = cMath::MatrixInverse(modelMtx).GetTranspose();
      std::memcpy(payload.invModelMat, invF4.v, sizeof(payload.invModelMat));
    }
    // prevModelMat for motion vectors. Rotate prev<-cur once per frame per slot
    // (keyed on frameIndex): submitObject can run several times per frame for
    // one object (cWorld::PrepareFrame's scene submit + the raster loop), and
    // rotating on each call would zero its velocity. A new occupant starts with
    // prev = cur so the first frame has no velocity.
    if (!req.found) {
      std::memcpy(req.state->prevModelMat, modelF4.v,
                  sizeof(req.state->prevModelMat));
      std::memcpy(req.state->curModelMat, modelF4.v,
                  sizeof(req.state->curModelMat));
    } else if (req.state->lastSubmitFrame != frameIndex) {
      std::memcpy(req.state->prevModelMat, req.state->curModelMat,
                  sizeof(req.state->prevModelMat));
      std::memcpy(req.state->curModelMat, modelF4.v,
                  sizeof(req.state->curModelMat));
    }
    req.state->lastSubmitFrame = frameIndex;
    std::memcpy(payload.prevModelMat, req.state->prevModelMat,
                sizeof(payload.prevModelMat));
    const cMatrixf uvF4 = desc.uvMatrix.GetTranspose();
    std::memcpy(payload.uvMat, uvF4.v, sizeof(payload.uvMat));

    // Per-stream shader handles: Vulkan supplies BDAs, DXIL raw-SRV descriptor
    // indices. Priority: explicit override (particles → scratch ring) > derive
    // from vb (absent stream/flag → 0) > carry forward the slot's existing
    // handles (data-only passes must not zero what a handle-reading pass set).
    // A GPU skin or an in-place upload keeps the same stream allocations.
    // Only reuse a complete set derived from this VB, never explicit overrides.
    constexpr uint32_t both = kSubmitVertex | kSubmitIndex;
    const bool deriveAll = vb && (flags & both) == both &&
                           !desc.streamRefs.set && !desc.streamHandles.set;
    const bool reuseStreams = deriveAll && state.hasDerivedStreams &&
                              state.streamVersion == vb->StreamAllocationVersion();
    state.hasDerivedStreams = deriveAll;
    if (deriveAll)
      state.streamVersion = vb->StreamAllocationVersion();
    if (desc.streamRefs.set) {
      payload.posHandle = explicitHandles[0];
      payload.normalHandle = explicitHandles[1];
      payload.tangentHandle = explicitHandles[2];
      payload.uv0Handle = explicitHandles[3];
      payload.colorHandle = explicitHandles[4];
      payload.indexHandle = explicitHandles[5];
#if (DEVICE_IMPL_VULKAN)
    } else if (desc.streamHandles.set && RIIsTargetSelected(RI_DEVICE_API_VK)) {
      payload.posHandle = desc.streamHandles.pos;
      payload.normalHandle = desc.streamHandles.normal;
      payload.tangentHandle = desc.streamHandles.tangent;
      payload.uv0Handle = desc.streamHandles.uv0;
      payload.colorHandle = desc.streamHandles.color;
      payload.indexHandle = desc.streamHandles.index;
#endif
    } else if (!reuseStreams && vb && (flags & both)) {
      auto shaderHandleOf = [&](eVertexBufferElement type) -> uint64_t {
        const auto *element = vb->GetElement(type);
        RIBuffer *buf = element ? element->GetBuffer() : nullptr;
        // Vulkan returns the existing BDA. D3D12 returns the raw-SRV index
        // registered for ByteAddressBuffer geometry; never feed a D3D12 GPU
        // VA into the DXIL descriptor-index path.
        return buf ? buf->GetShaderResourceHandle(&pGraphics->device) : 0;
      };
      if (flags & kSubmitVertex) {
        payload.posHandle = shaderHandleOf(eVertexBufferElement_Position);
        payload.normalHandle = shaderHandleOf(eVertexBufferElement_Normal);
        payload.tangentHandle =
            shaderHandleOf(eVertexBufferElement_Texture1Tangent);
        payload.colorHandle = shaderHandleOf(eVertexBufferElement_Color0);
        payload.uv0Handle = shaderHandleOf(eVertexBufferElement_Texture0);
      }
      if (flags & kSubmitIndex)
        payload.indexHandle =
            vb->GetIndexRIBuffer()
                ? vb->GetIndexRIBuffer()->GetShaderResourceHandle(
                      &pGraphics->device)
                : 0;
    } else if (req.found && !bufferChanged) {
      payload.posHandle = req.state->lastPayload.posHandle;
      payload.normalHandle = req.state->lastPayload.normalHandle;
      payload.tangentHandle = req.state->lastPayload.tangentHandle;
      payload.uv0Handle = req.state->lastPayload.uv0Handle;
      payload.colorHandle = req.state->lastPayload.colorHandle;
      payload.indexHandle = req.state->lastPayload.indexHandle;
    }

    // Re-stage on a new occupant (!found: lastPayload belongs to the prior
    // object) or any field change; otherwise skip, since m_objectBuffer
    // persists last frame's value.
    const bool payloadChanged =
        !req.found ||
        std::memcmp(&payload, &req.state->lastPayload, sizeof(payload)) != 0;
    if (payloadChanged) {
      RIResourceBufferTransaction trans = {};
      trans.target = m_objectBuffer;
      trans.size = sizeof(UniformObject);
      trans.offset = (size_t)slot * sizeof(UniformObject);
      trans.currentState = RI_RESOURCE_STATE_UNORDERED_ACCESS;
      trans.currentStages = RI_STAGE_ALL_SHADER;
      trans.postState = RI_RESOURCE_STATE_UNORDERED_ACCESS;
      trans.postStages = RI_STAGE_ALL_SHADER;
      RI_ResourceBeginCopyBuffer(&pGraphics->device, &pGraphics->uploader,
                                 &trans);
      std::memcpy(trans.mapped.data, &payload, sizeof(payload));
      RI_ResourceEndCopyBuffer(&pGraphics->device, &pGraphics->uploader,
                               &trans);
      req.state->lastPayload = payload;
      ++m_payloadUpdates;
    } else {
      ++m_payloadReuses;
    }
  }
  return slot;
}

void GlobalManagedSets::flushMirrors(RIDevice *device) {
  TracyPlot("Object payload uploads", (int64_t)m_payloadUpdates);
  TracyPlot("Object payload reuses", (int64_t)m_payloadReuses);
  m_payloadUpdates = m_payloadReuses = 0;
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  struct Item {
    RIBuffer *buf;
    BindlessShadowMirror *mir;
  };
  const Item items[] = {
      {&m_bindlessSlotGenerationBuffer, &m_bindlessSlotGenerationMirror},
  };
  for (const auto &it : items) {
    if (!it.mir->hasDirty())
      continue;
    const size_t off = it.mir->dirtyMinByte;
    const size_t sz = it.mir->dirtyMaxByte - off;
    RIResourceBufferTransaction trans = {};
    trans.target = *it.buf;
    trans.size = sz;
    trans.offset = off;
    // Read as storage by the gbuffer VS and RT chit+ahit; the WAR pre-barrier
    // (currentState/currentStages) waits on prior-frame reads before the copy.
    trans.currentState = RI_RESOURCE_STATE_UNORDERED_ACCESS;
    trans.currentStages = RI_STAGE_ALL_SHADER;
    trans.postState = RI_RESOURCE_STATE_UNORDERED_ACCESS;
    trans.postStages = RI_STAGE_ALL_SHADER;
    RI_ResourceBeginCopyBuffer(device, &pGraphics->uploader, &trans);
    std::memcpy(trans.mapped.data, it.mir->shadow.data() + off, sz);
    RI_ResourceEndCopyBuffer(device, &pGraphics->uploader, &trans);
    it.mir->clearDirty();
  }
}

void GlobalManagedSets::destroy(RIDevice *device) {
  m_pinnedImages.clear();
  // Everything initialize() created — a missed entry here trips the VMA
  // leak assert in vmaDestroyAllocator at device teardown.
  RIBuffer *ownedBuffers[] = {
      &m_objectBuffer,          &m_bindlessSlotGenerationBuffer,
      &m_lightGridCountBuffer,  &m_lightGridListBuffer,
      &m_lightGridWeightBuffer, &m_materialBuffer,
      &m_animTexBuffer,
  };
  for (RIBuffer *buf : ownedBuffers) {
    buf->dispose(device);
    *buf = {};
  }
  m_bindlessSet.destroy(device);
}

} // namespace hpl
