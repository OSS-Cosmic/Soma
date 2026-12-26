/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "graphics/VertexBuffer.h"
#include "graphics/Graphics.h"
#include "graphics/RIQuery.h"
#include "graphics/RIRenderer.h"
#include "graphics/RIResourceUploader.h"
#include "math/Math.h"
#include "system/LowLevelSystem.h"
#include "graphics/RIScratchAlloc.h"

#include <tracy/Tracy.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace hpl {

size_t cVertexBuffer::GetSizeFromHPL(eVertexBufferElementFormat format) {
  switch (format) {
  case eVertexBufferElementFormat_Float:
    return sizeof(float);
  case eVertexBufferElementFormat_Int:
    return sizeof(uint32_t);
  case eVertexBufferElementFormat_Byte:
    return sizeof(char);
  default:
    break;
  }
  HPL_Assert(false, "Unknown vertex attribute type.");
  return 0;
}

static const char* elementTypeName(eVertexBufferElement type) {
    switch (type) {
    case eVertexBufferElement_Position: return "Position";
    case eVertexBufferElement_Normal: return "Normal";
    case eVertexBufferElement_Color0: return "Color0";
    case eVertexBufferElement_Color1: return "Color1";
    case eVertexBufferElement_Texture0: return "Texture0";
    case eVertexBufferElement_Texture1Tangent: return "Texture1Tangent";
    case eVertexBufferElement_Texture1: return "Texture1";
    case eVertexBufferElement_Texture2: return "Texture2";
    case eVertexBufferElement_Texture3: return "Texture3";
    case eVertexBufferElement_Texture4: return "Texture4";
    case eVertexBufferElement_User0: return "User0";
    case eVertexBufferElement_User1: return "User1";
    case eVertexBufferElement_User2: return "User2";
    case eVertexBufferElement_User3: return "User3";
    default: return "Unknown";
    }
}

cVertexBuffer::cVertexBuffer(eVertexBufferType aType,
			eVertexBufferDrawType aDrawType,eVertexBufferUsageType aUsageType,
			int alReserveVtxSize,int alReserveIdxSize)
    : mType(aType), mVertexFlags(0),
      mDrawType(aDrawType), mUsageType(aUsageType),
      mlReservedVtxSize(alReserveVtxSize), mlReservedIdxSize(alReserveIdxSize),
      mlElementNum(-1), mbTangents(false) {
}

cVertexBuffer::~cVertexBuffer() {
  DeferOwnedResources();
  m_onDestroyed.Signal();
}
void cVertexBuffer::Bind() {

} 

void cVertexBuffer::DrawIndices(	unsigned int *apIndices, int alCount,
								eVertexBufferDrawType aDrawType) {} 
	
void cVertexBuffer::CreateShadowDouble(bool abUpdateData) {}

void cVertexBuffer::PushVertexElements(
    std::span<const float> values, eVertexBufferElement elementType,
    std::span<cVertexBuffer::VertexElement> elements) {
  for (auto &element : elements) {
    if (element.type == elementType) {
      auto &buffer = element.m_shadowData;
      switch (element.format) {
      case eVertexBufferElementFormat_Float: {
        for (size_t i = 0; i < element.num; i++) {
          union {
            float f;
            unsigned char b[sizeof(float)];
          } entry = {i < values.size() ? values[i] : 0};
          buffer.insert(buffer.end(), std::begin(entry.b), std::end(entry.b));
        }
      } break;
      case eVertexBufferElementFormat_Int: {
        for (size_t i = 0; i < element.num; i++) {
          union {
            int f;
            unsigned char b[sizeof(int)];
          } entry = {i < values.size() ? static_cast<int>(values[i]) : 0};
          buffer.insert(buffer.end(), std::begin(entry.b), std::end(entry.b));
        }
      } break;
      case eVertexBufferElementFormat_Byte: {
        for (size_t i = 0; i < element.num; i++) {
          buffer.emplace_back(i < values.size() ? static_cast<char>(values[i])
                                                : 0);
        }
      } break;
      default:
        break;
      }
      return;
    }
  }
}

size_t cVertexBuffer::VertexElement::Stride() const {
  return GetSizeFromHPL(format) * num;
}

size_t cVertexBuffer::VertexElement::NumElements() const {
  return m_shadowData.size() / Stride();
}

void cVertexBuffer::AddVertexVec3f(eVertexBufferElement aElement,
                                     const cVector3f &avVtx) {
  m_updateFlags |= GetVertexElementFlagFromEnum(aElement);
  PushVertexElements(
      std::span(std::begin(avVtx.v), std::end(avVtx.v)), aElement,
      std::span(m_vertexElements.begin(), m_vertexElements.end()));
}

void cVertexBuffer::AddVertexVec4f(eVertexBufferElement aElement,
                                     const cVector3f &avVtx, float afW) {
  m_updateFlags |= GetVertexElementFlagFromEnum(aElement);
  PushVertexElements(
      std::span(std::begin(avVtx.v), std::end(avVtx.v)), aElement,
      std::span(m_vertexElements.begin(), m_vertexElements.end()));
}

void cVertexBuffer::AddVertexColor(eVertexBufferElement aElement,
                                     const cColor &aColor) {
  m_updateFlags |= GetVertexElementFlagFromEnum(aElement);
  PushVertexElements(
      std::span(std::begin(aColor.v), std::end(aColor.v)), aElement,
      std::span(m_vertexElements.begin(), m_vertexElements.end()));
}

void cVertexBuffer::AddIndex(unsigned int alIndex) {
  m_updateIndices = true;
  m_indices.push_back(alIndex);
}

