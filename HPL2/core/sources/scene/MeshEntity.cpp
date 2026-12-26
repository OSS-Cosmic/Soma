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

#include "scene/ParticleSystem.h"
#include "scene/MeshEntity.h"
#include "system/Trace.h"

#include <algorithm>
#include <cmath>

#include <tracy/Tracy.hpp>

#include "resources/Resources.h"
#include "resources/MaterialManager.h"
#include "resources/MeshManager.h"
#include "resources/AnimationManager.h"
#include "graphics/VertexBuffer.h"
#include "graphics/Graphics.h"
#include "graphics/Material.h"
#include "graphics/Mesh.h"
#include "graphics/SubMesh.h"

#include "resources/MeshLoaderHandler.h"
#include "resources/FileSearcher.h"

#include "graphics/Animation.h"
#include "graphics/AnimationTrack.h"
#include "graphics/Skeleton.h"
#include "graphics/Bone.h"
#include "graphics/BoneState.h"

#include "scene/AnimationState.h"
#include "scene/NodeState.h"
#include "scene/Scene.h"
#include "scene/World.h"
#include "scene/SoundEntity.h"

#include "physics/PhysicsBody.h"
#include "physics/PhysicsWorld.h"

#include "math/Math.h"

#include "engine/Engine.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "impl/ScriptChildIterator.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cMeshEntity::cMeshEntity(const tString asName,cMesh* apMesh, cMaterialManager* apMaterialManager,
							cMeshManager* apMeshManager, cAnimationManager *apAnimationManager) : 
							iEntity3D(asName)
	{
		mpMaterialManager = apMaterialManager;
		mpMeshManager = apMeshManager;
		mpAnimationManager = apAnimationManager;

		mpWorld = NULL;

		mpCallback = NULL;

		mpMesh = apMesh;

		mpBoneStateRoot = NULL;
		
		mpBody=NULL;

		mbApplyTransformToBV = false;

		mbIsVisible = true;
		mfIlluminationAmount = 1.0f;
		mfCoverageAmount = 1.0f;
		mlRenderFlags =0;

		mlInvWorldMatrixTransformCount = -1;
		mlBoneMatricesTransformCount = -1;

		mbBoneMatricesNeedUpdate = true;

		mbStatic = false;
		mbUpdateBonesWhenCulled = false;

		mbSkeletonPhysics = false;
		mfSkeletonPhysicsWeight = 1.0f;
		mbSkeletonPhysicsFading = false;
		mfSkeletonPhysicsFadeSpeed = 1.0f;
		
		mbSkeletonPhysicsSleeping = false;
		mbSkeletonPhysicsCanSleep = true;
		
		mbSkeletonColliders = false;

		mbNormalizeAnimationWeights = true;

		mbUpdatedBones = false;
		mbHasUpdatedAnimation = true;

		////////////////////////////////////////////////
		//Create sub entities
		for(int i=0;i<mpMesh->GetSubMeshNum();i++)
		{
			cSubMesh *pSubMesh = mpMesh->GetSubMesh(i);
			cSubMeshEntity* pSub = hplNew( cSubMeshEntity, (asName + "_" + pSubMesh->GetName(),this,pSubMesh,mpMaterialManager) );

			mvSubMeshes.push_back(pSub);
			pSub->mlEmitterSlot = (uint32_t)mvSubMeshes.size();
			m_mapSubMeshes.insert(tSubMeshEntityMap::value_type(mpMesh->GetSubMesh(i)->GetName(), pSub));
			
			cVertexBuffer *pVtxBuffer = mpMesh->GetSubMesh(i)->GetVertexBuffer();

			//A vertex buffer without a position stream would assert in GetVertexNum().
			//Warn and skip its bounding-volume contribution; the render path already
			//tolerates position-less buffers (the renderer skips the draw).
			if(pVtxBuffer==NULL || (pVtxBuffer->GetVertexElementFlags() & eVertexElementFlag_Position)==0)
			{
				HPL_Warning("Scene", false, "Mesh entity '%s' submesh '%s' has no position vertex stream — skipping geometry", asName.c_str(), pSubMesh->GetName().c_str());
				continue;
			}

			pSub->mBoundingVolume.AddArrayPoints(pVtxBuffer->GetFloatArray(eVertexBufferElement_Position), pVtxBuffer->GetVertexNum());
			pSub->mBoundingVolume.CreateFromPoints(pVtxBuffer->GetElementNum(eVertexBufferElement_Position));
		}
				
		////////////////////////////////////////////////
		//Create animation states from mesh.
		mvAnimationStates.reserve( mpMesh->GetAnimationNum());
		for(int i=0; i<  mpMesh->GetAnimationNum(); i++)
		{
			cAnimation* pAnimation = mpMesh->GetAnimation(i);
			
			cAnimationState* pAnimState = hplNew( cAnimationState, (pAnimation,pAnimation->GetName(),NULL) );

			mvAnimationStates.push_back(pAnimState);

			tAnimationStateIndexMap::value_type value(pAnimState->GetName(), (int)mvAnimationStates.size()-1);
			m_mapAnimationStateIndices.insert(value);
		}

		
		////////////////////////////////////////////////
		// Create Skeleton
		if(mpMesh->GetSkeleton())
		{
			//Use bones in skeleton to create nodes
			cSkeleton *pSkeleton = mpMesh->GetSkeleton();

			//Create the root node and attach all node without parents to this.
			mpBoneStateRoot = hplNew( cNode3D, ("BoneStateRoot",false) );
				
			//Create the root callback
			AddNodeChild(mpBoneStateRoot);
			
			//Reserve space for bones to be added
			mvBoneStates.reserve(pSkeleton->GetBoneNum());
            
			//////////////////////////////////
			//Fill the state array with the bones so
			//that each state has the same index as the bones.
			for(int i=0; i< pSkeleton->GetBoneNum(); i++)
			{
				cBone* pBone = pSkeleton->GetBoneByIndex(i);

				cBoneState *pState = hplNew( cBoneState,(pBone->GetName(), false) );
				pState->SetMatrix(pBone->GetLocalTransform());

				//Add bone to array and add it's index to the map.
				mvBoneStates.push_back(pState);
				m_mapBoneStateIndices.insert(tBoneIdxNameMap::value_type(pState->GetName(),i));
			}

			//////////////////////////////////
			//Set parents and children of the nodes in the array
			for(int i=0; i< (int)mvBoneStates.size();i++)
			{
				cNode3D* pState = mvBoneStates[i];
				cBone* pBone = pSkeleton->GetBoneByIndex(i);

				//Set the parent if there is one
				//TODO: Perhaps this should be removed.
				if(pBone->GetParent())
				{
					cNode3D *pParentState = GetBoneStateFromName(pBone->GetParent()->GetName());
					if(pParentState)
						pState->SetParent(pParentState);
					else
						pState->SetParent(mpBoneStateRoot);
				}
				else
				{
					pState->SetParent(mpBoneStateRoot);
				}
			}

			//Create an array to fill with bone matrices
			mvBoneMatrices.resize(pSkeleton->GetBoneNum());

			//////////////////////////////////
			//Reset all bones states
			for(size_t i=0;i < mvBoneStates.size(); i++)
			{
				cNode3D *pState = mvBoneStates[i];
				cBone* pBone = mpMesh->GetSkeleton()->GetBoneByIndex((int)i);

				pState->SetMatrix(pBone->GetLocalTransform());
			}

			//////////////////////////////////
			//Create temp bone nodes
			mvTempBoneStates.resize(mvBoneStates.size());
			for(size_t i=0;i < mvTempBoneStates.size(); i++)
			{
				mvTempBoneStates[i] = hplNew( cBoneState,(mvBoneStates[i]->GetName(),false));
			}

			//////////////////////////////////
			//Iterate and attach the sub meshes
			for(size_t i=0; i< mvSubMeshes.size(); ++i)
			{
				cSubMeshEntity *pSubEnt = mvSubMeshes[i];

				AddChild(pSubEnt);
			}

		}
		////////////////////////////////////////////////
		// No skeleton but animations. Create nodes and attach submeshes to them.
		else if(mvAnimationStates.empty()==false)
		{
			CreateNodes();	
		}
		////////////////////////////////////////////////
		// No skeleton or animation. Attach sub meshes directly!
		else
		{
			//Iterate and attach the sub meshes
			for(size_t i=0; i< mvSubMeshes.size(); ++i)
			{
				cSubMesh *pSubMesh = mpMesh->GetSubMesh((int)i);
				cSubMeshEntity *pSubEnt = mvSubMeshes[i];
				
				//If the mesh has nodes, search for right one and set matrix of submesh to it
				if(mpMesh->GetNodeNum() >0)
				{
					cNode3D* pNode = mpMesh->GetNodeByName(pSubMesh->GetName());
					if(pNode)
						pSubEnt->SetMatrix(pNode->GetWorldMatrix());
					else
						HPL_Error("Scene", false, "Cannot find node '%s' in mesh '%s'",pSubMesh->GetName().c_str(), mpMesh->GetName().c_str());
				}
				//Attach the submesh
				AddChild(pSubEnt);
			}
		}
	}

	//-----------------------------------------------------------------------

	cMeshEntity::~cMeshEntity()
	{
		if(!m_gpuBones.isEmpty())
			Interface<cGraphics>::Get()->graphicsDefer.push(m_gpuBones);

		for(int i=0;i<(int)mvSubMeshes.size();i++)
		{
			cSubMeshEntity *pSub = mvSubMeshes[i];

			//Remove from parent
			iEntity3D *pParent = pSub->GetEntityParent();
			if(pParent) pParent->RemoveChild(pSub);

			hplDelete(pSub);
		}

		if(mpBoneStateRoot)
		{
			//RemoveNodeChild(mpBoneStateRoot);
			hplDelete(mpBoneStateRoot);
		}
		
		mpMeshManager->Destroy(mpMesh);
		
		STLDeleteAll(mvNodeStates);
		STLDeleteAll(mvBoneStates);
		
		STLDeleteAll(mvTempBoneStates);

		STLDeleteAll(mvAnimationStates);
	}

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	
	//-----------------------------------------------------------------------
	
	//This functions sets the matrices of the bones according the matrices of
	//the body that is attached to each bone.
	//To get max speed all this is done recursivly from the root and then down.
	//To use function, iterate notes of root bone and call this function for each.
	void cMeshEntity::SetBoneMatrixFromBodyRec(const cMatrixf& a_mtxParentWorld,cBoneState *apBoneState)
	{
		iPhysicsBody *pBody = apBoneState->GetBody();
		
		if(pBody)
		{
			cMatrixf mtxBoneWorld = cMath::MatrixMul(pBody->GetWorldMatrix(),apBoneState->GetInvBodyMatrix());
			cMatrixf mtxParentInv = cMath::MatrixInverse(a_mtxParentWorld);

			apBoneState->SetMatrix(cMath::MatrixMul(mtxParentInv,mtxBoneWorld),false);

			for (auto *child : apBoneState->GetChildren())
			{
				auto *pBoneState = static_cast<cBoneState *>(child);
				SetBoneMatrixFromBodyRec(mtxBoneWorld, pBoneState);
			}
		}
		else
		{
			apBoneState->UpdateWorldTransform();
			const cMatrixf &mtxBoneWorld = apBoneState->GetWorldMatrix();
			
			for (auto *child : apBoneState->GetChildren())
			{
				auto *pBoneState = static_cast<cBoneState *>(child);

				SetBoneMatrixFromBodyRec(mtxBoneWorld, pBoneState);
			}
		}
	}

	//-----------------------------------------------------------------------
	

	/**
	 * This function will make less work be made in UpdateMatrix(...), else that might demand alot!
	 */
	void cMeshEntity::UpdateNodeMatrixRec(cNode3D *apNode)
	{
		if(apNode->IsActive())
		{
			apNode->UpdateMatrix(false);
		}

		apNode->ApplyPreAnimTransform(false);
		apNode->ApplyPostAnimTransform(false);
		

		//Should not be needed at all:
		//apNode->UpdateWorldTransform();
		//const cMatrixf& mtxWorld = apNode->GetWorldMatrix();

		for (cNode3D *pChildNode : apNode->GetChildren())
		{
			UpdateNodeMatrixRec(pChildNode);
		}
	}
	
	//-----------------------------------------------------------------------
	
	void cMeshEntity::UpdateLogic(float afTimeStep)
	{	
		if(mbStatic) return; //No update on static models

		if(mpActorAnimController) mpActorAnimController->Update(afTimeStep);

		/////////////////////////////////////////////
		//Update the skeleton physics fade
		if(mbSkeletonPhysicsFading && mbSkeletonPhysics)
		{
			mfSkeletonPhysicsWeight -= afTimeStep * mfSkeletonPhysicsFadeSpeed;
			if(mfSkeletonPhysicsWeight <= 0)
			{
				mbSkeletonPhysicsFading = false;
				mfSkeletonPhysicsWeight = 1.0f;
				SetSkeletonPhysicsActive(false);
			}
		}
		
		/////////////////////////////////////////////
		//Check if all bodies connected to the skeleton is at rest,
		//If so we can skip skinning the body and simply just use the mesh as is.
		//Without this a resting ragdoll is re-skinned and re-uploaded every frame,
		//which also forces a BLAS rebuild per submesh on the ray traced backend.
		mbSkeletonPhysicsSleeping = false;
		if(mbSkeletonPhysics && mfSkeletonPhysicsWeight==1.0f && mbSkeletonPhysicsCanSleep)
		{
			bool bEnabled = false;
			bool bHasBody = false;
			for(int bone =0; bone< GetBoneStateNum(); ++bone)
			{
				cBoneState *pState = GetBoneState(bone);
				iPhysicsBody *pBody = pState->GetBody();
				
				if(pBody)
				{
					bHasBody = true;
					if(pBody->GetEnabled()){
						bEnabled = true;
						break;
					}
				}
			}
			if(bHasBody && bEnabled == false){
				mbSkeletonPhysicsSleeping = true;
			}
		}
		/////////////////////////////////////////////
		//Update animations and skeleton physics
		if(mvAnimationStates.empty()==false || mbSkeletonPhysics)
		{
			////////////////////////
			//Check if it is animated
			bool bAnimationActive = false;
			for(size_t i=0; i< mvAnimationStates.size(); i++)
			{
				if(mvAnimationStates[i]->IsActive()){
					bAnimationActive = true;
					break;
				}
			}

			//////////////////////////////////////
			// SKELETON
			if(mpMesh->GetSkeleton())
			{
				//If transform needs to be updated.
				bool bUpdateTransform = false;

				//////////
				//Reset all bones states
				if(	bAnimationActive || mbUpdatedBones == false ||
					(mbSkeletonPhysics && !mbSkeletonPhysicsSleeping))
				{
					for(size_t i=0;i < mvBoneStates.size(); i++)
					{
						cNode3D *pState = mvBoneStates[i];

						//Animation tracks are relative to the skeleton, never to the instance pose
						//(retail UpdateAnimation, 0xe49a95).
						const cMatrixf& mtxRest = bAnimationActive ?
							mpMesh->GetSkeleton()->GetBoneByIndex((int)i)->GetLocalTransform() : GetBoneRestLocal((int)i);

						if(pState->IsActive())
						{
							pState->SetMatrix(mtxRest,false);
						}
						
						//can optimize this by doing it in the order of the tree
						//and using recursive. (should be enough as is...)
						if(mbSkeletonPhysics && mfSkeletonPhysicsWeight!=1.0f)
						{
							mvTempBoneStates[i]->SetMatrix(mtxRest,false);
						}
					}

					bUpdateTransform = true;
				}

				///////////////////////////
				// Update skeleton physics
				if(	mbSkeletonPhysics && (!mbSkeletonPhysicsSleeping || mbUpdatedBones==false))
				{
					mbUpdatedBones = true;
					for (auto *child : mpBoneStateRoot->GetChildren())
					{
						auto *pBoneState = static_cast<cBoneState *>(child);
	                    
						SetBoneMatrixFromBodyRec(mpBoneStateRoot->GetWorldMatrix(),pBoneState);
					}
					
					//Interpolate matrices
					if(mfSkeletonPhysicsWeight!=1.0f)
					{	
						for(size_t i=0;i < mvBoneStates.size(); i++)
						{
							cMatrixf mtxMixLocal = cMath::MatrixSlerp(	mfSkeletonPhysicsWeight,
																		mvTempBoneStates[i]->GetLocalMatrix(),
																		mvBoneStates[i]->GetLocalMatrix(),
																		true);
							
							mvBoneStates[i]->SetMatrix(mtxMixLocal, false);
						}
					}
				}

				//////////////////////////////////
				//An active state that can't blend is applied solo.
				cAnimationState *pSoloState = NULL;
				for(size_t i=0; i< mvAnimationStates.size(); i++)
				{
					cAnimationState *pAnimState = mvAnimationStates[i];
					if(pAnimState->CanBlend()==false && pAnimState->IsActive()) pSoloState = pAnimState;
				}

				//////////////////////////////////
				//Go through all active animations, layer by layer, and update the bones
				CollectActiveAnimations();
				float fAnimationWeightMul = 1.0f;
				for(size_t state=0; state< mvActiveAnimations.size(); state++)
				{
					cAnimationState *pAnimState = mvActiveAnimations[state];

					if(state==0 || pAnimState->GetLayer() != mvActiveAnimations[state-1]->GetLayer())
					{
						//The previous layer is done, end its blend.
						if(state > 0) for(cBoneState *pBone : mvBoneStates) pBone->NormalizeRotation();

						//Get the weight mul (in case weights are normalized!)
						fAnimationWeightMul = pSoloState ? 1.0f : GetAnimationWeightMul(pAnimState->GetLayer());
					}

					if(pSoloState == NULL || pSoloState == pAnimState)
					{
						cAnimation *pAnim = pAnimState->GetAnimation();

						/////////////////////////////////////
						//Go through all tracks in animation and apply to nodes
						for(int i=0; i<pAnim->GetTrackNum(); i++)
						{
							cAnimationTrack *pTrack = pAnim->GetTrack(i);
							
							///////////////////////////////////
							//If index not yet set, get it!
							if(pTrack->GetNodeIndex()==-1)
							{
								int lBoneIdx = mpMesh->GetSkeleton()->GetBoneIndexByName(pTrack->GetName());
								if(lBoneIdx==-1)
								{
									// XXX: This line is commented to avoid log clutter 
									//Error("Track '%s' in '%s' does not have a corresponding bone! Skeleton bone name mismatch?\n", pTrack->GetName().c_str(), mpMesh->GetName().c_str());
									pTrack->SetNodeIndex(-2);
								}
								else
									pTrack->SetNodeIndex(lBoneIdx);
							}
							
							cNode3D* pState = GetBoneState(pTrack->GetNodeIndex());
							
							///////////////////////////////////
							//Apply the animation track to node.
							if(pState && pState->IsActive())
							{
								// Retail: a state fading out under a global space animation keeps
								// its old world transform on the root bones.
								if(pAnimState->HasRootOffset() && pState->GetParent() == mpBoneStateRoot)
									pTrack->ApplyToNodeWithOffset(pState,pAnimState->GetTimePosition(),pAnimState->GetWeight() * fAnimationWeightMul, pAnimState->IsLooping(),
																  pAnimState->GetRootOffsetPos(), pAnimState->GetRootOffsetRot());
								else
									pTrack->ApplyToNode(pState,pAnimState->GetTimePosition(),pAnimState->GetWeight() * fAnimationWeightMul, pAnimState->IsLooping());
							}
						}

						//AMFP advances every state in the event loop instead.
						pAnimState->Update(afTimeStep);
					}
				}
				
				//////////////////////////////////
				//Go through all states and update the matrices (and thereby adding the animations together).
				if(bAnimationActive)
				{
					for (cNode3D *pBoneState : mpBoneStateRoot->GetChildren())
					{
						UpdateNodeMatrixRec(pBoneState);
					}

					//Entities are updated after BV is calculated, as the entity has the rootnode attached to it.
				}

				////////////////////////////
				//Update attached entities
				if(bAnimationActive || mbSkeletonPhysics)
				{
					for(size_t i=0;i < mvBoneStates.size(); i++)
					{
						mvBoneStates[i]->UpdateEntityChildren();
					}
				}
				
				//////////////////////////////////
				//Update the colliders if they are active
				//Note this must be done after all bone states are updated.
				if(mbSkeletonColliders && mbSkeletonPhysics==false)
				{
					for(size_t i=0;i < mvBoneStates.size(); i++)
					{
						cBoneState *pState = mvBoneStates[i];
						iPhysicsBody *pColliderBody = pState->GetColliderBody();

						if(pColliderBody)
						{
							cMatrixf mtxBody = cMath::MatrixMul(pState->GetWorldMatrix(), pState->GetBodyMatrix());
							pColliderBody->SetMatrix(mtxBody);
						}
					}
				}

				/////////////////////////////////////
				//Update the sub entity transform, so that they are updated in the renderable container.
				if(bUpdateTransform)
				{
					for(size_t i=0; i<mvSubMeshes.size(); ++i)
					{
						mvSubMeshes[i]->SetTransformUpdated(true);
					}
				}
				
			}
			//////////////////////////
			// NODES
			else
			{
				//////////////////////////////
				//Animation is being played
				if(bAnimationActive)
				{
					//Reset all state matrices
					for(size_t i=0;i < mvNodeStates.size(); i++)
					{
						cNode3D *pState = mvNodeStates[i];
						if(pState->IsActive()) pState->SetMatrix(cMatrixf::Identity);
					}

					/////////////////////////
					//Go through all active animations, layer by layer, and set the nodes
					CollectActiveAnimations();
					float fAnimationWeightMul = 1.0f;
					for(size_t state=0; state< mvActiveAnimations.size(); state++)
					{
						cAnimationState *pAnimState = mvActiveAnimations[state];

						if(state==0 || pAnimState->GetLayer() != mvActiveAnimations[state-1]->GetLayer())
						{
							//The previous layer is done, end its blend.
							if(state > 0) for(auto *pNode : mvNodeStates) pNode->NormalizeRotation();

							//Get the weight mul (in case weights are normalized!)
							fAnimationWeightMul = GetAnimationWeightMul(pAnimState->GetLayer());
						}

						{
							cAnimation *pAnim = pAnimState->GetAnimation();

							for(int i=0; i<pAnim->GetTrackNum(); i++)
							{
								cAnimationTrack *pTrack = pAnim->GetTrack(i);

								// -1 = not resolved yet, -2 = no matching node
								if(pTrack->GetNodeIndex()==-1)
								{
									int lIdx = GetNodeStateIndex(pTrack->GetName());
									pTrack->SetNodeIndex(lIdx >= 0 ? lIdx : -2);
								}
								if(pTrack->GetNodeIndex()<0)
									continue;

								cNode3D* pNodeState = GetNodeState(pTrack->GetNodeIndex());

								if(pNodeState && pNodeState->IsActive()) 
									pTrack->ApplyToNode(pNodeState,pAnimState->GetTimePosition(),pAnimState->GetWeight() * fAnimationWeightMul);
							}

							//AMFP advances every state in the event loop instead.
							pAnimState->Update(afTimeStep);
						}
					}

					//////////////////////
					//Go through all states and update the matrices (and thereby adding the animations together).
				
					tNode3DListIt nodeIt = mlstNodeChildren.begin();
					for(; nodeIt != mlstNodeChildren.end(); ++nodeIt)
					{
						cNode3D *pNodeState = *nodeIt;

						UpdateNodeMatrixRec(pNodeState);
					}

					mbHasUpdatedAnimation = true;
				}
				//////////////////////////////
				//No animation is played, only do this if an animation has been played.
				else if(mbHasUpdatedAnimation)
				{
					//Reset all state matrices
					for(size_t i=0;i < mvNodeStates.size(); i++)
					{
						cNode3D *pState = mvNodeStates[i];
						cNode3D* pMeshNode = mpMesh->GetNode((int)i);
						if(pState->IsActive()) pState->SetMatrix(pMeshNode->GetLocalMatrix());
					}
					mbHasUpdatedAnimation = false;
				}
			}
			
			//////////////////
			//Call callback
			if(mpCallback )mpCallback->AfterAnimationUpdate(this,afTimeStep);
		}
				
		UpdateProcAnimations(afTimeStep);

		/////////////////////////////////////////
		/// Update Sub Entities
		for(size_t i=0; i<mvSubMeshes.size(); ++i)
		{
			cSubMeshEntity *pSub = mvSubMeshes[i];

			pSub->UpdateLogic(afTimeStep);
		}
		
		/////////////////////////////////////////
		/// Update animation events
		if(mvAnimationStates.empty()==false)
		{
			for(size_t i=0; i< mvAnimationStates.size(); ++i)
			{
				cAnimationState *pState = mvAnimationStates[i];

				if(pState->IsActive()==false || pState->IsPaused()) continue;

				for(int j=0; j < pState->GetEventNum(); ++j)
				{
					cAnimationEvent *pEvent = pState->GetEvent(j);

					if(	pEvent->mfTime >= pState->GetPreviousTimePosition() &&
						pEvent->mfTime < pState->GetTimePosition())
					{
						HandleAnimationEvent(pEvent);
					}
				}
			}
		}

		/////////////////////////////////////////
		/// Final things
		if(mpMesh->GetSkeleton()) mbBoneMatricesNeedUpdate = true;
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::UpdateProcAnimations(float afTimeStep)
	{
		if(mvProcAnimations.empty()) return;

		bool bActive = false;
		for(auto &pAnim : mvProcAnimations) bActive = bActive || pAnim->IsActive();
		if(bActive == false && mbProcAnimationApplied == false) return;

		for(cProcAnimationEntity &entity : mvProcAnimationEntities) entity.Clear();
		for(auto &pAnim : mvProcAnimations) pAnim->Update(afTimeStep, mvProcAnimationEntities);
		// The last animation has stopped: put the sub meshes back once.
		if(bActive == false)
			for(cProcAnimationEntity &entity : mvProcAnimationEntities) entity.mbUpdated = true;
		for(cProcAnimationEntity &entity : mvProcAnimationEntities) entity.ApplyTransformations();
		mbProcAnimationApplied = bActive;
	}

	//-----------------------------------------------------------------------

	cProcAnimation* cMeshEntity::CreateProcAnimation(const tString& asName)
	{
		if(cProcAnimation *pAnim = GetProcAnimationFromName(asName)) return pAnim;
		mvProcAnimations.push_back(std::make_unique<cProcAnimation>(asName));
		return mvProcAnimations.back().get();
	}

	cProcAnimation* cMeshEntity::GetProcAnimation(int alIdx)
	{
		return alIdx >= 0 && alIdx < GetProcAnimationNum() ? mvProcAnimations[alIdx].get() : NULL;
	}

	int cMeshEntity::GetProcAnimationIndex(const tString& asName)
	{
		for(int i=0; i<GetProcAnimationNum(); ++i)
			if(mvProcAnimations[i]->GetName() == asName) return i;
		return -1;
	}

	cProcAnimation* cMeshEntity::GetProcAnimationFromName(const tString& asName)
	{
		return GetProcAnimation(GetProcAnimationIndex(asName));
	}

	int cMeshEntity::GetProcAnimationEntityIndex(const tString& asSubMesh)
	{
		cSubMeshEntity *pSub = GetSubMeshEntityName(asSubMesh);
		if(pSub == NULL) return -1;
		for(size_t i=0; i<mvProcAnimationEntities.size(); ++i)
			if(mvProcAnimationEntities[i].mpSubMesh == pSub) return (int)i;
		mvProcAnimationEntities.emplace_back(pSub);
		return (int)mvProcAnimationEntities.size()-1;
	}

	//-----------------------------------------------------------------------

	static float GetProcAnimationSpeed(float afAnimTime)
	{
		return std::fabs(afAnimTime) > 0.001f ? 1.0f / afAnimTime : 9999.0f;
	}

	void cMeshEntity::ProcPlay(int alIdx, float afAnimTime, bool abLoop, bool abStopPrev)
	{
		cProcAnimation *pAnim = GetProcAnimation(alIdx);
		if(pAnim == NULL)
		{
			HPL_Warning("Scene", false, "Procedural animation %d does not exist in mesh entity '%s'", alIdx, msName.c_str());
			return;
		}
		if(abStopPrev) ProcStop();
		if(mbProcAnimationApplied == false) SetProcAnimationBase();
		pAnim->SetActive(true);
		pAnim->SetTime(afAnimTime > 0 ? 0.0f : 1.0f);
		pAnim->SetLooping(abLoop);
		pAnim->SetSpeed(GetProcAnimationSpeed(afAnimTime));
		pAnim->SetAmount(1);
	}

	void cMeshEntity::ProcPlayName(const tString& asName, float afAnimTime, bool abLoop, bool abStopPrev)
	{
		ProcPlay(GetProcAnimationIndex(asName), afAnimTime, abLoop, abStopPrev);
	}

	void cMeshEntity::ProcPlayFadeTo(int alIdx, float afAnimTime, bool abLoop, float afFadeTime)
	{
		cProcAnimation *pAnim = GetProcAnimation(alIdx);
		if(pAnim == NULL)
		{
			HPL_Warning("Scene", false, "Procedural animation %d does not exist in mesh entity '%s'", alIdx, msName.c_str());
			return;
		}
		if(mbProcAnimationApplied == false) SetProcAnimationBase();
		if(pAnim->IsActive() == false)
		{
			pAnim->SetAmount(0);
			pAnim->SetTime(afAnimTime > 0 ? 0.0f : 1.0f);
		}
		pAnim->SetActive(true);
		pAnim->SetLooping(abLoop);
		pAnim->SetSpeed(GetProcAnimationSpeed(afAnimTime));
		pAnim->FadeAmount(1, afFadeTime);
	}

	void cMeshEntity::ProcPlayFadeToName(const tString& asName, float afAnimTime, bool abLoop, float afFadeTime)
	{
		const int lIdx = GetProcAnimationIndex(asName);
		if(lIdx < 0)
			HPL_Warning("Scene", false, "Procedural animation '%s' does not exist in mesh entity '%s'", asName.c_str(), msName.c_str());
		else
			ProcPlayFadeTo(lIdx, afAnimTime, abLoop, afFadeTime);
	}

	void cMeshEntity::ProcStop()
	{
		for(auto &pAnim : mvProcAnimations) pAnim->SetActive(false);
	}

	// Sub meshes can be attached to bodies after the animations are loaded, so the
	// rest transform is taken when nothing is being animated.
	void cMeshEntity::SetProcAnimationBase()
	{
		for(auto &pAnim : mvProcAnimations) if(pAnim->IsActive()) return;
		for(cProcAnimationEntity &entity : mvProcAnimationEntities) entity.m_mtxBase = entity.mpSubMesh->GetLocalMatrix();
	}

	//-----------------------------------------------------------------------

	cAnimationState* cMeshEntity::AddAnimation(cAnimation *apAnimation,const tString &asName, float afBaseSpeed)
	{
		if(apAnimation == NULL)
		{
			HPL_Error("Scene", false, "Cannot add NULL animation '%s'!", asName.c_str());
			return NULL;
		}

		/////////////////////////////
		// Create nodes. Will only be done once
		CreateNodes();

		/////////////////////////////
		// Create and set up animation state
		cAnimationState* pAnimState = hplNew( cAnimationState, (apAnimation,asName,mpAnimationManager) );
		
		pAnimState->SetBaseSpeed(afBaseSpeed);
		
		mvAnimationStates.push_back(pAnimState);

		tAnimationStateIndexMap::value_type value(pAnimState->GetName(), (int)mvAnimationStates.size()-1);
		m_mapAnimationStateIndices.insert(value);

		return pAnimState;
	}

	void cMeshEntity::ClearAnimations()
	{
		mpActorAnimController.reset(); // Points to the states
		STLDeleteAll(mvAnimationStates);
	}

	//-----------------------------------------------------------------------

	cActorAnimController* cMeshEntity::GetActorAnimController()
	{
		if(mpActorAnimController==nullptr) mpActorAnimController = std::make_unique<cActorAnimController>(this);
		return mpActorAnimController.get();
	}

	//-----------------------------------------------------------------------

	cAnimationState* cMeshEntity::GetAnimationState(int alIndex)
	{
		return mvAnimationStates[alIndex];
	}
	int cMeshEntity::GetAnimationStateIndex(const tString &asName)
	{
		tAnimationStateIndexMapIt it = m_mapAnimationStateIndices.find(asName);
		if(it != m_mapAnimationStateIndices.end())
		{
			return it->second;
		}
		else
		{
			return -1;
		}
	}
	cAnimationState* cMeshEntity::GetAnimationStateFromName(const tString &asName)
	{
		int lIdx = GetAnimationStateIndex(asName);
		if(lIdx >= 0)
		{
			return mvAnimationStates[lIdx];
		}
		else
		{
			return NULL;
		}
	}
	int cMeshEntity::GetAnimationStateNum()
	{
		return (int)mvAnimationStates.size();
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::Play(int alIndex,bool abLoop, bool bStopPrev)
	{
		if(bStopPrev) Stop();
		if(alIndex >= (int)mvAnimationStates.size()) return;
		
		mvAnimationStates[alIndex]->SetActive(true);
		mvAnimationStates[alIndex]->SetTimePosition(0);
		mvAnimationStates[alIndex]->SetLoop(abLoop);
		mvAnimationStates[alIndex]->SetWeight(1);
	}

	void cMeshEntity::PlayName(const tString &asName,bool abLoop, bool bStopPrev)
	{
		int lIdx = GetAnimationStateIndex(asName);
		if(lIdx>=0)
		{
			Play(lIdx,abLoop,bStopPrev);
		}
		else
		{
			HPL_Warning("Scene", false, "Can not find animation '%s' in meshentity '%s'",asName.c_str(),
																	msName.c_str());
		}
	}
	
	//-----------------------------------------------------------------------

	void cMeshEntity::PlayFadeTo(int alIndex,bool abLoop, float afTime)
	{
		const tString& sLayer = mvAnimationStates[alIndex]->GetLayer();

		///////////////////////
		// Fade out previous
		for(size_t i=0; i< mvAnimationStates.size(); i++)
		{
			cAnimationState *pAnim = mvAnimationStates[i];
			if(pAnim->IsActive() && pAnim->GetLayer() == sLayer) pAnim->FadeOut(afTime);
		}

		///////////////////////
		// Fade in new
		cAnimationState *pAnim = mvAnimationStates[alIndex];
		if(pAnim->IsActive()==false)
		{
			pAnim->SetWeight(0);
		}

		pAnim->SetActive(true);
		pAnim->SetTimePosition(0);
		pAnim->SetLoop(abLoop);
		pAnim->FadeIn(afTime);
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::FadeOutCurrent(float afTime)
	{
		for(size_t i=0; i< mvAnimationStates.size(); i++)
		{
			if(mvAnimationStates[i]->IsActive())
			{
				mvAnimationStates[i]->FadeOutSpeed(afTime);
			}
		}
	}

	void cMeshEntity::FadeInCurrent(float afTime, bool abLoop)
	{
		bool bAny = false;

		for(size_t i=0; i< mvAnimationStates.size(); i++)
		{
			if(mvAnimationStates[i]->IsActive())
			{
				mvAnimationStates[i]->FadeInSpeed(afTime);
				mvAnimationStates[i]->SetLoop(abLoop);
				bAny = true;
			}
		}

		if(bAny == false)
		{
			///////////////
			// Play the first animation if none are active
			for(size_t i=0; i< mvAnimationStates.size(); i++)
			{
				mvAnimationStates[i]->SetActive(true);
				mvAnimationStates[i]->SetTimePosition(0);
				mvAnimationStates[i]->SetLoop(abLoop);
				mvAnimationStates[i]->FadeIn(0.0001f);
				mvAnimationStates[i]->FadeInSpeed(afTime);
				mvAnimationStates[i]->SetSpeed(0);
			}
		}
	}
	
	void cMeshEntity::PlayFadeToName(const tString &asName,bool abLoop, float afTime)
	{
		int lIdx = GetAnimationStateIndex(asName);
		if(lIdx>=0)
		{
			PlayFadeTo(lIdx, abLoop, afTime);
		}
		else
		{
			HPL_Warning("Scene", false, "Can not find animation '%s' in mesh entity '%s'",asName.c_str(), msName.c_str());
		}
	}

	//-----------------------------------------------------------------------

	
	void cMeshEntity::Stop()
	{
		for(size_t i=0; i< mvAnimationStates.size(); i++)
		{
			mvAnimationStates[i]->SetActive(false);
			mvAnimationStates[i]->SetTimePosition(0);
		}
	}

	//-----------------------------------------------------------------------

	bool cMeshEntity::AnimationIsOver(const tString &asName)
	{
		int lIdx = GetAnimationStateIndex(asName);
		if(lIdx>=0)
		{
			return mvAnimationStates[lIdx]->IsOver();
		}
		else
		{
			HPL_Warning("Scene", false, "Can not find animation '%s' in mesh entity '%s'",asName.c_str(), msName.c_str());
			return false;
		}
	}
	
	//-----------------------------------------------------------------------

	cBoneState* cMeshEntity::GetBoneState(int alIndex)
	{
		if ( alIndex < 0 || alIndex >= mvBoneStates.size() )
		{
			return NULL;
		}
		return mvBoneStates[alIndex];
	}

	int cMeshEntity::GetBoneStateIndex(const tString &asName)
	{
		tNodeStateIndexMapIt it = m_mapBoneStateIndices.find(asName);
		if(it != m_mapBoneStateIndices.end())
		{
			return it->second;
		}
		else
		{
			return -1;
		}
	}

	int cMeshEntity::GetBoneStateIndexFromPtr(cBoneState* apBoneState)
	{
		for(size_t i=0; i<mvBoneStates.size(); ++i)
		{
			if(apBoneState == mvBoneStates[i]) return (int)i;
		}

		return -1;
	}

	cBoneState* cMeshEntity::GetBoneStateFromName(const tString &asName)
	{
		int lIdx = GetBoneStateIndex(asName);
		if(lIdx >= 0)
		{
			return mvBoneStates[lIdx];
		}
		else
		{
			return NULL;
		}
	}
	//-----------------------------------------------------------------------

	cNode3D* cMeshEntity::AddSocket(const tString& asName, const tString& asAttachedBoneName, const cMatrixf& a_mtxLocalTransform, bool abRescale)
	{
		cBoneState *pBone = GetBoneStateFromName(asAttachedBoneName);
		if(pBone==NULL) return NULL;

		cSocket socket;
		socket.mpNode = std::make_unique<cNode3D>(asName, false);
		socket.mpBone = pBone;
		socket.m_mtxLocal = a_mtxLocalTransform;
		socket.mbRescale = abRescale;
		mvSockets.push_back(std::move(socket));
		return GetSocketFromIndex((int)mvSockets.size()-1);
	}

	cNode3D* cMeshEntity::GetSocket(const tString& asName)
	{
		for(size_t i=0; i<mvSockets.size(); ++i)
			if(mvSockets[i].mpNode->GetName() == asName) return GetSocketFromIndex((int)i);

		if(cBoneState *pBone = GetBoneStateFromName("Socket_" + asName)) return pBone;
		if(cBoneState *pBone = GetBoneStateFromName("socket_" + asName)) return pBone;
		return GetBoneStateFromName(asName);
	}

	cNode3D* cMeshEntity::GetSocketFromIndex(int alIdx)
	{
		if(alIdx < 0 || alIdx >= (int)mvSockets.size()) return NULL;
		cSocket& socket = mvSockets[alIdx];

		cMatrixf mtxWorld = cMath::MatrixMul(socket.mpBone->GetWorldMatrix(), socket.m_mtxLocal);
		if(socket.mbRescale)
		{
			// Only the skeleton's scale goes: what is held follows the size of the mesh entity
			// (the player's hands are drawn at a quarter of their size).
			mtxWorld = cMath::MatrixMul(cMath::MatrixInverse(GetWorldMatrix()), mtxWorld);
			for(int col=0; col<3; ++col)
			{
				const float fLength = std::sqrt(mtxWorld.m[0][col]*mtxWorld.m[0][col] + mtxWorld.m[1][col]*mtxWorld.m[1][col] +
												mtxWorld.m[2][col]*mtxWorld.m[2][col]);
				if(fLength > 0) for(int row=0; row<3; ++row) mtxWorld.m[row][col] /= fLength;
			}
			mtxWorld = cMath::MatrixMul(GetWorldMatrix(), mtxWorld);
		}
		socket.mpNode->SetMatrix(mtxWorld);
		return socket.mpNode.get();
	}

	void cMeshEntity::ClearSockets()
	{
		mvSockets.clear();
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::SetBonePoseLocal(int alIdx, const cMatrixf& a_mtxLocal)
	{
		cSkeleton *pSkeleton = mpMesh->GetSkeleton();
		if(pSkeleton==NULL || alIdx < 0 || alIdx >= (int)mvBoneStates.size()) return;

		if(mvBonePose.empty())
		{
			mvBonePose.resize(mvBoneStates.size());
			for(size_t i=0; i<mvBonePose.size(); ++i)
				mvBonePose[i] = pSkeleton->GetBoneByIndex((int)i)->GetLocalTransform();
		}
		mvBonePose[alIdx] = a_mtxLocal;
		mvBoneStates[alIdx]->SetMatrix(a_mtxLocal);
		mbBoneMatricesNeedUpdate = true;
		for(size_t i=0; i<mvSubMeshes.size(); ++i) mvSubMeshes[i]->SetTransformUpdated(true);
	}

	void cMeshEntity::BakePoseToVertices()
	{
		if(mpMesh->GetSkeleton()==NULL) return;

		mbBoneMatricesNeedUpdate = true;
		UpdateGraphicsForFrame(0);
		for(cSubMeshEntity *pSub : mvSubMeshes) pSub->BakeSkin(mvBoneMatrices);
	}

	const cMatrixf& cMeshEntity::GetBoneRestLocal(int alIdx)
	{
		if(alIdx < (int)mvBonePose.size()) return mvBonePose[alIdx];
		return mpMesh->GetSkeleton()->GetBoneByIndex(alIdx)->GetLocalTransform();
	}

	//-----------------------------------------------------------------------

	int cMeshEntity::GetBoneStateNum()
	{
		return (int)mvBoneStates.size();
	}

	//----------------------------------------------------------------------
	
	void cMeshEntity::SetSkeletonPhysicsActive(bool abX)
	{
		mbSkeletonPhysics = abX;

		ResetGraphicsUpdated();

		mbSkeletonPhysicsFading = false;
		mfSkeletonPhysicsWeight = 1.0f;

		for(int bone =0; bone< GetBoneStateNum(); ++bone)
		{
			cBoneState *pState = GetBoneState(bone);
			iPhysicsBody *pBody = pState->GetBody();
			iPhysicsBody *pColliderBody = pState->GetColliderBody();

			if(pBody)
			{
				pBody->SetActive(abX);
				pBody->Enable();

				if(abX==false)
				{
					pBody->SetLinearVelocity(0);
					pBody->SetAngularVelocity(0);
				}

				if(mbSkeletonColliders)
				{
					pColliderBody->SetActive(!abX);
				}
			}
		}
	}

	bool cMeshEntity::GetSkeletonPhysicsActive()
	{
		return mbSkeletonPhysics;
	}

	//----------------------------------------------------------------------

	void cMeshEntity::FadeSkeletonPhysicsWeight(float afTime)
	{
		if(mbSkeletonPhysics)
		{
			mbSkeletonPhysicsFading = true;
			mfSkeletonPhysicsFadeSpeed = 1.0f / afTime;

			for(int bone =0; bone< GetBoneStateNum(); ++bone)
			{
				cBoneState *pState = GetBoneState(bone);
				iPhysicsBody *pBody = pState->GetBody();
				iPhysicsBody *pColliderBody = pState->GetColliderBody();

				if(pBody) pBody->SetActive(false);
			}
		}
	}

	//----------------------------------------------------------------------


	float cMeshEntity::GetSkeletonPhysicsWeight()
	{
		return mfSkeletonPhysicsWeight;
	}
	void cMeshEntity::SetSkeletonPhysicsWeight(float afX)
	{
		mfSkeletonPhysicsWeight = afX;
	}

	//----------------------------------------------------------------------

	void cMeshEntity::SetSkeletonCollidersActive(bool abX)
	{		
		mbSkeletonColliders = abX;

		//Set active to the correct state.
		for(int bone =0; bone< GetBoneStateNum(); ++bone)
		{
			cBoneState *pState = GetBoneState(bone);
			iPhysicsBody *pColliderBody = pState->GetColliderBody();

			if(pColliderBody)
			{
				if(abX && !mbSkeletonPhysics) pColliderBody->SetActive(true);
				else if(!abX) pColliderBody->SetActive(false);
			}
		}
	}
	bool cMeshEntity::GetSkeletonCollidersActive()
	{
		return mbSkeletonColliders;
	}

	//----------------------------------------------------------------------

	void cMeshEntity::AlignBodiesToSkeleton(bool abCalculateSpeed)
	{
		for(int bone =0; bone< GetBoneStateNum(); ++bone)
		{
			cBoneState *pState = GetBoneState(bone);
			iPhysicsBody *pBody = pState->GetBody();

			if(pBody)
			{
				cMatrixf mtxBody = cMath::MatrixMul(pState->GetWorldMatrix(), pState->GetBodyMatrix());
				pBody->SetMatrix(mtxBody);

				if(abCalculateSpeed)
				{
					//TODO: calculate speed based on the previous frame of the animation.
				}
			}
		}
	}

	//----------------------------------------------------------------------

	cMatrixf cMeshEntity::CalculateTransformFromSkeleton(cVector3f *apPostion,cVector3f *apAngles)
	{
		//Root bone
		cBoneState *pBoneState = static_cast<cBoneState *>(mpBoneStateRoot->GetChildren().front());

		//Get the root bone (should only be one)
		cBone* pBone = GetMesh()->GetSkeleton()->GetRootBone()->GetChildren().front();

		//Rotation and position
		cMatrixf mtxInvBind = pBone->GetInvWorldTransform();
		cMatrixf mtxInvBone = cMath::MatrixInverse(pBoneState->GetWorldMatrix());
		cVector3f vStateForward = mtxInvBone.GetForward();
		cVector3f vBindForward = mtxInvBind.GetForward();

		float fBindYAngle = -cMath::GetAngleFromPoints2D(0,cVector2f(-vBindForward.x,-vBindForward.z));
		float fStateYAngle = -cMath::GetAngleFromPoints2D(0,cVector2f(-vStateForward.x,-vStateForward.z));
		float fYAngle = fStateYAngle - fBindYAngle;

		cMatrixf mtxTransform = cMath::MatrixRotateY(fYAngle);

		cVector3f vRootBoneOffset = pBone->GetLocalTransform().GetTranslation();
		vRootBoneOffset.y =0;
		vRootBoneOffset = cMath::MatrixMul(mtxTransform,vRootBoneOffset);

		mtxTransform.SetTranslation(pBoneState->GetWorldPosition());// - vRootBoneOffset);
		
		if(apPostion) *apPostion = pBoneState->GetWorldPosition();// - vRootBoneOffset;
		if(apAngles) *apAngles = cVector3f(0,fYAngle,0);

		return mtxTransform;
	}

	//----------------------------------------------------------------------

	bool cMeshEntity::CheckColliderShapeCollision(iPhysicsWorld *apWorld,
						iCollideShape *apShape, const cMatrixf &a_mtxShape,
						tVector3fList *apPosList, tIntList *apNumList)
	{
		bool bCollision = false;
		cCollideData collideData;
		collideData.SetMaxSize(1);

		for(size_t i=0; i< mvBoneStates.size(); ++i)
		{
			cBoneState *pState = mvBoneStates[i];
			iPhysicsBody *pBody = pState->GetColliderBody();
			if(pBody==NULL) continue;

			cMatrixf mtxBody = cMath::MatrixMul(pState->GetWorldMatrix(), pState->GetBodyMatrix());
			pBody->SetMatrix(mtxBody);
			
			bool bRet = apWorld->CheckShapeCollision(pBody->GetShape(),
												pBody->GetLocalMatrix(),
												apShape,a_mtxShape,
												collideData,1, false);

			if(bRet)
			{
				bCollision = true;
				if(!apPosList && !apNumList) break;

				if(apPosList) apPosList->push_back(collideData.mvContactPoints[0].mvPoint);
				if(apNumList) apNumList->push_back((int)i);
			}
		}
		
		return bCollision;
	}

	//----------------------------------------------------------------------

	void cMeshEntity::ResetGraphicsUpdated()
	{
		mbBoneMatricesNeedUpdate = true;
		mbUpdatedBones = false;
	}

	//----------------------------------------------------------------------

	cNode3D* cMeshEntity::GetNodeState(int alIndex)
	{
		if(alIndex < 0 || alIndex >= static_cast<int>(mvNodeStates.size()))
			return NULL;
		return mvNodeStates[alIndex];
	}

	int cMeshEntity::GetNodeStateIndex(const tString &asName)
	{
		tNodeStateIndexMapIt it = m_mapNodeStateIndices.find(asName);
		if(it != m_mapNodeStateIndices.end())
		{
			return it->second;
		}
		else
		{
			return -1;
		}
	}

	cNode3D* cMeshEntity::GetNodeStateFromName(const tString &asName)
	{
		int lIdx = GetNodeStateIndex(asName);
		if(lIdx >= 0)
		{
			return mvNodeStates[lIdx];
		}
		else
		{
			return NULL;
		}
	}
	int cMeshEntity::GetNodeStateNum()
	{
		return (int)mvNodeStates.size();
	}

	//-----------------------------------------------------------------------
	
	cSubMeshEntity* cMeshEntity::GetSubMeshEntity(unsigned int alIdx)
	{
		if(alIdx >= mvSubMeshes.size()) return NULL;

		return mvSubMeshes[alIdx];
	}

	cSubMeshEntity* cMeshEntity::GetSubMeshEntityName(const tString &asName)
	{
		tSubMeshEntityMapIt it = m_mapSubMeshes.find(asName);
		if(it == m_mapSubMeshes.end())return NULL;

		return it->second;
	}

	int cMeshEntity::GetSubMeshEntityNum()
	{
		return (int)mvSubMeshes.size();
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::UpdateGraphicsForFrame(float afFrameTime)
	{
		ZoneScopedN("cMeshEntity::UpdateGraphicsForFrame");
		//////////////////////////////////////////
		//Check so update is needed
		if(	mbBoneMatricesNeedUpdate == false &&
			mlBoneMatricesTransformCount == GetTransformUpdateCount())
		{
			return;
		}

		mlBoneMatricesTransformCount = GetTransformUpdateCount();
		mbBoneMatricesNeedUpdate = false;

		///////////////////////////////////
		//Update the bone matrices
		cSkeleton *pSkeleton = mpMesh->GetSkeleton();
		if(pSkeleton)
		{
			if(mlInvWorldMatrixTransformCount != GetTransformUpdateCount())
			{
				mlInvWorldMatrixTransformCount = GetTransformUpdateCount();
				m_mtxInvWorldMatrix = cMath::MatrixInverse(GetWorldMatrix());
			}
			
			// Logic updates can dirty a skeleton without deforming it. Only the
			// final skinning matrices determine whether the GPU needs new vertices.
			bool changed = mlBoneMatricesVersion == 0;
			for(int i=0; i< pSkeleton->GetBoneNum(); i++)
			{
				cBone *pBone = pSkeleton->GetBoneByIndex(i);
				cNode3D* pState = mvBoneStates[i];
				cMatrixf mtxLocal = cMath::MatrixMul(m_mtxInvWorldMatrix,pState->GetWorldMatrix());
				
				const cMatrixf skin = cMath::MatrixMul(mtxLocal, pBone->GetInvWorldTransform());
				if(changed || mvBoneMatrices[i] != skin)
				{
					mvBoneMatrices[i] = skin;
					changed = true;
				}
			}
			if(changed) ++mlBoneMatricesVersion;
		}
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::SetVisible(bool abX)
	{
		if(abX == mbIsVisible) return;

		mbIsVisible = abX;
		for(int i=0;i<(int)mvSubMeshes.size();i++)
		{
			mvSubMeshes[i]->SetVisible(abX);
		}
	}

	//-----------------------------------------------------------------------

	cBoundingVolume* cMeshEntity::GetBoundingVolume()
	{
		///////////////////////////////////////////////
		// Update the BV from bones
		if(mpMesh->GetSkeleton())
		{
			if(mbUpdateBoundingVolume)
			{
				UpdateBVFromSkeleton();
				mbUpdateBoundingVolume = false;
			}
		}
		///////////////////////////////////////////////
		// Update the BV from the sub meshes
		else
		{
			if(mbUpdateBoundingVolume)
			{
				mbUpdateBoundingVolume = false;

				cBoundingVolume *pBV = mvSubMeshes[0]->GetBoundingVolume(); 
				cVector3f vFinalMin = pBV->GetMin();
				cVector3f vFinalMax = pBV->GetMax();

				for(int i=1; i< (int)mvSubMeshes.size(); i++)
				{
					cBoundingVolume *pBV = mvSubMeshes[i]->GetBoundingVolume(); 

					cVector3f vMin = pBV->GetMin();
					cVector3f vMax = pBV->GetMax();

					if(vFinalMin.x > vMin.x)vFinalMin.x = vMin.x;
					if(vFinalMax.x < vMax.x)vFinalMax.x = vMax.x;

					if(vFinalMin.y > vMin.y)vFinalMin.y = vMin.y;
					if(vFinalMax.y < vMax.y)vFinalMax.y = vMax.y;

					if(vFinalMin.z > vMin.z)vFinalMin.z = vMin.z;
					if(vFinalMax.z < vMax.z)vFinalMax.z = vMax.z;
				}

				mBoundingVolume.SetLocalMinMax(vFinalMin,vFinalMax);
			}
		}
	
		//Return the bounding volume.
		return &mBoundingVolume;
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::SetStatic(bool abX)
	{
		if(abX == mbStatic) return;

		mbStatic = abX;
		for(int i=0;i<(int)mvSubMeshes.size();i++)
		{
			mvSubMeshes[i]->SetStatic(abX);
		}
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::SetRenderFlagBit(tRenderableFlag alFlagBit, bool abSet)
	{
		for(int i=0;i<(int)mvSubMeshes.size();i++)
		{
			mvSubMeshes[i]->SetRenderFlagBit(alFlagBit, abSet);
		}
	}

	uint32_t cMeshEntity::GetEmitterOwnerId()
	{
		// Main-thread allocation (entities are created and lit on the main thread).
		static uint32_t sNextEmitterOwnerId = 0;
		if(mlEmitterOwnerId == 0)
		{
			if(++sNextEmitterOwnerId == 0) ++sNextEmitterOwnerId; // never hand out 0
			mlEmitterOwnerId = sNextEmitterOwnerId;
		}
		return mlEmitterOwnerId;
	}

	void cMeshEntity::SetIlluminationAmount(float afX)
	{
		if(mfIlluminationAmount == afX) return;

		mfIlluminationAmount = afX;

		for(int i=0;i<(int)mvSubMeshes.size();i++)
		{
			mvSubMeshes[i]->SetIlluminationAmount(mfIlluminationAmount);
		}
	}

	void cMeshEntity::SetColorMul(const cColor& aX)
	{
		mColorMul = aX;
		for(size_t i=0;i<mvSubMeshes.size();i++) mvSubMeshes[i]->SetColorMul(aX);
	}

	void cMeshEntity::SetIllumColor(const cColor& aX)
	{
		mIllumColor = aX;
		for(size_t i=0;i<mvSubMeshes.size();i++) mvSubMeshes[i]->SetIllumColor(aX);
	}

	void cMeshEntity::SetCoverageAmount(float afX)
	{
		afX = cMath::Clamp(afX, 0.0f, 1.0f);

		if(mfCoverageAmount == afX) return;

		mfCoverageAmount = afX;

		for(int i=0;i<(int)mvSubMeshes.size();i++)
		{
			mvSubMeshes[i]->SetCoverageAmount(mfCoverageAmount);
		}
	}

	
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIAVTE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	void cMeshEntity::CollectActiveAnimations()
	{
		mvActiveAnimations.clear();
		for(cAnimationState *pAnimState : mvAnimationStates)
			if(pAnimState->IsActive()) mvActiveAnimations.push_back(pAnimState);

		std::stable_sort(mvActiveAnimations.begin(), mvActiveAnimations.end(),
						 [](const cAnimationState *apA, const cAnimationState *apB){ return apA->GetLayer() < apB->GetLayer(); });
	}

	//-----------------------------------------------------------------------

	float cMeshEntity::GetAnimationWeightMul(const tString& asLayer)
	{
		// Viseme weights say how open the mouth is, so they are used as they are.
		if(mbNormalizeAnimationWeights==false || asLayer == cAnimationState::kLipsyncLayer) return 1.0f;
		
		float fAnimNum =0;
		float fTotalAnimWeight =0;
		for(size_t i=0; i< mvAnimationStates.size(); i++)
		{
			cAnimationState *pAnimState = mvAnimationStates[i];

			if(pAnimState->IsActive() && pAnimState->GetLayer() == asLayer)
			{
				fAnimNum++;
				fTotalAnimWeight += pAnimState->GetWeight();
			}
		}

		//Calculate the mul
		if(fAnimNum >0 && fTotalAnimWeight >0)
		{
			return 1.0f / fTotalAnimWeight;
		}
		
		return 1.0f;
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::CreateNodes()
	{
		/////////////////////////////////
		//Check so it is okay to add nodes
		if(mvNodeStates.empty() ==false) return;
		if(mpMesh->GetSkeleton()) return;
		if(mpMesh->GetNodeNum()==0) return;
		
		////////////////////////
		//Make sure that the submeshes are not added to t
		for(size_t i=0; i<mvSubMeshes.size(); ++i)
		{
			cSubMeshEntity *pSubEnt = mvSubMeshes[i];

            RemoveChild(pSubEnt);
			pSubEnt->SetMatrix(cMatrixf::Identity);
		}
		

		////////////////////////////////
		// Set up data

		//Reserve size for nodes to be added
		mvNodeStates.reserve(mpMesh->GetNodeNum());
		
		////////////////////////////////
		//Create the nodes and attach sub meshes
		for(int i=0; i< mpMesh->GetNodeNum(); i++)
		{
			cNode3D* pMeshNode = mpMesh->GetNode(i);

			cBoneState *pNode = hplNew( cBoneState, (pMeshNode->GetName(), false) );
			pNode->SetMatrix(pMeshNode->GetLocalMatrix());

			//Add node to array and add it's index to the map.
			mvNodeStates.push_back(pNode);
			m_mapNodeStateIndices.insert(tNodeStateIndexMap::value_type(pNode->GetName(),i));

			//Connect with sub mesh entity
			cSubMeshEntity *pSubEntity = GetSubMeshEntityName(pMeshNode->GetName());
			if(pSubEntity)
			{
				pSubEntity->SetLocalNode(pNode);
			}
		}

		////////////////////////////////
		//Set up hierarchy
		for(int i=0; i< (int)mvNodeStates.size();i++)
		{
			cNode3D* pStateNode = mvNodeStates[i];
			cNode3D* pMeshNode = mpMesh->GetNode(i);

			//Set the parent if there is one
			if(pMeshNode->GetParent())
			{
				cNode3D* pParentNode = GetNodeStateFromName(pMeshNode->GetParent()->GetName());
				if(pParentNode)
				{
					pStateNode->SetParent(pParentNode);
				}
				else 
				{
					AddNodeChild(pStateNode);
				}
			}
			//If not set root node as parent.
			else
			{
				AddNodeChild(pStateNode);
			}

			//Add children if there are any.
			for (cNode3D* pChildNode : pMeshNode->GetChildren())
			{
				pStateNode->AddChild(GetNodeStateFromName(pChildNode->GetName()));
			}
		}

		//Make sure everything gets updated!
		SetTransformUpdated(true);
	}
	
	//-----------------------------------------------------------------------

	void cMeshEntity::HandleAnimationEvent(cAnimationEvent *apEvent)
	{
		if(apEvent->msValue == "") return;

		// Loop sounds and messages belong to the game entity (iLuxProp::UpdateAnimation).
		iEntity3D *pEntity = NULL;
		if(apEvent->mType == eAnimationEventType_PlaySound)
			pEntity = mpWorld->CreateSoundEntity(GetName() + "_AnimEvent",apEvent->msValue,true);
		else if(apEvent->mType == eAnimationEventType_CreateParticle)
			pEntity = mpWorld->CreateParticleSystem(GetName() + "_AnimEvent",apEvent->msValue,cVector3f(0),true);
		if(pEntity==NULL) return;

		pEntity->SetIsSaved(false);
		AttachAnimationEventEntity(apEvent->msDestSocket, pEntity);
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::AttachAnimationEventEntity(const tString& asSocket, iEntity3D *apEntity)
	{
		//Node animated meshes have no skeleton, so no bone state root.
		if(mpBoneStateRoot==NULL)
		{
			apEntity->SetPosition(GetWorldPosition());
			return;
		}

		if(asSocket != "")
		{
			//Socket nodes only move when asked for, so follow the bone instead.
			for(cSocket &socket : mvSockets)
			{
				if(socket.mpNode->GetName() != asSocket) continue;
				apEntity->SetPosition(socket.m_mtxLocal.GetTranslation());
				socket.mpBone->AddEntity(apEntity);
				return;
			}
			if(cNode3D *pBone = GetSocket(asSocket))
			{
				pBone->AddEntity(apEntity);
				return;
			}
			HPL_Warning("Scene", false, "Animation event socket '%s' does not exist in '%s'", asSocket.c_str(), GetName().c_str());
		}

		if(const auto &children = mpBoneStateRoot->GetChildren(); !children.empty())
			children.front()->AddEntity(apEntity);
		else
			apEntity->SetPosition(mBoundingVolume.GetWorldCenter());
	}

	//-----------------------------------------------------------------------
	
	void cMeshEntity::UpdateBVFromSkeleton()
	{
		if(mpMesh->GetSkeleton()==NULL) return;
		
		if(mvBoneStates.empty())
		{
			////////////////////////////////
			//Using vertices

			//Go through all the sub meshes and build BV from vertices.
			for(int i=0;i<GetSubMeshEntityNum();i++)
			{
				cSubMeshEntity* pSub = GetSubMeshEntity(i);

				cVertexBuffer *pVtxBuffer = pSub->GetVertexBuffer();

				//Skip submeshes without a position stream (GetVertexNum would assert).
				if(pVtxBuffer==NULL || (pVtxBuffer->GetVertexElementFlags() & eVertexElementFlag_Position)==0)
					continue;

				mBoundingVolume.AddArrayPoints(pVtxBuffer->GetFloatArray(eVertexBufferElement_Position),
																pVtxBuffer->GetVertexNum());
			}
			if(GetSubMeshEntityNum()>0)
				mBoundingVolume.CreateFromPoints(GetSubMeshEntity(0)->GetVertexBuffer()->GetElementNum(eVertexBufferElement_Position));
		}
		else
		{
			////////////////////////////////
			//Using bones
			cVector3f vMin,vMax;
			GetAABBFromBones(vMin, vMax);
			
			mBoundingVolume.SetTransform(cMatrixf::Identity);
			mBoundingVolume.SetLocalMinMax(vMin, vMax);
		}
	}

	//-----------------------------------------------------------------------

	void cMeshEntity::GetAABBFromBones(cVector3f &avMin, cVector3f &avMax)
	{
		avMin = mvBoneStates[0]->GetWorldPosition();
		avMax = avMin;

		for(size_t i=1; i< mvBoneStates.size(); ++i)
		{
			cBoneState *pState = mvBoneStates[i];
			float fBoundingRadius = mpMesh->GetBoneBoundingRadius((int)i);
			cVector3f vMaxPos = pState->GetWorldPosition() + cVector3f(fBoundingRadius);
			cVector3f vMinPos = pState->GetWorldPosition() - cVector3f(fBoundingRadius);

			if(avMax.x < vMaxPos.x) avMax.x = vMaxPos.x;
			if(avMax.y < vMaxPos.y) avMax.y = vMaxPos.y;
			if(avMax.z < vMaxPos.z) avMax.z = vMaxPos.z;

			if(avMin.x > vMinPos.x) avMin.x = vMinPos.x;
			if(avMin.y > vMinPos.y) avMin.y = vMinPos.y;
			if(avMin.z > vMinPos.z) avMin.z = vMinPos.z;
		}
	}
	
	//-----------------------------------------------------------------------
}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

void cMeshEntity::Reflect(IReflection& context) {
  auto binding = context.Class<cMeshEntity>("cMeshEntity");
  binding.Adapter<&script::GetChildIterator<cMeshEntity>>("cEntity3DIterator@ GetChildIterator()");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cMeshEntity::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cMeshEntity::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cMeshEntity* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cMeshEntity::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cMeshEntity::HasParent>("bool HasParent()");
  binding.Method<&cMeshEntity::IsActive>("bool IsActive() const");
  binding.Method<&cMeshEntity::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cMeshEntity::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cMeshEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cMeshEntity::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cMeshEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cMeshEntity::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cMeshEntity* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cMeshEntity::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cMeshEntity* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cMeshEntity::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cMeshEntity::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cMeshEntity::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cMeshEntity::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cMeshEntity::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cMeshEntity::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cMeshEntity::GetMesh>("cMesh@ GetMesh()");
  binding.Method<&cMeshEntity::SetColorMul>("void SetDiffuseColorMul(const cColor&in aColor)");
  // The port's illumination is a single amount; the game only sets greys.
  binding.Adapter<[](cMeshEntity* self, const cColor& color) {
    self->SetIlluminationAmount(cMath::Max(color.r, cMath::Max(color.g, color.b)));
  }>("void SetIlluminationColor(const cColor&in aColor)");
  binding.Method<&cMeshEntity::GetSubMeshEntity>("cSubMeshEntity@ GetSubMeshEntity(uint alIdx)");
  binding.Method<&cMeshEntity::GetSubMeshEntityName>("cSubMeshEntity@ GetSubMeshEntityName(const tString &in asName)");
  binding.Method<&cMeshEntity::GetSubMeshEntityNum>("int GetSubMeshEntityNum()");
  binding.Method<&cMeshEntity::GetAnimationState>("cAnimationState@ GetAnimationState(int alIndex)");
  binding.Method<&cMeshEntity::GetAnimationStateIndex>("int GetAnimationStateIndex(const tString &in asName)");
  binding.Method<&cMeshEntity::GetAnimationStateFromName>("cAnimationState@ GetAnimationStateFromName(const tString &in asName)");
  binding.Method<&cMeshEntity::GetAnimationStateNum>("int GetAnimationStateNum()");
  binding.Method<&cMeshEntity::Play>("void Play(int alIndex, bool abLoop, bool bStopPrev)");
  binding.Method<&cMeshEntity::PlayName>("void PlayName(const tString &in asName, bool abLoop, bool bStopPrev)");
  binding.Method<&cMeshEntity::Stop>("void Stop()");
  binding.Method<&cMeshEntity::PlayFadeTo>("void PlayFadeTo(int alIndex, bool abLoop, float afTime)");
  binding.Method<&cMeshEntity::PlayFadeToName>("void PlayFadeToName(const tString &in asName, bool abLoop, float afTime)");
  binding.Method<&cMeshEntity::ProcPlay>("void ProcPlay(int alIdx, float afAnimTime, bool abLoop, bool abStopPrev)");
  binding.Method<&cMeshEntity::ProcPlayName>("void ProcPlayName(const tString&in asName, float afAnimTime, bool abLoop, bool abStopPrev)");
  binding.Method<&cMeshEntity::ProcPlayFadeTo>("void ProcPlayFadeTo(int alIndex, float afAnimTime, bool abLoop, float afFadeTime)");
  binding.Method<&cMeshEntity::ProcPlayFadeToName>("void ProcPlayFadeToName(const tString &in asName, float afAnimTime, bool abLoop, float afFadeTime)");
  binding.Method<&cMeshEntity::ProcStop>("void ProcStop()");
  binding.Method<&cMeshEntity::GetProcAnimationNum>("int GetProcAnimationNum()");
  binding.Method<&cMeshEntity::AnimationIsOver>("bool AnimationIsOver(const tString &in asName)");
  binding.Method<&cMeshEntity::GetActorAnimController>("cActorAnimController@ GetActorAnimController()");
  binding.Method<&cMeshEntity::SetNormalizeAnimationWeights>("void SetNormalizeAnimationWeights(bool abX)");
  binding.Method<&cMeshEntity::GetNormalizeAnimationWeights>("bool GetNormalizeAnimationWeights()");
  binding.Method<&cMeshEntity::GetBoneStateRoot>("cNode3D@ GetBoneStateRoot()");
  binding.Method<&cMeshEntity::GetBoneState>("cBoneState@ GetBoneState(int alIndex)");
  binding.Method<&cMeshEntity::GetBoneStateIndex>("int GetBoneStateIndex(const tString &in asName)");
  binding.Method<&cMeshEntity::GetBoneStateIndexFromPtr>("int GetBoneStateIndexFromPtr(cBoneState@ apBoneState)");
  binding.Method<&cMeshEntity::GetBoneStateFromName>("cBoneState@ GetBoneStateFromName(const tString &in asName)");
  binding.Method<&cMeshEntity::GetBoneStateNum>("int GetBoneStateNum()");
  binding.Adapter<[](cMeshEntity* self, const tString& a0, const tString& a1, const script::ScriptMatrix& a2, bool a3) -> cNode3D* { return self->AddSocket(a0, a1, a2, a3); }>("cNode3D@ AddSocket(const tString&in asName, const tString&in asAttachedBoneName, const cMatrixf&in a_mtxLocalTransform, bool abRescale=true)");
  binding.Method<&cMeshEntity::GetSocket>("cNode3D@ GetSocket(const tString&in asName)");
  binding.Method<&cMeshEntity::ClearSockets>("void ClearSockets()");
  binding.Method<&cMeshEntity::GetSocketNum>("int GetSocketNum()");
  binding.Method<&cMeshEntity::GetSocketFromIndex>("cNode3D@ GetSocketFromIndex(int alIdx)");
  binding.Method<&cMeshEntity::SetSkeletonPhysicsActive>("void SetSkeletonPhysicsActive(bool abX)");
  binding.Method<&cMeshEntity::GetSkeletonPhysicsActive>("bool GetSkeletonPhysicsActive()");
  binding.Method<&cMeshEntity::SetSkeletonPhysicsCanSleep>("void SetSkeletonPhysicsCanSleep(bool abX)");
  binding.Method<&cMeshEntity::GetSkeletonPhysicsCanSleep>("bool GetSkeletonPhysicsCanSleep()");
  binding.Method<&cMeshEntity::GetSkeletonPhysicsWeight>("float GetSkeletonPhysicsWeight()");
  binding.Method<&cMeshEntity::SetSkeletonPhysicsWeight>("void SetSkeletonPhysicsWeight(float afX)");
  binding.Method<&cMeshEntity::FadeSkeletonPhysicsWeight>("void FadeSkeletonPhysicsWeight(float afTime)");
  binding.Method<&cMeshEntity::SetSkeletonCollidersActive>("void SetSkeletonCollidersActive(bool abX)");
  binding.Method<&cMeshEntity::GetSkeletonCollidersActive>("bool GetSkeletonCollidersActive()");
  binding.Method<&cMeshEntity::AlignBodiesToSkeleton>("void AlignBodiesToSkeleton(bool abCalculateSpeed)");
  binding.Method<&cMeshEntity::ResetGraphicsUpdated>("void ResetGraphicsUpdated()");
  binding.Method<&cMeshEntity::GetNodeState>("cNode3D@ GetNodeState(int alIndex)");
  binding.Method<&cMeshEntity::GetNodeStateIndex>("int GetNodeStateIndex(const tString &in asName)");
  binding.Method<&cMeshEntity::GetNodeStateFromName>("cNode3D@ GetNodeStateFromName(const tString &in asName)");
  binding.Method<&cMeshEntity::GetNodeStateNum>("int GetNodeStateNum()");
  binding.Method<&cMeshEntity::IsVisible>("bool IsVisible()");
  binding.Method<&cMeshEntity::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cMeshEntity::SetStatic>("void SetStatic(bool abX)");
  binding.Method<&cMeshEntity::IsStatic>("bool IsStatic()");
  binding.Adapter<[](cMeshEntity* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Method<&cMeshEntity::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.Method<&cMeshEntity::GetCoverageAmount>("float GetCoverageAmount()");
}

} // namespace hpl
