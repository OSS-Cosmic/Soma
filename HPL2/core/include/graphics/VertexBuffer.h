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

#ifndef HPL_VERTEXBUFFER_H
#define HPL_VERTEXBUFFER_H

#include "graphics/GraphicsTypes.h"
#include "system/Trace.h"
#include "math/MathTypes.h"
#include "system/SystemTypes.h"
#include "math/BoundingVolume.h"

#include "graphics/RITypes.h"
#include "graphics/Graphics.h"
#include "system/Event.h"

#include <cassert>
#include <algorithm>
#include <array>
#include <memory>
#include <span>
#include <vector>

namespace hpl {

class cBoundingVolume;

// The single concrete vertex buffer. CPU-side geometry building + shadow data
// plus the RI (Vulkan) GPU stream / BLAS management. Formerly split across the
// abstract iVertexBuffer interface and its sole implementation VertexBuffer_RI;
// collapsed into one type now that there is only one backend.
class cVertexBuffer {
public:
  static size_t GetSizeFromHPL(eVertexBufferElementFormat format);

  struct VertexElement {
  public:
    // GPU buffer, shared-owned; the owning cVertexBuffer defers its disposal to
    // Interface<cGraphics>::Get()->graphicsDefer on regrow / teardown. Borrow the raw handle via GetBuffer().
    RISharedPointer<RIBuffer> buffer;
    RIBuffer *GetBuffer() const;
    eVertexBufferElementFormat format =
        eVertexBufferElementFormat::eVertexBufferElementFormat_Float;
    eVertexBufferElement type =
        eVertexBufferElement::eVertexBufferElement_Position;
    tVertexElementFlag flag = 0;
    size_t num = 0;
    int programVarIndex = 0; // for legacy behavior

    size_t Stride() const;
    size_t NumElements() const;

    template <typename TData> std::span<TData> GetElements() {
      HPL_Assert(sizeof(TData) == Stride(), "Data must be same size as stride");
      return std::span<TData *>(reinterpret_cast<TData *>(m_shadowData.data()),
                                m_shadowData.size() / Stride());
    }

    std::span<uint8_t> Data() const { return m_shadowData; }

    template <typename TData> TData &GetElement(size_t index) {
      HPL_Assert(sizeof(TData) <= Stride(), "Date must be less than or equal to stride");
      return *reinterpret_cast<TData *>(m_shadowData.data() + index * Stride());
    }

    template <typename TData> const TData &GetElement(size_t index) const {
      HPL_Assert(sizeof(TData) <= Stride(), "Date must be less than or equal to stride");
      return *reinterpret_cast<TData *>(m_shadowData.data() + index * Stride());
    }

  private:
    mutable size_t m_activeCopy = 0;         // the active copy of the data
    mutable size_t m_internalBufferSize = 0; // the size of the internal buffer
    mutable std::vector<uint8_t> m_shadowData = {};
    friend class cVertexBuffer;
  };

  cVertexBuffer(eVertexBufferType aType,
			eVertexBufferDrawType aDrawType,eVertexBufferUsageType aUsageType,
			int alReserveVtxSize = 0,int alReserveIdxSize = 0);
  ~cVertexBuffer();

  inline eVertexBufferType GetType() const { return mType; }

  void CreateShadowDouble(bool abUpdateData);

  void CreateElementArray(eVertexBufferElement aType,
                          eVertexBufferElementFormat aFormat,
                          int alElementNum,
                          int alProgramVarIndex = 0);

  void AddVertexVec3f(eVertexBufferElement aElement, const cVector3f &avVtx);
  void AddVertexVec4f(eVertexBufferElement aElement, const cVector3f &avVtx,
                      float afW);
  void AddVertexColor(eVertexBufferElement aElement, const cColor &aColor);
  void AddIndex(unsigned int alIndex);

  bool Compile(tVertexCompileFlag aFlags);
  void UpdateData(tVertexElementFlag aTypes, bool abIndices);

  void Transform(const cMatrixf &mtxTransform);

  void Draw(eVertexBufferDrawType aDrawType = eVertexBufferDrawType_LastEnum);
  void Bind();
  void UnBind();
  void DrawIndices(unsigned int *apIndices, int alCount,
                   eVertexBufferDrawType aDrawType);

  struct GeometryBinding {
    struct VertexGeometryEntry {
      VertexElement *element;
      uint64_t offset;
    };
    struct VertexIndexEntry {
      std::shared_ptr<RIBuffer> m_buffer;
      uint64_t offset;
      uint32_t numIndicies;
    };
    std::array<VertexGeometryEntry, eVertexBufferElement_LastEnum>
        m_vertexElement; // elements are in the order they are requested
    VertexIndexEntry m_indexBuffer;
  };