void cVertexBuffer::Transform(const cMatrixf &mtxTransform) {
  cMatrixf mtxRot = mtxTransform.GetRotation();
  cMatrixf mtxNormalRot = cMath::MatrixInverse(mtxRot).GetTranspose();

  ///////////////
  // Get position
  auto positionElement =
      std::find_if(m_vertexElements.begin(), m_vertexElements.end(),
                   [](const auto &element) {
                     return element.type == eVertexBufferElement_Position;
                   });
  if (positionElement != m_vertexElements.end()) {
    HPL_Assert(positionElement->format == eVertexBufferElementFormat_Float, "Only float format supported");
    HPL_Assert(positionElement->num >= 3, "Only 3 component format supported");
    struct PackedVec3 {
      float x;
      float y;
      float z;
    };
    for (size_t i = 0; i < positionElement->NumElements(); i++) {
      auto &position = positionElement->GetElement<PackedVec3>(i);
      cVector3f outputPos = cMath::MatrixMul(
          mtxTransform, cVector3f(position.x, position.y, position.z));
      position = {outputPos.x, outputPos.y, outputPos.z};
    }
  }

  auto normalElement =
      std::find_if(m_vertexElements.begin(), m_vertexElements.end(),
                   [](const auto &element) {
                     return element.type == eVertexBufferElement_Normal;
                   });
  if (normalElement != m_vertexElements.end()) {
    HPL_Assert(normalElement->format == eVertexBufferElementFormat_Float, "Only float format supported");
    HPL_Assert(normalElement->num >= 3, "Only 3 component format supported");
    struct PackedVec3 {
      float x;
      float y;
      float z;
    };
    for (size_t i = 0; i < normalElement->NumElements(); i++) {
      auto &normal = normalElement->GetElement<PackedVec3>(i);
      cVector3f outputNormal = cMath::MatrixMul(
          mtxNormalRot, cVector3f(normal.x, normal.y, normal.z));
      // Non-uniform scale changes the length of inverse-transpose normals.
      // Map caches encode these as signed normalized bytes; values outside
      // [-1, 1] would wrap and can reverse the surface's lighting direction.
      outputNormal.Normalize();
      normal = {outputNormal.x, outputNormal.y, outputNormal.z};
    }
  }

  auto tangentElement = std::find_if(
      m_vertexElements.begin(), m_vertexElements.end(),
      [](const auto &element) {
        return element.type == eVertexBufferElement_Texture1Tangent;
      });
  if (tangentElement != m_vertexElements.end()) {
    HPL_Assert(tangentElement->format == eVertexBufferElementFormat_Float, "Only float format supported");
    HPL_Assert(tangentElement->num >= 3, "Only 4 component format supported");
    struct PackedVec3 {
      float x;
      float y;
      float z;
    };
    for (size_t i = 0; i < tangentElement->NumElements(); i++) {
      auto &tangent = tangentElement->GetElement<PackedVec3>(i);
      cVector3f outputTangent =
          cMath::MatrixMul(mtxRot, cVector3f(tangent.x, tangent.y, tangent.z));
      outputTangent.Normalize();
      tangent = {outputTangent.x, outputTangent.y, outputTangent.z};
    }
  }

  // ////////////////////////////
  // //Update the data
  tVertexElementFlag vtxFlag = eVertexElementFlag_Position;
  if (normalElement != m_vertexElements.end()) {
    vtxFlag |= eVertexElementFlag_Normal;
  }
  if (tangentElement != m_vertexElements.end()) {
    vtxFlag |= eVertexElementFlag_Texture1;
  }

  UpdateData(vtxFlag, false);
}

int cVertexBuffer::GetElementNum(eVertexBufferElement aElement) {
  auto element = std::find_if(
      m_vertexElements.begin(), m_vertexElements.end(),
      [aElement](const auto &element) { return element.type == aElement; });
  if (element != m_vertexElements.end()) {
    return static_cast<int>(element->num);
  }
  return 0;
}

eVertexBufferElementFormat
cVertexBuffer::GetElementFormat(eVertexBufferElement aElement) {
  auto element = std::find_if(
      m_vertexElements.begin(), m_vertexElements.end(),
      [aElement](const auto &element) { return element.type == aElement; });
  if (element != m_vertexElements.end()) {
    return element->format;
  }
  return eVertexBufferElementFormat_LastEnum;
}

int cVertexBuffer::GetElementProgramVarIndex(eVertexBufferElement aElement) {
  auto element = std::find_if(
      m_vertexElements.begin(), m_vertexElements.end(),
      [aElement](const auto &element) { return element.type == aElement; });
  if (element != m_vertexElements.end()) {
    return element->programVarIndex;
  }
  return 0;
}

