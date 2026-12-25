#include <cstdlib>
#include <atomic>
/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see
 <https://www.gnu.org/licenses/>.
 */

#include "graphics/Color.h"
#include "graphics/GpuSkinningPass.h"
#include "scene/World.h"

#include <tracy/Tracy.hpp>
#include <unordered_map>

#include <tinyxml2.h>

#include "system/LowLevelSystem.h"
#include "system/Script.h"
#include "system/String.h"

#include "math/Math.h"
#include "math/MathTypes.h"

#include "engine/Engine.h"

#include "LightChange.h"
#include "graphics/GlobalManagedSets.h"
#include "graphics/GraphicUtils.h"
#include "graphics/Graphics.h"
#include "graphics/HybridRenderer.h"
#include "graphics/Image.h"
#include "graphics/Material.h"
#include "graphics/Mesh.h"
#include "graphics/MeshCreator.h"
#include "graphics/RIResourceUploader.h"
#include "graphics/Renderer.h"
#include "graphics/SubMesh.h"
#include "graphics/VertexBuffer.h"

#include "resources/EntFileManager.h"
#include "resources/FileSearcher.h"
#include "resources/LowLevelResources.h"
#include "resources/MaterialManager.h"
#include "resources/ParticleManager.h"
#include "resources/Resources.h"
#include "resources/ScriptManager.h"
#include "resources/SoundEntityManager.h"
#include "resources/TextureManager.h"
#include "resources/XmlHelper.h"

#include "scene/Beam.h"
#include "scene/BillBoard.h"
#include "scene/Decal.h"
#include "scene/DummyRenderable.h"
#include "scene/FogArea.h"
#include "scene/GuiSetEntity.h"
#include "scene/LensFlare.h"
#include "scene/LightArea.h"
#include "scene/LightBox.h"
#include "scene/LightDirectional.h"
#include "scene/LightPoint.h"
#include "scene/LightSpot.h"
#include "scene/MeshEntity.h"
#include "scene/Node3D.h"
#include "scene/ParticleEmitter.h"
#include "scene/EnvironmentParticles.h"
#include "resources/XmlHelper.h"
#include "resources/HpmMapAdapter.h"
#include "scene/ParticleSystem.h"
#include "scene/RopeEntity.h"
#include "scene/Scene.h"
#include "scene/SoundEntity.h"
#include "sound/SoundEntityData.h"
#include "sound/SoundEvent.h"

#include "system/Platform.h"
#include "system/System.h"

#include "sound/Sound.h"
#include "sound/SoundEntityData.h"
#include "sound/SoundHandler.h"

#include "physics/Physics.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsJoint.h"
#include "physics/PhysicsWorld.h"

#include "ai/AI.h"
#include "ai/AINodeContainer.h"
#include "ai/AINodeGenerator.h"
#include "ai/AStar.h"

#include "haptic/Haptic.h"
#include "haptic/LowLevelHaptic.h"

#include <algorithm>
#include <cstdint>
#include <utility>
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include <angelscript.h>
#include "scriptarray.h"

