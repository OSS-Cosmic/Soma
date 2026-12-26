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

#include "impl/MeshLoaderMSH.h"

#include "system/LowLevelSystem.h"
#include "graphics/VertexBuffer.h"
#include "system/String.h"
#include "resources/BinaryBuffer.h"

#include "graphics/Mesh.h"
#include "graphics/Animation.h"
#include "graphics/AnimationTrack.h"
#include "graphics/Skeleton.h"
#include "graphics/Bone.h"
#include "graphics/SubMesh.h"
#include "resources/MaterialManager.h"
#include "resources/MeshManager.h"
#include "graphics/Material.h"

#include "scene/Node3D.h"

#include "math/Math.h"

#include <algorithm>

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC DATA
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------
	
	bool gbLogMSHLoad = false;
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cMeshLoaderMSH::cMeshLoaderMSH()
	{
			AddSupportedExtension("msh");
			AddSupportedExtension("anm");
	}

	//-----------------------------------------------------------------------

	cMeshLoaderMSH::~cMeshLoaderMSH()
	{
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cWorld* cMeshLoaderMSH::LoadWorld(const tWString& asFile, cScene* apScene,tWorldLoadFlag aFlags)
	{
		return NULL;	//Not used!
	}

	//-----------------------------------------------------------------------

	cMesh* cMeshLoaderMSH::LoadMesh(const tWString& asFile,tMeshLoadFlag aFlags)
	{
		if(gbLogMSHLoad) HPL_Info("System", "------ Loading ---------");
		/////////////////////////////////////////////////
		// Load file
		cBinaryBuffer binBuff(asFile);
		if(binBuff.Load()==false)
		{
			HPL_Error("System", false, "Could not load file '%s' in MSH loader.", cString::To8Char(asFile).c_str());
			return NULL;
		}

		/////////////////////////////////////////////////
		// Header
		int lMagicNum = binBuff.GetInt32();
		int lVersion = binBuff.GetInt32();
		
		//Check magic number
		if(lMagicNum != MSH_FORMAT_MAGIC_NUMBER)
		{
			HPL_Error("System", false, "File '%s' does not have right MSH magic number! Invalid header!", cString::To8Char(asFile).c_str());
			return NULL;
		}

		//Check so file has he right version. Version 8 is the SOMA (HPL3)
		//layout: one extra header int, and per sub mesh an index-set count
		//(always 1 in retail data) before the indices plus one trailing int.
		if(lVersion != MSH_FORMAT_VERSION && lVersion != MSH_FORMAT_VERSION_HPL3)
		{
			HPL_Error("System", false, "File '%s' does not have right MSH version!", cString::To8Char(asFile).c_str());
			return NULL;
		}
		const bool bHpl3 = lVersion == MSH_FORMAT_VERSION_HPL3;
		// Bit 1 selects the same bounds table used by standalone v10 animations.
		const int meshFlags = bHpl3 ? binBuff.GetInt32() : 0;
		const int animationVersion = (meshFlags & 2) ? MSH_ANIM_FORMAT_VERSION_HPL3_BOUNDS : lVersion;

		/////////////////////////////////////////////////
		// General properties
		int lSubMeshNum = binBuff.GetInt32();
		int lAnimationNum = binBuff.GetInt32();
		bool bSkeleton = binBuff.GetBool();

		if(gbLogMSHLoad) HPL_Info("System", "General: %d %d %d", lSubMeshNum, lAnimationNum, bSkeleton);
		
		// Create the mesh
		tString sMeshName = cString::GetFileName(cString::To8Char(asFile));
		cMesh* pMesh = hplNew( cMesh, (sMeshName, asFile,mpMaterialManager,mpAnimationManager) );

		////////////////////////////
		// Skeleton
		if(bSkeleton)
		{
			cSkeleton* pSkeleton = hplNew( cSkeleton, () );
            
			int lRootChildNum = binBuff.GetInt32();
			for(int i=0; i<lRootChildNum; ++i)
			{
				GetBoneFromBuffer(pSkeleton->GetRootBone(), &binBuff, 0);
			}

			pMesh->SetSkeleton(pSkeleton);
		}

		////////////////////////////
		// Nodes
		{
			cNode3D *pRootNode = pMesh->GetRootNode();
			
			int lRootChildNum = binBuff.GetInt32();
			if(gbLogMSHLoad) HPL_Info("System", "Nodes num: %d", lRootChildNum);

			for(int i=0; i<lRootChildNum; ++i)
			{
				GetNodeFromBuffer(pRootNode, pMesh, &binBuff, 0);
			}
		}
		
		/////////////////////////////////////////////////
		// Sub Meshes
		for(int sub=0; sub<lSubMeshNum; ++sub)
		{

			/////////////////////////
			// General Data
			tString sName, sMaterial;
			binBuff.GetString(&sName);
			binBuff.GetString(&sMaterial);

			cMatrixf mtxTransform; cVector3f vModelScale;
            binBuff.GetMatrixf(&mtxTransform);
			binBuff.GetVector3f(&vModelScale);
			bool bCollideShape = binBuff.GetBool();
						
			//Create sub mesh and set up data
			cSubMesh *pSubMesh = pMesh->CreateSubMesh(sName);

			pSubMesh->SetLocalTransform(mtxTransform);
			pSubMesh->SetModelScale(vModelScale);
			pSubMesh->SetIsCollideShape(bCollideShape);

			//////////////////
			//Set material
			pSubMesh->SetMaterialName(sMaterial);
			if(sMaterial != "")
			{
				//Use fast load material if set.
				if(	mpMeshManager->GetUseFastloadMaterial() &&	mpMeshManager->GetFastloadMaterial() != "")
				{
					sMaterial = mpMeshManager->GetFastloadMaterial();
				}

				pSubMesh->SetMaterial(mpMaterialManager->CreateMaterial(sMaterial));
			}

			if(gbLogMSHLoad) HPL_Info("System", "Submesh %d: '%s' '%s'", sub, sName.c_str(), sMaterial.c_str());

			////////////////////
			// Colliders
			{
				int lColliderNum = binBuff.GetInt32();

				if(gbLogMSHLoad) HPL_Info("System", " Colliders: %d",lColliderNum);
				
				for(int i=0; i<lColliderNum; ++i)
				{
					eCollideShapeType type = (eCollideShapeType)binBuff.GetShort16();

					cMeshCollider *pCollider = pSubMesh->CreateCollider(type);
					binBuff.GetMatrixf(&pCollider->m_mtxOffset);
					binBuff.GetVector3f(&pCollider->mvSize);
					pCollider->mbCharCollider = binBuff.GetBool();

					if(gbLogMSHLoad) HPL_Info("System", "  Collider%d: %d %s %s %d",i,	type, pCollider->m_mtxOffset.ToString().c_str(), 
																			pCollider->mvSize.ToString().c_str(), pCollider->mbCharCollider);
				}
			}

			////////////////////
			// Vertex Bone Pairs
			{
				int lVtxBonePairNum = binBuff.GetInt32();
				pSubMesh->ResizeVertexBonePairs(lVtxBonePairNum);

				if(gbLogMSHLoad) HPL_Info("System", " VertexBonePairs: %d",pSubMesh->GetVertexBonePairNum(), lVtxBonePairNum);

				for(int i=0; i<pSubMesh->GetVertexBonePairNum(); ++i)
				{
					cVertexBonePair& vtxBonePair = pSubMesh->GetVertexBonePair(i);
					vtxBonePair.vtxIdx = binBuff.GetInt32();
					vtxBonePair.boneIdx = binBuff.GetInt32();
					vtxBonePair.weight = binBuff.GetFloat32();
				}
			}

						
			////////////////////
			// Vertex data
			cVertexBuffer* pVtxBuff = new cVertexBuffer(	eVertexBufferType_Hardware, eVertexBufferDrawType_Tri,
																				eVertexBufferUsageType_Static, 0, 0);
			{
				int lVtxNum = binBuff.GetInt32();
				int lVtxTypeNum = binBuff.GetInt32();
				
				if(gbLogMSHLoad) HPL_Info("System", " VertexBuffers num: %d typenum: %d",lVtxNum, lVtxTypeNum);
				
				////////////////////
				// Get vertex arrays
				for(int i=0; i< lVtxTypeNum; ++i)
				{
					//Get the settings
					eVertexBufferElement arrayType = (eVertexBufferElement)binBuff.GetShort16();
					eVertexBufferElementFormat elementFormat = (eVertexBufferElementFormat)binBuff.GetShort16();
					int lProgramVarIndex = binBuff.GetInt32();
					int lElementNum = binBuff.GetInt32();

					// HPL3 (SOMA) numbers its vertex elements differently: UV0 is
					// element 7 there (HPL2's Texture2). Every SOMA mesh, v7 or v8,
					// stores UV0 that way.
					if(arrayType == eVertexBufferElement_Texture2 && lElementNum == 3)
						arrayType = eVertexBufferElement_Texture0;

					if(gbLogMSHLoad) HPL_Info("System", "   Vtx %d: %d %d %d", i, arrayType, lProgramVarIndex, lElementNum);

					//Create the array
					pVtxBuff->CreateElementArray(arrayType, elementFormat, lElementNum, lProgramVarIndex);
					pVtxBuff->ResizeArray(arrayType, lVtxNum * lElementNum);
					
					//Get and fill the array data
					void *pData = GetVertexBufferWithFormat(pVtxBuff, arrayType, elementFormat);
					size_t lDataCount = (size_t)(lVtxNum * lElementNum);
					if(pData == NULL || lDataCount == 0)
					{
						HPL_Error("System", false, "Vertex array for element %d is empty or invalid while loading '%s' - skipping data",
							  arrayType, cString::To8Char(asFile).c_str());
						// Skip the bytes so the rest of the stream stays in sync
						size_t lElementSize = elementFormat == eVertexBufferElementFormat_Byte ? 1 : 4;
						binBuff.AddPos(lDataCount * lElementSize);
					}
					else
					{
						GetBinaryBufferDataWithFormat(&binBuff, pData, lDataCount, elementFormat);

						// Some SOMA meshes store position w as 0, which turns the
						// position into a direction under a world transform (no
						// translation). Positions are always points.
						if(arrayType == eVertexBufferElement_Position && lElementNum == 4 &&
						   elementFormat == eVertexBufferElementFormat_Float)
						{
							float *pPos = static_cast<float*>(pData);
							for(int v=0; v<lVtxNum; ++v) pPos[v*4 + 3] = 1.0f;
						}
					}
				}
			}

			////////////////////
			//Get Indices
			{
				if(bHpl3)
				{
					int lIndexSets = binBuff.GetInt32();
					if(lIndexSets != 1)
					{
						HPL_Error("System", false, "MSH file '%s' has %d index sets; only 1 is supported!", cString::To8Char(asFile).c_str(), lIndexSets);
						delete pVtxBuff;
						hplDelete(pMesh);
						return NULL;
					}
				}
				int lIdxNum =  binBuff.GetInt32();
				// HPL3 index sets carry one more int before their indices (0 in
				// every shipped SOMA mesh), not after them.
				if(bHpl3) binBuff.GetInt32();

				if(gbLogMSHLoad) HPL_Info("System", "Indices: %d", lIdxNum);

				if(lIdxNum > 0)
				{
					pVtxBuff->ResizeIndices(lIdxNum);
					unsigned int *pIndices = pVtxBuff->GetIndices();
					if(pIndices)
						binBuff.GetInt32Array((int*)pIndices, lIdxNum);
					else
						binBuff.AddPos((size_t)lIdxNum * sizeof(int));
				}
			}

			
			///////////////////
			//Compile vertex buffer and set to submesh
			// CreateTangents: derive per-vertex tangent (float4 incl. handedness
			// .w) from position + normal + UV0 via cMath::CreateTriTangentVectors.
			// Without this flag the tangent stream is empty, opaqueTangentHandles
			// returns BDA=0 for the instance, and the visibility composite's
			// bindless_triangle.glsl falls back to vec4(1,0,0,1) — which is
			// collinear with N on +/-X-facing walls, collapses to zero under
			// Gram-Schmidt, and produces NaN T/B → severe parallax warping on
			// vertical surfaces. Normal mapping needs the same data.
			// Tangents are derived from UV0. SOMA meshes already store them
			// (element 4), and with no UV0 there is nothing to derive from.
			const bool bHasUV = pVtxBuff->GetFloatArray(eVertexBufferElement_Texture0) != NULL;
			const bool bHasTangents = pVtxBuff->GetFloatArray(eVertexBufferElement_Texture1Tangent) != NULL;
			pVtxBuff->Compile(bHasUV && !bHasTangents ? eVertexCompileFlag_CreateTangents : 0);

			pSubMesh->SetVertexBuffer(pVtxBuff);
			pSubMesh->Compile();
		}

		////////////////////////////
		// Compile Mesh
		pMesh->CompileBonesAndSubMeshes();


		////////////////////////////
		// Animations
		{
            int lAnimationNum = binBuff.GetInt32();
			if(gbLogMSHLoad) HPL_Info("System", " Animation num: %d",lAnimationNum);
			for(int i=0; i<lAnimationNum; ++i)
			{
				cAnimation *pAnim = GetAnimation(&binBuff, asFile, animationVersion);
				pMesh->AddAnimation(pAnim);
			}
		}
	

		return pMesh;
	}

	//-----------------------------------------------------------------------

	bool cMeshLoaderMSH::SaveMesh(cMesh* apMesh, const tWString& asFile)
	{
		cBinaryBuffer binBuff(asFile);

		if(gbLogMSHLoad) HPL_Info("System", "------ Saving ---------");

		////////////////////////////////////////
		// Header
        binBuff.AddInt32(MSH_FORMAT_MAGIC_NUMBER);
		binBuff.AddInt32(MSH_FORMAT_VERSION);
		
		////////////////////////////////////////
		// General Data
		binBuff.AddInt32(apMesh->GetSubMeshNum());
		binBuff.AddInt32(apMesh->GetAnimationNum());
		binBuff.AddBool(apMesh->GetSkeleton() != NULL); //TODO: Check for skeleton!

		////////////////////////////
		// Skeleton
		if(apMesh->GetSkeleton() != NULL)
		{
			cBone *pRootBone = apMesh->GetSkeleton()->GetRootBone();
			binBuff.AddInt32((int)pRootBone->GetChildList()->size());

			//Iterate bones
			for (auto *item : pRootBone->GetChildren())
			{
				AddBoneToBuffer(item, &binBuff, 0);
			}
        }

		////////////////////////////
		// Nodes
		{
			cNode3D *pRootNode = apMesh->GetRootNode();
			binBuff.AddInt32((int)pRootNode->GetChildList()->size());

			if(gbLogMSHLoad) HPL_Info("System", "Nodes num: %d", pRootNode->GetChildList()->size());

			//Iterate child nodes
			for (auto *item : pRootNode->GetChildren())
			{
				AddNodeToBuffer(item, &binBuff, 0);
			}
		}

		////////////////////////////////////////
		// Sub Meshes
		for(int sub=0; sub< apMesh->GetSubMeshNum(); sub++)
		{
			cSubMesh* pSubMesh = apMesh->GetSubMesh(sub);
			cVertexBuffer *pVtxBuff = pSubMesh->GetVertexBuffer();
			
			////////////////////////////
			//Add variables
			binBuff.AddString(pSubMesh->GetName());
			
			binBuff.AddString(pSubMesh->GetMaterialName());
			binBuff.AddMatrixf(pSubMesh->GetLocalTransform());
			binBuff.AddVector3f(pSubMesh->GetModelScale());
			binBuff.AddBool(pSubMesh->IsCollideShape());


			if(gbLogMSHLoad) HPL_Info("System", "Submesh %d: '%s' '%s'", sub, pSubMesh->GetName().c_str(), pSubMesh->GetMaterialName().c_str());

			////////////////////
			// Colliders
			{
				binBuff.AddInt32(pSubMesh->GetColliderNum());

				if(gbLogMSHLoad) HPL_Info("System", " Colliders: %d",pSubMesh->GetColliderNum());

				for(int i=0; i<pSubMesh->GetColliderNum(); ++i)
				{
					cMeshCollider *pCollider = pSubMesh->GetCollider(i);

					binBuff.AddShort16(pCollider->mType);
					binBuff.AddMatrixf(pCollider->m_mtxOffset);
					binBuff.AddVector3f(pCollider->mvSize);
					binBuff.AddBool(pCollider->mbCharCollider);

					if(gbLogMSHLoad) HPL_Info("System", "  Collider%d: %d %s %s %d",i, pCollider->mType, pCollider->m_mtxOffset.ToString().c_str(), 
																		pCollider->mvSize.ToString().c_str(), pCollider->mbCharCollider);
				}
			}

			////////////////////
			// Vertex Bone Pairs
			{
				if(gbLogMSHLoad) HPL_Info("System", " VertexBonePairs: %d",pSubMesh->GetVertexBonePairNum());

				binBuff.AddInt32(pSubMesh->GetVertexBonePairNum());

				for(int i=0; i<pSubMesh->GetVertexBonePairNum(); ++i)
				{
					cVertexBonePair& vtxBonePair = pSubMesh->GetVertexBonePair(i);
					binBuff.AddInt32(vtxBonePair.vtxIdx);
					binBuff.AddInt32(vtxBonePair.boneIdx);
					binBuff.AddFloat32(vtxBonePair.weight);
				}
			}

			////////////////////////////
			//Add Vertices
			{
				int lVtxNum =  pVtxBuff->GetVertexNum();
				binBuff.AddInt32(lVtxNum);

				//////////////////////////////
				// Calculate the number of vertex buffer types
				int lVtxTypeNum =  0;
				for(int i=0; i < eVertexBufferElement_LastEnum;i++)
				{
					if(pVtxBuff->GetElementNum((eVertexBufferElement)i) > 0) ++lVtxTypeNum;
				}
				binBuff.AddInt32(lVtxTypeNum);
				
				if(gbLogMSHLoad) HPL_Info("System", " VertexBuffers num: %d typenum: %d",lVtxNum, lVtxTypeNum);
			
				//////////////////////////////
				// Iterate the Vertices
				for(int i=0; i < eVertexBufferElement_LastEnum;i++)
				{
					eVertexBufferElement arrayType = (eVertexBufferElement)i;

					if(pVtxBuff->GetElementNum(arrayType) <= 0) continue;

					int lElementNum = pVtxBuff->GetElementNum(arrayType);
					eVertexBufferElementFormat elementFormat = pVtxBuff->GetElementFormat(arrayType);
					
					binBuff.AddShort16(arrayType);
					binBuff.AddShort16(elementFormat);
					binBuff.AddInt32(pVtxBuff->GetElementProgramVarIndex(arrayType));
					binBuff.AddInt32(lElementNum);

					if(gbLogMSHLoad) HPL_Info("System", "  Vtx %d: %d %d %d", i, arrayType, pVtxBuff->GetElementProgramVarIndex(arrayType), lElementNum);

					void *pData = GetVertexBufferWithFormat(pVtxBuff, arrayType, elementFormat);
					AddBinaryBufferDataWithFormat(&binBuff, pData, (size_t)(lVtxNum * lElementNum), elementFormat);
				}
			}

			////////////////////////////
			//Add Indices
			{
				int lIdxNum =  pVtxBuff->GetIndexNum();

				if(gbLogMSHLoad) HPL_Info("System", "Indices: %d", lIdxNum);

				binBuff.AddInt32(lIdxNum);
				binBuff.AddInt32Array((int*)pVtxBuff->GetIndices(), lIdxNum);
			}
		}

		
		////////////////////////////
		// Animations
		{
			binBuff.AddInt32(apMesh->GetAnimationNum());
			if(gbLogMSHLoad) HPL_Info("System", " Animation num: %d",apMesh->GetAnimationNum());

            for(int i=0; i<apMesh->GetAnimationNum(); ++i)
			{
				AddAnimation(apMesh->GetAnimation(i), &binBuff);
			}
		}
		
		////////////////////////////
		// Save data
		bool bRet = binBuff.Save();
		if(bRet==false) 	HPL_Error("System", false, "Couldn't save mesh to '%s'", cString::To8Char(asFile).c_str());
		
		return bRet;
	}
	
	//-----------------------------------------------------------------------

	cAnimation* cMeshLoaderMSH::LoadAnimation(const tWString& asFile)
	{
		if(gbLogMSHLoad) HPL_Info("System", "------ Loading Anim ---------");
		/////////////////////////////////////////////////
		// Load file
		cBinaryBuffer binBuff(asFile);
		if(binBuff.Load()==false)
		{
			HPL_Error("System", false, "Could not load file '%s' in MSH loader.", cString::To8Char(asFile).c_str());
			return NULL;
		}

		/////////////////////////////////////////////////
		// Header
		int lMagicNum = binBuff.GetInt32();
		int lVersion = binBuff.GetInt32();

		//Check magic number
		if(lMagicNum != MSH_FORMAT_MAGIC_NUMBER)
		{
			HPL_Error("System", false, "File '%s' does not have right MSH magic number! Invalid header!", cString::To8Char(asFile).c_str());
			return NULL;
		}

		//Check so file has he right version
		if(lVersion != MSH_FORMAT_VERSION && lVersion != MSH_ANIM_FORMAT_VERSION_HPL3 &&
		   lVersion != MSH_ANIM_FORMAT_VERSION_HPL3_BOUNDS)
		{
			HPL_Warning("System", false, "File '%s' does not have right MSH version!", cString::To8Char(asFile).c_str());
			return NULL;
		}

		/////////////////////////////////////////////////
		// Animation
		cAnimation *pAnimation = GetAnimation(&binBuff, asFile, lVersion);
		
		return pAnimation;
	}
	
	//-----------------------------------------------------------------------

	bool cMeshLoaderMSH::SaveAnimation(cAnimation* apAnimation, const tWString& asFile)
	{
		cBinaryBuffer binBuff(asFile);

		if(gbLogMSHLoad) HPL_Info("System", "------ Saving ---------");

		////////////////////////////////////////
		// Header
		binBuff.AddInt32(MSH_FORMAT_MAGIC_NUMBER);
		binBuff.AddInt32(MSH_FORMAT_VERSION);

		////////////////////////////////////////
		// Animation
        AddAnimation(apAnimation, &binBuff);

		////////////////////////////
		// Save data
		bool bRet = binBuff.Save();
		if(bRet==false) 	HPL_Error("System", false, "Couldn't save animation to '%s'", asFile.c_str());

		return bRet;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cMeshLoaderMSH::AddAnimation(cAnimation *apAnimation, cBinaryBuffer* apBuffer)
	{
		////////////////////////
		// General properties
		apBuffer->AddString(apAnimation->GetName());
		apBuffer->AddFloat32(apAnimation->GetLength());
		apBuffer->AddInt32(apAnimation->GetTrackNum());

		if(gbLogMSHLoad) HPL_Info("System", " Animation %s: %f %d", apAnimation->GetName().c_str(), apAnimation->GetLength(), apAnimation->GetTrackNum());

		////////////////////////
		// Tracks
        for(int track=0;track<apAnimation->GetTrackNum(); ++track)
		{
			cAnimationTrack *pTrack = apAnimation->GetTrack(track);

			/////////////////////////
			// General Properties
            apBuffer->AddString(pTrack->GetName());
			apBuffer->AddShort16(pTrack->GetTransformFlags());
			apBuffer->AddInt32(pTrack->GetKeyFrameNum());

			if(gbLogMSHLoad) HPL_Info("System", "  Track %d %s: %d %d", track, pTrack->GetName().c_str(), pTrack->GetTransformFlags(), pTrack->GetKeyFrameNum());

			/////////////////////////
			// Key Frames
			for(int frame=0; frame<pTrack->GetKeyFrameNum(); ++frame)
			{
				cKeyFrame *pFrame = pTrack->GetKeyFrame(frame);

				//if(gbLogMSHLoad) Log("   Frame%d (%s) (%s, %f) %f\n",	frame, pFrame->trans.ToString().c_str(), 
				//														pFrame->rotation.v.ToString().c_str(), pFrame->rotation.w, pFrame->time);

                apBuffer->AddFloat32(pFrame->time);
				apBuffer->AddVector3f(pFrame->trans);
				apBuffer->AddQuaternion(pFrame->rotation);
			}
		}
	}
	
	//-----------------------------------------------------------------------

	cAnimation* cMeshLoaderMSH::GetAnimation(cBinaryBuffer* apBuffer, const tWString &asFullPath, int alVersion)
	{
		/////////////////////////
		// General Properties
		tString sAnimName;
		apBuffer->GetString(&sAnimName);
		float fLength = apBuffer->GetFloat32();
		int lTrackNum = apBuffer->GetInt32();
		// SOMA's animated skeleton bounds, stored after the tracks (see the
		// header). Nothing here uses them; they are skipped below.
		const int lBoundsNum = alVersion == MSH_ANIM_FORMAT_VERSION_HPL3_BOUNDS ? apBuffer->GetInt32() : 0;
		
		cAnimation *pAnimation = hplNew(cAnimation, (cString::To8Char(asFullPath), asFullPath, cString::GetFileName(cString::To8Char(asFullPath))));
		// Single-pose exports can carry the exporter's negative time sentinel.
		// Keep a positive interval for looping, fades and relative time queries.
		if (alVersion != MSH_FORMAT_VERSION && !(fLength > 0))
			fLength = 1.0f / 24.0f;
		pAnimation->SetLength(fLength);

		if(gbLogMSHLoad) HPL_Info("System", " Animation %s: %f %d", pAnimation->GetName().c_str(), pAnimation->GetLength(), lTrackNum);

		////////////////////////
		// Tracks
		pAnimation->ReserveTrackNum(lTrackNum);
		for(int track=0;track<lTrackNum; ++track)
		{
			/////////////////////////
			// General Properties
			tString sTrackName;
			apBuffer->GetString(&sTrackName);
			tAnimTransformFlag transFlag = apBuffer->GetShort16();
			int lFrameNum = apBuffer->GetInt32();

			cAnimationTrack *pTrack = pAnimation->CreateTrack(sTrackName,transFlag);
			
			if(gbLogMSHLoad) HPL_Info("System", "  Track %d %s: %d %d", track, pTrack->GetName().c_str(), pTrack->GetTransformFlags(), lFrameNum);

			/////////////////////////
			// Key Frames
			// Room for as many as the rest of the file can hold, should the count be broken.
			const size_t lMaxFrames = (apBuffer->GetSize() - apBuffer->GetPos()) / (sizeof(float) * 8);
			if(lFrameNum > 0) pTrack->ReserveKeyFrames(std::min((size_t)lFrameNum, lMaxFrames));
			for(int frame=0; frame<lFrameNum; ++frame)
			{
				cKeyFrame *pFrame = pTrack->CreateKeyFrame(apBuffer->GetFloat32());

				apBuffer->GetVector3f(&pFrame->trans);
				apBuffer->GetQuaternion(&pFrame->rotation);
				
				//if(gbLogMSHLoad) Log("   Frame%d (%s) (%s, %f) %f\n",	frame, pFrame->trans.ToString().c_str(), 
				//														pFrame->rotation.v.ToString().c_str(), pFrame->rotation.w, pFrame->time);

			}
		}

		if(lBoundsNum > 0)
			apBuffer->AddPos((size_t)lBoundsNum * (sizeof(float) * 7)); // time, min xyz, max xyz

		return pAnimation;
	}

	//-----------------------------------------------------------------------
	
	static tString gsLevelTemp = "";
	const char* GetLevelSpaces(int alLevel)
	{
			gsLevelTemp ="";
			for(int i=0; i<alLevel; ++i) gsLevelTemp += " ";
			return gsLevelTemp.c_str();
	}

	//-----------------------------------------------------------------------

	void cMeshLoaderMSH::AddNodeToBuffer(cNode3D *apNode, cBinaryBuffer* apBuffer, int alLevel)
	{
		apBuffer->AddString(apNode->GetName());
		apBuffer->AddMatrixf(apNode->GetLocalMatrix());
		apBuffer->AddInt32(apNode->GetCustomFlags());
		
		apBuffer->AddInt32((int)apNode->GetChildList()->size());
		
		if(gbLogMSHLoad) HPL_Info("System", "%s Node '%s' %d %d (%s)",	GetLevelSpaces(alLevel), apNode->GetName().c_str(),apNode->GetCustomFlags(), 
															apNode->GetChildList()->size(), apNode->GetLocalMatrix().ToString().c_str());

		for (auto *item : apNode->GetChildren())
		{
			AddNodeToBuffer(item, apBuffer, alLevel+1);
		}
	}

	//-----------------------------------------------------------------------

	void cMeshLoaderMSH::GetNodeFromBuffer(cNode3D *apParentNode, cMesh *apMesh, cBinaryBuffer* apBuffer, int alLevel)
	{
		///////////////////////////////
		// Get properties
		tString sName;
		cMatrixf mtxTransform;

		apBuffer->GetString(&sName);
		apBuffer->GetMatrixf(&mtxTransform);
		int lCustomFlags = apBuffer->GetInt32();
		int lChildNum = apBuffer->GetInt32();

		///////////////////////////////
		// Create node
		cNode3D *pNode = apParentNode->CreateChild(sName);
		apMesh->AddNode(pNode);
		pNode->SetMatrix(mtxTransform);
		pNode->SetCustomFlags(lCustomFlags);

		if(gbLogMSHLoad) HPL_Info("System", "%s Node '%s' %d %d (%s)",	GetLevelSpaces(alLevel), pNode->GetName().c_str(), pNode->GetCustomFlags(), 
															lChildNum, pNode->GetLocalMatrix().ToString().c_str());

		///////////////////////////////
		// Iterate children
		for(int i=0; i<lChildNum; ++i)
		{
			GetNodeFromBuffer(pNode,apMesh, apBuffer, alLevel+1);
		}
	}
	//-----------------------------------------------------------------------

	void cMeshLoaderMSH::AddBoneToBuffer(cBone *apBone, cBinaryBuffer* apBuffer, int alLevel)
	{
		apBuffer->AddString(apBone->GetName());
		apBuffer->AddString(apBone->GetSid());
		apBuffer->AddMatrixf(apBone->GetLocalTransform());
		apBuffer->AddInt32((int)apBone->GetChildList()->size());

		if(gbLogMSHLoad) HPL_Info("System", "%s Bone '%s' '%s' %d (%s)",	GetLevelSpaces(alLevel), apBone->GetName().c_str(), apBone->GetSid().c_str(), 
															apBone->GetChildList()->size(), apBone->GetLocalTransform().ToString().c_str());

		for (auto *item : apBone->GetChildren())
		{
			AddBoneToBuffer(item, apBuffer, alLevel+1);
		}
	}
	
	//-----------------------------------------------------------------------

	void cMeshLoaderMSH::GetBoneFromBuffer(cBone *apParentBone, cBinaryBuffer* apBuffer, int alLevel)
	{
		tString sName, sSid;
		cMatrixf mtxTransform;

		apBuffer->GetString(&sName);
		apBuffer->GetString(&sSid);
		apBuffer->GetMatrixf(&mtxTransform);
		int lChildNum = apBuffer->GetInt32();

		cBone *pBone = apParentBone->CreateChildBone(sName, sSid);
		pBone->SetTransform(mtxTransform);
		
		if(gbLogMSHLoad) HPL_Info("System", "%s Bone '%s' '%s' %d (%s)",	GetLevelSpaces(alLevel), pBone->GetName().c_str(), pBone->GetSid().c_str(), 
															lChildNum, pBone->GetLocalTransform().ToString().c_str());

        for(int i=0; i<lChildNum; ++i)
		{
			GetBoneFromBuffer(pBone, apBuffer, alLevel+1);
		}
	}

	//-----------------------------------------------------------------------

	void* cMeshLoaderMSH::GetVertexBufferWithFormat(cVertexBuffer *apVtxBuffer, eVertexBufferElement aElement, eVertexBufferElementFormat aFormat)
	{
		switch(aFormat)
		{
		case eVertexBufferElementFormat_Int:		return (void*)apVtxBuffer->GetIntArray(aElement);
		case eVertexBufferElementFormat_Float:		return (void*)apVtxBuffer->GetFloatArray(aElement);
		case eVertexBufferElementFormat_Byte:		return (void*)apVtxBuffer->GetByteArray(aElement);
		}
		
		HPL_Error("System", false, "Vertex buffer has incorrect format when getting vertexbuffer data during loading of MSH file!");
		return NULL;
	}

	//-----------------------------------------------------------------------
	
	void cMeshLoaderMSH::AddBinaryBufferDataWithFormat(cBinaryBuffer* apBuffer, void *apSrcData, size_t alSize, eVertexBufferElementFormat aFormat)
	{
		switch(aFormat)
		{
		case eVertexBufferElementFormat_Int:
			apBuffer->AddInt32Array((int*)apSrcData, alSize);
			break;
		case eVertexBufferElementFormat_Float:
			apBuffer->AddFloat32Array((float*)apSrcData, alSize);
			break;
		case eVertexBufferElementFormat_Byte:		
			apBuffer->AddCharArray((char*)apSrcData, alSize);
			break;
		default:
			HPL_Error("System", false, "Vertex buffer has incorrect format when adding binary data during loading of MSH file!");
			break;
		}
	}
	
	//-----------------------------------------------------------------------

	void cMeshLoaderMSH::GetBinaryBufferDataWithFormat(cBinaryBuffer* apBuffer, void *apDestData, size_t alSize, eVertexBufferElementFormat aFormat)
	{
		switch(aFormat)
		{
		case eVertexBufferElementFormat_Int:
			apBuffer->GetInt32Array((int*)apDestData, alSize);
			break;
		case eVertexBufferElementFormat_Float:
			apBuffer->GetFloat32Array((float*)apDestData, alSize);
			break;
		case eVertexBufferElementFormat_Byte:		
			apBuffer->GetCharArray((char*)apDestData, alSize);
			break;
		default:
			HPL_Error("System", false, "Vertex buffer has incorrect format when getting binary data during loading of MSH file!");
			break;
		}
	}

	//-----------------------------------------------------------------------


}