bool cVertexBuffer::Compile(tVertexCompileFlag aFlags) {
  if (aFlags & eVertexCompileFlag_CreateTangents) {
    CreateElementArray(eVertexBufferElement_Texture1Tangent,
                       eVertexBufferElementFormat_Float, 4);
    auto positionElement =
        std::find_if(m_vertexElements.begin(), m_vertexElements.end(),
                     [](const auto &element) {
                       return element.type == eVertexBufferElement_Position;
                     });
    auto normalElement =
        std::find_if(m_vertexElements.begin(), m_vertexElements.end(),
                     [](const auto &element) {
                       return element.type == eVertexBufferElement_Normal;
                     });
    auto textureElement =
        std::find_if(m_vertexElements.begin(), m_vertexElements.end(),
                     [](const auto &element) {
                       return element.type == eVertexBufferElement_Texture0;
                     });
    auto tangentElement = std::find_if(
        m_vertexElements.begin(), m_vertexElements.end(),
        [](const auto &element) {
          return element.type == eVertexBufferElement_Texture1Tangent;
        });

    HPL_Assert(positionElement != m_vertexElements.end(), "No position element found");
    HPL_Assert(normalElement != m_vertexElements.end(), "No normal element found");
    HPL_Assert(textureElement != m_vertexElements.end(), "No texture element found");
    HPL_Assert(tangentElement != m_vertexElements.end(), "No tangent element found");
    HPL_Assert(positionElement->format == eVertexBufferElementFormat_Float, "Only float format supported");
    HPL_Assert(normalElement->format == eVertexBufferElementFormat_Float, "Only float format supported");
    HPL_Assert(textureElement->format == eVertexBufferElementFormat_Float, "Only float format supported");
    HPL_Assert(tangentElement->format == eVertexBufferElementFormat_Float, "Only float format supported");
    HPL_Assert(positionElement->num >= 3, "Only 3 component format supported");
    HPL_Assert(normalElement->num >= 3, "Only 3 component format supported");
    HPL_Assert(textureElement->num >= 2, "Only 2 component format supported");
    HPL_Assert(tangentElement->num >= 4, "Only 4 component format supported");

    ResizeArray(eVertexBufferElement_Texture1Tangent, GetVertexNum() * 4);

    cMath::CreateTriTangentVectors(
        reinterpret_cast<float *>(tangentElement->m_shadowData.data()),
        m_indices.data(), static_cast<int>(m_indices.size()),
        reinterpret_cast<float *>(positionElement->m_shadowData.data()),
        static_cast<int>(positionElement->num),
        reinterpret_cast<float *>(textureElement->m_shadowData.data()),
        reinterpret_cast<float *>(normalElement->m_shadowData.data()),
        static_cast<int>(positionElement->NumElements()));
  }
  //// Shared deleter: route through the active frame's deferred-free queue so
  //// the VkBuffer outlives any in-flight upload / draw command buffer that
  //// still references it. The buffer + allocation get destroyed when the set
  //// rotates back around (i.e. RI_NUMBER_FRAMES_FLIGHT frames later).
  //auto destroyBuffer = [](RIBuffer *b) {
  //  if (b->vk.buffer) {
  //    auto *cntx = Interface<cGraphics>::Get()->GetActiveSet();
  //    cntx->freelist.push_back(RIFree(b->vk.buffer));
  //    cntx->freelist.push_back(RIFree(b->vk.allocation));
  //  }
  //  delete b;
  //};

  //VmaAllocator allocator = Interface<cGraphics>::Get()->device.vk.vmaAllocator;

  //auto elementTypeName = [](eVertexBufferElement type) -> const char * {
  //  switch (type) {
  //  case eVertexBufferElement_Position: return "Position";
  //  case eVertexBufferElement_Normal: return "Normal";
  //  case eVertexBufferElement_Color0: return "Color0";
  //  case eVertexBufferElement_Color1: return "Color1";
  //  case eVertexBufferElement_Texture0: return "Texture0";
  //  case eVertexBufferElement_Texture1Tangent: return "Texture1Tangent";
  //  case eVertexBufferElement_Texture1: return "Texture1";
  //  case eVertexBufferElement_Texture2: return "Texture2";
  //  case eVertexBufferElement_Texture3: return "Texture3";
  //  case eVertexBufferElement_Texture4: return "Texture4";
  //  case eVertexBufferElement_User0: return "User0";
  //  case eVertexBufferElement_User1: return "User1";
  //  case eVertexBufferElement_User2: return "User2";
  //  case eVertexBufferElement_User3: return "User3";
  //  default: return "Unknown";
  //  }
  //};

  //auto uploadBuffer = [&](VkDeviceSize size, const void *src,
  //                        VkBufferUsageFlags usage,
  //                        VkPipelineStageFlags2 postStage,
  //                        VkAccessFlags2 postAccess,
  //                        const char *label)
  //    -> std::shared_ptr<RIBuffer> {
  //  std::shared_ptr<RIBuffer> buf(new RIBuffer(), destroyBuffer);

  //  uint32_t queueFamilies[RI_QUEUE_LEN] = {0};
  //  VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  //  VK_ConfigureBufferQueueFamilies(&bci, Interface<cGraphics>::Get()->device.queues, RI_QUEUE_LEN,
  //                                  queueFamilies, RI_QUEUE_LEN);
  //  bci.size = size;
  //  bci.usage = usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
  //              VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;

  //  VmaAllocationCreateInfo aci = {};
  //  aci.usage = VMA_MEMORY_USAGE_AUTO;
  //  VK_WrapResult(vmaCreateBuffer(allocator, &bci, &aci, &buf->vk.buffer,
  //                                &buf->vk.allocation, nullptr));

  //  if (vkSetDebugUtilsObjectNameEXT) {
  //    char debugName[128];
  //    std::snprintf(debugName, sizeof(debugName), "VB[%p]:%s",
  //                  static_cast<void *>(this), label ? label : "Unknown");
  //    VkDebugUtilsObjectNameInfoEXT nameInfo = {
  //        VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT, NULL,
  //        VK_OBJECT_TYPE_BUFFER, (uint64_t)buf->vk.buffer, debugName};
  //    VK_WrapResult(
  //        vkSetDebugUtilsObjectNameEXT(Interface<cGraphics>::Get()->device.vk.device, &nameInfo));
  //  }

  //  RIResourceBufferTransaction trans = {};
  //  trans.target = *buf;
  //  trans.size = size;
  //  trans.offset = 0;
  //  trans.currentState = RI_RESOURCE_STATE_UNDEFINED;
  //  trans.currentStages = RI_STAGE_NONE;
  //  trans.postState = postState;
  //  trans.postStages = postStages;
  //  RI_ResourceBeginCopyBuffer(&Interface<cGraphics>::Get()->device, &Interface<cGraphics>::Get()->uploader, &trans);
  //  std::memcpy(trans.mapped.data, src, size);
  //  RI_ResourceEndCopyBuffer(&Interface<cGraphics>::Get()->device, &Interface<cGraphics>::Get()->uploader, &trans);
  //  
  //  auto *cntx = Interface<cGraphics>::Get()->GetActiveSet();
  //  cntx->bufferLink.push_back(buf);

  //  return buf;
  //};

  //// Position and index buffers double as BLAS build inputs — ray tracing is
  //// required.
  //for (auto &element : m_vertexElements) {
  //  if (element.m_shadowData.empty())
  //    continue;
  //  VkBufferUsageFlags usage =
  //      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
  //  if (element.type == eVertexBufferElement_Position) {
  //    usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
  //  }
  //  element.buffer = uploadBuffer(
  //      element.m_shadowData.size(), element.m_shadowData.data(), usage,
  //      VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
  //      elementTypeName(element.type));
  //}

  //if (!m_indices.empty()) {
  //  m_indexBuffer = uploadBuffer(
  //      m_indices.size() * sizeof(uint32_t), m_indices.data(),
  //      VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
  //          VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
  //      VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
  //      "Index");
  //}

  m_generation++;
  m_geometryGeneration++;
  m_updateFlags = 0;
  m_updateIndices = false;
  // Topology rebuilt: tell the renderer so it bumps the reuse generation of any
  // bindless slot anchoring surfels to this VB (see OnGeometryChanged()).
  m_onGeometryChanged.Signal();
  return true;
}