namespace hpl {

namespace {

//-----------------------------------------------------------------------
// Morton (Z-order) helpers for decal locality. Spread the low 10 bits of
// each axis so a 30-bit interleaved code keeps spatially-near points near
// in linear order. See cWorld::Compile for why decals are sorted this way.
//-----------------------------------------------------------------------

inline uint32_t Part1By2(uint32_t v) {
  v &= 0x000003ffu; // keep 10 bits
  v = (v ^ (v << 16)) & 0xff0000ffu;
  v = (v ^ (v << 8)) & 0x0300f00fu;
  v = (v ^ (v << 4)) & 0x030c30c3u;
  v = (v ^ (v << 2)) & 0x09249249u;
  return v;
}

inline uint32_t MortonCode3D(uint32_t x, uint32_t y, uint32_t z) {
  return (Part1By2(z) << 2) | (Part1By2(y) << 1) | Part1By2(x);
}

} // namespace

namespace detail {

bool IsReallocBuffer(size_t len, size_t &reserved) {
  if (len <= reserved)
    return false;
  while (len > reserved) {
    if (reserved == 0) {
      reserved = 1;
    } else {
      reserved *= 2;
    }
  }
  return true;
}
} // namespace detail
//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

struct cWorld::TlasScratch {
  // Packed base record of one renderable, in traversal order. The transform
  // revision stands in for the model matrix.
  struct CachedInstance {
    VkAccelerationStructureInstanceKHR record{};
    iRenderable *object = nullptr;
    int transformRevision = 0;
    uint32_t flags = 0;
    bool forceOpaque = false;
    bool allShadows = false;
    bool translucent = false;
  };
  std::vector<CachedInstance> cached;
  // Direct-mapped and valid for one walk only (`batch`): editor and viewport
  // passes can mutate texture slots later in the frame.
  struct MaterialEntry {
    cMaterial *material = nullptr;
    uint64_t batch = 0;
    uint32_t id = UINT32_MAX;
    bool opaque = false;
  };
  std::vector<MaterialEntry> materials = std::vector<MaterialEntry>(1024);
  uint64_t batch = 0;
  bool builtEmpty = false;
  std::vector<VkAccelerationStructureInstanceKHR> instances;
  // What the instance buffer holds, record for record, up to its size.
  std::vector<VkAccelerationStructureInstanceKHR> uploaded;
  // The TLAS was built from `uploaded` when the BLAS serial had this value.
  bool builtFromUploaded = false;
  uint64_t builtBlasSerial = 0;
  // Build sizes for `sizedInstances` instances; they only grow with the count.
  uint32_t sizedInstances = 0;
  bool sized = false;
  uint64_t storageSize = 0;
  uint64_t buildScratchSize = 0;
};

cWorld::cWorld(tString asName, cGraphics *apGraphics, cResources *apResources,
               cSound *apSound, cPhysics *apPhysics, cScene *apScene,
               cSystem *apSystem, cAI *apAI, cHaptic *apHaptic) {
  mpGraphics = apGraphics;
  mpResources = apResources;
  mpSound = apSound;
  mpPhysics = apPhysics;
  mpScene = apScene;
  mpSystem = apSystem;
  mpAI = apAI;
  mpHaptic = apHaptic;

  mpRootNode = hplNew(cNode3D, ());

  msName = asName;

  mbActive = true;

  mAmbientColor = cColor(0, 0);

  mbIsSoundEmitter = false;

  mlSoundCreationIDCount = 0;

  mpPhysicsWorld = NULL;
  mbAutoDeletePhysicsWorld = false;

  //////////////////////////////
  // Sky box
  mpSkyBoxVtxBuffer =
      mpGraphics ? mpGraphics->GetMeshCreator()->CreateSkyBoxVertexBuffer(1)
                 : nullptr;
  mbAutoDestroySkybox = false;
  mbSkyBoxActive = false;
  mSkyBoxColor = cColor(1, 1);

  //////////////////////////////
  // Fog
  mbFogActive = false;
  mfFogStart = 0;
  mfFogEnd = 10;
  mfFogFalloffExp = 1;
  mFogColor = cColor(1, 1);
  mbFogCulling = true;

  msFilePath = _W("");
}

//-----------------------------------------------------------------------

cWorld::~cWorld() {
  // The decal / fog / light buffers (and the decal diffuse-Image pins) are
  // pinned every frame in PrepareFrame, so the last frame's copies outlive
  // teardown on their own once the GPU passes — nothing to dispose here.
  if (mpSkyBoxVtxBuffer)
    hplDelete(mpSkyBoxVtxBuffer);
  if (mpSkyBoxImage && mbAutoDestroySkybox) {
    mpResources->GetTextureManager()->Destroy(mpSkyBoxImage);
  }

  DestroyAllEntities(0);

  hplDelete(mpRootNode);
}

void cWorld::DestroyAllEntities(tWorldDestroyAllFlag aFlags) {
  for (auto it = mlstForceFields.begin(); it != mlstForceFields.end();) {
    auto field = *it;
    if (field->IsStatic() &&
        (aFlags & eWorldDestroyAllFlag_SkipStaticEntities)) {
      ++it;
      continue;
    }
    mWorldEntityIDs.erase(field->mID);
    it = mlstForceFields.erase(it);
    hplDelete(field);
  }
  if ((aFlags & eWorldDestroyAllFlag_SkipStaticEntities) == 0) {
    STLDeleteAll(mlstStaticMeshEntities);

    // Decals are static. Each cDecal owns its material via a
    // SharedResourceHandle, released automatically when the decal is deleted.
    STLDeleteAll(mvDecals);
  }

  STLDeleteAll(mlstDynamicMeshEntities);
  STLDeleteAll(mlstLights);
  STLDeleteAll(mlstBillboards);
  while (!mvLensFlares.empty())
    DestroyLensFlare(mvLensFlares.back());
  STLDeleteAll(mlstBeams);
  if (mpEnvironmentParticles) {
    RemoveRenderableFromContainer(mpEnvironmentParticles);
    hplDelete(mpEnvironmentParticles);
    mpEnvironmentParticles = nullptr;
    mbEnvironmentParticlesActive = false;
  }
  STLDeleteAll(mlstParticleSystems);
  STLDeleteAll(mlstGuiSetEntities);
  STLDeleteAll(mlstRopeEntities);
  STLDeleteAll(mlstFogAreas);
  STLDeleteAll(mlstStartPosEntities);
  STLMapDeleteAll(m_mapAreaEntities);

  STLDeleteAll(mlstAINodeContainers);
  STLDeleteAll(mlstAStarHandlers);
  STLMapDeleteAll(m_mapTempNodes);

  if ((aFlags & eWorldDestroyAllFlag_SkipPhysics) == 0) {
    if (mpPhysicsWorld && mbAutoDeletePhysicsWorld)
      mpPhysics->DestroyWorld(mpPhysicsWorld);
  }

  // So that bodies can stop sound entities on destruction.
  STLDeleteAll(mlstSoundEntities);
}

//-----------------------------------------------------------------------

void cWorld::Update(float afTimeStep) {
  mForceFieldSwayTime += afTimeStep;
  for (auto it = mlstForceFields.begin(); it != mlstForceFields.end();) {
    cForceField *f = *it;
    if (f->IsActive())
      f->UpdateLogic(afTimeStep);
    if (f->mAutoRemove && f->IsDead()) {
      mWorldEntityIDs.erase(f->mID);
      it = mlstForceFields.erase(it);
      hplDelete(f);
    } else
      ++it;
  }

  START_TIMING(Physics);
  if (mpPhysicsWorld)
    mpPhysicsWorld->Update(afTimeStep);
  STOP_TIMING(Physics);

  START_TIMING(Entities);
  UpdateEntities(afTimeStep);
  STOP_TIMING(Entities);

  START_TIMING(Particles);
  UpdateParticles(afTimeStep);
  STOP_TIMING(Particles);

  START_TIMING(Lights);
  UpdateLights(afTimeStep);
  STOP_TIMING(Lights);

  START_TIMING(SoundEntities);
  UpdateSoundEntities(afTimeStep);
  STOP_TIMING(SoundEntities);

  // Decal materials never enter the render list, so tick their UV animation
  // here, once per render frame as cRenderList2::AddObject does for meshes
  // (a material shared with a mesh is then not advanced twice).
  for (uint32_t lIdx : mvAnimatedDecals) {
    cMaterial *pMat = lIdx < mvDecals.size() && mvDecals[lIdx]
                          ? mvDecals[lIdx]->GetMaterial()
                          : nullptr;
    if (pMat &&
        pMat->GetRenderFrameCount() != iRenderer::GetRenderFrameCount()) {
      pMat->SetRenderFrameCount(iRenderer::GetRenderFrameCount());
      pMat->UpdateBeforeRendering(afTimeStep);
    }
  }
}

//-----------------------------------------------------------------------

void cWorld::VariableUpdate(float afFrameTime) {
  // Not in the logic step: SOMA's descent moves the field at 12.75 m/s, and
  // jumps of up to 21 cm at 60 Hz make it flicker at any other frame rate. Retail moves
  // it here too.
  if (mbEnvironmentParticlesActive)
    mpEnvironmentParticles->UpdateMotion(afFrameTime);
}

//-----------------------------------------------------------------------

void cWorld::PreUpdate(float afTotalTime, float afTimeStep) {
  mpSound->GetSoundHandler()->SetSilent(true);

  while (afTotalTime > 0) {
    if (mpPhysicsWorld)
      mpPhysicsWorld->Update(afTimeStep);
    UpdateParticles(afTimeStep);

    afTotalTime -= afTimeStep;
  }

  mpSound->GetSoundHandler()->SetSilent(false);
}

//-----------------------------------------------------------------------

cRenderableSet *cWorld::GetRenderableSet(eWorldContainerType aType) {
  return &mvRenderableSets[aType];
}

//-----------------------------------------------------------------------

void cWorld::SetPhysicsWorld(iPhysicsWorld *apWorld, bool abAutoDelete) {
  mpPhysicsWorld = apWorld;
  mbAutoDeletePhysicsWorld = abAutoDelete;
  if (mpPhysicsWorld)
    mpPhysicsWorld->SetWorld(this);
}

iPhysicsWorld *cWorld::GetPhysicsWorld() { return mpPhysicsWorld; }

//-----------------------------------------------------------------------

static void CheckMinMaxUpdate(cVector3f &avMin, cVector3f &avMax,
                              const cVector3f &avLocalMin,
                              const cVector3f &avLocalMax) {
  if (avMin.x > avLocalMin.x)
    avMin.x = avLocalMin.x;
  if (avMax.x < avLocalMax.x)
    avMax.x = avLocalMax.x;

  if (avMin.y > avLocalMin.y)
    avMin.y = avLocalMin.y;
  if (avMax.y < avLocalMax.y)
    avMax.y = avLocalMax.y;

  if (avMin.z > avLocalMin.z)
    avMin.z = avLocalMin.z;
  if (avMax.z < avLocalMax.z)
    avMax.z = avLocalMax.z;
}

//-----------------------------------------------------------------------

void cWorld::Compile(bool abCalcPhysicsWorldSize) {
  // Only statics freeze; the dynamic set keeps refreshing AABBs every frame.
  mvRenderableSets[eWorldContainerType_Static].Compile();
  CompileDecals();

  if (mpPhysicsWorld && abCalcPhysicsWorldSize) {
    cVector3f vMin, vMax;
    bool bHasBounds =
        mvRenderableSets[eWorldContainerType_Static].GetBounds(vMin, vMax);

    // Entities (props, doors, elevators, ...) can carry collision that reaches
    // past the raw level-geometry bounds above, so fold the dynamic set in too.
    // Otherwise this recompute can shrink the physics world below
    // entity-provided floors/walls, and the broadphase AABB query used by every
    // collision check silently rejects anything outside it from then on.
    cVector3f vDynMin, vDynMax;
    if (mvRenderableSets[eWorldContainerType_Dynamic].GetBounds(vDynMin,
                                                                vDynMax)) {
      if (bHasBounds) {
        CheckMinMaxUpdate(vMin, vMax, vDynMin, vDynMax);
      } else {
        vMin = vDynMin;
        vMax = vDynMax;
        bHasBounds = true;
      }
    }

    // Renderable bounds don't cover collision: static physics bodies (e.g.
    // combined static meshes) can extend well past them, and anything outside
    // the world box is dropped from the Newton broadphase, so the player falls
    // through it. Fold every body in.
    for (iPhysicsBody *pBody : mpPhysicsWorld->GetBodies()) {
      const cVector3f vBodyMin = pBody->GetBoundingVolume()->GetMin();
      const cVector3f vBodyMax = pBody->GetBoundingVolume()->GetMax();
      // One broken body must not size the world: past a few km Newton loses the
      // precision to find anything, and NaN drops every body.
      constexpr float kMaxExtent = 10000.0f;
      bool bValid = true;
      for (int i = 0; i < 3; ++i)
        bValid = bValid && vBodyMin.v[i] >= -kMaxExtent && vBodyMax.v[i] <= kMaxExtent;
      if (!bValid) {
        HPL_Warning("Physics", false, "Body '%s' has invalid bounds (%g %g %g)-(%g %g %g), leaving it out of the world size",
                    pBody->GetName().c_str(), vBodyMin.x, vBodyMin.y, vBodyMin.z, vBodyMax.x, vBodyMax.y, vBodyMax.z);
        continue;
      }
      if (bHasBounds) {
        CheckMinMaxUpdate(vMin, vMax, vBodyMin, vBodyMax);
      } else {
        vMin = vBodyMin;
        vMax = vBodyMax;
        bHasBounds = true;
      }
    }

    if (bHasBounds) {
      // Create a 10 m border around the world too
      mpPhysicsWorld->SetWorldSize(vMin - cVector3f(10, 10, 10),
                                   vMax + cVector3f(10, 10, 10));
    }
  }
}

//-----------------------------------------------------------------------

// Retail bakes decal meshes once against the editor-time scene; the GPU
// projection here would put a world-fixed decal on anything inside its box.
// Skinned meshes (cables, tentacles, characters) and meshes on movable physics
// bodies do not receive decals.
static bool IsMovableDecalReceiver(iRenderable *apObj) {
  if (apObj->GetRenderType() != eRenderableType_SubMesh)
    return false;
  cMeshEntity *pMesh = static_cast<cSubMeshEntity *>(apObj)->GetMeshEntity();
  if (pMesh == nullptr)
    return false;
  if (pMesh->GetMesh() && pMesh->GetMesh()->GetSkeleton())
    return true;
  for (iEntity3D *pParent = pMesh->GetEntityParent(); pParent;
       pParent = pParent->GetEntityParent()) {
    iPhysicsBody *pBody = dynamic_cast<iPhysicsBody *>(pParent);
    // Mass > 0: simulated. Volatile: a mass-0 body that scripts move (the
    // leaf of a Prop_SlideDoor sets Volatile="true"; its frame body does not).
    if (pBody && (pBody->GetMass() > 0 || pBody->IsVolatile()))
      return true;
  }
  return false;
}

void cWorld::CompileDecals() {
  // An explicit compile consumes any queued association rebuild. This avoids
  // PrepareFrame repeating the same load-time rebuild when Compile() called it.
  mbDecalAssociationsDirty = false;

  // Clear every receiver before rebuilding. This is required even when there
  // are no decals, or when a receiver has no bounds to test against.
  for (int i = 0; i < 2; ++i) {
    for (iRenderable *pObj : mvRenderableSets[i].GetObjects())
      pObj->SetDecalList(0, 0);
  }

  if (mvDecals.size() > 1) {
    cVector3f vBoundsMin(0.0f), vBoundsMax(0.0f);
    bool bFirst = true;
    for (cDecal *pDecal : mvDecals) {
      cBoundingVolume *pBV = pDecal ? pDecal->GetBoundingVolume() : NULL;
      if (pBV == NULL)
        continue;
      const cVector3f vC = pBV->GetWorldCenter();
      if (bFirst) {
        vBoundsMin = vBoundsMax = vC;
        bFirst = false;
        continue;
      }
      vBoundsMin.x = std::min(vBoundsMin.x, vC.x);
      vBoundsMin.y = std::min(vBoundsMin.y, vC.y);
      vBoundsMin.z = std::min(vBoundsMin.z, vC.z);
      vBoundsMax.x = std::max(vBoundsMax.x, vC.x);
      vBoundsMax.y = std::max(vBoundsMax.y, vC.y);
      vBoundsMax.z = std::max(vBoundsMax.z, vC.z);
    }

    const cVector3f vExtent = vBoundsMax - vBoundsMin;
    auto quant = [](float v, float lo, float ext) -> uint32_t {
      if (ext <= 0.0f)
        return 0u;              // degenerate axis -> single bucket
      float t = (v - lo) / ext; // -> [0,1]
      t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
      return (uint32_t)(t * 1023.0f + 0.5f);
    };

    // Precompute (code, decal) once so the sort doesn't re-fetch the BV.
    std::vector<std::pair<uint32_t, cDecal *>> lvOrder;
    lvOrder.reserve(mvDecals.size());
    for (cDecal *pDecal : mvDecals) {
      cBoundingVolume *pBV = pDecal ? pDecal->GetBoundingVolume() : NULL;
      const cVector3f vC = pBV ? pBV->GetWorldCenter() : cVector3f(0.0f);
      const uint32_t lCode = MortonCode3D(quant(vC.x, vBoundsMin.x, vExtent.x),
                                          quant(vC.y, vBoundsMin.y, vExtent.y),
                                          quant(vC.z, vBoundsMin.z, vExtent.z));
      lvOrder.emplace_back(lCode, pDecal);
    }
    std::stable_sort(lvOrder.begin(), lvOrder.end(),
                     [](const std::pair<uint32_t, cDecal *> &a,
                        const std::pair<uint32_t, cDecal *> &b) {
                       return a.first < b.first;
                     });
    for (size_t i = 0; i < lvOrder.size(); ++i)
      mvDecals[i] = lvOrder[i].second;
  }

  // NOTE: the OOB decal box is world-fixed at this position, so receivers that
  // can move or deform (skinned meshes, meshes on dynamic or volatile bodies)
  // are excluded from the dynamic set (IsMovableDecalReceiver).
  mvDecalObjectIndices.clear();
  if (mvDecals.empty() == false) {
    auto associateSet = [&](cRenderableSet &aSet, int alCategoryBits,
                            bool abSkipMovable) {
      for (iRenderable *pObj : aSet.GetObjects()) {
        cBoundingVolume *pObjBV = pObj->GetBoundingVolume();
        if (pObjBV == NULL)
          continue;
        if (abSkipMovable && IsMovableDecalReceiver(pObj))
          continue; // decal list already cleared above

        // What the object is (static object / primitive / entity) decides
        // the OnStatic/OnPrimitive/OnEntity match, not the container: a
        // StaticProp entity lives in the static set but is an entity.
        const int lCategory = pObj->GetDecalReceiverCategory() != 0
                                  ? pObj->GetDecalReceiverCategory()
                                  : alCategoryBits;
        const int lOffset = (int)mvDecalObjectIndices.size();
        int lCount = 0;
        for (size_t i = 0; i < mvDecals.size(); ++i) {
          if ((mvDecals[i]->GetReceiverMask() & lCategory) == 0)
            continue;
          cBoundingVolume *pDecalBV = mvDecals[i]->GetBoundingVolume();
          if (pDecalBV == NULL)
            continue;
          if (cMath::CheckBVIntersection(*pObjBV, *pDecalBV) == false)
            continue;
          if (lCount >= 255) // 8-bit count in UniformObject.decalList
          {
            HPL_Warning("Scene", false, "cWorld::Compile: object exceeded 255 overlapping "
                    "decals; clipping");
            break;
          }
          mvDecalObjectIndices.push_back((uint32_t)i);
          ++lCount;
        }
        pObj->SetDecalList(lOffset, lCount);
      }
    };

    associateSet(mvRenderableSets[eWorldContainerType_Static],
                 eDecalReceiver_Static, false);
    associateSet(mvRenderableSets[eWorldContainerType_Dynamic],
                 eDecalReceiver_Entity | eDecalReceiver_Primitive, true);
  }

  // CompileDecals only builds the CPU-side decal association (Morton order
  // above
  // + mvDecalObjectIndices); mark the GPU buffers dirty so the next
  // PrepareFrame (re)bakes them from mvDecals / mvDecalObjectIndices.
  MarkDecalBuffersDirty();
}

//-----------------------------------------------------------------------

// Build one GpuDecal from a world decal, in stable (Morton-sorted) order. The
// bindless diffuse slot is resolved inline (cTextureManager-assigned, lifetime
// stable) and baked in; decals are static, so this runs once per bake, not per
// frame.
// The material UV matrix's 2D affine part (row-major cMatrixf: translation in
// column 3), as the decal shader applies it to the atlas UV.
static void SetDecalUvMatrix(GpuDecal &d, const cMatrixf &m) {
  d.uvMatRow0 = float2{m.m[0][0], m.m[0][1]};
  d.uvMatRow1 = float2{m.m[1][0], m.m[1][1]};
  d.uvMatOffset = float2{m.m[0][3], m.m[1][3]};
}

static GpuDecal BuildDecal(cDecal *pDecal) {
  cMaterial *pMat = pDecal ? pDecal->GetMaterial() : nullptr;

  GpuDecal d{};
  cMatrixf *pMtx =
      pDecal ? pDecal->GetModelMatrix(nullptr) : nullptr; // frustum-independent
  const cMatrixf wm = pMtx ? *pMtx : cMatrixf::Identity;
  const cMatrixf invF4 = cMath::MatrixInverse(wm).GetTranspose();
  std::memcpy(d.invModelMat, invF4.v, sizeof(d.invModelMat));

  // World-space projection axis = the decal box's local +Y in world space;
  // normalize out the box scale.
  cVector3f up = wm.GetUp();
  const float upLen = up.Length();
  up = upLen > 1e-6f ? up / upLen : cVector3f(0, 1, 0);
  d.projAxisWS = float3{up.x, up.y, up.z};
  const cColor c = pDecal ? pDecal->GetDecalColor() : cColor(1, 1);
  d.color = float4{c.r, c.g, c.b, c.a};

  Image *img = pMat ? pMat->GetImage(eMaterialTexture_Diffuse) : nullptr;
  d.diffuseTexIndex = img ? img->GetBindlessSlot() : kInvalidTextureIndex;
  auto slotFor = [pMat](eMaterialTexture type) {
    Image *image = pMat ? pMat->GetImage(type) : nullptr;
    return image ? image->GetBindlessSlot() : kInvalidTextureIndex;
  };
  d.normalTexIndex = slotFor(eMaterialTexture_NMap);
  d.specularTexIndex = slotFor(eMaterialTexture_Specular);
  d.detailTexIndex = slotFor(eMaterialTexture_DetailDiffuse);
  Image *nmap = pMat ? pMat->GetImage(eMaterialTexture_NMap) : nullptr;
  d.decalConfig = (nmap && nmap->GetTexture() &&
                   nmap->GetTexture()->format == RI_FORMAT_BC5_RG_UNORM)
                      ? kMaterialFlagNormalMapBC5
                      : 0u;
  if (pMat && cMaterial::IsTranslucent(pMat->GetMaterialID()))
    d.decalConfig |= kDecalConfigUnlit;
  d.detailWeight = 0.0f;
  d.detailUvMul = float2{4.0f, 4.0f};
  if (const MaterialDecal *decalData =
          pMat ? std::get_if<MaterialDecal>(&pMat->Data()) : nullptr) {
    d.decalConfig |= kDecalConfigGBuffer;
    d.detailWeight = decalData->m_detailWeight;
    d.detailUvMul =
        float2{decalData->m_detailUvMulX, decalData->m_detailUvMulY};
    d.detailFadeStart = decalData->m_detailFadeStart;
    d.detailFadeLength =
        decalData->m_detailFadeEnd - decalData->m_detailFadeStart;
  }
  d.receiverMask = (uint32_t)(pDecal ? pDecal->GetReceiverMask() : 0);
  d.blendMode = pMat ? (uint32_t)pMat->GetBlendMode() : 0u;
  // SOMA also projects solid materials as decals (textures/decals/oil/*:
  // black diffuse with normal and spec maps). Those carry no blend mode
  // (None), which the decal blend treats as "leave the surface alone". HPL3
  // writes them like a surface: diffuse, normal and spec weighted by the
  // diffuse alpha, which is the Alpha decal path here.
  if (pMat && pMat->GetBlendMode() == eMaterialBlendMode_None &&
      !std::get_if<MaterialDecal>(&pMat->Data()))
    d.blendMode = (uint32_t)eMaterialBlendMode_Alpha;
  // Atlas grid: the material's UVSubDivs, as HPL3 baked it (the map's SubDiv
  // is often a stale "1 1"); the decal's own SubDiv only without one.
  cVector2l sd = pDecal ? pDecal->GetSubDiv() : cVector2l(1, 1);
  if (pMat && pMat->GetUvSubDivs().x > 0 && pMat->GetUvSubDivs().y > 0)
    sd = pMat->GetUvSubDivs();
  sd.x = std::max(sd.x, 1);
  sd.y = std::max(sd.y, 1);
  d.subDivX = (uint32_t)sd.x;
  d.subDivY = (uint32_t)sd.y;
  const int cellCount = sd.x * sd.y;
  const int cell = pDecal ? pDecal->GetCurrentSubDiv() : 0;
  d.subDivIndex = (uint32_t)std::clamp(cell, 0, cellCount - 1);
  SetDecalUvMatrix(d, pMat ? pMat->GetUvMatrix() : cMatrixf::Identity);
  return d;
}

//-----------------------------------------------------------------------

// Retail SetupFogInstance uses squared, normalized RGB for absorption
// and squared RGB scaled by brightness for scattering. They are independent.
static float3 FogAbsorption(const cColor &c) {
  const float inv = 1.0f / std::max(c.r*c.r + c.g*c.g + c.b*c.b, 1.0e-12f);
  return {c.r*c.r*inv, c.g*c.g*inv, c.b*c.b*inv};
}

static float4 FogScattering(const cColor &c, float brightness, bool underwater) {
  if (underwater)
    return {c.r*c.r*brightness, c.g*c.g*brightness, c.b*c.b*brightness, c.a};
  return {sRGBToLinear(c.r)*brightness, sRGBToLinear(c.g)*brightness,
          sRGBToLinear(c.b)*brightness, c.a};
}

// Build the GPU struct for one fog area (mirrors the former per-frame fill in
// HybridRenderer). invModelMat maps world → the fog box's unit cube; colour is
// sRGB→linear like the box-light path; flags pack the backside-visibility bits.
static FogAreaParams BuildFogParams(cFogArea *apFogArea) {
  FogAreaParams fa{};
  // Use the computed model matrix (world × size-scale), not GetModelMatrixPtr()
  // — the cached raw pointer is null at Compile/bake time (it's only wired up
  // during the per-frame render walk). Mirrors the decal bake.
  cMatrixf *pMtx = apFogArea->GetModelMatrix(nullptr);
  const cMatrixf inv = cMath::MatrixInverse(pMtx ? *pMtx : cMatrixf::Identity);
  const cMatrixf invF4 = inv.GetTranspose();
  std::memcpy(fa.invModelMat, invF4.v, sizeof(fa.invModelMat));
  const cColor c = apFogArea->GetColor();
  const auto scatter = FogScattering(c, apFogArea->GetBrightness(), apFogArea->GetUnderwater());
  fa.color = float3{scatter.x, scatter.y, scatter.z};
  fa.absorption = FogAbsorption(c);
  fa.colorA = c.a;
  fa.start = apFogArea->GetStart();
  fa.end = apFogArea->GetEnd();
  fa.falloffExp = apFogArea->GetFalloffExp();
  fa.flags = (apFogArea->GetShowBacksideWhenInside() ? 1u : 0u) |
             (apFogArea->GetShowBacksideWhenOutside() ? 2u : 0u) |
             (apFogArea->GetUnderwater() ? 4u : 0u) |
             (apFogArea->GetUseSkybox() ? 8u : 0u);
  return fa;
}

// Read an Image's lifetime-stable bindless slot AND pin it for this frame. The
// light buffers reference gobo/source textures purely by slot, so without a pin
// a light destroyed mid-frame (DestroyLight during Update) would free the Image
// and its image view while the GPU's bindless set still references it — the
// same hazard the material path guards in GlobalManagedSets::submitMaterial.
// The pin parks the Image in graphicsDefer until the GPU passes this frame.
static uint32_t PinnedBindlessSlot(Image *img) {
  if (!img)
    return kInvalidTextureIndex;
  Interface<cGraphics>::Get()->graphicsDefer.push(PinResource(img));
  return img->GetBindlessSlot();
}

void cWorld::SetFogSkyboxTexture(const tString &name) {
  if (name.empty()) {
    mFogSkybox = SharedResourceHandle<Image>();
    return;
  }
  mFogSkybox = mpResources->GetTextureManager()->CreateCubeMapImage(name, false);
}

Image *cWorld::GetFogSkyboxTexture() const {
  return mFogSkybox.Get() ? mFogSkybox.Get() : mpSkyBoxImage;
}

// Both backends start with zero-initialized constants. Local volumes can
// still use the sky texture when global fog is disabled.
void cWorld::FillFogConstants(SceneConstants &frame) const {
  Image *cube = GetFogSkyboxTexture();
  frame.fogCubeIndex = cube && cube->IsBindlessCube() ? PinnedBindlessSlot(cube) : kInvalidTextureIndex;
  const cColor skyColor = GetSkyBoxRenderColor();
  frame.skyBoxColor = {skyColor.r, skyColor.g, skyColor.b, skyColor.a};
  if (!mbFogActive || mfFogEnd <= mfFogStart) return;
  frame.fogEnabled = 1u;
  frame.fogFlags = (mbFogUnderwater ? 1u : 0u) | (mbFogUseSkybox ? 2u : 0u) |
                   (mbFogApplyAfterFogAreas ? 4u : 0u);
  frame.worldFogStart = mfFogStart;
  frame.worldFogLength = mfFogEnd - mfFogStart;
  frame.fogFalloffExp = mfFogFalloffExp;
  frame.worldFogColor = FogScattering(mFogColor, mfFogBrightness, mbFogUnderwater);
  frame.fogAbsorption = FogAbsorption(mFogColor);
  frame.oneMinusFogAlpha = 1.0f - mFogColor.a;
  if (mbSecondaryFogActive && mfSecondaryFogEnd > mfSecondaryFogStart) {
    frame.secondaryFogStart = mfSecondaryFogStart;
    frame.secondaryFogLength = mfSecondaryFogEnd - mfSecondaryFogStart;
    frame.secondaryFogFalloffExp = mfSecondaryFogFalloffExp;
    frame.secondaryFogColor = FogScattering(mSecondaryFogColor, mfSecondaryFogBrightness, mbFogUnderwater);
  }
}

// Point/spot lights shade with the retail SOMA (HPL3) model
// (deferred_light_frag, ILight.slang pointLightAtten): pow(1 - d/radius,
// falloff) * intensity / radius, where radius = GetRadius() (the retail radius;
// iLight::Resolved) and intensity / radius acts as Brightness. The colour is
// squared, as retail's cRendererDeferred::GetLightInstanceData does (rgb =
// DiffuseColor.rgb^2 * Brightness; alpha stays raw as the specular amount):
// RetailLightColor.
static float RetailLightColor(float v) {
  v = std::max(v, 0.0f);
  return v * v;
}

template <class T> static void ApplyLightMask(iLight *pLight, T &aOut) {
  const cVector3f vMaskCenter =
      pLight->HasMask() ? pLight->GetMaskCenter() : cVector3f(0.0f);
  const cVector3f vMaskHalf =
      pLight->HasMask() ? pLight->GetMaskSize() * 0.5f : cVector3f(0.0f);
  aOut.maskCenter = {vMaskCenter.x, vMaskCenter.y, vMaskCenter.z};
  aOut.maskHalfExtent = {vMaskHalf.x, vMaskHalf.y, vMaskHalf.z};
}

template <class T> static void ApplyRetailLight(iLight *pLight, T &aOut) {
  aOut.falloff = 2.0f * pLight->GetFalloffPow();
  // GoboType="Specular" lights are highlight-only in retail; the PBR
  // renderers don't model that, so skip them (grid skips radius <= 0).
  if (pLight->GetGoboType() == eLightGoboType_Specular)
    aOut.radius = 0.0f;
  ApplyLightMask(pLight, aOut);
}

// Bounce values: the light's recent peak (iLight::GetSteadyLight), so the
// radiance-cascade indirect lighting stays steady while the direct light
// flickers. `toLinear` matches the type's colour convention.
template <class T, class ColorFn>
static void ApplyBounceLight(iLight *pLight, T &aOut, ColorFn &&toLinear) {
  cColor c;
  float fIntensity = 0.0f, fReach = 0.0f;
  const bool bLit = pLight->GetSteadyLight(c, fIntensity, fReach);
  aOut.bounceColor = {std::max(toLinear(c.r), 0.0f),
                      std::max(toLinear(c.g), 0.0f),
                      std::max(toLinear(c.b), 0.0f)};
  aOut.bounceIntensity = fIntensity;
  // Hidden and highlight-only lights bounce nothing (as radius 0 below).
  aOut.bounceRadius =
      bLit && pLight->GetGoboType() != eLightGoboType_Specular ? fReach : 0.0f;
}

// Physical emitter size: every point/spot/tube light is a sphere/capsule that
// path-tracer bounce rays can hit (ILight.slang), so none may be a zero-area
// point. An authored SourceRadius wins; otherwise a fraction of the reach,
// clamped to a lamp-bulb range.
static float EmitterSourceRadius(iLight *pLight) {
  const float fAuthored = pLight->GetSourceRadius();
  if (fAuthored > 0.0f)
    return std::max(fAuthored, kLightMinSourceRadius);
  return std::clamp(kPointLightDefaultSourceRadiusFrac * pLight->GetRadius(),
                    kLightMinSourceRadius, kLightMaxDefaultSourceRadius);
}

// Build one GPU light struct from a world light. All lights of a type get a
// stable slot (slot = build order); invisible ones get radius 0 so
// LightGridBuildPass skips them while their slot stays stable for ReSTIR DI
// temporal reuse (which persists the unified light index — no shader change).

static PointLight BuildPointLight(iLight *pLight) {
  PointLight pl{};
  const cVector3f pos = pLight->GetWorldPosition();
  pl.position[0] = pos.x;
  pl.position[1] = pos.y;
  pl.position[2] = pos.z;
  const cColor c = pLight->GetDiffuseColor();
  pl.color[0] = RetailLightColor(c.r);
  pl.color[1] = RetailLightColor(c.g);
  pl.color[2] = RetailLightColor(c.b);
  pl.intensity = pLight->GetIntensity();
  pl.radius = pLight->GetRadius();
  pl.sourceRadius = EmitterSourceRadius(pLight);
  pl.ownerId = pLight->GetEmitterOwnerId();
  pl.emissionProfileIndex = PinnedBindlessSlot(pLight->GetEmissionProfile());
  pl.goboTextureIndex = PinnedBindlessSlot(pLight->GetGoboImage());
  pl.specularScale =
      std::clamp(c.a, 0.0f, 1.0f); // legacy: diffuse alpha = specular
  pl.shadowEnabled = (Interface<cGraphics>::Get()->allLightsCastShadows ||
                      pLight->GetCastShadows())
                         ? 1u
                         : 0u;
  cMatrixf world = pLight->GetWorldMatrix();
  // A baked light carries its entity's scale, which its shape below takes from
  // the light itself. Directions looked up in its maps must stay unscaled.
  if (pLight->IsBaked()) {
    for (int c = 0; c < 3; ++c) {
      const float len = std::sqrt(world.m[0][c] * world.m[0][c] +
                                  world.m[1][c] * world.m[1][c] +
                                  world.m[2][c] * world.m[2][c]);
      for (int r = 0; len > 1e-6f && r < 3; ++r)
        world.m[r][c] /= len;
    }
  }
  pl.worldToLightX[0] = world.m[0][0];
  pl.worldToLightX[1] = world.m[0][1];
  pl.worldToLightX[2] = world.m[0][2];
  pl.worldToLightY[0] = world.m[1][0];
  pl.worldToLightY[1] = world.m[1][1];
  pl.worldToLightY[2] = world.m[1][2];
  pl.worldToLightZ[0] = world.m[2][0];
  pl.worldToLightZ[1] = world.m[2][1];
  pl.worldToLightZ[2] = world.m[2][2];
  // Cylinder (tube) light: the segment runs along the light's local X axis
  // (world matrix column 0). Its length scales with the entity's X scale, the
  // same way a mesh tube would.
  // Emitter shape (PointLight.shape tag + shared shape block; sphere = the
  // zeroed default). A box emitter replaces the tube.
  const cLightPoint *pPoint = static_cast<const cLightPoint *>(pLight);
  const cVector3f vAxis(world.m[0][0], world.m[1][0], world.m[2][0]);
  const float fAxisScale = vAxis.Length();
  cVector3f vAxes[3], vHalf;
  if (const_cast<cLightPoint *>(pPoint)->GetWorldSourceBox(vAxes, vHalf)) {
    // Oriented box in the light's local axes (scaled with the entity).
    pl.shape = kPointShapeBox;
    for (int k = 0; k < 3; ++k) {
      pl.shapeAxisX[k] = vAxes[0].v[k];
      pl.shapeAxisY[k] = vAxes[1].v[k];
      pl.shapeExtent[k] = std::max(vHalf.v[k], 1.0e-4f);
    }
  } else if (pPoint->GetSourceLength() > 0.0f && fAxisScale > 1.0e-6f) {
    // Cylinder (tube): the segment runs along the light's local X axis (world
    // matrix column 0); its length scales with the entity's X scale, the same
    // way a mesh tube would.
    pl.shape = kPointShapeCapsule | (pPoint->GetCapEnds() ? kPointShapeCapEnds : 0u);
    pl.shapeAxisX[0] = vAxis.x / fAxisScale;
    pl.shapeAxisX[1] = vAxis.y / fAxisScale;
    pl.shapeAxisX[2] = vAxis.z / fAxisScale;
    pl.shapeExtent[0] = 0.5f * pPoint->GetSourceLength() * fAxisScale;
  } else {
    pl.shape = kPointShapeSphere;
  }
  // A 2D emission profile is a capsule map and only means something on a tube;
  // on any other point light it is ignored rather than read as a cube.
  if (const Image *pProfile = pLight->GetEmissionProfile();
      pProfile && !pProfile->IsBindlessCube()) {
    if ((pl.shape & kPointShapeKindMask) == kPointShapeCapsule)
      pl.shape |= kPointShapeProfile2D;
    else
      pl.emissionProfileIndex = kInvalidTextureIndex;
  }
  if (pLight->GetEmissivePatch() >= 0) {
    pl.shape |= kPointShapeEmissivePatch;
    pl.emissionProfileIndex = PinnedBindlessSlot(pLight->GetFaceStrengthMap());
    pl.shadowEnabled = 1;
    // Never fall back to an unmasked box when the asset is missing.
    if (pl.emissionProfileIndex == kInvalidTextureIndex ||
        !pLight->GetBakedSubMeshSlot() || !pl.ownerId)
      return {};
  }
  ApplyRetailLight(pLight, pl);
  if (!pLight->IsVisible())
    pl.radius = 0.0f; // grid skips radius <= 0
  ApplyBounceLight(pLight, pl, RetailLightColor);
  return pl;
}

static SpotLight BuildSpotLight(iLight *pLight) {
  iLightSpot *pSpot = static_cast<iLightSpot *>(pLight);
  SpotLight sl{};
  const cVector3f pos = pSpot->GetWorldPosition();
  sl.position[0] = pos.x;
  sl.position[1] = pos.y;
  sl.position[2] = pos.z;
  const cMatrixf &world = pSpot->GetWorldMatrix();
  sl.direction[0] = -world.m[0][2];
  sl.direction[1] = -world.m[1][2];
  sl.direction[2] = -world.m[2][2];
  {
    float len = std::sqrt(sl.direction[0] * sl.direction[0] +
                          sl.direction[1] * sl.direction[1] +
                          sl.direction[2] * sl.direction[2]);
    if (len > 1e-6f) {
      sl.direction[0] /= len;
      sl.direction[1] /= len;
      sl.direction[2] /= len;
    }
  }
  sl.cosOuterAngle = std::cos(pSpot->GetFOV() * 0.5f);
  const cColor c = pSpot->GetDiffuseColor();
  sl.color[0] = RetailLightColor(c.r);
  sl.color[1] = RetailLightColor(c.g);
  sl.color[2] = RetailLightColor(c.b);
  sl.intensity = pSpot->GetIntensity();
  sl.radius = pSpot->GetRadius();
  sl.sourceRadius = EmitterSourceRadius(pSpot);
  sl.ownerId = pSpot->GetEmitterOwnerId();
  sl.emissionProfileIndex = PinnedBindlessSlot(pSpot->GetEmissionProfile());
  sl.goboTextureIndex = PinnedBindlessSlot(pSpot->GetGoboImage());
  sl.specularScale =
      std::clamp(c.a, 0.0f, 1.0f); // legacy: diffuse alpha = specular
  sl.shadowEnabled = (Interface<cGraphics>::Get()->allLightsCastShadows ||
                      pSpot->GetCastShadows())
                         ? 1u
                         : 0u;
  const cMatrixf vpF4 = pSpot->GetViewProjMatrix().GetTranspose();
  std::memcpy(sl.viewProjection, vpF4.v, sizeof(sl.viewProjection));
  sl.nearClip = std::max(pSpot->GetNearClipPlane(), 0.0f);
  sl.spotFalloffPow = std::max(pSpot->GetSpotFalloffPow(), 0.0f);
  ApplyRetailLight(pSpot, sl);
  if (!pSpot->IsVisible())
    sl.radius = 0.0f;
  ApplyBounceLight(pSpot, sl, RetailLightColor);
  return sl;
}

static RectLight BuildRectLight(iLight *pLight) {
  cLightArea *pArea = static_cast<cLightArea *>(pLight);
  RectLight al{};
  const cVector3f pos = pArea->GetWorldPosition();
  al.position[0] = pos.x;
  al.position[1] = pos.y;
  al.position[2] = pos.z;
  const cColor c = pArea->GetDiffuseColor();
  al.color[0] = sRGBToLinear(c.r);
  al.color[1] = sRGBToLinear(c.g);
  al.color[2] = sRGBToLinear(c.b);
  al.intensity = pArea->GetIntensity();
  al.radius = pArea->GetRadius();
  al.barnDoorAngle = pArea->GetBarnDoorAngle();
  // Barn doors describe a rectangular source only.
  al.disk = pArea->IsDisk() ? 1u : 0u;
  al.barnDoorLength = al.disk ? 0.0f : pArea->GetBarnDoorLength();
  al.emissionProfileIndex = PinnedBindlessSlot(pArea->GetEmissionProfile());
  al.sourceTextureIndex = PinnedBindlessSlot(pArea->GetGoboImage());
  al.specularScale =
      std::clamp(c.a, 0.0f, 1.0f); // legacy: diffuse alpha = specular
  al.ownerId = pArea->GetEmitterOwnerId();
  ApplyLightMask(pArea, al);
  al.shadowEnabled = (Interface<cGraphics>::Get()->allLightsCastShadows ||
                      pArea->GetCastShadows())
                         ? 1u
                         : 0u;
  // UE Rect Light basis: width = local +Y (world col 1), height = local +Z
  // (col 2), emission normal = local +X (col 0).
  // The shader wants a unit frame; a scaled parent (e.g. an entity placed at
  // Scale 2) scales the rect instead, as the cylinder light's length does.
  const cMatrixf &world = pArea->GetWorldMatrix();
  auto axis = [&world](int col, auto &aOut) {
    const float x = world.m[0][col], y = world.m[1][col], z = world.m[2][col];
    const float len = std::sqrt(x * x + y * y + z * z);
    const float inv = len > 1.0e-6f ? 1.0f / len : 0.0f;
    aOut[0] = x * inv;
    aOut[1] = y * inv;
    aOut[2] = z * inv;
    return len;
  };
  axis(0, al.normal);
  al.width = pArea->GetWidth() * axis(1, al.right);
  al.height = pArea->GetHeight() * axis(2, al.up);
  if (!pArea->IsVisible())
    al.radius = 0.0f;
  ApplyBounceLight(pArea, al, [](float v) { return sRGBToLinear(v); });
  return al;
}

static DirectionalLight BuildDirectionalLight(iLight *pLight) {
  cLightDirectional *pSun = static_cast<cLightDirectional *>(pLight);
  DirectionalLight dl{};
  const cVector3f dir = pSun->GetDirection();
  dl.direction[0] = dir.x;
  dl.direction[1] = dir.y;
  dl.direction[2] = dir.z;
  const cColor c = pSun->GetDiffuseColor();
  dl.color[0] = sRGBToLinear(c.r);
  dl.color[1] = sRGBToLinear(c.g);
  dl.color[2] = sRGBToLinear(c.b);
  dl.intensity = pSun->GetIntensity();
  dl.cosAngularRadius = std::cos(
      cMath::Clamp(pSun->GetAngularRadius(), 0.0f, cMath::ToRad(45.0f)));
  dl.specularScale =
      std::clamp(c.a, 0.0f, 1.0f); // legacy: diffuse alpha = specular
  dl.shadowEnabled = (Interface<cGraphics>::Get()->allLightsCastShadows ||
                      pSun->GetCastShadows())
                         ? 1u
                         : 0u;
  dl.goboTextureIndex = PinnedBindlessSlot(pSun->GetGoboImage());
  {
    // uv 0.5 at the light's position; v grows down, as on a spot's gobo.
    const cMatrixf &world = pSun->GetWorldMatrix();
    const cVector3f pos = pSun->GetWorldPosition();
    const float size = std::max(pSun->GetGoboSize(), 0.01f);
    auto axis = [&](int col, float sign) {
      cVector3f v(world.m[0][col], world.m[1][col], world.m[2][col]);
      const float len = v.Length();
      return len > 1e-6f ? v * (sign / (len * size)) : cVector3f(0.0f);
    };
    const cVector3f u = axis(0, 1.0f), v = axis(1, -1.0f);
    dl.goboU = {u.x, u.y, u.z};
    dl.goboV = {v.x, v.y, v.z};
    dl.goboOffsetU = 0.5f - cMath::Vector3Dot(u, pos);
    dl.goboOffsetV = 0.5f - cMath::Vector3Dot(v, pos);
  }
  ApplyLightMask(pSun, dl);
  // No reach of its own: the constant stands in so radius 0 still means skip.
  dl.radius = kDirectionalLightReach;
  if (!pSun->IsVisible())
    dl.radius = 0.0f;
  return dl;
}

// Stamp each built light with last frame's power and reach (LightChange.h) and
// remember this frame's per slot. Slots are stable for a light's lifetime, so
// slot i last frame is the same light unless it was freed and reassigned -- a
// reassigned slot either held a hole (power 0 ⇒ counts as newly lit) or another
// light, which is a lighting change at that spot anyway. `powerScale` converts
// intensity to the quantity the grid ranks on (rect lights rank on intensity /
// area).
template <typename T, typename PowerScaleFn>
static void StampLightChange(std::vector<T> &lights,
                             std::vector<cWorld::GpuLightPrev> &prev,
                             PowerScaleFn &&powerScale) {
  prev.resize(lights.size());
  for (size_t i = 0; i < lights.size(); ++i) {
    T &light = lights[i];
    const float maxChannel =
        std::max(light.color[0], std::max(light.color[1], light.color[2]));
    light.prevPower = prev[i].power;
    light.prevRadius = prev[i].radius;
    prev[i].power = lightChangePower(
        maxChannel, light.intensity * powerScale(light), light.radius);
    prev[i].radius = light.radius;
  }
}

// Grow-or-keep a per-world storage buffer, then upload its elements. The buffer
// is sized to the reserved (doubling) capacity with a >=1-element floor so the
// per-world binding stays valid even for an empty type. The caller pins the
// previous buffer to the defer queue each frame, so a grow can simply drop the
// old buffer here — an in-flight frame keeps reading the pinned copy until the
// GPU passes this frame. Used for the dynamic light + fog SSBOs (read in
// COMPUTE | FRAGMENT).
template <typename T>
static void SyncStorageBuffer(const std::vector<T> &items,
                              RISharedPointer<RIBuffer> &buf,
                              size_t &reserved) {
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  const size_t bytes = sizeof(T) * std::max<size_t>(items.size(), 1);
  if (detail::IsReallocBuffer(bytes, reserved)) {
    buf = RISharedPointer<RIBuffer>(
        &pGraphics->device,
        RIBuffer::create(&pGraphics->device,
                         {(uint64_t)reserved,
                          RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE |
                              RI_BUFFER_USAGE_TRANSFER_DST,
                          RI_MEMORY_DEVICE, 0}));
  }
  if (items.empty())
    return;
  RIResourceBufferTransaction trans = {};
  trans.target = *buf;
  trans.size = sizeof(T) * items.size();
  trans.offset = 0;
  trans.currentState = RI_RESOURCE_STATE_UNORDERED_ACCESS;
  trans.currentStages = RI_STAGE_FRAGMENT | RI_STAGE_COMPUTE;
  trans.postState = RI_RESOURCE_STATE_UNORDERED_ACCESS;
  trans.postStages = RI_STAGE_FRAGMENT | RI_STAGE_COMPUTE;
  RI_ResourceBeginCopyBuffer(&pGraphics->device, &pGraphics->uploader, &trans);
  std::memcpy(trans.mapped.data, items.data(), trans.size);
  RI_ResourceEndCopyBuffer(&pGraphics->device, &pGraphics->uploader, &trans);
}

// Take the lowest free GPU slot (bottom-up keeps the per-type buffer + grid
// loop packed). If the pool's reserve is exhausted, grow it — which extends the
// id space so PrepareFrame's scatter reaches a new high slot and
// SyncStorageBuffer reallocs the device buffer to fit — then re-request, so
// adding a light never fails.
static uint32_t AcquireLightSlot(IndexPool &pool) {
  uint32_t slot = pool.requestIdLow();
  if (slot == UINT32_MAX) {
    pool.grow(256);
    slot = pool.requestIdLow();
  }
  return slot;
}

IndexPool *cWorld::GpuLightPoolFor(iLight *apLight) {
  // Slot ownership follows the SHAPE: a slot is a stable identity that ReSTIR
  // reuses across frames. A hidden light keeps its slot and uploads a zero
  // radius (BuildPointLight and friends), which costs one array entry and
  // keeps every reservoir valid.
  switch (apLight->GetLightType()) {
  case eLightType_Point:
    return &mPointLightPool;
  case eLightType_Spot:
    return &mSpotLightPool;
  case eLightType_Area:
    return &mAreaLightPool;
  case eLightType_Directional:
    return &mDirectionalLightPool;
  default:
    return nullptr; // box lights aren't uploaded to the GPU
  }
}

void cWorld::PrepareFrame(cGraphics::FrameContext *cntx) {
  // Once per frame, whoever evaluates first. cScene::Render drives this for
  // visible viewports, but headless evaluators (editor camera capture,
  // thumbnails) run from OnDraw BEFORE cScene::Render — without publishing
  // here first, their RT passes would trace last frame's TLAS against this
  // frame's rewritten bindless object slots (stale instanceCustomIndex →
  // garbage vertex BDA → GPU VM fault).
  if (mlPreparedFrameIndex == mpGraphics->frameIndex)
    return;
  mlPreparedFrameIndex = mpGraphics->frameIndex;
  ZoneScopedN("cWorld::PrepareFrame body");

  // Debounced decal association rebuild: decal edits mark this rather than
  // recompiling synchronously, so a continuous drag coalesces into one
  // CompileDecals() per frame here (which also marks the GPU buffers dirty for
  // the bake below). Load-time Compile() still performs the rebuild directly.
  if (mbDecalAssociationsDirty) {
    ZoneScopedN("cWorld::CompileDecals");
    mbDecalAssociationsDirty = false;
    CompileDecals();
  }

  // Pin the per-world GPU buffers to the deferred-dispose queue every frame so
  // a realloc / re-bake below — or world teardown — can drop them safely once
  // this frame's GPU work completes. The light + fog buffers realloc on grow;
  // the decal buffers are baked once but re-baked on membership change. Pushing
  // the current copies BEFORE the bake/sync keeps them alive for any in-flight
  // frame, so the overwrite below never frees a buffer the GPU is still
  // reading. The decal diffuse Images get the same per-frame keep-alive
  // PinnedBindlessSlot gives light gobo textures — their baked bindless slots
  // reference the Images by index only.
  mpGraphics->graphicsDefer.push(mpPointLightBuffer);
  mpGraphics->graphicsDefer.push(mpSpotLightBuffer);
  mpGraphics->graphicsDefer.push(mpAreaLightBuffer);
  mpGraphics->graphicsDefer.push(mpDirectionalLightBuffer);
  mpGraphics->graphicsDefer.push(mpLightExcludeBoxBuffer);
  mpGraphics->graphicsDefer.push(mpFogAreaBuffer);
  mpGraphics->graphicsDefer.push(mpDecalBuffer);
  mpGraphics->graphicsDefer.push(mpDecalObjectIndexBuffer);
  for (const SharedResourcePin &pin : mvDecalImagePins)
    mpGraphics->graphicsDefer.push(
        pin); // copy: keep the baked diffuse Images alive

  // Scatter each light into its STABLE per-type slot (assigned from the
  // matching IndexPool at creation) every frame, then grow-or-keep + upload
  // each device buffer. Sparse: unfilled slots below the high-water are zeroed
  // holes (radius 0) the light grid skips. The published "counts" are the
  // per-type high-water slot (= vector size), which the grid build +
  // Scene.slang decode consume as slot capacities — NOT live light counts.
  // Holding each light's slot for life is what keeps the packed id
  // (packLightId(type, slot)) stable across frames for ReSTIR DI reservoir
  // reuse.
  //
  // One lighting model: both renderer tiers shade from these buffers, so they
  // are built whichever backend is active.
  std::vector<PointLight> pointLight;
  std::vector<SpotLight> spotLight;
  std::vector<RectLight> rectLight;
  std::vector<DirectionalLight> directionalLight;
  // LightExclude boxes, copied per light into one pool: a light's
  // excludeList = (offset << 8) | count, 0 = none (LightExclude.slang).
  std::vector<LightExcludeBox> excludeBoxes;
  auto excludeListFor = [&](iLight *light) -> uint32_t {
    uint32_t list = mlstLightExcludeBoxes.empty()
                        ? 0u
                        : AppendLightExcludeBoxes(mlstLightExcludeBoxes,
                                                  light->GetName(), excludeBoxes);
    // The light's own fixture box follows the areas' boxes, in the same run.
    const cVector3f &vSize = light->GetShadowExcludeSize();
    if (vSize.x > 0.0f && vSize.y > 0.0f && vSize.z > 0.0f &&
        (list & 0xFFu) < kLightExcludeMaxPerLight) {
      cLightExcludeBox box("");
      box.SetBox(cMath::MatrixMul(light->GetWorldMatrix(),
                                  cMath::MatrixTranslate(light->GetShadowExcludeCenter())),
                 vSize);
      LightExcludeBox gpu = {};
      for (int k = 0; k < 3; ++k) {
        gpu.boxMin[k] = box.GetMin().v[k];
        gpu.boxMax[k] = box.GetMax().v[k];
      }
      gpu.flags = kLightExcludeShadow;
      // A glass emission bake: the fixture's glass is the emitter, read where
      // a ray aimed at this box meets the light's own mesh (RcShadowCommon.h
      // rcFixtureLight). Needs the mesh the light is paired with.
      // A baked light whose sub mesh is missing keeps its profile only.
      const bool painted = light->GetEmissivePatch() >= 0;
      if ((painted ? light->GetFaceStrengthMap() != nullptr :
                     light->GetGlassGlow() && light->GetGlassLobe()) &&
          (!light->IsBaked() || light->GetBakedSubMeshSlot() != 0u) &&
          light->GetEmitterOwnerId() != 0u) {
        const cMatrixf &mtxLight = light->GetWorldMatrix();
        cVector3f vAxisX = cMath::MatrixMul3x3(mtxLight, cVector3f(1, 0, 0));
        cVector3f vAxisY = cMath::MatrixMul3x3(mtxLight, cVector3f(0, 1, 0));
        // A lamp placed with a scale: the box grows with it, and the same
        // light leaves through a larger area of glass.
        const cVector3f vScale(
            vAxisX.Length(), vAxisY.Length(),
            cMath::MatrixMul3x3(mtxLight, cVector3f(0, 0, 1)).Length());
        vAxisX.Normalize();
        vAxisY.Normalize();
        const cVector3f vCenter =
            cMath::MatrixMul(mtxLight, light->GetShadowExcludeCenter());
        for (int k = 0; k < 3; ++k) {
          gpu.center[k] = vCenter.v[k];
          gpu.axisX[k] = vAxisX.v[k];
          gpu.axisY[k] = vAxisY.v[k];
          gpu.halfSize[k] = vSize.v[k] * 0.5f * vScale.v[k];
        }
        const cVector3f vBulb =
            cMath::MatrixMul(mtxLight, light->GetGlassBulbCenter());
        for (int k = 0; k < 3; ++k) {
          gpu.bulbCenter[k] = vBulb.v[k];
          gpu.bulbHalfSize[k] =
              light->GetGlassBulbSize().v[k] * 0.5f * vScale.v[k];
        }
        const float fAreaScale =
            (vScale.x * vScale.y + vScale.y * vScale.z + vScale.x * vScale.z) / 3.0f;
        gpu.glowScale = fAreaScale > 1.0e-8f ? 1.0f / fAreaScale : 1.0f;
        gpu.glowIndex = PinnedBindlessSlot(light->GetGlassGlow());
        gpu.lobeIndex = PinnedBindlessSlot(light->GetGlassLobe());
        gpu.ownerId = light->GetEmitterOwnerId();
        gpu.subMesh = light->GetBakedSubMeshSlot();
        if (painted) {
          gpu.glowIndex = PinnedBindlessSlot(light->GetFaceStrengthMap());
          gpu.lobeIndex = uint32_t(light->GetEmissivePatch());
          gpu.glowScale = 1;
          gpu.flags = kLightExcludeFixture | kLightExcludeEmissivePatch;
        } else if (gpu.glowIndex != kInvalidTextureIndex &&
                   gpu.lobeIndex != kInvalidTextureIndex)
          gpu.flags |= kLightExcludeFixture;
      }
      if (list == 0u)
        list = (uint32_t)excludeBoxes.size() << 8;
      excludeBoxes.push_back(gpu);
      list += 1u;
    }
    return list;
  };
  auto scatter = [&](auto &vec, uint32_t slot, auto &&built) {
    if (slot >= vec.size())
      vec.resize(slot + 1); // value-inits holes (radius 0)
    vec[slot] = built;
    vec[slot].excludeList = 0u;
  };
  {
    ZoneScopedN("cWorld: scatter lights");
    for (iLight *light : mlstLights) {
      IndexPool *pool = GpuLightPoolFor(light);
      if (!pool)
        continue; // light type not uploaded to the GPU (e.g. box lights)
      uint32_t slot = light->GetGpuLightSlot();
      if (slot == UINT32_MAX) {
        // Safety net for any creation path that bypassed Create*Light: assign a
        // stable slot now so the light renders + persists correctly.
        slot = AcquireLightSlot(*pool);
        light->SetGpuLightSlot(slot);
      }
      if (slot == UINT32_MAX)
        continue; // pool grow failed (overflow) — drop rather than corrupt
      switch (light->GetLightType()) {
      case eLightType_Point:
        scatter(pointLight, slot, BuildPointLight(light));
        pointLight[slot].excludeList = excludeListFor(light);
        break;
      case eLightType_Spot:
        scatter(spotLight, slot, BuildSpotLight(light));
        spotLight[slot].excludeList = excludeListFor(light);
        break;
      case eLightType_Area:
        scatter(rectLight, slot, BuildRectLight(light));
        rectLight[slot].excludeList = excludeListFor(light);
        break;
      case eLightType_Directional:
        scatter(directionalLight, slot, BuildDirectionalLight(light));
        directionalLight[slot].excludeList = excludeListFor(light);
        break;
      default:
        break;
      }
    }
  }
  {
    const auto unitScale = [](const auto &) { return 1.0f; };
    StampLightChange(pointLight, mvPrevPointLight, unitScale);
    StampLightChange(spotLight, mvPrevSpotLight, unitScale);
    StampLightChange(rectLight, mvPrevAreaLight, [](const RectLight &al) {
      return 1.0f / std::max(al.width * al.height * (al.disk ? 0.78539816f : 1.0f), 1.0e-4f);
    });
    StampLightChange(directionalLight, mvPrevDirectionalLight, unitScale);
  }
  {
    // Emitter bounds for the TLAS's procedural light instances (BuildTlas).
    // Light type ids match Scene.slang (kLightTypePoint 0, Spot 1, Area 2).
    ZoneScopedN("cWorld: emitter bounds");
    mvEmitterBounds.clear();
    constexpr uint32_t kSlotLimit = 1u << kEmitterInstanceTypeShift;
    auto push = [this](uint32_t type, uint32_t slot, const float3 &c,
                       float hx, float hy, float hz) {
      EmitterBounds b;
      b.center[0] = c[0];
      b.center[1] = c[1];
      b.center[2] = c[2];
      // A flat rect gets a sliver of thickness; AABBs must not be degenerate.
      b.half[0] = std::max(hx, 1.0e-3f);
      b.half[1] = std::max(hy, 1.0e-3f);
      b.half[2] = std::max(hz, 1.0e-3f);
      b.customIndex = (type << kEmitterInstanceTypeShift) | slot;
      mvEmitterBounds.push_back(b);
    };
    for (uint32_t slot = 0; slot < pointLight.size() && slot < kSlotLimit; ++slot) {
      const PointLight &l = pointLight[slot];
      // A flickered-off light keeps its instance while its steady bounce
      // light is on: RC's bounce rays reach it there (RcSplit.h rcBounceTrace).
      if ((l.radius <= 0.0f || l.intensity <= 0.0f) &&
          (l.bounceRadius <= 0.0f || l.bounceIntensity <= 0.0f))
        continue;
      const uint32_t kind = l.shape & kPointShapeKindMask;
      if (kind == kPointShapeBox) {
        // Box emitter: world AABB of the OBB = sum |axis_i| * half_i.
        const float ax[3] = {l.shapeAxisX[0], l.shapeAxisX[1], l.shapeAxisX[2]};
        const float ay[3] = {l.shapeAxisY[0], l.shapeAxisY[1], l.shapeAxisY[2]};
        const float az[3] = {ax[1] * ay[2] - ax[2] * ay[1],
                             ax[2] * ay[0] - ax[0] * ay[2],
                             ax[0] * ay[1] - ax[1] * ay[0]};
        float h[3];
        for (int k = 0; k < 3; ++k)
          h[k] = std::fabs(ax[k]) * l.shapeExtent[0] +
                 std::fabs(ay[k]) * l.shapeExtent[1] +
                 std::fabs(az[k]) * l.shapeExtent[2];
        push(0u, slot, l.position, h[0], h[1], h[2]);
        continue;
      }
      if (l.sourceRadius <= 0.0f)
        continue;
      const float r = l.sourceRadius;
      const float hl = kind == kPointShapeCapsule ? l.shapeExtent[0] : 0.0f;
      push(0u, slot, l.position, r + hl * std::fabs(l.shapeAxisX[0]),
           r + hl * std::fabs(l.shapeAxisX[1]), r + hl * std::fabs(l.shapeAxisX[2]));
    }
    for (uint32_t slot = 0; slot < spotLight.size() && slot < kSlotLimit; ++slot) {
      const SpotLight &l = spotLight[slot];
      if (((l.radius <= 0.0f || l.intensity <= 0.0f) &&
           (l.bounceRadius <= 0.0f || l.bounceIntensity <= 0.0f)) ||
          l.sourceRadius <= 0.0f)
        continue;
      push(1u, slot, l.position, l.sourceRadius, l.sourceRadius, l.sourceRadius);
    }
    for (uint32_t slot = 0; slot < rectLight.size() && slot < kSlotLimit; ++slot) {
      const RectLight &l = rectLight[slot];
      if (((l.radius <= 0.0f || l.intensity <= 0.0f) &&
           (l.bounceRadius <= 0.0f || l.bounceIntensity <= 0.0f)) ||
          l.width * l.height <= 0.0f)
        continue;
      float h[3];
      for (int k = 0; k < 3; ++k)
        h[k] = 0.5f * (l.width * std::fabs(l.right[k]) + l.height * std::fabs(l.up[k]));
      push(2u, slot, l.position, h[0], h[1], h[2]);
    }
  }
  {
    ZoneScopedN("cWorld: upload light buffers");
    SyncStorageBuffer(pointLight, mpPointLightBuffer, pointLightReserved);
    SyncStorageBuffer(spotLight, mpSpotLightBuffer, spotLightReserved);
    SyncStorageBuffer(rectLight, mpAreaLightBuffer, areaLightReserved);
    SyncStorageBuffer(directionalLight, mpDirectionalLightBuffer,
                      directionalLightReserved);
    SyncStorageBuffer(excludeBoxes, mpLightExcludeBoxBuffer,
                      lightExcludeBoxReserved);
  }
  mLightExcludeBoxCount = (uint32_t)excludeBoxes.size();

  mPointLightCount = (uint32_t)pointLight.size();
  mSpotLightCount = (uint32_t)spotLight.size();
  mAreaLightCount = (uint32_t)rectLight.size();
  mDirectionalLightCount = (uint32_t)directionalLight.size();

  // Fog areas are dynamic (move / colour) — rebuild + re-upload every frame
  // too.
  std::vector<FogAreaParams> fogAreas;
  fogAreas.reserve(mlstFogAreas.size());
  for (cFogArea *fog : mlstFogAreas)
    fogAreas.push_back(BuildFogParams(fog));
  SyncStorageBuffer(fogAreas, mpFogAreaBuffer, fogAreaReserved);
  mFogAreaCount = (uint32_t)fogAreas.size();

  // Decals are static set-dressing — bake the buffers once (on membership
  // change / first submit). The lifetime-stable bindless slot is baked in; the
  // diffuse Images are kept alive by the per-frame pin pushes above, so
  // re-baking just overwrites the buffers (the previous copies were pinned for
  // this frame).
  if (mbDecalBuffersDirty) {
    ZoneScopedN("cWorld: bake decal buffers");
    mbDecalBuffersDirty =
        false; // consumed (cleared even if the bake early-outs)

    // Build the static GpuDecal[] geometry in stable (Morton-sorted) order, and
    // hold a pin on each diffuse Image so its baked bindless slot stays valid
    // for the buffer's lifetime, independent of the decal objects.
    std::vector<GpuDecal> decals(mvDecals.size());
    mvAnimatedDecals.clear();
    mvDecalImagePins.clear();
    mvDecalImagePins.reserve(mvDecals.size());
    for (size_t i = 0; i < mvDecals.size(); ++i) {
      cDecal *pDecal = mvDecals[i];
      decals[i] = BuildDecal(pDecal);
      cMaterial *pMat = pDecal ? pDecal->GetMaterial() : nullptr;
      if (pMat && pMat->HasUvAnimation())
        mvAnimatedDecals.push_back((uint32_t)i);
      Image *img = pMat ? pMat->GetImage(eMaterialTexture_Diffuse) : nullptr;
      if (img)
        mvDecalImagePins.push_back(PinResource(img));
    }

    const uint32_t kSsboUsage =
        RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE | RI_BUFFER_USAGE_TRANSFER_DST;

    auto uploadStatic = [&](RIBuffer *buf, const void *src, size_t bytes) {
      RIResourceBufferTransaction trans = {};
      trans.target = *buf;
      trans.size = bytes;
      trans.offset = 0;
      trans.currentState = RI_RESOURCE_STATE_SHADER_RESOURCE;
      trans.currentStages = RI_STAGE_COMPUTE | RI_STAGE_FRAGMENT;
      trans.postState = RI_RESOURCE_STATE_SHADER_RESOURCE;
      trans.postStages = RI_STAGE_COMPUTE | RI_STAGE_FRAGMENT;
      RI_ResourceBeginCopyBuffer(&mpGraphics->device, &mpGraphics->uploader,
                                 &trans);
      std::memcpy(trans.mapped.data, src, bytes);
      RI_ResourceEndCopyBuffer(&mpGraphics->device, &mpGraphics->uploader,
                               &trans);
    };

    // gDecals[] — one GpuDecal per world decal. Allocate at least one element
    // so the set-2 binding stays valid even for a decal-less world (the shader
    // never reads it then — every object's decalList count is 0).
    {
      const size_t count = decals.empty() ? (size_t)1 : decals.size();
      mpDecalBuffer = RISharedPointer<RIBuffer>(
          &mpGraphics->device,
          RIBuffer::create(&mpGraphics->device,
                           {(uint64_t)(count * sizeof(GpuDecal)), kSsboUsage,
                            RI_MEMORY_DEVICE, 0}));
      if (decals.empty() == false)
        uploadStatic(mpDecalBuffer.Get(), decals.data(),
                     decals.size() * sizeof(GpuDecal));
    }

    // gObjectDecalIndices[] — flat per-object pool (built by CompileDecals()).
    // Allocate at least one element so the set-2 binding stays valid even with
    // no receivers.
    {
      const size_t count = mvDecalObjectIndices.empty()
                               ? (size_t)1
                               : mvDecalObjectIndices.size();
      mpDecalObjectIndexBuffer = RISharedPointer<RIBuffer>(
          &mpGraphics->device,
          RIBuffer::create(&mpGraphics->device,
                           {(uint64_t)(count * sizeof(uint32_t)), kSsboUsage,
                            RI_MEMORY_DEVICE, 0}));
      if (mvDecalObjectIndices.empty() == false)
        uploadStatic(mpDecalObjectIndexBuffer.Get(),
                     mvDecalObjectIndices.data(),
                     mvDecalObjectIndices.size() * sizeof(uint32_t));
    }
  }

  // Animated decal materials (scrolling oil trickles): rewrite only the UV
  // matrix of those decals, ticked in Update. The three float2 fields are
  // contiguous at the end of GpuDecal, so one small copy per decal.
  if (mpDecalBuffer && !mvAnimatedDecals.empty()) {
    ZoneScopedN("cWorld: animated decal UVs");
    constexpr size_t kUvOffset = offsetof(GpuDecal, uvMatRow0);
    constexpr size_t kUvBytes = sizeof(float2) * 3;
    static_assert(offsetof(GpuDecal, uvMatOffset) + sizeof(float2) ==
                      kUvOffset + kUvBytes,
                  "GpuDecal uv fields must stay contiguous");
    for (uint32_t lIdx : mvAnimatedDecals) {
      if (lIdx >= mvDecals.size() || mvDecals[lIdx] == nullptr)
        continue;
      cMaterial *pMat = mvDecals[lIdx]->GetMaterial();
      if (pMat == nullptr)
        continue;
      GpuDecal d{};
      SetDecalUvMatrix(d, pMat->GetUvMatrix());
      RIResourceBufferTransaction trans = {};
      trans.target = *mpDecalBuffer.Get();
      trans.size = kUvBytes;
      trans.offset = lIdx * sizeof(GpuDecal) + kUvOffset;
      trans.currentState = RI_RESOURCE_STATE_SHADER_RESOURCE;
      trans.currentStages = RI_STAGE_COMPUTE | RI_STAGE_FRAGMENT;
      trans.postState = RI_RESOURCE_STATE_SHADER_RESOURCE;
      trans.postStages = RI_STAGE_COMPUTE | RI_STAGE_FRAGMENT;
      RI_ResourceBeginCopyBuffer(&mpGraphics->device, &mpGraphics->uploader,
                                 &trans);
      std::memcpy(trans.mapped.data,
                  reinterpret_cast<const uint8_t *>(&d) + kUvOffset, kUvBytes);
      RI_ResourceEndCopyBuffer(&mpGraphics->device, &mpGraphics->uploader,
                               &trans);
    }
  }

  // No descriptor binding here. The light/fog buffers ride the dedicated
  // per-world set kWorldSet, bound by each consuming pass via
  // RIProgram::bindDescriptors (cached) — see appendWorldLightFog in
  // HybridRenderer.cpp. cWorld only owns + uploads its buffers; the set-2 decal
  // buffers are bound at the composite pass. The per-world counts are read by
  // the renderer via GetPointLightCount()/etc. into its per-viewport
  // SceneConstants.

  // Skin animated meshes on the GPU first: with acceleration structures this
  // records into blasSubmit ahead of the BLAS refits BuildTlas issues below, so
  // ray-traced geometry matches this frame's pose (and off-screen characters
  // are skinned too, since the TLAS is not frustum culled).
  if (mpGraphics->gpuSkinning)
    mpGraphics->gpuSkinning->Run(this, 0.0f);

  // Build this world's ray-tracing TLAS from its own renderable set
  // (whole-scene, no frustum cull — meshes' model matrices are
  // frustum-independent, so a null frustum is fine for this viewport-less
  // per-world prepare). Bound via GetTlas(). Standard requests this only for
  // hardware triangle queries.
  if (mpGraphics->device.accelerationStructureEnabled && NeedsTlas())
    BuildTlas(cntx, /*apFrustum=*/nullptr);
}

//-----------------------------------------------------------------------

uint32_t cWorld::SubmitRenderableObject(iRenderable *pObject,
                                        cGraphics::FrameContext *cntx,
                                        cFrustum *apFrustum,
                                        uint32_t cookieSalt) {
  cVertexBuffer *pVB = pObject->GetVertexBuffer();
  cMaterial *pMat = pObject->GetMaterial();
  if (!pVB || !pMat)
    return UINT32_MAX;

  const uint32_t materialId =
      mpGraphics->globalset
          ->submitMaterial(cntx, pMat, (uint32_t)mpGraphics->frameIndex)
          .materialId;
  if (materialId == UINT32_MAX)
    return UINT32_MAX; // material-slot pool exhausted — skip this object

  return SubmitObjectData(pObject, pVB, pMat, materialId,
                          pObject->GetModelMatrix(apFrustum), cookieSalt);
}

uint32_t cWorld::SubmitObjectData(iRenderable *pObject, cVertexBuffer *pVB,
                                  cMaterial *pMat, uint32_t materialId,
                                  cMatrixf *model, uint32_t cookieSalt) {
  cMeshEntity *pMeshEnt =
      pObject->GetRenderType() == eRenderableType_SubMesh
          ? static_cast<cSubMeshEntity *>(pObject)->GetMeshEntity()
          : nullptr;
  // Light-owning mesh (a lamp's bulb/shade): pair it with its lights so a
  // path-tracer bounce ray that hits it continues to the emitter inside.
  const bool ownsEmitter = pMeshEnt && pMeshEnt->HasEmitterOwnerId();
  const uint32_t emitterOwnerId = ownsEmitter ? pMeshEnt->GetEmitterOwnerId() : 0u;
  const uint32_t emitterSubMesh =
      ownsEmitter ? static_cast<cSubMeshEntity *>(pObject)->GetEmitterSlot() : 0u;
  // Per-entity lighting-only emission scale (IllumLightMul).
  const float giEmissionMul = pMeshEnt ? pMeshEnt->GetGiEmissionMul() : 1.0f;

  auto buildDesc = [&]() {
    ObjectSubmitDesc d;
    d.modelMatrix = model;
    d.materialId = materialId;
    // UV animation/transform is per material and must travel with the object
    // slot; a shared slot may be submitted by multiple viewport panes.
    d.uvMatrix = pMat->GetUvMatrix();
    d.dissolveAmount = pObject->GetCoverageAmount();
    d.illuminationAmount = pObject->GetIlluminationAmount();
    d.colorMul = pObject->GetColorMul();
    d.illumColor = pObject->GetIllumColor();
    d.renderFlags = pObject->GetRenderFlags();
    if (pObject->IsStatic())
      d.renderFlags |= kObjectFlagStatic;
    d.giEmissionMul = giEmissionMul;
    d.emitterOwnerId = emitterOwnerId;
    d.emitterSubMesh = emitterSubMesh;
    if (pMat->GetForceFieldAffected())
      FillForceFieldData(d, pMat, pObject->GetBoundingVolume());
    // Precomputed receiver list (cWorld::CompileDecals): (offset<<8)|count into
    // gObjectDecalIndices. Receivers without associated decals have count 0.
    const uint32_t off = (uint32_t)pObject->GetDecalListOffset();
    const uint32_t cnt = (uint32_t)pObject->GetDecalListCount();
    d.decalList = (off << 8) | (cnt & 0xFFu);
    return d;
  };
  static_assert(kObjectFlagGiIgnoreIllumBrightness ==
                    eRenderableFlag_GiIgnoreIllumBrightness,
                "shader flag mirrors GraphicsTypes.h");

  // Stable object slot keyed on the renderable's unique cookie (NOT its
  // transform — a moving object keeps its slot, its surfels follow via
  // object-space anchoring + the per-frame modelMat upload). A non-zero salt
  // carves a disjoint slot for the same renderable. kSubmitVertex|kSubmitIndex
  // fans the VB's per-stream BDAs into the slot's opaque*Handles for bindless
  // pulling (gbuffer VS / surfel-RT chit), refreshed whenever the VB's stream
  // allocations change so a SubmitToGPU realloc can't dangle them.
  const hash_t cookie =
      cookieSalt
          ? hash_u32(hash_u64(HASH_INITIAL_VALUE, pObject->GetUniqueCookie()),
                     cookieSalt)
          : (hash_t)pObject->GetUniqueCookie();
  auto *vb = static_cast<cVertexBuffer *>(pVB);
  const uint32_t frame = (uint32_t)mpGraphics->frameIndex;

  // A mesh whose payload follows only its transform and draw revisions keeps
  // the slot's resident payload: this runs for every renderable in the world
  // each frame the TLAS is built. The UV matrix and force fields change
  // without bumping either revision, so those materials always resubmit.
  if (pMeshEnt && !pMat->HasUvAnimation() && !pMat->GetForceFieldAffected()) {
    uint32_t giBits;
    std::memcpy(&giBits, &giEmissionMul, sizeof(giBits));
    hash_t extra = hash_u32(HASH_INITIAL_VALUE, giBits);
    extra = hash_u32(extra, emitterOwnerId);
    extra = hash_u32(extra, emitterSubMesh);
    return mpGraphics->globalset->submitMesh(
        cookie, frame, vb, *pObject, materialId, (uint32_t)extra,
        [](void *p) { return (*static_cast<decltype(buildDesc) *>(p))(); },
        &buildDesc);
  }
  return mpGraphics->globalset->submitObject(
      cookie, frame, vb, buildDesc(),
      kSubmitData | kSubmitVertex | kSubmitIndex);
}

//-----------------------------------------------------------------------

// Gather one TLAS instance per ray-traced renderable (opaque solids +
// refractive/reflective translucent meshes) across the whole world — NO frustum
// cull, because RT shadows/GI need geometry behind the camera too. Mirrors the
// former cHybridRenderer gather: submitMaterial/submitObject stamp the
// per-frame bindless object slot into instanceCustomIndex (idempotent per
// cookie, so the renderer's culled raster loop re-fetches the same slot for its
// indirect draws), and BuildBlas ensures each mesh's BLAS is current before its
// device address is read. Then grow/upload the instance buffer and record the
// TLAS build.
void cWorld::BuildTlas(cGraphics::FrameContext *cntx, cFrustum *apFrustum) {
  ZoneScopedN("cWorld::BuildTlas");
  if (!mpGraphics->device.accelerationStructureEnabled)
    return;
  // Nothing reads a TLAS while Standard is drawing, unless its GI asked.
  if (!NeedsTlas())
    return;

  // Keep last frame's TLAS resources alive for any in-flight frame (and across
  // world teardown), exactly like the light/fog/decal buffers above — a re-init
  // or grow below then just overwrites the members.
  mpGraphics->graphicsDefer.push(mpTlas);
  mpGraphics->graphicsDefer.push(mpTlasStorage);
  mpGraphics->graphicsDefer.push(mpTlasInstanceBuffer);
  mpGraphics->graphicsDefer.push(mpEmitterBlas);
  mpGraphics->graphicsDefer.push(mpEmitterBlasStorage);
  mpGraphics->graphicsDefer.push(mpEmitterAabbBuffer);

  // One instance record serves both backends:
  // VkAccelerationStructureInstanceKHR and D3D12_RAYTRACING_INSTANCE_DESC are
  // byte-identical (row-major 3x4 transform, instanceCustomIndex:24 + mask:8,
  // SBT record offset:24 + flags:8, then the 8-byte acceleration-structure
  // address), and the RIAccelInstanceBits_e values coincide with
  // D3D12_RAYTRACING_INSTANCE_FLAG_*. Assert the layout rather than trusting
  // it, so a header change here fails the build instead of silently corrupting
  // D3D12 TLAS builds.
  static_assert(sizeof(VkAccelerationStructureInstanceKHR) == 64,
                "TLAS instance record must stay 64 bytes for D3D12 reuse");
  static_assert(offsetof(VkAccelerationStructureInstanceKHR, transform) == 0,
                "TLAS instance transform must lead the record");
  static_assert(offsetof(VkAccelerationStructureInstanceKHR,
                         accelerationStructureReference) == 56,
                "TLAS instance AS address must occupy the trailing 8 bytes");
#if (DEVICE_IMPL_D3D12)
  static_assert(
      sizeof(VkAccelerationStructureInstanceKHR) ==
          sizeof(D3D12_RAYTRACING_INSTANCE_DESC),
      "TLAS instance record must match D3D12_RAYTRACING_INSTANCE_DESC");
  static_assert(
      offsetof(D3D12_RAYTRACING_INSTANCE_DESC, AccelerationStructure) ==
          offsetof(VkAccelerationStructureInstanceKHR,
                   accelerationStructureReference),
      "TLAS instance AS address must land at the same offset");
  static_assert(
      (uint32_t)RI_ACCEL_INSTANCE_TRIANGLE_CULL_DISABLE ==
              (uint32_t)D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE &&
          (uint32_t)RI_ACCEL_INSTANCE_TRIANGLE_FLIP_FACING ==
              (uint32_t)
                  D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_FRONT_COUNTERCLOCKWISE &&
          (uint32_t)RI_ACCEL_INSTANCE_FORCE_OPAQUE ==
              (uint32_t)D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_OPAQUE &&
          (uint32_t)RI_ACCEL_INSTANCE_FORCE_NON_OPAQUE ==
              (uint32_t)D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE,
      "RIAccelInstanceBits_e must match D3D12_RAYTRACING_INSTANCE_FLAG_*");
#endif
  if (!mpTlasScratch)
    mpTlasScratch = std::make_unique<TlasScratch>();
  auto &tlasInstances = mpTlasScratch->instances;
  auto &cachedInstances = mpTlasScratch->cached;
  auto &materials = mpTlasScratch->materials;
  const uint64_t batch = ++mpTlasScratch->batch;
  tlasInstances.clear();
  size_t cachedIndex = 0;
  int64_t recordHits = 0, materialHits = 0, materialMisses = 0, blasHits = 0;

  // Walk both containers with NO frustum cull. Only sub-meshes are ray-traced
  // (particles/billboards/beams/ropes/decals are never TLAS instances); opaque
  // meshes always enter, translucent meshes only when refractive/reflective
  // (matching the surfel ray-bounce set — plain additive/dissolve translucents
  // would feed a slot with no albedo into the ray cone).
  auto handler = [&](iRenderable *pObject) {
    if (!pObject || pObject->GetRenderType() != eRenderableType_SubMesh)
      return;
    const bool shadowOnly =
        pObject->GetRenderFlagBit(eRenderableFlag_ShadowOnly);
    if (!rendering::IsObjectIsVisible(
            pObject, eRenderableFlag_VisibleInNonReflection, {}))
      return;
    cMaterial *pMat = pObject->GetMaterial();
    if (!pMat)
      return;
    const MaterialID id = pMat->GetMaterialID();
    if (id == MaterialID::Decal)
      return;
    const bool translucent = cMaterial::IsTranslucent(id);
    // Non-refractive translucents (cobwebs, additive overlays, dissolve
    // sprites) are NOT ray-traced — the RT primary ray would shade them as
    // opaque diffuse. The raster translucent pass draws them over the V-buffer
    // instead. Only refractive (glass/water) translucents enter the TLAS, as
    // kRayMaskTranslucent.
    if (translucent && !pMat->HasRefraction())
      return;
    cVertexBuffer *pVB = pObject->GetVertexBuffer();
    if (!pVB || pVB->GetIndexNum() <= 0)
      return;
    auto *vb = static_cast<cVertexBuffer *>(pVB);

    // BuildBlas submits the VB geometry first (internal SubmitToGPU), so the
    // BLAS
    // + the submitObject payload (below) see the post-realloc index count.
    if (vb->BlasCurrent()) {
      ++blasHits;
      // Swaps in the compacted BLAS when its size has come back, before the
      // address is read below.
      if (vb->BlasCompactionPending())
        vb->UpdateBlasCompaction(&mpGraphics->blasSubmit.cmds[0],
                                 &mpGraphics->device);
    } else
      vb->BuildBlas(&mpGraphics->blasSubmit.cmds[0], &mpGraphics->device, cntx);

    // This walk is read-only with respect to materials, so one submit per
    // material covers it. A collision just submits again.
    auto &material = materials[pMat->GetUniqueCookie() % materials.size()];
    if (material.material != pMat || material.batch != batch) {
      material.material = pMat;
      material.batch = batch;
      material.id = mpGraphics->globalset
                        ->submitMaterial(cntx, pMat, (uint32_t)mpGraphics->frameIndex)
                        .materialId;
      material.opaque = !translucent && !pMat->GetImage(eMaterialTexture_Alpha) &&
                        !pMat->GetImage(eMaterialTexture_DissolveAlpha) &&
                        !pMat->GetUseAlphaDissolveFilter();
      ++materialMisses;
    } else {
      ++materialHits;
    }
    if (material.id == UINT32_MAX)
      return;

    // Submit the renderable into the bindless object pool, stamping its slot
    // into instanceCustomIndex. The opaque path keys on the raw unique cookie —
    // the same cookie the renderer's raster loop uses, so both share one stable
    // slot. The translucent path salts the cookie so its TLAS slot stays
    // disjoint from the translucent mesh pass's slot for the same renderable
    // (it occupies both).
    cMatrixf *pMtx = pObject->GetModelMatrix(apFrustum);
    const uint32_t slot = SubmitObjectData(
        pObject, vb, pMat, material.id, pMtx, translucent ? 0x71A57AA5u : 0u);
    if (slot == UINT32_MAX)
      return;

    auto blas = vb->accelStructure();
    // isEmpty() dispatches per backend; reading blas->vk.handle directly would
    // read D3D12 union storage on a D3D12 device.
    if (!blas || blas->isEmpty())
      return;

    const uint64_t blasAddress = blas->getDeviceAddress(&mpGraphics->device);
    HPL_Assert(blasAddress != 0);
    const bool forceOpaque = material.opaque && pObject->GetCoverageAmount() >= 1.0f;
    const uint32_t flags = pObject->GetRenderFlags();
    const int transformRevision = pObject->GetTransformUpdateCount();
    // Cache the packed base record in traversal order. Validate all its inputs
    // even on a hit: slots can be evicted and the sets can be reordered.
    if (cachedIndex == cachedInstances.size())
      cachedInstances.emplace_back();
    TlasScratch::CachedInstance *cached = &cachedInstances[cachedIndex++];
    VkAccelerationStructureInstanceKHR inst = {};
    if (cached->object == pObject &&
        cached->transformRevision == transformRevision &&
        cached->record.accelerationStructureReference == blasAddress &&
        cached->record.instanceCustomIndex == slot && cached->flags == flags &&
        cached->forceOpaque == forceOpaque && cached->translucent == translucent &&
        cached->allShadows == mpGraphics->allLightsCastShadows) {
      inst = cached->record;
      ++recordHits;
    } else {
      // Both are row-major [row][column]; the TLAS drops the last row.
      const cMatrixf &modelMtx = pMtx ? *pMtx : cMatrixf::Identity;
      for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c)
          inst.transform.matrix[r][c] = modelMtx.m[r][c];
      inst.instanceCustomIndex = slot;
      inst.mask =
          shadowOnly ? 0 : (translucent ? kRayMaskTranslucent : kRayMaskOpaque);
      // Apply the global shadow policy here so shadow queries always use the
      // shadow bit. Proxies stay out of primary/GI/reflection rays, and the
      // visible mesh they replace cannot seal the proxy's open windows.
      if (!translucent &&
          !pObject->GetRenderFlagBit(eRenderableFlag_ShadowReplaced) &&
          (mpGraphics->allLightsCastShadows ||
           pObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster)))
        inst.mask |= kRayMaskShadow;
      // Light probes pass the models the player holds (Constants.h). The
      // scripts clear both flags on hands, tools and hand-held terminals.
      if (flags & (eRenderableFlag_ShadowCaster | eRenderableFlag_VisibleInReflection)) {
        if (inst.mask & kRayMaskOpaque)
          inst.mask |= kRayMaskProbeOpaque;
        if (inst.mask & kRayMaskShadow)
          inst.mask |= kRayMaskProbeShadow;
      }
      inst.instanceShaderBindingTableRecordOffset = 0;
      inst.flags = RI_ACCEL_INSTANCE_TRIANGLE_FLIP_FACING;
      // Path-traced rays continue through glass, so they must hit its back faces
      // on the way out even though the ray flags cull back faces for opaque hits.
      if (translucent)
        inst.flags |= RI_ACCEL_INSTANCE_TRIANGLE_CULL_DISABLE;
      if (forceOpaque)
        inst.flags |= RI_ACCEL_INSTANCE_FORCE_OPAQUE;
      inst.accelerationStructureReference = blasAddress;
      *cached = {inst, pObject, transformRevision, flags, forceOpaque,
                 mpGraphics->allLightsCastShadows, translucent};
    }
    // Two-sided shadow casters: shadow rays cull back faces, as the raster
    // does, so a one-sided wall only blocks rays that meet its visible side. A cull-disabled
    // shadow-only twin blocks both sides while primary/GI/reflection rays keep
    // seeing through the back of the original instance.
    if ((inst.mask & kRayMaskShadow) &&
        pObject->GetRenderFlagBit(eRenderableFlag_TwoSidedShadow)) {
      VkAccelerationStructureInstanceKHR shadowInst = inst;
      shadowInst.mask = inst.mask & (kRayMaskShadow | kRayMaskProbeShadow);
      shadowInst.flags |= RI_ACCEL_INSTANCE_TRIANGLE_CULL_DISABLE;
      inst.mask &= ~(kRayMaskShadow | kRayMaskProbeShadow);
      tlasInstances.push_back(shadowInst);
    }
    if (inst.mask != 0)
      tlasInstances.push_back(inst);
  };
  // A whole-world walk never queries the frustum AABB array. The raster
  // renderer refreshes that array before its own camera queries.
  {
    ZoneScopedN("TLAS static instances");
    for (auto *object : mvRenderableSets[eWorldContainerType_Static].GetObjects())
      handler(object);
  }
  const size_t staticCount = tlasInstances.size();
  {
    ZoneScopedN("TLAS dynamic instances");
    for (auto *object : mvRenderableSets[eWorldContainerType_Dynamic].GetObjects())
      handler(object);
  }
  cachedInstances.resize(cachedIndex);
  TracyPlot("TLAS static instances", (int64_t)staticCount);
  TracyPlot("TLAS dynamic instances", (int64_t)(tlasInstances.size() - staticCount));
  TracyPlot("TLAS records reused", recordHits);
  TracyPlot("TLAS material hits", materialHits);
  TracyPlot("TLAS material misses", materialMisses);
  TracyPlot("TLAS BLAS skipped", blasHits);
  // Light emitters: one procedural instance per lit light, the unit AABB
  // scaled + moved onto the emitter's bounds. Hit group 1 (the procedural
  // group: closest-hit + emitter intersection shader); only scatter rays carry
  // kRayMaskEmitter, so shadow / RC / reflection queries never see them.
  // HPL_RT_EMITTERS=0 leaves the emitter instances out of the TLAS (debug A/B:
  // the path tracer then sees no light shapes, only NEE).
  static const bool kRtEmitters = [] {
    const char *v = std::getenv("HPL_RT_EMITTERS");
    return !(v && v[0] == '0' && v[1] == '\0');
  }();
  // Emitter instances are procedural (AABB) geometry that only the path
  // tracer's ray-tracing pipelines intersect; inline queries skip procedural
  // primitives. A device without RT pipelines (Metal) leaves them out.
  if (kRtEmitters && mpGraphics->device.rayTracingPipelineEnabled &&
      !mvEmitterBounds.empty() && EnsureEmitterBlas(cntx)) {
    const uint64_t emitterBlasAddress =
        mpEmitterBlas->getDeviceAddress(&mpGraphics->device);
    for (const EmitterBounds &b : mvEmitterBounds) {
      VkAccelerationStructureInstanceKHR inst = {};
      for (int r = 0; r < 3; ++r) {
        inst.transform.matrix[r][r] = b.half[r];
        inst.transform.matrix[r][3] = b.center[r];
      }
      inst.instanceCustomIndex = b.customIndex;
      inst.mask = kRayMaskEmitter;
      inst.instanceShaderBindingTableRecordOffset = 1;
      inst.flags = RI_ACCEL_INSTANCE_FORCE_OPAQUE;
      inst.accelerationStructureReference = emitterBlasAddress;
      tlasInstances.push_back(inst);
    }
  }
  ZoneValue(tlasInstances.size());

  // ---------- TLAS build ----------
  // Emit one TLAS build into the primary cmd buffer. Also runs once with zero
  // instances when no TLAS exists yet (empty editor world): every RT descriptor
  // push requires a valid handle, and rays into an empty TLAS just miss.
  if (tlasInstances.empty() && mpTlasScratch->builtEmpty && !mpTlas.isEmpty())
    return;

  const uint32_t instanceCount = (uint32_t)tlasInstances.size();
  auto &uploaded = mpTlasScratch->uploaded;
  constexpr size_t kRecordSize = sizeof(VkAccelerationStructureInstanceKHR);
  // The instance buffer holds the backend's native records, which on Metal
  // are larger than the Vulkan records kept here (RIWriteAccelInstances).
  const size_t kGpuRecordSize = RIAccelInstanceRecordSize(&mpGraphics->device);

  // First record that differs from what the instance buffer holds. The static
  // records lead the array, so a frame where only dynamic objects moved
  // re-uploads the tail.
  uint32_t firstChanged = 0;
  {
    const uint32_t common =
        std::min(instanceCount, (uint32_t)uploaded.size());
    while (firstChanged < common &&
           std::memcmp(&tlasInstances[firstChanged], &uploaded[firstChanged],
                       kRecordSize) == 0)
      ++firstChanged;
  }

  // Same instances over the same BLAS contents as the last build: the TLAS
  // already bound is this frame's TLAS. A BLAS refit keeps its address, hence
  // the serial.
  const uint64_t blasSerial = cVertexBuffer::BlasBuildSerial();
  const bool unchanged = mpTlasScratch->builtFromUploaded &&
                         !mpTlas.isEmpty() &&
                         instanceCount == uploaded.size() &&
                         firstChanged == instanceCount &&
                         mpTlasScratch->builtBlasSerial == blasSerial;
  TracyPlot("TLAS build skipped", (int64_t)(unchanged ? 1 : 0));
  if (unchanged) {
    TracyPlot("TLAS upload bytes", (int64_t)0);
    return;
  }
  mpTlasScratch->builtFromUploaded = false;

  // Grow the instance buffer on demand. Keep at least one element so the
  // empty-TLAS build still has a valid instance-buffer device address.
  const uint32_t instanceCapacityNeeded = std::max(instanceCount, 1u);
  if (instanceCapacityNeeded > mTlasCapacity) {
    uint32_t newCap = mTlasCapacity ? mTlasCapacity : 256;
    while (newCap < instanceCapacityNeeded)
      newCap += (newCap >> 1);
    // Device-local: the instance buffer is a transfer destination written each
    // frame via the resource uploader. A persistent host mapping would race the
    // GPU's TLAS read for the previous frame still in flight.
    mpTlasInstanceBuffer = RISharedPointer<RIBuffer>(
        &mpGraphics->device,
        RIBuffer::create(
            &mpGraphics->device,
            {(uint64_t)newCap * kGpuRecordSize,
             RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPT |
                 RI_BUFFER_USAGE_DEVICE_ADDRESS | RI_BUFFER_USAGE_TRANSFER_DST,
             RI_MEMORY_DEVICE, 16}));
    mTlasCapacity = newCap;
    // The new buffer holds nothing yet.
    uploaded.clear();
    firstChanged = 0;
  }

  // Stage the changed records through the resource uploader so frame N+1's
  // write doesn't clobber the buffer mid-build for frame N.
  TracyPlot("TLAS upload bytes",
            (int64_t)((instanceCount - firstChanged) * kGpuRecordSize));
  if (instanceCount > firstChanged) {
    RIResourceBufferTransaction trans = {};
    trans.target = *mpTlasInstanceBuffer;
    trans.size = (size_t)(instanceCount - firstChanged) * kGpuRecordSize;
    trans.offset = (size_t)firstChanged * kGpuRecordSize;
    // BUILD_INPUT, not ACCEL_READ: this is the instance-descriptor array the
    // TLAS build consumes, not an acceleration structure. D3D12 rejects an AS
    // access bit on a buffer that was not created as one.
    //
    // The before-state stays a real state rather than UNDEFINED -- the
    // uploader's pre-barrier is what orders this frame's copy after the
    // previous frame's TLAS build has finished reading the buffer, and
    // UNDEFINED lowers to NO_ACCESS, which would drop that edge.
    trans.currentState = RI_RESOURCE_STATE_ACCEL_BUILD_INPUT;
    trans.currentStages = RI_STAGE_ACCEL_BUILD;
    trans.postState = RI_RESOURCE_STATE_ACCEL_BUILD_INPUT;
    trans.postStages = RI_STAGE_ACCEL_BUILD;
    RI_ResourceBeginCopyBuffer(&mpGraphics->device, &mpGraphics->uploader,
                               &trans);
    RIWriteAccelInstances(&mpGraphics->device, trans.mapped.data, &tlasInstances[firstChanged],
                          instanceCount - firstChanged);
    RI_ResourceEndCopyBuffer(&mpGraphics->device, &mpGraphics->uploader,
                             &trans);
  }
  // Records past instanceCount stay in the buffer but are no longer tracked;
  // a later, longer array uploads them again.
  uploaded.resize(instanceCount);
  std::copy(tlasInstances.begin() + firstChanged, tlasInstances.end(),
            uploaded.begin() + firstChanged);

  // BLAS builds are recorded into Interface<cGraphics>::Get()->blasSubmit
  // (submitted + semaphore-synced ahead of the primary in
  // CloseAndSubmitActiveSet), so they complete before this primary buffer's
  // TLAS build runs — no inline accel→accel barrier needed.

  // Size the TLAS for the worst-case instance count we've seen; re-init when
  // the instance count exceeds what the current storage was sized for.
  RIAccelStructureDesc tlasDesc = {};
  tlasDesc.type = RI_ACCEL_STRUCTURE_TYPE_TOP_LEVEL;
  tlasDesc.flags = RI_ACCEL_BUILD_PREFER_FAST_TRACE;
  tlasDesc.geometryOrInstanceNum = instanceCount;

  // The driver query is only needed when the count outgrows the one the sizes
  // were taken for; a smaller build fits in the same storage and scratch.
  if (!mpTlasScratch->sized || instanceCount > mpTlasScratch->sizedInstances) {
    tlasDesc.getMemoryReqs(&mpGraphics->device, &mpTlasScratch->storageSize,
                           &mpTlasScratch->buildScratchSize, nullptr);
    mpTlasScratch->sizedInstances = instanceCount;
    mpTlasScratch->sized = true;
  }
  const uint64_t tlasStorageSize = mpTlasScratch->storageSize;
  const uint64_t tlasBuildScratch = mpTlasScratch->buildScratchSize;

  if (mpTlas.isEmpty() ||
      (mpTlasStorage.isEmpty() || tlasStorageSize > mTlasStorageCapacity)) {
    mpTlasStorage = RISharedPointer<RIBuffer>(
        &mpGraphics->device,
        RIBuffer::create(&mpGraphics->device,
                         {(uint64_t)tlasStorageSize,
                          RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE |
                              RI_BUFFER_USAGE_DEVICE_ADDRESS,
                          RI_MEMORY_DEVICE, 0}));
    tlasDesc.storage = mpTlasStorage.Get();
    tlasDesc.storageOffset = 0;
    tlasDesc.storageSize = tlasStorageSize;
    // Build into a local handle, then adopt on success so the TLAS has a single
    // refcount domain (mpTlas stays empty if init fails → skip build).
    RIAccelStructure tlas{};
    if (tlas.init(&mpGraphics->device, &tlasDesc) == RI_SUCCESS) {
      mpTlas = RISharedPointer<RIAccelStructure>(&mpGraphics->device, tlas);
      mTlasStorageCapacity = static_cast<uint32_t>(tlasStorageSize);
    } else {
      // Leave the capacity unrecorded so the next frame retries instead of
      // treating the failed storage as a usable TLAS allocation. Drop mpTlas
      // too: on a grow it still addresses the storage just replaced (already
      // deferred above), which must not outlive that defer.
      HPL_Warning("Scene", false, "TLAS init failed (instances=%u, storage=%llu); RT passes see no "
              "TLAS",
              instanceCount, (unsigned long long)tlasStorageSize);
      mpTlas = {};
      mpTlasStorage = {};
      mTlasStorageCapacity = 0;
    }
  }

  if (!mpTlas.isEmpty()) {
    // Source TLAS build scratch from the per-frame accel pool (recycled across
    // frames; oversized one-shot path for builds exceeding blockSize).
    // RIBlockMem embeds an RIBuffer, so hand its address straight to the build
    // desc.
    RIBufferScratchAllocReq scratchReq = RIAllocBufferFromScratchAlloc(
        &mpGraphics->device, &cntx->accelScratchAlloc, tlasBuildScratch);

    RIBuildTlasDesc build = {};
    build.dst = mpTlas.Get();
    build.src = nullptr;
    build.mode = RI_ACCEL_BUILD_MODE_BUILD;
    build.instanceNum = instanceCount;
    build.instanceBuffer = mpTlasInstanceBuffer.Get();
    build.instanceOffset = 0;
    build.scratchBuffer = &scratchReq.block.buffer;
    build.scratchOffset = scratchReq.bufferOffset;
    mpGraphics->primary.cmds[0].buildTlas(&mpGraphics->device, &build, 1);
    mpTlasScratch->builtEmpty = instanceCount == 0;
    mpTlasScratch->builtFromUploaded = true;
    mpTlasScratch->builtBlasSerial = blasSerial;

    // Consumed by both the RT pipelines and fragment-stage ray queries — one
    // barrier covers both.
    mpGraphics->primary.cmds[0].vk_d3d12_memoryBarrier(
        {RI_RESOURCE_STATE_ACCEL_WRITE, RI_RESOURCE_STATE_ACCEL_READ,
         RI_STAGE_ACCEL_BUILD, RI_STAGE_FRAGMENT | RI_STAGE_RAY_TRACING});
  }
}

