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

#ifndef HPL_SUB_MESH_ENTITY_H
#define HPL_SUB_MESH_ENTITY_H

#include <cstdint>
#include <map>
#include <vector>

#include "graphics/GraphicsTypes.h"
#include "graphics/Renderable.h"
#include "math/MathTypes.h"
#include "math/MeshTypes.h"
#include "resources/ResourceBase.h"
#include "scene/Entity3D.h"
#include "system/SystemTypes.h"

namespace hpl {
class IReflection;

class cMaterialManager;
class cMeshManager;
class cMesh;
class cSubMesh;
class cMeshEntity;
class cAnimationState;
class cNodeState;
class cBone;
class cNode3D;
class iPhysicsBody;
class cMaterial;
class cBoneState;

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

class cSubMeshEntityBodyUpdate : public iEntityCallback {
public:
  void OnTransformUpdate(iEntity3D *apEntity);
};

//-----------------------------------------------------------------------

class cSubMeshEntity : public iRenderable {
  friend class cMeshEntity;
  friend class cGpuSkinningPass;

public:
  static void Reflect(hpl::IReflection &context);
  cSubMeshEntity(const tString &asName, cMeshEntity *apMeshEntity,
                 cSubMesh *apSubMesh, cMaterialManager *apMaterialManager);
  ~cSubMeshEntity();

  cMaterial *GetMaterial();

  cVertexBuffer *GetVertexBuffer();

  cBoundingVolume *GetBoundingVolume();

  cMatrixf *GetModelMatrix(cFrustum *apFrustum);

  int GetMatrixUpdateCount();

  eRenderableType GetRenderType() { return eRenderableType_SubMesh; }

  cSubMesh *GetSubMesh() const { return mpSubMesh; }

  void SetLocalNode(cNode3D *apNode);
  cNode3D *GetLocalNode();

  void *GetUserData() { return mpUserData; }
  void SetUserData(void *apData) { mpUserData = apData; }

  // Entity implementation
  tString GetEntityType() { return "SubMesh"; }

  void UpdateLogic(float afTimeStep);

  cTriangleData &GetTriangle(int alIndex);
  int GetTriangleNum();
  tTriangleDataVec *GetTriangleVecPtr();

  void SetUpdateBody(bool abX);
  bool GetUpdateBody();

  void SetCustomMaterial(SharedResourceHandle<cMaterial> apMaterial,
                         bool abDestroyOldCustom = true);
  cMaterial *GetCustomMaterial() { return mpMaterial.Get(); }

  cMeshEntity *GetMeshEntity() { return mpMeshEntity; }

  // Index in the mesh entity + 1: which of its sub meshes a baked light's
  // maps belong to (iLight::GetBakedSubMeshSlot).
  uint32_t GetEmitterSlot() const { return mlEmitterSlot; }

  // Scales cMeshEntity::GetGiEmissionMul for this sub mesh alone, e.g. 0 for
  // a screen whose glow is an area light.
  void SetGiEmissionMul(float afX) {
    mfGiEmissionMul = afX > 0.0f ? afX : 0.0f;
  }
  float GetGiEmissionMul() const { return mfGiEmissionMul; }

private:
  void OnTransformUpdated();
  void BakeSkin(const std::vector<cMatrixf> &avBoneMatrices);

  cSubMesh *mpSubMesh;
  cMeshEntity *mpMeshEntity;

  SharedResourceHandle<cMaterial> mpMaterial;

  cNode3D *mpLocalNode;

  cMaterialManager *mpMaterialManager;

  cVertexBuffer *mpDynVtxBuffer;
  tTriangleDataVec mvDynTriangles;

  cSubMeshEntityBodyUpdate *mpEntityCallback;
  bool mbUpdateBody;
  uint32_t mlEmitterSlot = 0;
  float mfGiEmissionMul = 1.0f;

  // A skin is reusable only while its pose, input and output are current.
  uint32_t mlGpuSkinnedVersion = UINT32_MAX;
  uint32_t mlSkinBindGeneration = 0;
  uint32_t mlSkinOutputGeneration = 0;
  uint32_t mlSkinOutputAllocation = 0;

  char mlStaticNullMatrixCount;
  void *mpUserData;
};

typedef std::vector<cSubMeshEntity *> tSubMeshEntityVec;
typedef std::vector<cSubMeshEntity *>::iterator tSubMeshEntityVecIt;

typedef std::multimap<tString, cSubMeshEntity *> tSubMeshEntityMap;
typedef tSubMeshEntityMap::iterator tSubMeshEntityMapIt;

}; // namespace hpl
#endif // HPL_SUB_MESH_ENTITY_H