void cVertexBuffer::SubmitToGPU(RIDevice *device) {
  if (m_generation == m_lastSubmitted)
    return;

  ZoneScopedN("cVertexBuffer::SubmitToGPU");
  cGraphics* pGraphics = Interface<cGraphics>::Get();
  HPL_Assert(device);

  // Allocate a fresh GPU buffer. Used only on the first submit, on shadow-data
  // growth (ResizeArray / ResizeIndices), or when a CreateCopy'd element still
  // points at its source buffer with a zero capacity tag.
  auto allocBuffer = [&](VkDeviceSize size, uint32_t usage,
                         const char *label) -> RIBuffer {
    RIBuffer buf = RIBuffer::create(
        device, {(uint64_t)size,
                 usage | RI_BUFFER_USAGE_TRANSFER_DST | RI_BUFFER_USAGE_DEVICE_ADDRESS,
                 RI_MEMORY_DEVICE, 0});

    char debugName[128];
    std::snprintf(debugName, sizeof(debugName), "VB[%p]:%s",
                  static_cast<void *>(this), label ? label : "Unknown");
    buf.setDebugObjectName(device, debugName);
    return buf;
  };

  // Stage-copy `src` into an existing buffer. The transaction takes a value
  // copy of the RIBuffer, but the underlying VkBuffer / VmaAllocation handles
  // are shared, so the upload lands in the same GPU memory.
  auto stageUpload = [&](RIBuffer *target, VkDeviceSize size, const void *src,
                         enum RIResourceState_e postState,
                         uint32_t postStages) {
    RIResourceBufferTransaction trans = {};
    trans.target = *target;
    trans.size = size;
    trans.offset = 0;
    trans.currentState = RI_RESOURCE_STATE_UNDEFINED;
    trans.currentStages = RI_STAGE_NONE;
    trans.postState = postState;
    trans.postStages = postStages;
    RI_ResourceBeginCopyBuffer(&pGraphics->device, &pGraphics->uploader, &trans);
    std::memcpy(trans.mapped.data, src, size);
    RI_ResourceEndCopyBuffer(&pGraphics->device, &pGraphics->uploader, &trans);
  };

  // Set when any stream gets a fresh VkBuffer below (first submit, shadow-data
  // growth, CreateCopy sentinel). A realloc moves the buffer-device-address, so
  // any surfel anchored here via the old BDA / triangle count is now stale; we
  // signal OnGeometryChanged once after the uploads so the renderer bumps the
  // slot generation.
  bool reallocated = false;

  for (auto &element : m_vertexElements) {
    if (element.m_shadowData.empty())
      continue;
    const size_t needed = element.m_shadowData.size();
    uint32_t usage =
        RI_BUFFER_USAGE_VERTEX_BUFFER | RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE;
    if (element.type == eVertexBufferElement_Position &&
        device->accelerationStructureEnabled) {
      usage |= RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPT;
    }
    // m_internalBufferSize == 0 with element.buffer set is the CreateCopy
    // sentinel: the handle was inherited (shallow) from the source VB but we own
    // no GPU storage of our own yet. Treat it as "needs allocation."
    const bool needsAlloc = element.buffer.isEmpty() ||
                            element.m_internalBufferSize == 0 ||
                            element.m_internalBufferSize < needed;
    if (needsAlloc) {
      // Defer the old buffer (if we own one) so an in-flight draw can't read a
      // freed handle, then take the new one by value.
      if (!element.buffer.isEmpty())
        pGraphics->graphicsDefer.push(element.buffer);
      RIBuffer created = allocBuffer(needed, usage, elementTypeName(element.type));
      if(created.isEmpty())
        HPL_Fatal("System", "RI D3D12: failed to create buffer");
      reallocated = true;
      element.buffer = RISharedPointer<RIBuffer>(&pGraphics->device, created);
      ++m_streamAllocationVersion;
      element.m_internalBufferSize = needed;
    }
    // Always upload on (re)alloc; otherwise only when the caller flagged this
    // stream dirty via UpdateData().
    if (needsAlloc || (m_updateFlags & element.flag)) {
      stageUpload(element.buffer.Get(), needed, element.m_shadowData.data(),
                  RI_RESOURCE_STATE_UNORDERED_ACCESS, RI_STAGE_VERTEX);
    }
  }

  if (!m_indices.empty()) {
    const size_t needed = m_indices.size() * sizeof(uint32_t);
    const uint32_t idxUsage =
        RI_BUFFER_USAGE_INDEX_BUFFER | RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE |
        (device->accelerationStructureEnabled
             ? RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPT
             : 0);
    const bool needsAlloc =
        m_indexBuffer.isEmpty() || m_indexBufferCapacity < needed;
    if (needsAlloc) {
      if (!m_indexBuffer.isEmpty())
        pGraphics->graphicsDefer.push(m_indexBuffer);
      RIBuffer created = allocBuffer(needed, idxUsage, "Index");
      if(created.isEmpty())
        HPL_Fatal("System", "RI D3D12: failed to create index buffer");
      reallocated = true;
      m_indexBuffer = RISharedPointer<RIBuffer>(&pGraphics->device, created);
      ++m_streamAllocationVersion;
      m_indexBufferCapacity = needed;
    }
    if (needsAlloc || m_updateIndices) {
      stageUpload(m_indexBuffer.Get(), needed, m_indices.data(),
                  RI_RESOURCE_STATE_UNORDERED_ACCESS, RI_STAGE_VERTEX);
    }
  }
  // A realloc moved the BDAs above, so notify regardless of whether a BLAS
  // rebuild follows (BuildBlas) — surfels anchored to the old address must be
  // invalidated either way.
  if (reallocated)
    m_onGeometryChanged.Signal();

  // Dirty flags only drive the *partial* upload path above; clear them so the
  // next submit (after a future UpdateData) re-uploads only the touched streams.
  // A failed stream keeps a zero capacity, so it is re-allocated on retry.
  m_updateFlags = 0;
  m_updateIndices = false;
  m_lastSubmitted = m_generation;
}

namespace {
bool BlasCompactionSupported(RIDevice *device);
}