//-----------------------------------------------------------------------

bool cWorld::EnsureEmitterBlas(cGraphics::FrameContext *cntx) {
  if (!mpEmitterBlas.isEmpty())
    return true;
  RIDevice *device = &mpGraphics->device;

  // One [-1,1]^3 AABB; each light instance scales it to its emitter.
  RIAccelAabb unit;
  unit.minX = unit.minY = unit.minZ = -1.0f;
  unit.maxX = unit.maxY = unit.maxZ = 1.0f;
  mpEmitterAabbBuffer = RISharedPointer<RIBuffer>(
      device, RIBuffer::create(
                  device, {(uint64_t)sizeof(RIAccelAabb),
                           RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPT |
                               RI_BUFFER_USAGE_DEVICE_ADDRESS,
                           RI_MEMORY_HOST_UPLOAD, 16}));
  if (mpEmitterAabbBuffer.isEmpty() || !mpEmitterAabbBuffer->mappedAddress) {
    HPL_Error("Scene", false, "emitter AABB buffer allocation failed; lights stay out of the TLAS");
    mpEmitterAabbBuffer = {};
    return false;
  }
  std::memcpy(mpEmitterAabbBuffer->mappedAddress, &unit, sizeof(unit));

  RIAccelGeometryDesc geom;
  geom.type = RI_ACCEL_GEOMETRY_TYPE_AABBS;
  geom.flags = RI_ACCEL_GEOMETRY_OPAQUE;
  geom.aabbs.buffer = mpEmitterAabbBuffer.Get();
  geom.aabbs.offset = 0;
  geom.aabbs.num = 1;
  geom.aabbs.stride = sizeof(RIAccelAabb);

  RIAccelStructureDesc asDesc = {};
  asDesc.type = RI_ACCEL_STRUCTURE_TYPE_BOTTOM_LEVEL;
  asDesc.flags = RI_ACCEL_BUILD_PREFER_FAST_TRACE;
  asDesc.geometryOrInstanceNum = 1;
  asDesc.geometries = &geom;
  uint64_t storageSize = 0, buildScratchSize = 0;
  asDesc.getMemoryReqs(device, &storageSize, &buildScratchSize, nullptr);

  mpEmitterBlasStorage = RISharedPointer<RIBuffer>(
      device, RIBuffer::create(
                  device, {(uint64_t)storageSize,
                           RI_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE |
                               RI_BUFFER_USAGE_DEVICE_ADDRESS,
                           RI_MEMORY_DEVICE, 0}));
  if (mpEmitterBlasStorage.isEmpty()) {
    HPL_Error("Scene", false, "emitter BLAS storage allocation failed; lights stay out of the TLAS");
    mpEmitterBlasStorage = {};
    return false;
  }
  asDesc.storage = mpEmitterBlasStorage.Get();
  asDesc.storageOffset = 0;
  asDesc.storageSize = storageSize;

  RIAccelStructure blas{};
  if (blas.init(device, &asDesc) != RI_SUCCESS) {
    HPL_Error("Scene", false, "emitter BLAS init failed; lights stay out of the TLAS");
    mpEmitterBlasStorage = {};
    return false;
  }
  blas.setDebugObjectName(device, "World:EmitterBlas");
  mpEmitterBlas = RISharedPointer<RIAccelStructure>(device, blas);

  // Recorded into blasSubmit, which is submitted and synced ahead of the
  // primary buffer that builds the TLAS (same as mesh BLAS builds).
  RIBufferScratchAllocReq scratchReq = RIAllocBufferFromScratchAlloc(
      device, &cntx->accelScratchAlloc, buildScratchSize);
  RIBuildBlasDesc build = {};
  build.dst = mpEmitterBlas.Get();
  build.mode = RI_ACCEL_BUILD_MODE_BUILD;
  build.geometries = &geom;
  build.geometryNum = 1;
  build.scratchBuffer = &scratchReq.block.buffer;
  build.scratchOffset = scratchReq.bufferOffset;
  mpGraphics->blasSubmit.cmds[0].buildBlas(device, &build, 1);
  return true;
}

