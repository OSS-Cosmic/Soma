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

#include "scene/SubMeshEntity.h"

#include "scene/MeshEntity.h"

#include "resources/MaterialManager.h"
#include "resources/MeshManager.h"
#include "graphics/VertexBuffer.h"
#include "graphics/Material.h"
#include "graphics/Mesh.h"
#include "graphics/SubMesh.h"

#include "graphics/Animation.h"
#include "graphics/AnimationTrack.h"
#include "graphics/Skeleton.h"
#include "graphics/Bone.h"

#include "scene/AnimationState.h"
#include "scene/NodeState.h"

#include "physics/PhysicsBody.h"

#include "math/Math.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "impl/ScriptChildIterator.h"

namespace hpl {
	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	cSubMeshEntity::cSubMeshEntity(const tString &asName, cMeshEntity *apMeshEntity, cSubMesh * apSubMesh,
								cMaterialManager* apMaterialManager) : iRenderable(asName)
	{
		mpMeshEntity = apMeshEntity;
		mpSubMesh = apSubMesh;

		mbIsOneSided = mpSubMesh->GetIsOneSided();
		mvOneSidedNormal = mpSubMesh->GetOneSidedNormal();

		mpMaterialManager = apMaterialManager;


		if(mpMeshEntity->GetMesh()->GetSkeleton())
		{
			mpDynVtxBuffer = mpSubMesh->GetVertexBuffer()->CreateCopy(eVertexBufferType_Hardware,eVertexBufferUsageType_Dynamic,eFlagBit_All);
			mvDynTriangles = *mpSubMesh->GetTriangleVecPtr();
		}
		else
		{
			mpDynVtxBuffer = NULL;
		}

		mpLocalNode = NULL;

		mpEntityCallback = hplNew( cSubMeshEntityBodyUpdate, () );
		mbUpdateBody = false;

		mpUserData = NULL;

		//This is used to see if null should be returned.
		// 0 = no check made, test if matrix is identity
		// -1 = Matrix was not identity
		// 1 = matrix was identiy
		mlStaticNullMatrixCount =0;
	}