void cVertexBuffer::BuildBlas(RICmd *cmd, RIDevice *device,
                                cGraphics::FrameContext *cntx) {
  // Streams must be current before any build — no-op if a prior submit (e.g.
  // the translucent/decal prepare) already uploaded this generation.
  SubmitToGPU(device);

  if (!device->accelerationStructureEnabled)
    return;

  HPL_Assert(cmd);
  HPL_Assert(cntx);

  if (!m_blas.isEmpty() && m_blasGeneration == m_geometryGeneration) {
    return;
  }

  ZoneScopedN("cVertexBuffer::BuildBlas");
  cGraphics* pGraphics = Interface<cGraphics>::Get();

  // Validate inputs BEFORE tearing down the cached BLAS. If we exit here we
  // want the previously-built BLAS to remain valid so the object stays in the
  // TLAS — destroying it first would silently drop the object from ray-traced
  // shadows until a future successful rebuild.
  const VertexElement *position = GetElement(eVertexBufferElement_Position);
  const uint32_t vertexNum =
      position ? static_cast<uint32_t>(position->NumElements()) : 0;
  const uint32_t indexNum = static_cast<uint32_t>(m_indices.size());
  if (!position || position->buffer.isEmpty() ||
      m_indexBuffer.isEmpty() || vertexNum == 0 || indexNum < 3) {
    return;
  }

  RIAccelGeometryDesc geom = {};
  geom.type = RI_ACCEL_GEOMETRY_TYPE_TRIANGLES;
  // Non-opaque: candidate triangle hits are reported to the ray-query proceed
  // loop in traceray_rq.glsl, which runs the alpha-reject test that mirrors
  // gbuffer.frag:28-30. Marking the BLAS opaque would let the driver auto-
  // commit hits and bypass the shader filter entirely, so shadow/surfel rays
  // would get blocked by alpha-cutout texels the gbuffer already discarded.
  geom.flags = 0;
  geom.triangles.vertexBuffer = position->buffer.Get();
  geom.triangles.vertexOffset = 0;
  geom.triangles.vertexNum = vertexNum;
  geom.triangles.vertexStride = static_cast<uint16_t>(position->Stride());
  geom.triangles.vertexFormat = RI_FORMAT_RGB32_SFLOAT;
  geom.triangles.indexBuffer = m_indexBuffer.Get();
  geom.triangles.indexOffset = 0;
  geom.triangles.indexNum = indexNum;
  geom.triangles.indexType = RI_INDEX_TYPE_32;
  geom.triangles.transformBuffer = nullptr;
  geom.triangles.transformOffset = 0;

  // Cumulative; each plot's per-frame slope is its rate.
  static int64_t s_blasRefits = 0, s_blasTriangles = 0;
  s_blasTriangles += indexNum / 3;
  TracyPlot("BLAS triangles built or refit (cumulative)", s_blasTriangles);

  // Deforming meshes (skinned characters, ropes) change positions every frame
  // but keep their topology. Refit the existing BLAS in place instead of a
  // full build into fresh storage: same primitive count, same input buffers,
  // built with ALLOW_UPDATE. A periodic full build keeps refit quality from
  // drifting as the pose moves far from the one the tree was built for.
  constexpr uint32_t kMaxRefitsBeforeRebuild = 64;
  const bool deforming = mUsageType != eVertexBufferUsageType_Static;
  const bool canRefit =
      deforming && m_blasAllowsUpdate && !m_blas.isEmpty() &&
      !m_blasStorage.isEmpty() && m_blasVertexNum == vertexNum &&
      m_blasIndexNum == indexNum &&
      m_blasPositionBuffer == position->buffer.Get() &&
      m_blasIndexBuffer == m_indexBuffer.Get() &&
      m_blasRefitCount < kMaxRefitsBeforeRebuild;
  if (canRefit) {
    // The update rewrites the BLAS in place. Last frame's primary may still be
    // tracing it, and nothing orders this BLAS submit after it, so wait for all
    // earlier acceleration-structure reads on the queue once per frame before
    // the first in-place update. (A pipeline barrier's first scope covers every
    // command submitted earlier on the queue.)
    static uint64_t s_refitBarrierFrame = UINT64_MAX;
    if (s_refitBarrierFrame != pGraphics->frameIndex) {
      s_refitBarrierFrame = pGraphics->frameIndex;
      cmd->vk_d3d12_memoryBarrier(
          {RI_RESOURCE_STATE_ACCEL_READ, RI_RESOURCE_STATE_ACCEL_WRITE,
           RI_STAGE_ALL_SHADER | RI_STAGE_ACCEL_BUILD, RI_STAGE_ACCEL_BUILD});
    }
    // 0 is a valid answer (Metal's usual one): the refit needs no scratch. The
    // backends still take a buffer, so hand them a token one.
    struct RIBufferScratchAllocReq scratchReq = RIAllocBufferFromScratchAlloc(
        device, &cntx->accelScratchAlloc,
        std::max<uint64_t>(m_blasUpdateScratchSize, 16u));
    RIBuildBlasDesc refitDesc = {};
    refitDesc.dst = m_blas.Get();
    refitDesc.src = m_blas.Get();
    refitDesc.mode = RI_ACCEL_BUILD_MODE_UPDATE;
    refitDesc.geometries = &geom;
    refitDesc.geometryNum = 1;
    refitDesc.scratchOffset = scratchReq.bufferOffset;
    refitDesc.scratchBuffer = &scratchReq.block.buffer;
    cmd->buildBlas(device, &refitDesc, 1);
    ++s_blasBuildSerial;
    ++m_blasRefitCount;
    m_blasGeneration = m_geometryGeneration;
    ++s_blasRefits;
    TracyPlot("BLAS refits (cumulative)", s_blasRefits);
    return;
  }

  // Full build. Defer the previous BLAS + storage; an in-flight TLAS
  // build/trace may still reference them until the GPU passes this frame's
  // timeline value.
  CancelBlasCompaction();
  if (!m_blas.isEmpty())
    pGraphics->graphicsDefer.push(m_blas);
  if (!m_blasStorage.isEmpty())
    pGraphics->graphicsDefer.push(m_blasStorage);
  m_blas = {};
  m_blasStorage = {};
  m_blasAllowsUpdate = false;
  const bool compact = !deforming && BlasCompactionSupported(device);

  RIAccelStructureDesc asDesc = {};
  asDesc.type = RI_ACCEL_STRUCTURE_TYPE_BOTTOM_LEVEL;
  // Deforming meshes rebuild/refit every frame they move: favour build speed
  // and keep the tree updatable. Static meshes build once and are traced every
  // frame, so they keep the faster-trace layout.
  asDesc.flags = deforming
                     ? (RI_ACCEL_BUILD_ALLOW_UPDATE | RI_ACCEL_BUILD_PREFER_FAST_BUILD)
                     : (RI_ACCEL_BUILD_PREFER_FAST_TRACE |
                        (compact ? RI_ACCEL_BUILD_ALLOW_COMPACTION : 0u));
  asDesc.geometryOrInstanceNum = 1;
  asDesc.geometries = &geom;

  uint64_t storageSize = 0;
  uint64_t buildScratchSize = 0;
  uint64_t updateScratchSize = 0;
  asDesc.getMemoryReqs(device, &storageSize, &buildScratchSize,
                       deforming ? &updateScratchSize : NULL);

  // Cumulative; the plot's per-frame slope is the build rate.
  static int64_t s_blasBuilds = 0, s_blasStorageBytes = 0;
  ++s_blasBuilds;
  s_blasStorageBytes += (int64_t)storageSize;
  TracyPlot("BLAS full builds (cumulative)", s_blasBuilds);
  TracyPlot("BLAS storage bytes (cumulative)", s_blasStorageBytes);

  m_blasStorage = RISharedPointer<RIBuffer>(
      device, RIBuffer::create(
                  device, {(uint64_t)storageSize,
                           RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE |
                               RI_BUFFER_USAGE_DEVICE_ADDRESS,
                           RI_MEMORY_DEVICE, 0}));

  // create() swallows the VkResult — a failed/marginal allocation leaves
  // vk.buffer null. Building the BLAS on a null storage buffer produces an AS
  // with an invalid device address (the 0xffff8001... value the TLAS rejects),
  // so bail here instead, keeping any previously-built BLAS for this object.
  HPL_Assert(!m_blasStorage.isEmpty(), "BLAS storage allocation failed");
  if (m_blasStorage.isEmpty()) {
    HPL_Error("System", false, "BLAS storage allocation failed (size=%llu) for VB[%p]; skipping build",
          (unsigned long long)storageSize, static_cast<void *>(this));
    m_blasStorage = {};
    return;
  }

  char dbgName[128];
  std::snprintf(dbgName, sizeof(dbgName), "VB[%p]:BlasStorage",
                static_cast<void *>(this));
  m_blasStorage->setDebugObjectName(device, dbgName);

  asDesc.storage = m_blasStorage.Get();
  asDesc.storageOffset = 0;
  asDesc.storageSize = storageSize;

  // Build into a local handle, then adopt it into the shared owner so there's a
  // single refcount domain for the VkAccelerationStructure.
  RIAccelStructure blas{};
  if (blas.init(device, &asDesc) != RI_SUCCESS) {
    // Continuing would adopt a zeroed acceleration structure whose device
    // address is 0, and every TLAS instance referencing it would be invalid.
    // Drop the storage and keep any previously-built BLAS, exactly as the
    // storage-allocation failure above does.
    HPL_Error("System", false, "failed to construct acceleration structure for VB[%p]; skipping build",
          static_cast<void *>(this));
    m_blasStorage = {};
    return;
  }
  // Distinct name for the AS itself (was reusing the storage buffer's name).
  std::snprintf(dbgName, sizeof(dbgName), "VB[%p]:Blas", static_cast<void *>(this));
  blas.setDebugObjectName(device, dbgName);
  // If the address is zero/garbage every TLAS instance referencing it is
  // invalid. isEmpty()/getDeviceAddress() dispatch per backend; reading
  // blas.vk.* directly would read D3D12 union storage on a D3D12 device.
  HPL_Assert(!blas.isEmpty());
  HPL_Assert(blas.getDeviceAddress(device) != 0);
  m_blas = RISharedPointer<RIAccelStructure>(device, blas);

  struct RIBufferScratchAllocReq scratchReq = RIAllocBufferFromScratchAlloc(
      device, &cntx->accelScratchAlloc, buildScratchSize);
  RIBuildBlasDesc buildDesc = {};
  buildDesc.dst = m_blas.Get();
  buildDesc.src = nullptr;
  buildDesc.mode = RI_ACCEL_BUILD_MODE_BUILD;
  buildDesc.geometries = &geom;
  buildDesc.geometryNum = 1;
  buildDesc.scratchOffset = scratchReq.bufferOffset;
  buildDesc.scratchBuffer = &scratchReq.block.buffer;
  cmd->buildBlas(device, &buildDesc, 1);
  ++s_blasBuildSerial;

  m_blasGeneration = m_geometryGeneration;
  m_blasAllowsUpdate = deforming;
  m_blasVertexNum = vertexNum;
  m_blasIndexNum = indexNum;
  m_blasPositionBuffer = position->buffer.Get();
  m_blasIndexBuffer = m_indexBuffer.Get();
  m_blasUpdateScratchSize = updateScratchSize;
  m_blasRefitCount = 0;
  m_blasStorageBytes = storageSize;
  // The size query is recorded on a later frame, once this build has been
  // submitted (UpdateBlasCompaction).
  m_blasCompactState = compact ? 1 : 0;
}