//-----------------------------------------------------------------------

void cWorld::SetSkyBox(Image *apImage, bool abAutoDestroy) {
  if (mpSkyBoxImage && mbAutoDestroySkybox) {
    mpResources->GetTextureManager()->Destroy(mpSkyBoxImage);
  }
  mbAutoDestroySkybox = abAutoDestroy;
  mpSkyBoxImage = apImage;
}

void cWorld::SetSkyBoxActive(bool abX) { mbSkyBoxActive = abX; }

void cWorld::SetSkyBoxColor(const cColor &aColor) {
  if (mSkyBoxColor == aColor)
    return;

  mSkyBoxColor = aColor;
  UpdateSkyBoxVertexColor();
}

void cWorld::SetSkyBoxBrightness(float afX) {
  if (mfSkyBoxBrightness == afX)
    return;

  mfSkyBoxBrightness = afX;
  UpdateSkyBoxVertexColor();
}

cColor cWorld::GetSkyBoxRenderColor() const {
  return cColor(mSkyBoxColor.r * mfSkyBoxBrightness,
                mSkyBoxColor.g * mfSkyBoxBrightness,
                mSkyBoxColor.b * mfSkyBoxBrightness, mSkyBoxColor.a);
}

void cWorld::UpdateSkyBoxVertexColor() {
  if (mpSkyBoxVtxBuffer == nullptr)
    return;

  const cColor color = GetSkyBoxRenderColor();
  float *pColors =
      mpSkyBoxVtxBuffer->GetFloatArray(eVertexBufferElement_Color0);
  int lNum = mpSkyBoxVtxBuffer->GetVertexNum();
  for (int i = 0; i < lNum; ++i) {
    pColors[0] = color.r;
    pColors[1] = color.g;
    pColors[2] = color.b;
    pColors[3] = color.a;
    pColors += 4;
  }

  mpSkyBoxVtxBuffer->UpdateData(eVertexElementFlag_Color0, false);
}