	cSubMeshEntity::~cSubMeshEntity()
	{
		hplDelete(mpEntityCallback);

		if(mpDynVtxBuffer) hplDelete(mpDynVtxBuffer);

		/* Custom material (SharedResourceHandle) releases its reference automatically. */
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// BODY CALLBACK
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------
	
	void cSubMeshEntityBodyUpdate::OnTransformUpdate(iEntity3D* apEntity)
	{
		/*cSubMeshEntity *pSubEntity = static_cast<cSubMeshEntity*>(apEntity);

		if(pSubEntity->GetBody())
		{
			if(apEntity->GetWorldMatrix() != pSubEntity->GetBody()->GetLocalMatrix())
			{
				Log("Setting matrix on %s from\n",pSubEntity->GetBody()->GetName().c_str());
				Log("  %s\n",apEntity->GetWorldMatrix().ToString().c_str());
				Log("  %s\n",pSubEntity->GetBody()->GetLocalMatrix().ToString().c_str());

				pSubEntity->GetBody()->SetMatrix(apEntity->GetWorldMatrix());
			}
		}*/
	}
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cSubMeshEntity::UpdateLogic(float afTimeStep)
	{
		
	}

	//-----------------------------------------------------------------------


	cMaterial* cSubMeshEntity::GetMaterial()
	{
		if(!mpMaterial && mpSubMesh->GetMaterial()==NULL)
		{
			//Error("Materials for sub entity %s are NULL!\n",GetName().c_str());
		}

		if(mpMaterial)
			return mpMaterial.Get();
		else
			return mpSubMesh->GetMaterial();
	}

	//-----------------------------------------------------------------------

	cVertexBuffer* cSubMeshEntity::GetVertexBuffer()
	{
		if(mpDynVtxBuffer)
		{
			return mpDynVtxBuffer;
		}
		else
		{
			return mpSubMesh->GetVertexBuffer();
		}
	}

	//-----------------------------------------------------------------------


	cBoundingVolume* cSubMeshEntity::GetBoundingVolume()
	{
		if(mpMeshEntity->GetMesh()->GetSkeleton())
		{
			return mpMeshEntity->GetBoundingVolume();
		}	
		else
		{
			if(mbUpdateBoundingVolume)
			{
				mBoundingVolume.SetTransform(GetWorldMatrix());
				mbUpdateBoundingVolume = false;
			}

			return &mBoundingVolume;
		}
	}

	//-----------------------------------------------------------------------


	int cSubMeshEntity::GetMatrixUpdateCount()
	{
		return GetTransformUpdateCount();
	}

	//-----------------------------------------------------------------------

	cMatrixf* cSubMeshEntity::GetModelMatrix(cFrustum *apFrustum)
	{
		////////////////////////
		// Static entity
		if(IsStatic() && mlStaticNullMatrixCount>=0)
		{
			if(mlStaticNullMatrixCount==0)
			{
				if(GetWorldMatrix() == cMatrixf::Identity) 	mlStaticNullMatrixCount = 1;
				else										mlStaticNullMatrixCount = -1;

				if(mlStaticNullMatrixCount == 1)return NULL;
				else							return &GetWorldMatrix();
					
			}
			else
			{
				return NULL;
			}
		}
		////////////////////////
		// Dynamic
		else
		{
			return &GetWorldMatrix();
		}
	}

	//-----------------------------------------------------------------------

	void cSubMeshEntity::SetLocalNode(cNode3D *apNode)
	{
		mpLocalNode = apNode;

		mpLocalNode->AddEntity(this);
	}

	//-----------------------------------------------------------------------

	cNode3D* cSubMeshEntity::GetLocalNode()
	{
		return mpLocalNode;
	}

	//-----------------------------------------------------------------------

	void cSubMeshEntity::SetUpdateBody(bool abX)
	{
		mbUpdateBody = abX;

		/*if(mbUpdateBody)
		{
			AddCallback(mpEntityCallback);
		}
		else
		{
			RemoveCallback(mpEntityCallback);
		}*/
	}
	
	bool cSubMeshEntity::GetUpdateBody()
	{
		return mbUpdateBody;
	}

	//-----------------------------------------------------------------------

	void cSubMeshEntity::BakeSkin(const std::vector<cMatrixf>& avBoneMatrices)
	{
		cVertexBuffer *pSrc = mpSubMesh->GetVertexBuffer();
		if(mpDynVtxBuffer==NULL || mpSubMesh->mvVertexWeights.empty()) return;

		const int lVtxNum = pSrc->GetVertexNum();
		const eVertexBufferElement vTypes[] = {eVertexBufferElement_Position, eVertexBufferElement_Normal, eVertexBufferElement_Texture1Tangent};
		for(eVertexBufferElement type : vTypes)
		{
			const float *pIn = pSrc->GetFloatArray(type);
			float *pOut = mpDynVtxBuffer->GetFloatArray(type);
			if(pIn==NULL || pOut==NULL) continue;

			const int lStride = pSrc->GetElementNum(type);
			const bool bPosition = type == eVertexBufferElement_Position;
			for(int vtx=0; vtx<lVtxNum; ++vtx, pIn += lStride, pOut += lStride)
			{
				const float *pWeight = &mpSubMesh->mvVertexWeights[vtx*4];
				const unsigned char *pBone = &mpSubMesh->mvVertexBones[vtx*4];
				if(pWeight[0] == 0) continue; // Not connected to a bone

				const cVector3f vIn(pIn[0], pIn[1], pIn[2]);
				cVector3f vOut(0);
				for(int i=0; i<4 && pWeight[i] != 0; ++i)
				{
					const cMatrixf &mtxBone = avBoneMatrices[pBone[i]];
					vOut += (bPosition ? cMath::MatrixMul(mtxBone, vIn) : cMath::MatrixMul3x3(mtxBone, vIn)) * pWeight[i];
				}
				if(bPosition==false) vOut.Normalize();
				pOut[0] = vOut.x; pOut[1] = vOut.y; pOut[2] = vOut.z;
			}
		}
	}

	//-----------------------------------------------------------------------

	cTriangleData& cSubMeshEntity::GetTriangle(int alIndex)
	{ 
		if(mpDynVtxBuffer)
			return mvDynTriangles[alIndex];
		else
			return (*mpSubMesh->GetTriangleVecPtr())[alIndex];
	}
	int cSubMeshEntity::GetTriangleNum()
	{ 
		if(mpDynVtxBuffer)
			return (int)mvDynTriangles.size();
		else
			return (int)mpSubMesh->GetTriangleVecPtr()->size();
	}

	tTriangleDataVec* cSubMeshEntity::GetTriangleVecPtr()
	{ 
		if(mpDynVtxBuffer)
			return &mvDynTriangles;
		else
			return mpSubMesh->GetTriangleVecPtr();
	}
	
	//-----------------------------------------------------------------------
	
	void cSubMeshEntity::SetCustomMaterial(SharedResourceHandle<cMaterial> apMaterial, bool abDestroyOldCustom)
	{
		// abDestroyOldCustom == false: relinquish the old custom material without
		// releasing its reference (the caller still owns it elsewhere).
		if(!abDestroyOldCustom)
			mpMaterial.Release();

		mpMaterial = std::move(apMaterial);
	}
	
	//-----------------------------------------------------------------------
	
	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cSubMeshEntity::OnTransformUpdated()
	{
		mpMeshEntity->mbUpdateBoundingVolume = true;
	}

	//-----------------------------------------------------------------------

}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

void cSubMeshEntity::Reflect(IReflection& context) {
  auto binding = context.Class<cSubMeshEntity>("cSubMeshEntity");
  binding.Adapter<&script::GetChildIterator<cSubMeshEntity>>("cEntity3DIterator@ GetChildIterator()");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cSubMeshEntity::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cSubMeshEntity::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cSubMeshEntity* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cSubMeshEntity::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cSubMeshEntity::HasParent>("bool HasParent()");
  binding.Method<&cSubMeshEntity::IsActive>("bool IsActive() const");
  binding.Method<&cSubMeshEntity::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cSubMeshEntity::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cSubMeshEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cSubMeshEntity::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cSubMeshEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cSubMeshEntity::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cSubMeshEntity* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cSubMeshEntity::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cSubMeshEntity* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cSubMeshEntity::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cSubMeshEntity::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cSubMeshEntity::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cSubMeshEntity::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cSubMeshEntity::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cSubMeshEntity::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cSubMeshEntity::GetMaterial>("cMaterial@ GetMaterial()");
  binding.Method<&cSubMeshEntity::CollidesWithBV>("bool CollidesWithBV(cBoundingVolume@ apBV)");
  binding.Method<&cSubMeshEntity::CollidesWithFrustum>("bool CollidesWithFrustum(cFrustum @apFrustum)");
  binding.Adapter<[](cSubMeshEntity* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cSubMeshEntity* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cSubMeshEntity* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Method<&cSubMeshEntity::IsStatic>("bool IsStatic()");
  binding.Method<&cSubMeshEntity::IsVisible>("bool IsVisible()");
  binding.Method<&cSubMeshEntity::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cSubMeshEntity::GetVisibleVar>("bool GetVisibleVar()");
  binding.Method<&cSubMeshEntity::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.Method<&cSubMeshEntity::GetCoverageAmount>("float GetCoverageAmount() const");
  binding.Method<&cSubMeshEntity::GetMatrixUpdateCount>("int GetMatrixUpdateCount()");
  binding.Method<&cSubMeshEntity::GetRenderFrameCount>("int GetRenderFrameCount() const");
  binding.Method<&cSubMeshEntity::SetRenderFrameCount>("void SetRenderFrameCount(int alCount)");
  binding.Method<&cSubMeshEntity::SetLocalNode>("void SetLocalNode(cNode3D @apNode)");
  binding.Method<&cSubMeshEntity::GetLocalNode>("cNode3D@ GetLocalNode()");
  // The mesh takes a reference of its own, so the old material can always be dropped.
  binding.Adapter<[](cSubMeshEntity* self, cMaterial* material, bool) {
    self->SetCustomMaterial(RetainResource(material));
  }>("void SetCustomMaterial(cMaterial @apMaterial, bool abDestroyOldCustom)");
  binding.Method<&cSubMeshEntity::GetCustomMaterial>("cMaterial@ GetCustomMaterial()");
}

} // namespace hpl