namespace {
// Compacted-size queries shared by every vertex buffer. A BLAS holds one only
// for the few frames between its build and its compacting copy, so the pool
// size is also the most compactions that can be in flight at once -- which
// spreads a map load's worth of them over several frames.
struct BlasCompactionQueries {
  static constexpr uint32_t kQueryCount = 512;
  RIQueryPool pool;
  std::vector<uint32_t> free;
  bool failed = false;
};
BlasCompactionQueries s_blasCompaction;

bool BlasCompactionSupported(RIDevice *device) {
  // HPL_BLAS_COMPACTION=0 keeps every BLAS as built (debug A/B).
  static const bool kEnabled = [] {
    const char *v = std::getenv("HPL_BLAS_COMPACTION");
    return !(v && v[0] == '0' && v[1] == '\0');
  }();
  return kEnabled && !s_blasCompaction.failed &&
         device->accelerationStructureEnabled &&
         RIIsTargetSelected(RI_DEVICE_API_VK);
}

// Orders this frame's size queries and compacting copies after every earlier
// acceleration-structure write on the queue. Once per frame is enough: a
// barrier's first scope covers all commands submitted before it.
void BlasCompactionBarrier(RICmd *cmd, cGraphics *graphics) {
  static uint64_t s_frame = UINT64_MAX;
  if (s_frame == graphics->frameIndex)
    return;
  s_frame = graphics->frameIndex;
  cmd->vk_d3d12_memoryBarrier(
      {RI_RESOURCE_STATE_ACCEL_WRITE, RI_RESOURCE_STATE_ACCEL_READ,
       RI_STAGE_ACCEL_BUILD, RI_STAGE_ACCEL_BUILD});
}
} // namespace

void cVertexBuffer::CancelBlasCompaction() {
  // A query already recorded for this index is harmless: the next holder
  // resets the index before writing it, and reads only after its own write.
  if (m_blasCompactQuery != UINT32_MAX)
    s_blasCompaction.free.push_back(m_blasCompactQuery);
  m_blasCompactQuery = UINT32_MAX;
  m_blasCompactState = 0;
}

void cVertexBuffer::DisposeBlasCompaction(RIDevice *device) {
  s_blasCompaction.pool.dispose(device);
  s_blasCompaction.free.clear();
  s_blasCompaction.failed = false;
}

void cVertexBuffer::UpdateBlasCompaction(RICmd *cmd, RIDevice *device) {
  if (m_blasCompactState == 0)
    return;
  if (m_blas.isEmpty() || !BlasCompactionSupported(device)) {
    CancelBlasCompaction();
    return;
  }
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  auto &queries = s_blasCompaction;

  if (m_blasCompactState == 1) {
    if (queries.pool.isEmpty()) {
      if (!queries.pool.init(device, {RI_QUERY_TYPE_ACCEL_COMPACTED_SIZE,
                                      BlasCompactionQueries::kQueryCount})) {
        queries.failed = true;
        CancelBlasCompaction();
        return;
      }
      queries.pool.setDebugObjectName(device, "BlasCompactedSizeQueries");
      queries.free.resize(BlasCompactionQueries::kQueryCount);
      for (uint32_t i = 0; i < BlasCompactionQueries::kQueryCount; ++i)
        queries.free[i] = BlasCompactionQueries::kQueryCount - 1 - i;
    }
    if (queries.free.empty())
      return; // every query is in flight; try again next frame
    m_blasCompactQuery = queries.free.back();
    queries.free.pop_back();
    BlasCompactionBarrier(cmd, pGraphics);
    cmd->vk_d3d12_resetQueryPool(device, &queries.pool, m_blasCompactQuery, 1);
    cmd->vk_writeAccelCompactedSize(device, &queries.pool, m_blasCompactQuery,
                                    m_blas.Get());
    m_blasCompactTimeline = pGraphics->graphicsTimeline.pending() + 1;
    m_blasCompactState = 2;
    return;
  }

  // The result is only this BLAS's once the submit that wrote it has finished;
  // before that the index may still hold its previous holder's size.
  static uint64_t s_completedFrame = UINT64_MAX, s_completed = 0;
  if (s_completedFrame != pGraphics->frameIndex) {
    s_completedFrame = pGraphics->frameIndex;
    s_completed = pGraphics->graphicsTimeline.completed(device);
  }
  if (s_completed < m_blasCompactTimeline)
    return;
  uint64_t compactedSize = 0;
  if (!queries.pool.getResults(device, m_blasCompactQuery, 1, &compactedSize))
    return;
  CancelBlasCompaction(); // done with the query, whatever happens below
  if (compactedSize == 0 || compactedSize >= m_blasStorageBytes)
    return;

  ZoneScopedN("cVertexBuffer::CompactBlas");
  auto storage = RISharedPointer<RIBuffer>(
      device, RIBuffer::create(
                  device, {compactedSize,
                           RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE |
                               RI_BUFFER_USAGE_DEVICE_ADDRESS,
                           RI_MEMORY_DEVICE, 0}));
  // Either failure leaves the uncompacted BLAS in place.
  if (storage.isEmpty())
    return;
  RIAccelStructureDesc asDesc = {};
  asDesc.type = RI_ACCEL_STRUCTURE_TYPE_BOTTOM_LEVEL;
  asDesc.flags = m_blas->flags;
  asDesc.storage = storage.Get();
  asDesc.storageOffset = 0;
  asDesc.storageSize = compactedSize;
  RIAccelStructure compacted{};
  if (compacted.init(device, &asDesc) != RI_SUCCESS)
    return;
  char dbgName[128];
  std::snprintf(dbgName, sizeof(dbgName), "VB[%p]:BlasStorage(compact)",
                static_cast<void *>(this));
  storage->setDebugObjectName(device, dbgName);
  std::snprintf(dbgName, sizeof(dbgName), "VB[%p]:Blas(compact)",
                static_cast<void *>(this));
  compacted.setDebugObjectName(device, dbgName);

  BlasCompactionBarrier(cmd, pGraphics);
  cmd->vk_compactAccelStructure(device, &compacted, m_blas.Get());

  // The source must outlive the copy, and frames in flight still trace it.
  pGraphics->graphicsDefer.push(m_blas);
  pGraphics->graphicsDefer.push(m_blasStorage);
  static int64_t s_compacted = 0, s_savedBytes = 0;
  ++s_compacted;
  s_savedBytes += (int64_t)(m_blasStorageBytes - compactedSize);
  TracyPlot("BLAS compacted (cumulative)", s_compacted);
  TracyPlot("BLAS bytes saved by compaction (cumulative)", s_savedBytes);
  m_blas = RISharedPointer<RIAccelStructure>(device, compacted);
  m_blasStorage = storage;
  m_blasStorageBytes = compactedSize;
  // New address: every TLAS holding this BLAS has to rebuild.
  ++s_blasBuildSerial;
}