//-----------------------------------------------------------------------

static cLightDirectional *FindDirectionalLight(const tLightList &alstLights) {
  for (iLight *pLight : alstLights)
    if (pLight->GetLightType() == eLightType_Directional)
      return static_cast<cLightDirectional *>(pLight);
  return nullptr;
}

bool cWorld::HasDirectionalLight() const {
  return FindDirectionalLight(mlstLights) != nullptr;
}

cLightDirectional *cWorld::GetDirectionalLight() {
  cLightDirectional *pLight = FindDirectionalLight(mlstLights);
  if (pLight == nullptr) {
    // Scripts set it up before they turn it on (MapEffectsHandler.hps).
    pLight = CreateLightDirectional("DirLight");
    pLight->SetVisible(false);
  }
  return pLight;
}

void cWorld::SetDirectionalLightActive(bool abX) {
  // Nothing to turn on when the map's light is off or black.
  if (cLightDirectional *pLight = FindDirectionalLight(mlstLights))
    pLight->SetVisible(abX);
}

bool cWorld::GetDirectionalLightActive() {
  cLightDirectional *pLight = FindDirectionalLight(mlstLights);
  return pLight && pLight->GetVisibleVar();
}

//-----------------------------------------------------------------------

void cWorld::SetTerrainActive(bool abX) {
  if (mbTerrainActive == abX)
    return;
  mbTerrainActive = abX;
  if (mpTerrainMaterial == nullptr)
    return;
  // The loader merges neighbouring patches, so go by material, not by name.
  for (cMeshEntity *pMesh : mlstStaticMeshEntities)
    if (pMesh->GetSubMeshEntityNum() > 0 &&
        pMesh->GetSubMeshEntity(0)->GetMaterial() == mpTerrainMaterial)
      pMesh->SetVisible(abX);
}