  // Hand every owned GPU buffer/AS to Interface<cGraphics>::Get()->graphicsDefer (deferred dispose past
  // the next submit). Called from the destructor.
  void DeferOwnedResources();
  // Uploads dirty vertex/index streams (allocates GPU buffers on first submit /
  // shadow-data growth). No-op when nothing changed since the last submit.
  void SubmitToGPU(RIDevice *device);
  uint32_t StreamAllocationVersion() const { return m_streamAllocationVersion; }
  uint32_t GeometryGeneration() const { return m_generation; }
  // Revision of the CPU shadow data only: GeometryGeneration minus the
  // MarkGpuWritten bumps. For CPU-side readers of GetFloatArray, which see
  // nothing new when only the GPU wrote.
  uint32_t CpuGeneration() const { return m_generation - m_gpuWriteCount; }
  // The streams in `aTypes` were rewritten on the GPU (compute skinning) and
  // the CPU shadow data was not. Bumps the generations so the BLAS refits,
  // without marking the streams dirty for upload.
  void MarkGpuWritten(tVertexElementFlag aTypes);
  // Ensures streams are uploaded (calls SubmitToGPU), then (re)builds the BLAS
  // if it is missing or was built from an older geometry generation. Only call
  // for renderables that are TLAS instances; particles/billboards/beams/ropes/
  // decals just use SubmitToGPU. The build is recorded into `cmd`; the caller
  // must ensure it completes before the BLAS is read (e.g. via the accel-build
  // barrier before the TLAS build).
  bool BlasCurrent() const {
    return m_generation == m_lastSubmitted && !m_blas.isEmpty() &&
           m_blasGeneration == m_geometryGeneration;
  }
  void BuildBlas(RICmd *cmd, RIDevice *device,
                 cGraphics::FrameContext *cntx);
  // Counts every BLAS build or refit recorded by any vertex buffer. A refit
  // keeps the BLAS address, so a TLAS that wants to skip its own rebuild
  // compares this instead of its instance records.
  static uint64_t BlasBuildSerial() { return s_blasBuildSerial; }

  // A static mesh's BLAS is built once and traced for the rest of the map, so
  // it is built with ALLOW_COMPACTION and later swapped for a compacted copy.
  // That takes a few frames: the compacted size has to come back from the GPU
  // first. While this is true, call UpdateBlasCompaction once a frame, before
  // reading accelStructure() -- the swap changes the BLAS address. Vulkan only;
  // elsewhere the BLAS just stays as built.
  bool BlasCompactionPending() const { return m_blasCompactState != 0; }
  void UpdateBlasCompaction(RICmd *cmd, RIDevice *device);
  // Releases the shared compacted-size query pool. Before device teardown.
  static void DisposeBlasCompaction(RIDevice *device);

  cVertexBuffer *CreateCopy(eVertexBufferType aType,
                            eVertexBufferUsageType aUsageType,
                            tVertexElementFlag alVtxToCopy);

  cBoundingVolume CreateBoundingVolume();

  int GetVertexNum();
  int GetIndexNum();

  int GetElementNum(eVertexBufferElement aElement);
  eVertexBufferElementFormat GetElementFormat(eVertexBufferElement aElement);
  int GetElementProgramVarIndex(eVertexBufferElement aElement);

  float *GetFloatArray(eVertexBufferElement aElement);
  int *GetIntArray(eVertexBufferElement aElement);
  unsigned char *GetByteArray(eVertexBufferElement aElement);

  unsigned int *GetIndices();

  void ResizeArray(eVertexBufferElement aElement, int alSize);
  void ResizeIndices(int alSize);

  // Set the number of elements to draw. If < 0, draw all indices.
  void SetElementNum(int alNum) { mlElementNum = alNum; }
  int GetElementNum() { return mlElementNum; }

  tVertexElementFlag GetVertexElementFlags() { return mVertexFlags; }

  const cVertexBuffer::VertexElement *GetElement(eVertexBufferElement elementType);
  // Borrow the BLAS / index buffer; null when none has been built/allocated.
  RIAccelStructure *accelStructure() { return m_blas.isEmpty() ? nullptr : m_blas.Get(); }
  RIBuffer *GetIndexRIBuffer() const;