RIBuffer *cVertexBuffer::VertexElement::GetBuffer() const {
  return buffer.isEmpty() ? nullptr : buffer.Get();
}

RIBuffer *cVertexBuffer::GetIndexRIBuffer() const {
  return m_indexBuffer.isEmpty() ? nullptr : m_indexBuffer.Get();
}

// Hand every GPU buffer/AS this VB owns to the graphics deferral queue, freed
// once the GPU passes the next submit's timeline value (so an in-flight draw
// can't read a freed handle). Called from the destructor.
void cVertexBuffer::DeferOwnedResources() {
  CancelBlasCompaction();
  cGraphics* pGraphics = Interface<cGraphics>::Get();
  for (auto &element : m_vertexElements) {
    if (!element.buffer.isEmpty())
      pGraphics->graphicsDefer.push(element.buffer);
  }
  if (!m_indexBuffer.isEmpty())
    pGraphics->graphicsDefer.push(m_indexBuffer);
  if (!m_blas.isEmpty())
    pGraphics->graphicsDefer.push(m_blas);
  if (!m_blasStorage.isEmpty())
    pGraphics->graphicsDefer.push(m_blasStorage);
}

void cVertexBuffer::MarkGpuWritten(tVertexElementFlag aTypes) {
  // Same bookkeeping as UpdateData, minus the dirty bits: the GPU already holds
  // the data, so SubmitToGPU must not stage the (stale) shadow copy over it.
  const bool cpuClean = m_lastSubmitted == m_generation;
  m_generation++;
  m_gpuWriteCount++;
  if (aTypes & eVertexElementFlag_Position)
    m_geometryGeneration++;
  if (cpuClean)
    m_lastSubmitted = m_generation;
}

void cVertexBuffer::UpdateData(tVertexElementFlag aTypes, bool abIndices) {
  m_updateFlags |= aTypes;
  m_updateIndices |= abIndices;
  // Without this bump, SubmitToGPU short-circuits and the GPU buffers / BLAS
  // stay frozen at the last submitted state — silently breaking ray-traced
  // shadows for skinned meshes that re-skin into m_shadowData each frame.
  m_generation++;
  // Only geometry the BLAS reads invalidates it.
  if ((aTypes & eVertexElementFlag_Position) || abIndices)
    m_geometryGeneration++;
}

float *cVertexBuffer::GetFloatArray(eVertexBufferElement aElement) {
  auto element = std::find_if(
      m_vertexElements.begin(), m_vertexElements.end(),
      [aElement](const auto &element) { return element.type == aElement; });
  if (element != m_vertexElements.end()) {
    return reinterpret_cast<float *>(element->m_shadowData.data());
  }
  return nullptr;
}

int *cVertexBuffer::GetIntArray(eVertexBufferElement aElement) {
  auto element = std::find_if(
      m_vertexElements.begin(), m_vertexElements.end(),
      [aElement](const auto &element) { return element.type == aElement; });
  if (element != m_vertexElements.end()) {
    return reinterpret_cast<int *>(element->m_shadowData.data());
  }
  return nullptr;
}

unsigned char *cVertexBuffer::GetByteArray(eVertexBufferElement aElement) {
  auto element = std::find_if(
      m_vertexElements.begin(), m_vertexElements.end(),
      [aElement](const auto &element) { return element.type == aElement; });
  if (element != m_vertexElements.end()) {
    return element->m_shadowData.data();
  }
  return nullptr;
}

unsigned int *cVertexBuffer::GetIndices() { return m_indices.data(); }

void cVertexBuffer::ResizeArray(eVertexBufferElement aElement, int alSize) {
  auto element = std::find_if(
      m_vertexElements.begin(), m_vertexElements.end(),
      [aElement](const auto &element) { return element.type == aElement; });
  if (element != m_vertexElements.end()) {
    m_updateFlags |= element->flag;
    element->m_shadowData.resize(alSize * GetSizeFromHPL(element->format));
    m_generation++;
    if (aElement == eVertexBufferElement_Position)
      m_geometryGeneration++;
  }
}

void cVertexBuffer::ResizeIndices(int alSize) {
  m_updateIndices = true;
  m_indices.resize(alSize);
  m_generation++;
  m_geometryGeneration++;
}

const cVertexBuffer::VertexElement *
cVertexBuffer::GetElement(eVertexBufferElement elementType) {
  auto element = std::find_if(m_vertexElements.begin(), m_vertexElements.end(),
                              [elementType](const auto &element) {
                                return element.type == elementType;
                              });
  if (element != m_vertexElements.end()) {
    return &(*element);
  }
  return nullptr;
}

void cVertexBuffer::CreateElementArray(eVertexBufferElement aType,
                                         eVertexBufferElementFormat aFormat,
                                         int alElementNum,
                                         int alProgramVarIndex) {
  tVertexElementFlag elementFlag = GetVertexElementFlagFromEnum(aType);
  if (elementFlag & mVertexFlags) {
    HPL_Error("System", false, "Vertex element of type %d already present in buffer %d!", aType,
          this);
    return;
  }
  mVertexFlags |= elementFlag;

  VertexElement element;
  element.type = aType;
  element.flag = elementFlag;
  element.format = aFormat;
  element.num = alElementNum;
  element.programVarIndex = alProgramVarIndex;
  m_vertexElements.push_back(std::move(element));
}

int cVertexBuffer::GetVertexNum() {
  auto positionElement =
      std::find_if(m_vertexElements.begin(), m_vertexElements.end(),
                   [](const auto &element) {
                     return element.type == eVertexBufferElement_Position;
                   });
  HPL_Assert(positionElement != m_vertexElements.end(), "No position element found");
  return static_cast<int>(positionElement->NumElements());
}

int cVertexBuffer::GetIndexNum() { return static_cast<int>(m_indices.size()); }

cBoundingVolume cVertexBuffer::CreateBoundingVolume() {
  cBoundingVolume bv;
  if ((mVertexFlags & eVertexElementFlag_Position) == 0) {
    HPL_Warning("System", false, "Could not create bounding volume from buffer %d  because no "
            "position element was present!",
            this);
    return bv;
  }

  auto positionElement =
      std::find_if(m_vertexElements.begin(), m_vertexElements.end(),
                   [](const auto &element) {
                     return element.type == eVertexBufferElement_Position;
                   });

  if (positionElement == m_vertexElements.end()) {
    return bv;
  }

  if (positionElement->format != eVertexBufferElementFormat_Float) {
    HPL_Warning("System", false, "Could not breate bounding volume since postion was not for format "
            "float in buffer %d!",
            this);
    return bv;
  }

  bv.AddArrayPoints(
      reinterpret_cast<float *>(positionElement->m_shadowData.data()),
      GetVertexNum());
  bv.CreateFromPoints(static_cast<int>(positionElement->num));

  return bv;
}

void cVertexBuffer::Draw(eVertexBufferDrawType aDrawType) {}