//-----------------------------------------------------------------------
//-----------------------------------------------------------------------

cAreaEntity *cWorld::CreateAreaEntity(const tString &asName) {
  cAreaEntity *pArea = hplNew(cAreaEntity, ());
  pArea->msName = asName;
  m_mapAreaEntities.insert(tAreaEntityMap::value_type(asName, pArea));
  return pArea;
}

cAreaEntity *cWorld::GetAreaEntity(const tString &asName) {
  tAreaEntityMapIt it = m_mapAreaEntities.find(asName);
  if (it == m_mapAreaEntities.end())
    return NULL;

  return it->second;
}

//-----------------------------------------------------------------------

iEntity3D *cWorld::CreateEntity(const tString &asName,
                                const cMatrixf &a_mtxTransform,
                                const tString &asFile, int alID, bool abActive,
                                const cVector3f &avScale,
                                cResourceVarsObject *apInstanceVars,
                                bool abSkipNonStaticEntity) {
  iEntity3D *pEntity = NULL;

  // World owns the cEntFile via mlstEntFileCache (raw list, Destroyed in
  // ~cWorld); take the reference out of the handle as a raw pointer.
  SharedResourceHandle<cEntFile> pEntFile =
      mpResources->GetEntFileManager()->CreateEntFile(asFile);
  if (!pEntFile.IsValid()) {
    return NULL;
  }
  entityCache.push_back(pEntFile);

  tString sEntityType = "";
  tinyxml2::XMLElement *pDoc = pEntFile->GetXmlDoc();

  // Get Root element
  tinyxml2::XMLElement *pVarRootElem =
      pDoc->FirstChildElement("UserDefinedVariables");
  if (pVarRootElem == NULL) {
    HPL_Warning("Scene", false, "Can not find a UserDefinedVariables element in '%s'. Using "
            "default entity type",
            asFile.c_str());
  } else {
    sEntityType = GetAttributeString(pVarRootElem, "EntityType");
  }

  //////////////////////////////////
  // Get Loader and load data
  iEntityLoader *pLoader = mpResources->GetEntityLoader(sEntityType);
  if (pLoader) {
    if (abSkipNonStaticEntity == false || pLoader->GetCreatesStaticEntity()) {
      pEntity = pLoader->Load(asName, alID, abActive, pDoc, a_mtxTransform,
                              avScale, this, pEntFile->GetName(),
                              pEntFile->GetFullPath(), apInstanceVars);
      if (pEntity)
        pEntity->SetSourceFile(pEntFile->GetName());
    }
  } else {
    HPL_Error("Scene", false, "Couldn't find loader for type '%s' in file '%s'",
          sEntityType.c_str(), pEntFile->GetName().c_str());
  }

  return pEntity;
}

//-----------------------------------------------------------------------

cMeshEntity *cWorld::CreateMeshEntity(const tString &asName, cMesh *apMesh,
                                      bool abStatic) {
  cMeshEntity *pMeshEntity =
      hplNew(cMeshEntity, (asName, apMesh, mpResources->GetMaterialManager(),
                           mpResources->GetMeshManager(),
                           mpResources->GetAnimationManager()));

  //////////////////////////////
  // Put in entity list
  if (abStatic)
    mlstStaticMeshEntities.push_back(pMeshEntity);
  else
    mlstDynamicMeshEntities.push_back(pMeshEntity);

  //////////////////////////////
  // Add submeshes to renderable container
  for (int i = 0; i < pMeshEntity->GetSubMeshEntityNum(); ++i) {
    cSubMeshEntity *pSubEntity = pMeshEntity->GetSubMeshEntity(i);
    if (pSubEntity->GetSubMesh()->IsCollideShape())
      continue; // Collide shapes are never rendered!

    pSubEntity->SetStatic(abStatic);
    AddRenderableToContainer(pSubEntity);
  }

  pMeshEntity->SetWorld(this);

  return pMeshEntity;
}

//-----------------------------------------------------------------------

cDecal *cWorld::CreateDecal(const tString &asName, const tString &asMaterial,
                            const cColor &aColor, const cVector2l &avSubDiv) {
  SharedResourceHandle<cMaterial> pMaterial =
      mpResources->GetMaterialManager()->CreateMaterial(asMaterial);
  if (!pMaterial)
    return NULL;

  cDecal *pDecal = hplNew(
      cDecal, (asName, mpGraphics, std::move(pMaterial), aColor, avSubDiv));
  pDecal->SetStatic(true);

  mvDecals.push_back(pDecal);

  // Decals are static -> goes into the static renderable container, collected
  // into eRenderListType_Decal each frame by its decal material.
  AddRenderableToContainer(pDecal);

  MarkDecalBuffersDirty(); // membership changed → re-bake the decal buffers
  MarkDecalAssociationsDirty();
  return pDecal;
}

//-----------------------------------------------------------------------

void cWorld::DestroyDecal(cDecal *apDecal) {
  if (apDecal == NULL)
    return;

  RemoveRenderableFromContainer(apDecal);
  STLFindAndDelete(mvDecals, apDecal);

  // Membership changed → re-bake the GPU buffers and rebuild receiver
  // associations at the next PrepareFrame (coalesced with other decal edits).
  MarkDecalBuffersDirty();
  MarkDecalAssociationsDirty();
}

//-----------------------------------------------------------------------

void cWorld::DestroyMeshEntity(cMeshEntity *apMesh) {
  if (apMesh == NULL)
    return;

  for (int i = 0; i < apMesh->GetSubMeshEntityNum(); ++i) {
    RemoveRenderableFromContainer(apMesh->GetSubMeshEntity(i));
  }

  if (apMesh->IsStatic())
    STLFindAndDelete(mlstStaticMeshEntities, apMesh);
  else
    STLFindAndDelete(mlstDynamicMeshEntities, apMesh);
}

//-----------------------------------------------------------------------

cMeshEntity *cWorld::GetDynamicMeshEntity(const tString &asName) {
  return (cMeshEntity *)STLFindByName(mlstDynamicMeshEntities, asName);
}

//-----------------------------------------------------------------------

const tMeshEntityList &cWorld::GetDynamicMeshEntities() const {
  return mlstDynamicMeshEntities;
}

const tMeshEntityList &cWorld::GetStaticMeshEntities() const {
  return mlstStaticMeshEntities;
}

//-----------------------------------------------------------------------

void cWorld::RegisterLight(iLight *apLight, bool abStatic) {
  mlstLights.push_back(apLight);
  if (IndexPool *pool = GpuLightPoolFor(apLight))
    apLight->SetGpuLightSlot(
        AcquireLightSlot(*pool)); // stable GPU slot for life

  apLight->SetStatic(abStatic);
  AddRenderableToContainer(apLight);

  apLight->SetWorld(this);

  MarkLightBuffersDirty(); // membership changed → re-bake the light buffers
}

static void LoadPointLightGobo(cResources *apResources, iLight *apLight,
                               const tString &asGobo, const tString &asName) {
  if (asGobo == "")
    return;
  Image *pImage = apResources->GetTextureManager()
                      ->CreateCubeMapImage(asGobo, true)
                      .Release();
  if (pImage != NULL)
    apLight->SetGoboTexture(pImage);
  else
    HPL_Warning("Scene", false, "Couldn't load gobo texture '%s' for light '%s'", asGobo.c_str(),
            asName.c_str());
}

static void LoadSpotLightGobo(cResources *apResources, iLight *apLight,
                              const tString &asGobo, const tString &asName) {
  if (asGobo == "")
    return;
  Image *pImage =
      apResources->GetTextureManager()->Create2DImage(asGobo, true).Release();
  if (pImage != NULL)
    apLight->SetGoboTexture(pImage);
  else
    HPL_Warning("Scene", false, "Couldn't load gobo texture '%s' for light '%s'", asGobo.c_str(),
            asName.c_str());
}

cLightPoint *cWorld::CreateLightPoint(const tString &asName,
                                      const tString &asGobo, bool abStatic) {
  cLightPoint *pLight = hplNew(cLightPoint, (asName, mpResources));
  LoadPointLightGobo(mpResources, pLight, asGobo, asName);
  RegisterLight(pLight, abStatic);
  return pLight;
}

cLightSpot *cWorld::CreateLightSpot(const tString &asName,
                                    const tString &asGobo, bool abStatic) {
  cLightSpot *pLight = hplNew(cLightSpot, (asName, mpResources));
  LoadSpotLightGobo(mpResources, pLight, asGobo, asName);
  RegisterLight(pLight, abStatic);
  return pLight;
}

cLightArea *cWorld::CreateLightArea(const tString &asName, bool abStatic) {
  cLightArea *pLight = hplNew(cLightArea, (asName, mpResources));
  RegisterLight(pLight, abStatic);
  return pLight;
}

cLightDirectional *cWorld::CreateLightDirectional(const tString &asName,
                                                  bool abStatic) {
  cLightDirectional *pLight = hplNew(cLightDirectional, (asName, mpResources));
  RegisterLight(pLight, abStatic);
  return pLight;
}

cLightBoxLegacy *cWorld::CreateLightBoxLegacy(const tString &asName,
                                              bool abStatic) {
  cLightBoxLegacy *pLight = hplNew(cLightBoxLegacy, (asName, mpResources));
  RegisterLight(pLight, abStatic);
  return pLight;
}

// A light the code makes rather than the map, authored from a reach.
iLight *cWorld::CreateCodePointLight(const tString &asName,
                                     const tString &asGobo, bool abStatic,
                                     float afReach, const cColor &aLitColor,
                                     float afIntensityMul) {
  cLightPoint *pLight = CreateLightPoint(asName, asGobo, abStatic);

  cLightTuningState tuning;
  tuning.mDiffuseColor = aLitColor;
  tuning.mDefaultDiffuseColor = aLitColor;
  // Lights with no reach are dropped by the light grid, so the reach is
  // authored rather than derived.
  // Retail light (ApplyRetailLight): intensity = radius * Brightness.
  tuning.mfIntensity = afReach * afIntensityMul;
  tuning.mfOnValue = tuning.mfIntensity;
  tuning.mfReach = afReach;
  tuning.mbReachFollowsIntensity = false;

  pLight->SetTuning(tuning);
  pLight->SetRetailBrightness(afIntensityMul);
  return pLight;
}

//-----------------------------------------------------------------------

void cWorld::DestroyLight(iLight *apLight) {
  // Retail tolerates NULL: scripts destroy lights looked up by name that may be
  // gone (e.g. "ReadableLight" after loading a save made while reading).
  if (apLight == NULL)
    return;
  RemoveRenderableFromContainer(apLight);

  // Return the light's stable GPU slot so it can be reused (no-op for box
  // lights / unassigned). A new light reusing the slot will be shaded for a few
  // frames by any stale reservoir still pointing there until kReservoirMClamp
  // washes it out — bounded, and far better than every-add/remove breaking
  // reuse.
  if (IndexPool *pool = GpuLightPoolFor(apLight))
    if (apLight->GetGpuLightSlot() != UINT32_MAX)
      pool->returnId(apLight->GetGpuLightSlot());

  STLFindAndDelete(mlstLights, apLight);
  MarkLightBuffersDirty(); // membership changed → re-bake the light buffers
}

//-----------------------------------------------------------------------

iLight *cWorld::GetLight(const tString &asName) {
  tLightListIt LightIt = mlstLights.begin();
  for (; LightIt != mlstLights.end(); ++LightIt) {
    if ((*LightIt)->GetName() == asName) {
      return *LightIt;
    }
  }
  return NULL;
}

// The backend is a renderer tier, not a lighting model: lights keep the same
// tuning on both, so switching only changes which renderer draws.
void cWorld::SetRendererBackend(eRendererBackend aBackend) {
  if (mRendererBackend == aBackend)
    return;

  mRendererBackend = aBackend;

  // Release the acceleration structure when neither renderer needs it.
  if (!NeedsTlas() && mpGraphics) {
    mpGraphics->graphicsDefer.push(mpTlas);
    mpGraphics->graphicsDefer.push(mpTlasStorage);
    mpGraphics->graphicsDefer.push(mpTlasInstanceBuffer);
    mpTlas = {};
    mpTlasStorage = {};
    mpTlasInstanceBuffer = {};
    mpTlasScratch.reset();
    mTlasCapacity = 0;
  }

  MarkLightBuffersDirty();
}

//-----------------------------------------------------------------------

iLight *cWorld::GetLightFromUniqueID(int alID) {
  tLightListIt LightIt = mlstLights.begin();
  for (; LightIt != mlstLights.end(); ++LightIt) {
    if ((*LightIt)->GetUniqueID() == alID) {
      return *LightIt;
    }
  }
  return NULL;
}

//-----------------------------------------------------------------------

cBillboard *cWorld::CreateBillboard(const tString &asName,
                                    const cVector2f &avSize,
                                    eBillboardType aType,
                                    const tString &asMaterial, bool abStatic) {
  cBillboard *pBillboard =
      hplNew(cBillboard, (asName, avSize, aType, mpResources, mpGraphics));
  mlstBillboards.push_back(pBillboard);

  if (asMaterial != "") {
    pBillboard->SetMaterial(
        mpResources->GetMaterialManager()->CreateMaterial(asMaterial));
  }

  pBillboard->SetStatic(abStatic);
  AddRenderableToContainer(pBillboard);

  return pBillboard;
}
//-----------------------------------------------------------------------

void cWorld::DestroyBillboard(cBillboard *apObject) {
  if (!apObject) {
    // Retail derefs null here too. A null from script usually means a stubbed
    // lookup handed out the inert object (see the "unimplemented" log line).
    HPL_Error("Scene", false, "cWorld::DestroyBillboard: null billboard");
    return;
  }
  RemoveRenderableFromContainer(apObject);

  STLFindAndDelete(mlstBillboards, apObject);
}

//-----------------------------------------------------------------------

cBillboard *cWorld::GetBillboard(const tString &asName) {
  return (cBillboard *)STLFindByName(mlstBillboards, asName);
}

cBillboard *cWorld::GetBillboardFromUniqueID(int alID) {
  tBillboardListIt BillboardIt = mlstBillboards.begin();
  for (; BillboardIt != mlstBillboards.end(); ++BillboardIt) {
    if ((*BillboardIt)->GetUniqueID() == alID) {
      return *BillboardIt;
    }
  }
  return NULL;
}

//-----------------------------------------------------------------------

const tBillboardList &cWorld::GetBillboards() const {
  return mlstBillboards;
}

//-----------------------------------------------------------------------

cLensFlare *cWorld::CreateLensFlare(const tString &asName) {
  cLensFlare *pFlare = hplNew(cLensFlare, (asName, mpResources, mpGraphics));
  mvLensFlares.push_back(pFlare);
  for (int i = 0; i < eLensFlareType_LastEnum; ++i)
    AddRenderableToContainer(pFlare->GetPart(static_cast<eLensFlareType>(i)));
  return pFlare;
}

void cWorld::DestroyLensFlare(cLensFlare *apObject) {
  if (!apObject)
    return;
  for (int i = 0; i < eLensFlareType_LastEnum; ++i)
    RemoveRenderableFromContainer(apObject->GetPart(static_cast<eLensFlareType>(i)));
  STLFindAndDelete(mvLensFlares, apObject);
}

cLensFlare *cWorld::GetLensFlare(const tString &asName) {
  return static_cast<cLensFlare *>(STLFindByName(mvLensFlares, asName));
}

//-----------------------------------------------------------------------

cBeam *cWorld::CreateBeam(const tString &asName, bool abStatic) {
  cBeam *pBeam = hplNew(cBeam, (asName, mpResources, mpGraphics));
  mlstBeams.push_back(pBeam);

  pBeam->SetStatic(abStatic);
  AddRenderableToContainer(pBeam);

  return pBeam;
}
//-----------------------------------------------------------------------

void cWorld::DestroyBeam(cBeam *apObject) {
  RemoveRenderableFromContainer(apObject);

  STLFindAndDelete(mlstBeams, apObject);
}

//-----------------------------------------------------------------------

cBeam *cWorld::GetBeam(const tString &asName) {
  return (cBeam *)STLFindByName(mlstBeams, asName);
}

cBeam *cWorld::GetBeamFromUniqueID(int alID) {
  for (tBeamListIt BeamIt = mlstBeams.begin(); BeamIt != mlstBeams.end();
       ++BeamIt) {
    if ((*BeamIt)->GetUniqueID() == alID)
      return *BeamIt;
  }
  return NULL;
}

//-----------------------------------------------------------------------

const tBeamList &cWorld::GetBeams() const { return mlstBeams; }

//-----------------------------------------------------------------------

void cWorld::LoadEnvironmentParticles(const tinyxml2::XMLElement *xml) {
  if (mpEnvironmentParticles || !GetAttributeBool(xml, "Active")) return;
  const int count = GetAttributeInt(xml, "NumParticles");
  const int iterations = GetAttributeInt(xml, "NumIterations", 1);
  if (iterations <= 0 || count <= 0 || count > 65536 / iterations ||
      !(GetAttributeFloat(xml, "BoxSize") > 0)) return;
  const auto texture = HpmNormalizeResourcePath(GetAttributeString(xml, "Texture"));
  auto image = mpResources->GetTextureManager()->Create2DImage(texture, true);
  if (!image) return;
  auto material = mpResources->GetMaterialManager()->CreateCustomMaterial(
      "EnvParticles/" + GetName() + "/" + texture, MaterialID::Translucent);
  material->SetBlendMode(eMaterialBlendMode_Alpha);
  material->SetImage(eMaterialTexture_Diffuse, image.Release());
  mpEnvironmentParticles = hplNew(cEnvironmentParticles,
      (xml, count, iterations, std::move(material), mpGraphics, mpResources));
  mpEnvironmentParticles->SetWorld(this);
  AddRenderableToContainer(mpEnvironmentParticles);
  SetEnvironmentParticlesActive(true);
}

cEnvironmentParticles *cWorld::GetEnvironmentParticles(int index) {
  return index == 0 ? mpEnvironmentParticles : nullptr;
}

void cWorld::SetEnvironmentParticlesActive(bool active) {
  mbEnvironmentParticlesActive = active && mpEnvironmentParticles;
  if (mpEnvironmentParticles) mpEnvironmentParticles->SetActive(active);
}

cParticleSystem *cWorld::CreateParticleSystem(const tString &asName,
                                              const tString &asType,
                                              const cVector3f &avSize,
                                              bool abRemoveWhenDead) {
  cParticleSystem *pPS =
      mpResources->GetParticleManager()->CreatePS(asName, asType, avSize);
  if (pPS == NULL) {
    HPL_Error("Scene", false, "Couldn't create particle system '%s' of type '%s'", asName.c_str(),
          asType.c_str());
    return NULL;
  }

  // Log("Created particle system '%s' of type '%s'\n",asName.c_str(),
  // asType.c_str());
  if (false) // asName== "candlestick02_1_ParticleSystem_1")
  {
    for (int i = 0; i < pPS->GetEmitterNum(); ++i) {
      iParticleEmitter *pPE = pPS->GetEmitter(i);
      pPE->SetRenderFlagBit(eRenderableFlag_ContainerDebug, true);
    }
  }

  pPS->SetRemoveWhenDead(abRemoveWhenDead);

  // Add the emitters contained in the system.
  // Do not add the system itself.
  for (int i = 0; i < pPS->GetEmitterNum(); ++i) {
    iParticleEmitter *pPE = pPS->GetEmitter(i);

    AddRenderableToContainer(pPE);

    pPE->SetWorld(this);
  }

  mlstParticleSystems.push_back(pPS);

  // Log("Created particle system '%s'\n",asType.c_str());

  return pPS;
}

//-----------------------------------------------------------------------