  // Bindless-slot cleanup hook. GlobalManagedSets::submitObject binds an
  // EventHandler (stored in its object-slot cache) to this event; on destruction
  // the VB Signals it so the set bumps this VB's object-slot reuse generation,
  // invalidating anything holding a cached reference to the slot before the
  // now-freed vertex buffer-device-address is dereferenced -> GPUVM fault.
  Event<> &OnDestroyed() { return m_onDestroyed; }

  // Geometry-invalidation hook. Signaled whenever this VB's GPU geometry is
  // rebuilt in a way that can move triangles around — Compile() (incl. the
  // CreateCopy finalize) and the SubmitToGPU realloc path (first submit,
  // shadow-data growth, CreateCopy sentinel). A consumer that caches a
  // primitiveIndex / BDA per object slot can bind a handler here to bump that
  // slot's reuse generation, so the cached reference self-invalidates before the
  // now-stale vertex/index BDA is dereferenced -> OOB read -> GPUVM fault. Plain
  // UpdateData() re-uploads (same buffer, same triangle count) do NOT signal, so
  // animated meshes are not over-invalidated. Currently no subscriber:
  // GlobalManagedSets detects the same condition itself by comparing the VB's
  // index count per submit.
  Event<> &OnGeometryChanged() { return m_onGeometryChanged; }

protected:
  static void
  PushVertexElements(std::span<const float> values,
                     eVertexBufferElement elementType,
                     std::span<cVertexBuffer::VertexElement> elements);

  eVertexBufferType mType;
  tVertexElementFlag mVertexFlags;
  eVertexBufferDrawType mDrawType;
  eVertexBufferUsageType mUsageType;

  int mlReservedVtxSize;
  int mlReservedIdxSize;

  int mlElementNum;

  bool mbTangents;

  std::vector<VertexElement> m_vertexElements = {};
  RISharedPointer<RIBuffer> m_indexBuffer;
  std::vector<uint32_t> m_indices = {};

  uint32_t m_generation = 0;
  uint32_t m_lastSubmitted = 0;
  uint32_t m_streamAllocationVersion = 0;
  uint32_t m_gpuWriteCount = 0; // MarkGpuWritten calls, see CpuGeneration()
  // Bumped only when positions or indices change: colour / UV / normal-only
  // updates (billboard fades, beam colours, skinned normals) re-upload streams
  // through m_generation but leave the BLAS valid.
  uint32_t m_geometryGeneration = 0;
  uint32_t m_blasGeneration = 0; // m_geometryGeneration at the last BLAS build/refit

  // In-place refit state for deforming (Dynamic / Stream) meshes. A refit needs
  // the BLAS built with ALLOW_UPDATE over the same primitive layout and the
  // same input buffers; anything else takes a full build.
  bool m_blasAllowsUpdate = false;
  uint32_t m_blasVertexNum = 0;
  uint32_t m_blasIndexNum = 0;
  const RIBuffer *m_blasPositionBuffer = nullptr;
  const RIBuffer *m_blasIndexBuffer = nullptr;
  uint64_t m_blasUpdateScratchSize = 0;
  uint32_t m_blasRefitCount = 0; // refits since the last full build
  inline static uint64_t s_blasBuildSerial = 0;

  // 0 none, 1 waiting for a free size query, 2 size query recorded.
  uint8_t m_blasCompactState = 0;
  uint32_t m_blasCompactQuery = UINT32_MAX;
  uint64_t m_blasCompactTimeline = 0; // graphics timeline value of the query
  uint64_t m_blasStorageBytes = 0;
  void CancelBlasCompaction();

  size_t m_indexBufferActiveCopy = 0;
  size_t m_indexBufferCapacity = 0; // bytes allocated in m_indexBuffer
  tVertexElementFlag m_updateFlags = 0; // update no need to rebuild buffers
  bool m_updateIndices = false;

  // Cached BLAS built on first BuildBlas call. Shared-owned; the old value is
  // deferred to Interface<cGraphics>::Get()->graphicsDefer on rebuild / teardown so it outlives any
  // in-flight build.
  RISharedPointer<RIBuffer> m_blasStorage;
  RISharedPointer<RIAccelStructure> m_blas;

  // Signaled in the destructor; GlobalManagedSets connects a per-slot destroy
  // handler (owned by its object-slot cache) to it.
  Event<> m_onDestroyed;

  // Signaled on geometry rebuild (Compile / SubmitToGPU realloc). See
  // OnGeometryChanged() above.
  Event<> m_onGeometryChanged;

  friend struct VertexElement;
};

} // namespace hpl

#endif // HPL_VERTEXBUFFER_H