// DrawPacket cVertexBuffer::resolveGeometryBinding(
//     uint32_t frameIndex, std::span<eVertexBufferElement> elements) {
//     DrawPacket packet;
//     packet.m_type = DrawPacket::DrawIndvidualBuffers;
//     if(m_updateFlags) {
//         for (auto& element : m_vertexElements) {
//             const bool isDynamicAccess = detail::IsDynamicMemory(mUsageType);
//             const bool isUpdate = (m_updateFlags & element.m_flag) > 0;
//             if (isUpdate) {
//                 element.m_activeCopy = isDynamicAccess ?
//                 ((element.m_activeCopy + 1) % ForgeRenderer::SwapChainLength)
//                 : 0; size_t minimumSize = element.m_shadowData.size() *
//                 (isDynamicAccess ? ForgeRenderer::SwapChainLength: 1); if
//                 (!isDynamicAccess || elemenm_programVarIndex t.m_buffer.m_handle == nullptr ||
//                 element.m_buffer.m_handle->mSize > minimumSize) {
//                     // wait for any buffers updating before creating a new
//                     buffer waitForToken(&m_bufferSync);
//                     element.m_buffer.Load([&](Buffer** buffer) {
//                         BufferLoadDesc loadDesc = {};
//                         loadDesc.ppBuffer = buffer;
//                         loadDesc.mDesc.mDescriptors =
//                         DESCRIPTOR_TYPE_VERTEX_BUFFER;
//                         loadDesc.mDesc.mMemoryUsage =
//                         detail::toMemoryUsage(mUsageType);
//                         loadDesc.mDesc.mSize = minimumSize;
//                         if (detail::IsDynamicMemory(mUsageType)) {
//                             loadDesc.mDesc.mFlags =
//                             BUFFER_CREATION_FLAG_PERSISTENT_MAP_BIT;
//                         } else {
//                             loadDesc.pData = element.m_shadowData.data();
//                         }
//                         addResource(&loadDesc, &m_bufferSync);
//                         return true;
//                     });
//                 }
//                 if (isDynamicAccess) {
//                     ASSERT(element.m_buffer.IsValid() && "Buffer not
//                     initialized"); BufferUpdateDesc updateDesc = {
//                     element.m_buffer.m_handle }; updateDesc.mSize =
//                     element.m_shadowData.size(); updateDesc.mDstOffset =
//                     element.m_activeCopy * updateDesc.mSize;
//                     beginUpdateResource(&updateDesc);
//                     std::copy(element.m_shadowData.begin(),
//                     element.m_shadowData.end(),
//                     reinterpret_cast<uint8_t*>(updateDesc.pMappedData));
//                     endUpdateResource(&updateDesc, &m_bufferSync);
//                 }
//             }
//         }
//         m_updateFlags = 0;
//     }
//     if (m_updateIndices) {
//         const bool isDynamicAccess = detail::IsDynamicMemory(mUsageType);
//         size_t minimumSize = m_indices.size() * (isDynamicAccess ?
//         ForgeRenderer::SwapChainLength : 1) * sizeof(uint32_t); if
//         (!isDynamicAccess || m_indexBuffer.m_handle == nullptr ||
//         m_indexBuffer.m_handle->mSize > minimumSize) {
//             waitForToken(&m_bufferSync);
//             m_indexBuffer.Load([&](Buffer** buffer) {
//                 BufferLoadDesc loadDesc = {};
//                 loadDesc.ppBuffer = &m_indexBuffer.m_handle;
//                 loadDesc.mDesc.mDescriptors = DESCRIPTOR_TYPE_INDEX_BUFFER;
//                 loadDesc.mDesc.mMemoryUsage =
//                 detail::toMemoryUsage(mUsageType); loadDesc.mDesc.mSize =
//                 minimumSize; if (isDynamicAccess) {
//                     loadDesc.mDesc.mFlags =
//                     BUFFER_CREATION_FLAG_PERSISTENT_MAP_BIT;
//                 } else {
//                     loadDesc.pData = m_indices.data();
//                 }
//                 addResource(&loadDesc, &m_bufferSync);
//                 return true;
//             });
//         }
//         if (isDynamicAccess) {
//             ASSERT(m_indexBuffer.IsValid() && "Buffer not initialized");
//             m_indexBufferActiveCopy = isDynamicAccess ?
//             ((m_indexBufferActiveCopy + 1) % ForgeRenderer::SwapChainLength)
//             : 0;

//            BufferUpdateDesc updateDesc = { m_indexBuffer.m_handle };
//            updateDesc.mSize =  m_indices.size() * sizeof(uint32_t);
//            updateDesc.mDstOffset = m_indexBufferActiveCopy *
//            updateDesc.mSize; beginUpdateResource(&updateDesc);
//            std::copy(m_indices.begin(), m_indices.end(),
//            reinterpret_cast<uint32_t*>(updateDesc.pMappedData));
//            endUpdateResource(&updateDesc, &m_bufferSync);
//        }
//        m_updateIndices = false;
//    }

//    // GeometryBinding binding = {};
//    packet.m_indvidual.m_numStreams = 0;
//    for (auto& targetEle : elements) {
//        auto found = std::find_if(m_vertexElements.begin(),
//        m_vertexElements.end(), [&](auto& element) {
//            return element.m_type == targetEle;
//        });
//        ASSERT(found != m_vertexElements.end() && "Element not found");
//        auto& stream =
//        packet.m_indvidual.m_vertexStream[packet.m_indvidual.m_numStreams++];
//        stream.m_buffer = &found->m_buffer;
//        stream.m_offset = found->m_activeCopy * found->m_shadowData.size();
//        stream.m_stride = found->Stride();
//    }
//    const int requestNumIndecies = GetRequestNumberIndecies();
//    const uint32_t numIndecies = (requestNumIndecies >= 0) ?
//    requestNumIndecies : static_cast<uint32_t>(m_indices.size()) ;
//    packet.m_indvidual.m_indexStream.m_offset = m_indexBufferActiveCopy *
//    m_indices.size() * sizeof(uint32_t); packet.m_indvidual.m_numIndices =
//    numIndecies; packet.m_indvidual.m_indexStream.buffer = &m_indexBuffer;
//    return packet;
//}

void cVertexBuffer::UnBind() { }

cVertexBuffer *cVertexBuffer::CreateCopy(eVertexBufferType aType,
                                           eVertexBufferUsageType aUsageType,
                                           tVertexElementFlag alVtxToCopy) {
  auto *vertexBuffer =
      new cVertexBuffer(mType, mDrawType, aUsageType, GetVertexNum(), GetIndexNum());
  vertexBuffer->m_indices = m_indices;

  for (auto element : m_vertexElements) {
    if (element.flag & alVtxToCopy) {
      auto &vb = vertexBuffer->m_vertexElements.emplace_back(element);
      vertexBuffer->mVertexFlags |= element.flag;
      // The copied VertexElement inherited the source's GPU-buffer shared_ptr
      // and its m_internalBufferSize. The copy needs its own GPU storage
      // (otherwise its first UpdateData would stage into the source's buffer),
      // so drop both — SubmitToGPU's first run will allocate fresh. Dropping the
      // shared reference here does NOT dispose (the source VB still holds one).
      vb.buffer = {};
      vb.m_internalBufferSize = 0;
    }
  }
  vertexBuffer->Compile(0); // actually create the buffers
  return vertexBuffer;
}

} // namespace hpl