cParticleSystem *cWorld::CreateParticleSystem(const tString &asName,
                                              const tString &asDataName,
                                              tinyxml2::XMLElement *apElement,
                                              const cVector3f &avSize) {
  cParticleSystem *pPS = mpResources->GetParticleManager()->CreatePS(
      asName, asDataName, apElement, avSize);
  if (pPS == NULL) {
    HPL_Error("Scene", false, "Couldn't create particle system '%s' of type '%s'", asName.c_str(),
          asDataName.c_str());
    return NULL;
  }

  // Log("Created particle system '%s' of type '%s'\n",asName.c_str(),
  // asType.c_str());

  // Add the emitters contained in the system.
  // Do not add the system itself.
  for (int i = 0; i < pPS->GetEmitterNum(); ++i) {
    iParticleEmitter *pPE = pPS->GetEmitter(i);

    AddRenderableToContainer(pPE);

    pPE->SetWorld(this);
  }

  mlstParticleSystems.push_back(pPS);

  // Log("Created particle system '%s'\n",asType.c_str());

  return pPS;
}

//-----------------------------------------------------------------------

void cWorld::DestroyParticleSystem(cParticleSystem *apPS) {
  if (apPS == NULL)
    return;

  for (int i = 0; i < apPS->GetEmitterNum(); ++i) {
    iParticleEmitter *pPE = apPS->GetEmitter(i);

    RemoveRenderableFromContainer(pPE);
  }

  STLFindAndDelete(mlstParticleSystems, apPS);
}

//-----------------------------------------------------------------------

cParticleSystem *cWorld::GetParticleSystem(const tString &asName) {
  return (cParticleSystem *)STLFindByName(mlstParticleSystems, asName);
}

cParticleSystem *cWorld::GetParticleSystemFromUniqueID(int alID) {
  for (tParticleSystemListIt PSIt = mlstParticleSystems.begin();
       PSIt != mlstParticleSystems.end(); ++PSIt) {
    if ((*PSIt)->GetUniqueID() == alID)
      return *PSIt;
  }
  return NULL;
}

//-----------------------------------------------------------------------

bool cWorld::ParticleSystemExists(cParticleSystem *apPS) {
  tParticleSystemListIt it = mlstParticleSystems.begin();
  for (; it != mlstParticleSystems.end(); ++it) {
    if (apPS == *it)
      return true;
  }
  return false;
}

void cWorld::DestroyAllParticleSystems() {
  tParticleSystemListIt it = mlstParticleSystems.begin();
  for (; it != mlstParticleSystems.end(); ++it) {
    cParticleSystem *pPS = *it;

    for (int i = 0; i < pPS->GetEmitterNum(); ++i) {
      iParticleEmitter *pPE = pPS->GetEmitter(i);

      RemoveRenderableFromContainer(pPE);
    }
    hplDelete(pPS);
  }
  mlstParticleSystems.clear();
}

//-----------------------------------------------------------------------

cGuiSetEntity *cWorld::CreateGuiSetEntity(const tString &asName, cGuiSet *apSet,
                                          bool abStatic) {
  cGuiSetEntity *pSetEntity = hplNew(cGuiSetEntity, (asName, apSet));
  mlstGuiSetEntities.push_back(pSetEntity);

  pSetEntity->SetStatic(abStatic);
  AddRenderableToContainer(pSetEntity);

  return pSetEntity;
}

void cWorld::DestroyGuiSetEntity(cGuiSetEntity *apObject) {
  // TODO...RemoveRenderableFromContainer(...), etc

  STLFindAndDelete(mlstGuiSetEntities, apObject);
}

cGuiSetEntity *cWorld::GetGuiSetEntity(const tString &asName) {
  return static_cast<cGuiSetEntity *>(
      STLFindByName(mlstGuiSetEntities, asName));
}

cGuiSetEntity *cWorld::GetGuiSetEntityFromUniqueID(int alID) {
  for (tGuiSetEntityListIt it = mlstGuiSetEntities.begin();
       it != mlstGuiSetEntities.end(); ++it) {
    if ((*it)->GetUniqueID() == alID)
      return *it;
  }
  return NULL;
}

const tGuiSetEntityList &cWorld::GetGuiSetEntities() const {
  return mlstGuiSetEntities;
}

//-----------------------------------------------------------------------

cRopeEntity *cWorld::CreateRopeEntity(const tString &asName,
                                      iPhysicsRope *apRope, int alMaxSegments) {
  cRopeEntity *pRope = hplNew(
      cRopeEntity, (asName, mpResources, mpGraphics, apRope, alMaxSegments));
  mlstRopeEntities.push_back(pRope);

  AddRenderableToContainer(pRope);

  return pRope;
}

void cWorld::DestroyRopeEntity(cRopeEntity *apRope) {
  RemoveRenderableFromContainer(apRope);

  STLFindAndDelete(mlstRopeEntities, apRope);
}

cRopeEntity *cWorld::GetRopeEntity(const tString &asName) {
  return static_cast<cRopeEntity *>(STLFindByName(mlstRopeEntities, asName));
}

cRopeEntity *cWorld::GetRopeEntityFromUniqueID(int alID) {
  for (tRopeEntityListIt it = mlstRopeEntities.begin();
       it != mlstRopeEntities.end(); ++it) {
    if ((*it)->GetUniqueID() == alID)
      return *it;
  }
  return NULL;
}

const tRopeEntityList &cWorld::GetRopeEntities() const {
  return mlstRopeEntities;
}

//-----------------------------------------------------------------------

cLightExcludeBox *cWorld::CreateLightExcludeBox(const tString &asName) {
  mlstLightExcludeBoxes.emplace_back(asName);
  return &mlstLightExcludeBoxes.back();
}

void cWorld::DestroyLightExcludeBox(cLightExcludeBox *apBox) {
  mlstLightExcludeBoxes.remove_if(
      [apBox](const cLightExcludeBox &b) { return &b == apBox; });
}

//-----------------------------------------------------------------------

cFogArea *cWorld::CreateFogArea(const tString &asName, bool abStatic) {
  cFogArea *pFog = hplNew(cFogArea, (asName, mpResources));
  mlstFogAreas.push_back(pFog);
  pFog->SetStatic(abStatic);

  AddRenderableToContainer(pFog);

  MarkFogBufferDirty(); // membership changed → re-bake the fog buffer
  return pFog;
}

void cWorld::DestroyFogArea(cFogArea *apRope) {
  RemoveRenderableFromContainer(apRope);

  STLFindAndDelete(mlstFogAreas, apRope);
  MarkFogBufferDirty(); // membership changed → re-bake the fog buffer
}

cFogArea *cWorld::GetFogArea(const tString &asName) {
  return static_cast<cFogArea *>(STLFindByName(mlstFogAreas, asName));
}

cFogArea *cWorld::GetFogAreaFromUniqueID(int alID) {
  for (tFogAreaListIt it = mlstFogAreas.begin(); it != mlstFogAreas.end();
       ++it) {
    if ((*it)->GetUniqueID() == alID)
      return *it;
  }
  return NULL;
}

const tFogAreaList &cWorld::GetFogAreas() const {
  return mlstFogAreas;
}

//-----------------------------------------------------------------------

cSoundEntity *cWorld::CreateSoundEntity(const tString &asName,
                                        const tString &asSoundEntity,
                                        bool abRemoveWhenOver) {
  // SOMA: sounds are events ("project/group/event") played by the installed
  // event system; .snt files are the fallback.
  iSoundEventSystem *pEventSystem = Interface<iSoundEventSystem>::Get();
  if (pEventSystem && cString::GetFileExt(asSoundEntity) != "snt" &&
      pEventSystem->EventExists(asSoundEntity)) {
    iSoundEvent *pEvent = pEventSystem->CreateEvent(asSoundEntity, false);
    if (pEvent) {
      cSoundEntityData *pEventData =
          hplNew(cSoundEntityData, (asSoundEntity, mpResources, mpSound));
      cSoundEntity *pSound =
          hplNew(cSoundEntity,
                 (asName, pEventData, mpResources->GetSoundEntityManager(),
                  this, mpSound->GetSoundHandler(), abRemoveWhenOver,
                  mlSoundCreationIDCount++));
      pSound->SetupEvent(pEvent);
      mlstSoundEntities.push_back(pSound);
      return pSound;
    }
    // The event is in a project but could not be created: no .snt fallback.
    HPL_Error("Scene", false, "Could not create FMOD event '%s'", asSoundEntity.c_str());
    return NULL;
  }

  cSoundEntityData *pData =
      mpResources->GetSoundEntityManager()->CreateSoundEntity(asSoundEntity);
  if (pData == NULL) {
    HPL_Error("Scene", false, "Cannot find sound entity '%s'", asSoundEntity.c_str());
    return NULL;
  }

  cSoundEntity *pSound =
      hplNew(cSoundEntity, (asName, pData, mpResources->GetSoundEntityManager(),
                            this, mpSound->GetSoundHandler(), abRemoveWhenOver,
                            mlSoundCreationIDCount++));
  /*cSoundEntity *pSound = NULL;
  if(mlstSoundEntityPool.empty())
  {
          pSound = hplNew( cSoundEntity, (asName,pData,
                                                                          mpResources->GetSoundEntityManager(),
                                                                          this,
                                                                          mpSound->GetSoundHandler(),abRemoveWhenOver,mlSoundCreationIDCount++));
  }
  else
  {
          pSound = mlstSoundEntityPool.back();
          pSound->Setup(asName, pData, abRemoveWhenOver);
          mlstSoundEntityPool.pop_back();
  }*/

  mlstSoundEntities.push_back(pSound);

  return pSound;
}

void cWorld::DestroySoundEntity(cSoundEntity *apEntity) {
  // STLFindAndDelete(mlstSoundEntities,apEntity);

  // Only delete if found! (as it is possible that the sound entity is not
  // longer a valid pointer!
  tSoundEntityListIt it = mlstSoundEntities.begin();
  for (; it != mlstSoundEntities.end(); ++it) {
    cSoundEntity *pSound = *it;
    if (pSound == apEntity) {
      mlstSoundEntities.erase(it);
      hplDelete(pSound);
      // mlstSoundEntityPool.push_back(apEntity);
      break;
    }
  }
}

void cWorld::DestroyAllSoundEntities() {
  // Make sure no body has any sound entity
  if (mpPhysicsWorld) {
    for (iPhysicsBody *pBody : mpPhysicsWorld->GetBodies()) {
      pBody->SetScrapeSoundEntity(NULL);
      pBody->SetRollSoundEntity(NULL);
    }

    for (iPhysicsJoint *pJoint : mpPhysicsWorld->GetJoints()) {
      pJoint->SetSound(NULL);
    }
  }

  // Destroy all sound entities
  STLDeleteAll(mlstSoundEntities);
  mlstSoundEntities.clear();
}

cSoundEntity *cWorld::GetSoundEntity(const tString &asName) {
  return (cSoundEntity *)STLFindByName(mlstSoundEntities, asName);
}

cSoundEntity *cWorld::GetSoundEntityFromUniqueID(int alID) {
  for (tSoundEntityListIt it = mlstSoundEntities.begin();
       it != mlstSoundEntities.end(); ++it) {
    if ((*it)->GetUniqueID() == alID)
      return *it;
  }
  return NULL;
}

bool cWorld::SoundEntityExists(cSoundEntity *apEntity, int alCreationID) {
  tSoundEntityListIt it = mlstSoundEntities.begin();
  tSoundEntityListIt end = mlstSoundEntities.end();
  for (; it != end; ++it) {
    cSoundEntity *pTestSound = *it;
    if (*it == apEntity) {
      if (alCreationID == pTestSound->GetCreationID())
        return true;
      else
        return false;
    }
  }

  return false;
}

//-----------------------------------------------------------------------

cStartPosEntity *cWorld::CreateStartPos(const tString &asName) {
  cStartPosEntity *pStartPos = hplNew(cStartPosEntity, (asName));

  mlstStartPosEntities.push_back(pStartPos);

  return pStartPos;
}

cStartPosEntity *cWorld::GetStartPosEntity(const tString &asName) {
  return (cStartPosEntity *)STLFindByName(mlstStartPosEntities, asName);
}

cStartPosEntity *cWorld::GetFirstStartPosEntity() {
  if (mlstStartPosEntities.empty())
    return NULL;

  return mlstStartPosEntities.front();
}

//-----------------------------------------------------------------------

void cWorld::GenerateAINodes(cAINodeGeneratorParams *apParams) {
  mpAI->GetNodeGenerator()->Generate(this, apParams);
}

//-----------------------------------------------------------------------

cAINodeContainer *
cWorld::CreateAINodeContainer(const tString &asName, const tString &asNodeName,
                              const cVector3f &avSize, bool abNodeIsAtCenter,
                              int alMinEdges, int alMaxEdges,
                              float afMaxEdgeDistance, float afMaxHeight) {
  cAINodeContainer *pContainer = NULL;

  // unsigned long lStartTime = mpSystem->GetLowLevel()->GetTime();

  //////////////////////////////////
  // See if the container is allready loaded.
  tAINodeContainerListIt it = mlstAINodeContainers.begin();
  for (; it != mlstAINodeContainers.end(); ++it) {
    cAINodeContainer *pCont = *it;
    if (pCont->GetName() == asName) {
      pContainer = pCont;
    }
  }

  //////////////////////////////////
  // Get file name
  cFileSearcher *pFileSearcher = mpResources->GetFileSearcher();
  tWString sMapPath = GetFilePath();

  tWString sAiFileName = cString::SetFileExtW(sMapPath, _W(""));
  sAiFileName += _W("_") + cString::To16Char(asName);
  sAiFileName = cString::SetFileExtW(sAiFileName, _W("nodes"));

  //////////////////////////////////
  // If there is no container created, create it.
  if (pContainer == NULL) {
    tTempNodeContainerMapIt ContIt = m_mapTempNodes.find(asNodeName);
    if (ContIt == m_mapTempNodes.end()) {
      HPL_Warning("Scene", false, "AI node type '%s' does not exist!", asNodeName.c_str());
      return NULL;
    }
    cTempNodeContainer *pTempCont = ContIt->second;

    pContainer = hplNew(cAINodeContainer, (asName, asNodeName, this, avSize));
    mlstAINodeContainers.push_back(pContainer);

    // Set properties
    pContainer->SetMinEdges(alMinEdges);
    pContainer->SetMaxEdges(alMaxEdges);
    pContainer->SetMaxEdgeDistance(afMaxEdgeDistance);
    pContainer->SetMaxHeight(afMaxHeight);
    pContainer->SetNodeIsAtCenter(abNodeIsAtCenter);

    // Reserve space for the incoming nodes.
    pContainer->ReserveSpace(pTempCont->mlstNodes.size());

    // Add nodes to container
    tTempAiNodeListIt NodeIt = pTempCont->mlstNodes.begin();
    for (; NodeIt != pTempCont->mlstNodes.end(); ++NodeIt) {
      cTempAiNode &pNode = *NodeIt;
      pContainer->AddNode(pNode.msName, pNode.mlID, pNode.mvPos, NULL);
    }

    bool bLoadedFromFile = false;
    if (cPlatform::FileExists(sAiFileName)) {
      cDate dateMapFile = cPlatform::FileModifiedDate(sMapPath);
      cDate dateAIFile = cPlatform::FileModifiedDate(sAiFileName);

      if (dateAIFile > dateMapFile ||
          cResources::GetForceCacheLoadingAndSkipSaving()) {
        bLoadedFromFile = true;
        pContainer->LoadFromFile(sAiFileName);
      }
    }

    if (bLoadedFromFile == false) {
      HPL_Info("Scene", "Rebuilding node connections and saving to '%s'",
          cString::To8Char(sAiFileName).c_str());

      // Compile
      pContainer->Compile();

      // Save to disk
      if (cResources::GetForceCacheLoadingAndSkipSaving() == false) {
        pContainer->SaveToFile(sAiFileName);
      }
    }
  }

  // unsigned long lTime = mpSystem->GetLowLevel()->GetTime() - lStartTime;
  // Log("Creating ai nodes took: %d\n",lTime);

  return pContainer;
}

//-----------------------------------------------------------------------

cAStarHandler *cWorld::CreateAStarHandler(cAINodeContainer *apContainer) {
  cAStarHandler *pAStar = hplNew(cAStarHandler, (apContainer));

  mlstAStarHandlers.push_back(pAStar);

  return pAStar;
}

void cWorld::DestroyAStarHandler(cAStarHandler *apHandler) {
  STLFindAndDelete(mlstAStarHandlers, apHandler);
}

//-----------------------------------------------------------------------

void cWorld::AddAINode(const tString &asName, int alID, const tString &asType,
                       const cVector3f &avPosition) {
  cTempNodeContainer *pContainer = NULL;
  tTempNodeContainerMapIt it = m_mapTempNodes.find(asType);
  if (it != m_mapTempNodes.end()) {
    pContainer = it->second;
  }

  if (pContainer == NULL) {
    pContainer = hplNew(cTempNodeContainer, ());
    m_mapTempNodes.insert(
        tTempNodeContainerMap::value_type(asType, pContainer));
  }

  pContainer->mlstNodes.push_back(cTempAiNode(avPosition, asName, alID));
}

//-----------------------------------------------------------------------

tTempAiNodeList *cWorld::GetAINodeList(const tString &asType) {
  cTempNodeContainer *pContainer = NULL;
  tTempNodeContainerMapIt it = m_mapTempNodes.find(asType);
  if (it != m_mapTempNodes.end()) {
    pContainer = it->second;
  }

  if (pContainer == NULL) {
    pContainer = hplNew(cTempNodeContainer, ());
    m_mapTempNodes.insert(
        tTempNodeContainerMap::value_type(asType, pContainer));
  }

  return &pContainer->mlstNodes;
}

//-----------------------------------------------------------------------

bool cWorld::CreateFromFile(tString asFile) { return false; }

//-----------------------------------------------------------------------

cDummyRenderable *cWorld::CreateDummyRenderable(const tString &asName,
                                                bool abStatic) {
  cDummyRenderable *pDummy = hplNew(cDummyRenderable, (asName));
  mlstDummyRenderables.push_back(pDummy);
  pDummy->SetStatic(abStatic);

  AddRenderableToContainer(pDummy);

  return pDummy;
}

void cWorld::DestroyDummyRenderable(cDummyRenderable *apDummy) {
  RemoveRenderableFromContainer(apDummy);

  STLFindAndDelete(mlstDummyRenderables, apDummy);
}

cDummyRenderable *cWorld::GetDummyRenderable(const tString &asName) {
  return static_cast<cDummyRenderable *>(
      STLFindByName(mlstDummyRenderables, asName));
}

cDummyRenderable *cWorld::GetDummyRenderableFromUniqueID(int alID) {
  for (tDummyRenderableListIt it = mlstDummyRenderables.begin();
       it != mlstDummyRenderables.end(); ++it) {
    if ((*it)->GetUniqueID() == alID)
      return *it;
  }
  return NULL;
}

const tDummyRenderableList &cWorld::GetDummyRenderables() const {
  return mlstDummyRenderables;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cWorld::AddRenderableToContainer(iRenderable *apObject) {
  if (apObject->IsStatic())
    mvRenderableSets[eWorldContainerType_Static].Add(apObject);
  else
    mvRenderableSets[eWorldContainerType_Dynamic].Add(apObject);
}

//-----------------------------------------------------------------------

void cWorld::RemoveRenderableFromContainer(iRenderable *apObject) {
  if (apObject->IsStatic())
    mvRenderableSets[eWorldContainerType_Static].Remove(apObject);
  else
    mvRenderableSets[eWorldContainerType_Dynamic].Remove(apObject);
}

//-----------------------------------------------------------------------

void cWorld::UpdateParticles(float afTimeStep) {
  for (size_t i = 0; i < mlstParticleSystems.size();) {
    auto *pPS = mlstParticleSystems[i];

    pPS->UpdateLogic(afTimeStep);

    // Check if the system is alive, else destroy
    if (pPS->GetRemoveWhenDead() && pPS->IsDead()) {
      mlstParticleSystems.erase(mlstParticleSystems.begin() + i);
      for (int i = 0; i < pPS->GetEmitterNum(); ++i) {
        RemoveRenderableFromContainer(pPS->GetEmitter(i));
      }
      hplDelete(pPS);
    } else {
      ++i;
    }
  }
}
//-----------------------------------------------------------------------

void cWorld::UpdateEntities(float afTimeStep) {
  for (size_t i = 0; i < mlstDynamicMeshEntities.size(); ++i) {
    auto *pEntity = mlstDynamicMeshEntities[i];
    if (pEntity->IsActive())
      pEntity->UpdateLogic(afTimeStep);
  }
}

//-----------------------------------------------------------------------

void cWorld::UpdateLights(float afTimeStep) {
  for (size_t i = 0; i < mlstLights.size(); ++i) {
    auto *pLight = mlstLights[i];
    if (pLight->IsActive())
      pLight->UpdateLogic(afTimeStep);
  }
  for (cLensFlare *pFlare : mvLensFlares)
    pFlare->UpdateLogic(afTimeStep);
}

//-----------------------------------------------------------------------

void cWorld::UpdateSoundEntities(float afTimeStep) {
  for (size_t i = 0; i < mlstSoundEntities.size();) {
    auto *pSound = mlstSoundEntities[i];

    if (pSound->IsActive())
      pSound->UpdateLogic(afTimeStep);

    // Check if the system is stopped, else destroy
    if (pSound->IsStopped() && pSound->GetRemoveWhenOver()) {
      mlstSoundEntities.erase(mlstSoundEntities.begin() + i);
      // mlstSoundEntityPool.push_back(pSound);
      hplDelete(pSound);
    } else {
      ++i;
    }
  }
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SAVE OBJECT STUFF
//////////////////////////////////////////////////////////////////////////

//-------------------------------------------------------------------

kBeginSerializeBase(cAreaEntity) kSerializeVar(msName, eSerializeType_String)
    kSerializeVar(msType, eSerializeType_String)
        kSerializeVar(m_mtxTransform, eSerializeType_Matrixf)
            kSerializeVar(mvSize, eSerializeType_Vector3f) kEndSerialize()

    //-------------------------------------------------------------------

    kBeginSerializeBase(cStartPosEntity)
        kSerializeVar(msName, eSerializeType_String)
            kSerializeVar(m_mtxTransform, eSerializeType_Matrixf)
                kEndSerialize()

//-----------------------------------------------------------------------

} // namespace hpl

namespace hpl {
cForceField *cWorld::CreateForceField(const tString &name, bool remove,
                                      bool isStatic) {
  cForceField *f = hplNew(cForceField, (name));
  // Reserve a process-wide ID range disjoint from legacy pointer and Lux IDs.
  static std::atomic<uint64_t> nextID{uint64_t(1) << 63};
  f->mID = nextID.fetch_add(1) | (uint64_t(mCurrentIDSpace) << 48);
  mWorldEntityIDs[f->mID] = f;
  f->mAutoRemove = remove;
  f->SetStatic(isStatic);
  f->SetIsSaved(true);
  mlstForceFields.push_back(f);
  return f;
}
uint64_t cWorld::CreateForceFieldID(const tString &n, bool r, bool s) {
  return CreateForceField(n, r, s)->mID;
}
void cWorld::DestroyForceField(cForceField *f) {
  for (auto it = mlstForceFields.begin(); it != mlstForceFields.end(); ++it)
    if (*it == f) {
      mWorldEntityIDs.erase(f->mID);
      mlstForceFields.erase(it);
      hplDelete(f);
      return;
    }
}
cForceField *cWorld::GetForceField(const tString &n) {
  for (auto f : mlstForceFields)
    if (f->GetName() == n)
      return f;
  return NULL;
}
cForceField *cWorld::GetForceFieldFromID(uint64_t id) {
  return dynamic_cast<cForceField *>(GetEntityFromID(id));
}
} // namespace hpl

namespace hpl {
void cWorld::FillForceFieldData(ObjectSubmitDesc &data, cMaterial *material,
                                cBoundingVolume *bounds) {
  if (!material || !material->GetForceFieldAffected())
    return;
  std::vector<cForceField *> fields;
  for (auto f : mlstForceFields)
    if (f->IsVisible()) {
      auto delta = f->GetWorldPosition() -
                   (bounds ? bounds->GetWorldCenter() : cVector3f(0));
      float reach = f->GetRadius() * f->GetPulsateRadiusMulMax().y +
                    (bounds ? bounds->GetRadius() : 0);
      if (delta.SqrLength() <= reach * reach)
        fields.push_back(f);
    }
  std::stable_sort(fields.begin(), fields.end(),
                   [](cForceField *a, cForceField *b) {
                     return a->GetRadius() > b->GetRadius();
                   });
  data.forceFieldConfig =
      float4{material->GetForceFieldMax(), mForceFieldSwayTime,
             static_cast<float>(std::min<size_t>(4, fields.size())), 0};
  for (size_t i = 0; i < std::min<size_t>(4, fields.size()); ++i) {
    auto f = fields[i];
    auto p = f->GetWorldPosition();
    data.forceFieldPositions[i] = float4{p.x, p.y, p.z, f->GetT()};
    data.forceFieldProperties[i] =
        float4{f->GetFinalFalloffStartRadius(),
               f->GetFinalRadius() - f->GetFinalFalloffStartRadius(),
               f->GetFinalForce() * material->GetForceFieldMul(), 0};
  }
}
} // namespace hpl

namespace hpl {
iEntity3D *cWorld::GetEntityFromID(uint64_t id) {
  auto it = mWorldEntityIDs.find(id);
  return it == mWorldEntityIDs.end() ? nullptr : it->second;
}
uint64_t cWorld::SetEntityID(iEntity3D *entity, uint64_t id) {
  // Only owned live entities may be rebound; foreign handles cannot enter this
  // world.
  auto f = dynamic_cast<cForceField *>(entity);
  if (!f ||
      std::find(mlstForceFields.begin(), mlstForceFields.end(), f) ==
          mlstForceFields.end() ||
      id == UINT64_MAX)
    return UINT64_MAX;
  auto existing = mWorldEntityIDs.find(id);
  if (existing != mWorldEntityIDs.end() && existing->second != entity)
    return UINT64_MAX;
  mWorldEntityIDs.erase(f->mID);
  f->mID = id;
  mWorldEntityIDs[id] = entity;
  return id;
}
uint64_t cWorld::SetEntityID(iEntity3D *entity, int space, unsigned location,
                             unsigned inner) {
  if (space < 0 || space >= 256 || inner > 0xffffff)
    return UINT64_MAX;
  return SetEntityID(entity, (uint64_t(space) << 56) |
                                 (uint64_t(location) << 24) | inner);
}
} // namespace hpl

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

// Retail script lights start at Brightness 1 with intensity = radius * Brightness;
// HPL2 lights start dark, so let SetRadius drive the intensity.
static cLightSpot* CreateScriptLightSpot(cWorld* w, const tString& asName, const tString& asGobo, bool abStatic) {
  cLightSpot* l = w->CreateLightSpot(asName, asGobo, abStatic);
  if (l) l->SetIntensityFollowsRadius(true);
  return l;
}
static cLightPoint* CreateScriptLightPoint(cWorld* w, const tString& asName, const tString& asGobo, bool abStatic) {
  cLightPoint* l = w->CreateLightPoint(asName, asGobo, abStatic);
  if (l) l->SetIntensityFollowsRadius(true);
  return l;
}

// Every sub mesh whose bounds touch the box.
static void WorldGetSubMeshEntityInArea(asIScriptGeneric *g) {
  auto *world = static_cast<cWorld *>(g->GetObject());
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(0));
  if (!world || !out) return;
  const cVector3f min = **static_cast<cVector3f **>(g->GetAddressOfArg(1));
  const cVector3f max = **static_cast<cVector3f **>(g->GetAddressOfArg(2));
  for (const tMeshEntityList *list : {&world->GetStaticMeshEntities(), &world->GetDynamicMeshEntities()})
    for (cMeshEntity *mesh : *list)
      for (int i = 0; i < mesh->GetSubMeshEntityNum(); ++i) {
        cSubMeshEntity *sub = mesh->GetSubMeshEntity(i);
        cBoundingVolume *bv = sub->GetBoundingVolume();
        if (cMath::CheckAABBIntersection(min, max, bv->GetMin(), bv->GetMax())) out->InsertLast(&sub);
      }
}

void cWorld::Reflect(IReflection& context) {
  auto binding = context.Class<cWorld>("cWorld");
  // Retail script lights start at Brightness 1 with intensity = radius * Brightness;
  // HPL2 lights start dark, so let SetRadius drive the intensity.
  binding.Adapter<&CreateScriptLightSpot>("cLightSpot@ CreateLightSpot(const tString &in asName, const tString &in asGobo, bool abStatic)");
  binding.Adapter<&CreateScriptLightPoint>("cLightPoint@ CreateLightPoint(const tString &in asName, const tString &in asGobo, bool abStatic)");
  binding.Adapter<[](cWorld* w, const tString& n, const tString& g, bool st) { return script::tID::FromAddress(CreateScriptLightSpot(w, n, g, st)); }>(
      "tID CreateLightSpotID(const tString &in asName, const tString &in asGobo, bool abStatic)");

  // Force fields and 64-bit entity ids.
  binding.Method<&cWorld::CreateForceField>("cForceField@ CreateForceField(const tString&in asName, bool abAutoRemove, bool abStatic)");
  binding.Adapter<[](cWorld* w, const tString& n, bool r, bool st) { return script::tID(w->CreateForceFieldID(n, r, st)); }>(
      "tID CreateForceFieldID(const tString&in asName, bool abAutoRemove, bool abStatic)");
  binding.Method<&cWorld::GetForceField>("cForceField@ GetForceField(const tString&in asName)");
  binding.Adapter<[](cWorld* w, script::tID id) { return w->GetForceFieldFromID(id.mlValue); }>("cForceField@ GetForceFieldFromID(tID alID)");
  binding.Method<&cWorld::DestroyForceField>("void DestroyForceField(cForceField@ apForce)");
  binding.Method<&cWorld::GetForceFieldIteratorScript>("cForceFieldIterator@ GetForceFieldIterator()");
  binding.Adapter<[](cWorld* w) { return hplNew(cSoundEntityIterator, (w->GetSoundEntities())); }>("cSoundEntityIterator@ GetSoundEntityIterator()");
  binding.Adapter<[](cWorld* w, int id) -> cSoundEntity* {
    for (cSoundEntity* s : w->GetSoundEntities())
      if (s->GetCreationID() == id) return s;
    return nullptr;
  }>("cSoundEntity@ GetSoundEntityFromCreationID(int alID)");
  binding.Adapter<[](cWorld* w, script::tID id) { return w->GetEntityFromID(id.mlValue); }>("iEntity3D@ GetEntityFromID(tID aID)");
  binding.Adapter<[](cWorld* w, iEntity3D* e, script::tID id) { return script::tID(w->SetEntityID(e, id.mlValue)); }>(
      "tID SetEntityID(iEntity3D@ apEntity, tID alID)");
  binding.Adapter<[](cWorld* w, iEntity3D* e, int space, unsigned location, unsigned inner) { return script::tID(w->SetEntityID(e, space, location, inner)); }>(
      "tID SetEntityID(iEntity3D@ apEntity, eIDSpace aSpace, uint alLocation, uint alInner)");
  binding.Method<&cWorld::GetCurrentIDSpace>("eIDSpace GetCurrentIDSpace()");
  binding.Method<&cWorld::SetCurrentIDSpace>("void SetCurrentIDSpace(eIDSpace aSpace)");
  binding.Adapter<[](cWorld* w, const tString& n, const tString& g, bool st) { return script::tID::FromAddress(CreateScriptLightPoint(w, n, g, st)); }>(
      "tID CreateLightPointID(const tString &in asName, const tString &in asGobo, bool abStatic)");
  binding.Method<&cWorld::Update>("void Update(float afTimeStep)");
  binding.Method<&cWorld::SetActive>("void SetActive(bool abX)");
  binding.Method<&cWorld::IsActive>("bool IsActive() const");
  binding.Method<&cWorld::GetName>("tString GetName()");
  binding.Method<&cWorld::Compile>("void Compile(bool abCalcPhysicsWorldSize)");
  binding.Method<&cWorld::SetPhysicsWorld>("void SetPhysicsWorld(iPhysicsWorld@ apWorld, bool abAutoDelete)");
  binding.Method<&cWorld::GetPhysicsWorld>("iPhysicsWorld@ GetPhysicsWorld()");
  binding.Method<&cWorld::SetSkyBoxActive>("void SetSkyBoxActive(bool abX)");
  binding.Method<&cWorld::SetSkyBoxColor>("void SetSkyBoxColor(const cColor&in aColor)");
  binding.Method<&cWorld::GetSkyBoxActive>("bool GetSkyBoxActive()");
  binding.Method<&cWorld::GetSkyBoxColor>("const cColor& GetSkyBoxColor()");
  binding.Method<&cWorld::SetSkyBoxBrightness>("void SetSkyBoxBrightness(float afX)");
  binding.Method<&cWorld::GetSkyBoxBrightness>("float GetSkyBoxBrightness()");
  binding.Method<&cWorld::GetDirectionalLight>("cLightDirectional@ GetDirectionalLight()");
  binding.Method<&cWorld::SetDirectionalLightActive>("void SetDirectionalLightActive(bool abX)");
  binding.Method<&cWorld::GetDirectionalLightActive>("bool GetDirectionalLightActive()");
  binding.Method<&cWorld::SetTerrainActive>("void SetTerrainActive(bool abX)");
  binding.Method<&cWorld::GetTerrainActive>("bool GetTerrainActive()");
  // The areas that would stay visible are not split out of the static geometry
  // here (cLuxAreaLoader_Ignore), so hiding the rest would hide everything.
  binding.Adapter<[](cWorld *, bool) {}>("void SetMainRenderableContainerVisible(bool abX)");
  binding.Method<&cWorld::SetFogUnderwater>("void SetFogUnderwater(bool abX)");
  binding.Method<&cWorld::GetFogUnderwater>("bool GetFogUnderwater()");
  binding.Method<&cWorld::SetFogUseSkybox>("void SetFogUseSkybox(bool abX)");
  binding.Method<&cWorld::GetFogUseSkybox>("bool GetFogUseSkybox()");
  binding.Method<&cWorld::SetFogApplyAfterFogAreas>("void SetFogApplyAfterFogAreas(bool abX)");
  binding.Method<&cWorld::GetFogApplyAfterFogAreas>("bool GetFogApplyAfterFogAreas()");
  binding.Method<&cWorld::SetFogBrightness>("void SetFogBrightness(float afX)");
  binding.Method<&cWorld::GetFogBrightness>("float GetFogBrightness()");
  binding.Method<&cWorld::SetSecondaryFogActive>("void SetSecondaryFogActive(bool abX)");
  binding.Method<&cWorld::GetSecondaryFogActive>("bool GetSecondaryFogActive()");
  binding.Method<&cWorld::SetSecondaryFogStart>("void SetSecondaryFogStart(float afX)");
  binding.Method<&cWorld::GetSecondaryFogStart>("float GetSecondaryFogStart()");
  binding.Method<&cWorld::SetSecondaryFogEnd>("void SetSecondaryFogEnd(float afX)");
  binding.Method<&cWorld::GetSecondaryFogEnd>("float GetSecondaryFogEnd()");
  binding.Method<&cWorld::SetSecondaryFogFalloffExp>("void SetSecondaryFogFalloffExp(float afX)");
  binding.Method<&cWorld::GetSecondaryFogFalloffExp>("float GetSecondaryFogFalloffExp()");
  binding.Method<&cWorld::SetSecondaryFogColor>("void SetSecondaryFogColor(const cColor&in aCol)");
  binding.Method<&cWorld::GetSecondaryFogColor>("const cColor& GetSecondaryFogColor()");
  binding.Method<&cWorld::SetSecondaryFogBrightness>("void SetSecondaryFogBrightness(float afX)");
  binding.Method<&cWorld::GetSecondaryFogBrightness>("float GetSecondaryFogBrightness()");
  binding.Method<&cWorld::SetFogActive>("void SetFogActive(bool abX)");
  binding.Method<&cWorld::SetFogStart>("void SetFogStart(float afX)");
  binding.Method<&cWorld::SetFogEnd>("void SetFogEnd(float afX)");
  binding.Method<&cWorld::SetFogFalloffExp>("void SetFogFalloffExp(float afX)");
  binding.Method<&cWorld::SetFogColor>("void SetFogColor(const cColor&in aCol)");
  binding.Method<&cWorld::SetFogCulling>("void SetFogCulling(bool abX)");
  binding.Method<&cWorld::GetFogActive>("bool GetFogActive()");
  binding.Method<&cWorld::GetFogStart>("float GetFogStart()");
  binding.Method<&cWorld::GetFogEnd>("float GetFogEnd()");
  binding.Method<&cWorld::GetFogFalloffExp>("float GetFogFalloffExp()");
  binding.Method<&cWorld::GetFogColor>("const cColor& GetFogColor()");
  binding.Method<&cWorld::GetFogCulling>("bool GetFogCulling()");
  binding.Method<&cWorld::CreateMeshEntity>("cMeshEntity@ CreateMeshEntity(const tString &in asName, cMesh@ apMesh, bool abStatic)");
  binding.Method<&cWorld::DestroyMeshEntity>("void DestroyMeshEntity(cMeshEntity@ apMesh)");
  binding.Method<&cWorld::GetDynamicMeshEntity>("cMeshEntity@ GetDynamicMeshEntity(const tString&in asName)");
  binding.Method<&cWorld::DestroyLight>("void DestroyLight(iLight@ apLight)");
  binding.Method<&cWorld::GetLight>("iLight@ GetLight(const tString&in asName)");
  binding.Method<&cWorld::DestroyLensFlare>("void DestroyLensFlare(cLensFlare@ apObject)");
  binding.Method<&cWorld::GetLensFlare>("cLensFlare@ GetLensFlare(const tString &in asName)");
  binding.Adapter<[](cWorld* w) { return hplNew(cLensFlareIterator, (w->GetLensFlares())); }>("cLensFlareIterator@ GetLensFlareIterator()");
  binding.Method<&cWorld::DestroyBillboard>("void DestroyBillboard(cBillboard@ apObject)");
  binding.Method<&cWorld::GetBillboard>("cBillboard@ GetBillboard(const tString&in asName)");
  binding.Method<&cWorld::CreateFogArea>("cFogArea@ CreateFogArea(const tString&in asName, bool abStatic)");
  binding.Method<&cWorld::DestroyFogArea>("void DestroyFogArea(cFogArea@ apFogArea)");
  binding.Method<&cWorld::GetFogArea>("cFogArea@ GetFogArea(const tString&in asName)");
  binding.Method<&cWorld::DestroyParticleSystem>("void DestroyParticleSystem(cParticleSystem@ apPS)");
  binding.Method<&cWorld::GetEnvironmentParticlesActive>("bool GetEnvironmentParticlesActive()");
  binding.Method<&cWorld::GetEnvironmentParticles>("cEnvironmentParticles@ GetEnvironmentParticles(int i)");
  binding.Method<&cWorld::GetEnvironmentParticleNum>("int GetEnvironmentParticleNum()");
  binding.Method<&cWorld::CreateBillboard>("cBillboard@ CreateBillboard(const tString&in asName, const cVector2f&in avSize, eBillboardType aType, const tString&in asMaterial, bool abStatic)");
  binding.Adapter<[](cWorld* w, const tString& name, const tString& type, const cVector3f& size, bool removeWhenDead, bool) {
    return w->CreateParticleSystem(name, type, size, removeWhenDead);
  }>("cParticleSystem@ CreateParticleSystem( const tString&in asName, const tString&in asType, const cVector3f&in avSize, bool abRemoveWhenDead, bool abStatic)");
  binding.Generic("void GetSubMeshEntityInArea(array<cSubMeshEntity@> &inout avObjects, const cVector3f&in avMin, const cVector3f&in avMax)", &WorldGetSubMeshEntityInArea);
  binding.Method<&cWorld::SetEnvironmentParticlesActive>("void SetEnvironmentParticlesActive(bool abX)");
  binding.Method<&cWorld::GetParticleSystem>("cParticleSystem@ GetParticleSystem(const tString&in asName)");
  binding.Method<&cWorld::ParticleSystemExists>("bool ParticleSystemExists(cParticleSystem@ apPS)");
  binding.Method<&cWorld::DestroyAllParticleSystems>("void DestroyAllParticleSystems()");
  binding.Method<&cWorld::CreateBeam>("cBeam@ CreateBeam(const tString&in asName, bool abStatic)");
  binding.Method<&cWorld::DestroyBeam>("void DestroyBeam(cBeam@ apObject)");
  binding.Method<&cWorld::GetBeam>("cBeam@ GetBeam(const tString&in asName)");
  binding.Method<&cWorld::CreateGuiSetEntity>("cGuiSetEntity@ CreateGuiSetEntity(const tString&in asName, cGuiSet @apSet, bool abStatic)");
  binding.Method<&cWorld::DestroyGuiSetEntity>("void DestroyGuiSetEntity(cGuiSetEntity@ apObject)");
  binding.Method<&cWorld::GetGuiSetEntity>("cGuiSetEntity@ GetGuiSetEntity(const tString&in asName)");
  binding.Method<&cWorld::CreateSoundEntity>("cSoundEntity@ CreateSoundEntity(const tString &in asName, const tString &in asSoundDataFile, bool abRemoveWhenOver)");
  binding.Method<&cWorld::DestroySoundEntity>("void DestroySoundEntity(cSoundEntity@ apEntity)");
  binding.Method<&cWorld::GetSoundEntity>("cSoundEntity@ GetSoundEntity(const tString&in asName)");
  binding.Method<&cWorld::DestroyAllSoundEntities>("void DestroyAllSoundEntities()");
  binding.Adapter<[](cWorld* w, cSoundEntity* sound) {
    for (cSoundEntity* s : w->GetSoundEntities()) if (s == sound) return true;
    return false;
  }>("bool IsValid(cSoundEntity@ apEntity)");
  binding.Adapter<[](cWorld* w, uint64_t id) -> iLight* {
    for (iLight* l : w->GetLights()) if ((uint64_t)(uintptr_t)l == id) return l;
    return nullptr;
  }>("iLight@ GetLightFromID(tID aID)");
  binding.Method<&cWorld::SoundEntityExists>("bool SoundEntityExists(cSoundEntity@ apEntity, int alCreationID)");
  binding.Method<&cWorld::SetDepthOfFieldActive>("void SetDepthOfFieldActive(bool abX)");
  binding.Method<&cWorld::SetDepthOfFieldFocusStart>("void SetDepthOfFieldFocusStart(float afX)");
  binding.Method<&cWorld::SetDepthOfFieldFocusEnd>("void SetDepthOfFieldFocusEnd(float afX)");
  binding.Method<&cWorld::GetDepthOfFieldFocusStart>("float GetDepthOfFieldFocusStart()");
  binding.Method<&cWorld::GetDepthOfFieldFocusEnd>("float GetDepthOfFieldFocusEnd()");
  binding.Method<&cWorld::IsDepthOfFieldActive>("bool IsDepthOfFieldActive()");
  binding.Method<&cWorld::SetDepthOfFieldFalloff>("void SetDepthOfFieldFalloff(float afX)");
  binding.Method<&cWorld::GetDepthOfFieldFalloff>("float GetDepthOfFieldFalloff()");

  // Tone mapping. FadeToneMappingExposure and the bindings that take an iTexture
  // are in Hpl3ScriptPostEffect.cpp.
  binding.Adapter<[](cWorld* w, float x, float t) { w->GetToneMapping().FadeWhiteCut(x, t); }>("void FadeToneMappingWhiteCut(float afX, float afTime)");
  binding.Adapter<[](cWorld* w, float x) { w->GetToneMapping().SetKey(x); }>("void SetToneMappingKey(float afX)");
  binding.Adapter<[](cWorld* w) { return w->GetToneMapping().GetExposure(); }>("float GetToneMappingExposure()");
  binding.Adapter<[](cWorld* w) { return w->GetToneMapping().GetKey(); }>("float GetToneMappingKey()");
  binding.Adapter<[](cWorld* w) { return w->GetToneMapping().GetWhiteCut(); }>("float GetToneMappingWhiteCut()");
  binding.Adapter<[](cWorld* w) { return w->GetToneMapping().GetFadeTime(); }>("float GetToneMappingFadeTime()");
  binding.Adapter<[](cWorld* w, const tString& file, float t) { w->GetToneMapping().FadeGrading(file, t); }>("void FadeGradingTexture(const tString&in asTexture, float afTime)");
}

} // namespace hpl
