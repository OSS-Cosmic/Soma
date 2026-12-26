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

#ifndef HPL_MESH_ENTITY_H
#define HPL_MESH_ENTITY_H

#include <vector>
#include <map>

#include "math/MathTypes.h"
#include "graphics/GraphicsTypes.h"
#include "graphics/BoneState.h"
#include "system/SystemTypes.h"
#include "scene/Entity3D.h"
#include "math/MeshTypes.h"
#include "graphics/RISharedPointer.h"
#include "graphics/RITypes.h"

#include "scene/SubMeshEntity.h"

#include "scene/AnimationState.h"
#include "scene/ProcAnimation.h"
#include "scene/ActorAnimController.h"

#include <memory>

namespace hpl {
  class IReflection;

	class cMaterialManager;
	class cMeshManager;
	class cAnimationManager;
	class cMesh;
	class cSubMesh;
	class cMeshEntity;
	class cAnimation;
	class cAnimationState;
	class cNodeState;
	class cBone;
	class cNode3D;
	class iCollideShape;
	class iPhysicsBody;
	class iPhysicsWorld;
	class cWorld;

	//-----------------------------------------------------------------------

	class cMeshEntityRootNodeUpdate : public iEntityCallback
	{
	public:

		void OnTransformUpdate(iEntity3D * apEntity);
	};

	//------------------------------------------

	class cMeshEntityCallback
	{
	public:
		virtual void AfterAnimationUpdate(cMeshEntity *apMeshEntity, float afTimeStep)=0;
	};

	//------------------------------------------

	class cMeshEntity : public iEntity3D
	{
	friend class cSubMeshEntity;
	friend class cGpuSkinningPass;
	friend class cMeshEntityRootNodeUpdate;
	friend class cMesh;
	public:
		static void Reflect(hpl::IReflection& context);
		cMeshEntity(const tString asName,cMesh* apMesh, cMaterialManager* apMaterialManager,
					cMeshManager* apMeshManager, cAnimationManager *apAnimationManager);
		~cMeshEntity();
	
		void SetWorld(cWorld *apWorld){ mpWorld = apWorld;}
		cWorld* GetWorld(){ return mpWorld;}

		cMesh* GetMesh(){ return mpMesh;}

		void SetCallback(cMeshEntityCallback *apCallback){mpCallback = apCallback;}

		//Sub mesh entities
		cSubMeshEntity* GetSubMeshEntity(unsigned int alIdx);
		cSubMeshEntity* GetSubMeshEntityName(const tString &asName);
		int GetSubMeshEntityNum();

		//Animation states
		cAnimationState* AddAnimation(cAnimation *apAnimation,const tString &asName, float afBaseSpeed);
		void ClearAnimations();

		cAnimationState* GetAnimationState(int alIndex);
		int GetAnimationStateIndex(const tString &asName);
		cAnimationState* GetAnimationStateFromName(const tString &asName);
		int GetAnimationStateNum();

		//Animation controller
		void Play(int alIndex,bool abLoop, bool bStopPrev);
		void PlayName(const tString &asName,bool abLoop, bool bStopPrev);
		void Stop();

		/** Fades out the other animations in the same layer (cAnimationState::GetLayer). */
		void PlayFadeTo(int alIndex,bool abLoop, float afTime);
		void PlayFadeToName(const tString &asName,bool abLoop, float afTime);

		/**
		 * Pause/resume the active animations by fading their speed.
		 * FadeInCurrent starts all animations paused if none is active.
		 */
		void FadeOutCurrent(float afTime);
		void FadeInCurrent(float afTime, bool abLoop);

		bool AnimationIsOver(const tString &asName);

		/** Lipsync. Created on first use, never NULL. */
		cActorAnimController* GetActorAnimController();

		////////////////////////////////////
		// Procedural animations (HPL3 <ProcAnimations>)
		cProcAnimation* CreateProcAnimation(const tString& asName);
		int GetProcAnimationNum(){ return (int)mvProcAnimations.size(); }
		cProcAnimation* GetProcAnimation(int alIdx);
		cProcAnimation* GetProcAnimationFromName(const tString& asName);
		/** Index of the sub mesh for cProcAnimation::AddTrack, or -1 if there is no such sub mesh. */
		int GetProcAnimationEntityIndex(const tString& asSubMesh);

		/**
		 * afAnimTime is the length in seconds. Negative plays backwards from the end.
		 * Without looping, the animation stays at its last frame.
		 */
		void ProcPlay(int alIdx, float afAnimTime, bool abLoop, bool abStopPrev);
		void ProcPlayName(const tString& asName, float afAnimTime, bool abLoop, bool abStopPrev);
		/** An animation that is already active continues from its current time. */
		void ProcPlayFadeTo(int alIdx, float afAnimTime, bool abLoop, float afFadeTime);
		void ProcPlayFadeToName(const tString& asName, float afAnimTime, bool abLoop, float afFadeTime);
		void ProcStop();

		void SetNormalizeAnimationWeights(bool abX){ mbNormalizeAnimationWeights = abX;}
		bool GetNormalizeAnimationWeights(){  return mbNormalizeAnimationWeights;}

		//Bone states
		cNode3D* GetBoneStateRoot(){ return mpBoneStateRoot;}
		
		cBoneState* GetBoneState(int alIndex);
		int GetBoneStateIndex(const tString &asName);
		int GetBoneStateIndexFromPtr(cBoneState* apBoneState);
		cBoneState* GetBoneStateFromName(const tString &asName);
		int GetBoneStateNum();

		//Sockets: named nodes that follow a bone (HPL3 .ent <Socket>)
		/** a_mtxLocalTransform is relative to the bone. abRescale drops the bone's scale, but not the mesh entity's. NULL if there is no such bone. */
		cNode3D* AddSocket(const tString& asName, const tString& asAttachedBoneName, const cMatrixf& a_mtxLocalTransform, bool abRescale=true);
		/** Also finds bones that are sockets by name ("Socket_<name>"). At the bone's current transform; NULL if missing. */
		cNode3D* GetSocket(const tString& asName);
		void ClearSockets();
		int GetSocketNum(){ return (int)mvSockets.size();}
		cNode3D* GetSocketFromIndex(int alIdx);

		// Rest pose override (HPL3 map <Pose>): replaces the bind local transform of a bone
		// wherever bones are reset before animation / skeleton physics.
		void SetBonePoseLocal(int alIdx, const cMatrixf& a_mtxLocal);
		/** Writes the current pose into the sub mesh entities' own vertices on the CPU,
		 * for geometry that is merged into something static. Does nothing without a skeleton. */
		void BakePoseToVertices();
		/** Makes apEntity follow a socket, or the skeleton root when the name is "" or unknown. */
		void AttachAnimationEventEntity(const tString& asSocket, iEntity3D *apEntity);
		bool HasBonePose() const { return mvBonePose.empty()==false; }

		//Skeleton physics
		void SetSkeletonPhysicsActive(bool abX);
		bool GetSkeletonPhysicsActive();

		void SetSkeletonPhysicsCanSleep(bool abX){mbSkeletonPhysicsCanSleep = abX;}
		bool GetSkeletonPhysicsCanSleep(){ return mbSkeletonPhysicsCanSleep;}

		float GetSkeletonPhysicsWeight();
		void SetSkeletonPhysicsWeight(float afX);

		void FadeSkeletonPhysicsWeight(float afTime);
		
		void SetSkeletonCollidersActive(bool abX);
		bool GetSkeletonCollidersActive();

		void AlignBodiesToSkeleton(bool abCalculateSpeed);

		
		/**
		 * Calculates the transform (and angles and postion if wanted) of a mesh based on the postion of the root bone.
		 * This is useful when going from rag doll to mesh.
		 * \param *apPostion Can be NULL, the postion
		 * \param *apAngles Can be NULL, the angles.
		 */
		cMatrixf CalculateTransformFromSkeleton(cVector3f *apPostion,cVector3f *apAngles);

		/**
		 * Checks collision with the skeletons collider boides
		 * \param *apWorld Physics world
		 * \param *apShape The shape
		 * \param &a_mtxShape The shapes matrix
		 * \param *apPosList A list of positions that all contact points are stored in. can be NULL.
		 * \param *apNumList A list of ints of number of the bone state body hit. can be NULL.
		 */
		bool CheckColliderShapeCollision(iPhysicsWorld *apWorld,
										iCollideShape *apShape, const cMatrixf &a_mtxShape,
										tVector3fList *apPosList, tIntList *apNumList);

		void ResetGraphicsUpdated();

		//Node states
		cNode3D* GetNodeState(int alIndex);
		int GetNodeStateIndex(const tString &asName);
		cNode3D* GetNodeStateFromName(const tString &asName);
		int GetNodeStateNum();
		
		//Entity implementation
		tString GetEntityType(){ return "MeshEntity";}
		bool IsVisible(){ return mbIsVisible; }
		void SetVisible(bool abVisible);

		cBoundingVolume* GetBoundingVolume();

		void SetStatic(bool abX);
		bool IsStatic(){ return mbStatic;}

		// AMFP API. Only stored (and saved by the game): this renderer has no
		// per-submesh culled state to skip bone updates with, so bones are
		// always updated.
		void SetUpdateBonesWhenCulled(bool abX) { mbUpdateBonesWhenCulled = abX; }
		bool GetUpdateBonesWhenCulled() { return mbUpdateBonesWhenCulled; }

		void SetRenderFlagBit(tRenderableFlag alFlagBit, bool abSet);
		//bool GetRenderFlagBit(tRenderableFlag alFlagBit){ return (mlRenderFlags & alFlagBit)!=0;} 
		//inline tRenderableFlag GetRenderFlags() const { return mlRenderFlags;}

		void SetIlluminationAmount(float afX);
		float GetIlluminationAmount(){ return mfIlluminationAmount; }

		// Process-unique id (allocated on first use, never 0) that pairs this mesh
		// with the lights it owns (iLight::SetEmitterOwnerId), e.g. a lamp's bulb.
		uint32_t GetEmitterOwnerId();
		// True once lights were paired with this mesh (GetEmitterOwnerId called).
		bool HasEmitterOwnerId() const { return mlEmitterOwnerId != 0; }

		// Lighting-only emission scale (instance var IllumLightMul): how much
		// the illumination-map glow lights the scene (path tracer, GI, probes).
		// The on-screen glow is unaffected. 1 = unchanged.
		void SetGiEmissionMul(float afX) { mfGiEmissionMul = afX > 0.0f ? afX : 0.0f; }
		float GetGiEmissionMul() const { return mfGiEmissionMul; }

		// Applied to every sub mesh (see iRenderable::SetColorMul).
		void SetColorMul(const cColor& aX);
		const cColor& GetColorMul() const { return mColorMul; }
		void SetIllumColor(const cColor& aX);
		const cColor& GetIllumColor() const { return mIllumColor; }

		void SetCoverageAmount(float afX);
		float GetCoverageAmount(){ return mfCoverageAmount;}

		void UpdateLogic(float afTimeStep);

		void UpdateGraphicsForFrame(float afFrameTime);

		void SetBody(iPhysicsBody* apBody){ mpBody = apBody;}
		iPhysicsBody* GetBody(){ return mpBody;}

		void SetUserData(void* apData) { mpUserData = apData; }
		void* GetUserData() { return mpUserData; }

	private:
		float GetAnimationWeightMul(const tString& asLayer);
		/** Fills mvActiveAnimations with the active animations, ordered by layer. */
		void CollectActiveAnimations();
		void UpdateProcAnimations(float afTimeStep);
		int GetProcAnimationIndex(const tString& asName);
		void SetProcAnimationBase();

		void CreateNodes();

		void UpdateNodeMatrixRec(cNode3D *apNode);

		void HandleAnimationEvent(cAnimationEvent *apEvent);

		void SetBoneMatrixFromBodyRec(const cMatrixf& a_mtxParentWorld,cBoneState *apBoneState);

		void UpdateBVFromSkeleton();
		void GetAABBFromBones(cVector3f &avMin, cVector3f &avMax);

		void BuildBoneStatesRec(cBone *apBone, cNode3D *apParent);

		cMaterialManager* mpMaterialManager;
		cMeshManager* mpMeshManager;
		cAnimationManager *mpAnimationManager;

		cWorld *mpWorld;

		bool mbIsVisible;
		float mfIlluminationAmount;
		uint32_t mlEmitterOwnerId = 0;
		float mfGiEmissionMul = 1.0f;
		cColor mColorMul = cColor(1,1);
		cColor mIllumColor = cColor(1,1);
		float mfCoverageAmount;
		tRenderableFlag mlRenderFlags;
		
		bool mbBoneMatricesNeedUpdate;
		int mlBoneMatricesTransformCount;

		cMatrixf m_mtxInvWorldMatrix;
		int mlInvWorldMatrixTransformCount;

		bool mbStatic;
		bool mbUpdateBonesWhenCulled;

		tSubMeshEntityVec mvSubMeshes;
		tSubMeshEntityMap m_mapSubMeshes;

		tAnimationStateVec mvAnimationStates;
		tAnimationStateIndexMap m_mapAnimationStateIndices;
		tAnimationStateVec mvActiveAnimations; // Only valid during UpdateLogic
		std::unique_ptr<cActorAnimController> mpActorAnimController;

		std::vector<std::unique_ptr<cProcAnimation>> mvProcAnimations;
		std::vector<cProcAnimationEntity> mvProcAnimationEntities;
		bool mbProcAnimationApplied = false;

		cNode3D *mpBoneStateRoot;

		// One per skeleton bone, sized once in the constructor. Nodes, attached entities and
		// callers hold pointers to the elements, so this must never grow, shrink or be copied.
		std::vector<cBoneState> mvBoneStates;
		tNodeStateIndexMap m_mapBoneStateIndices;
		std::vector<cMatrixf> mvTempBoneLocals; // Rest pose, blended with the ragdoll pose

		std::vector<cMatrixf> mvBoneMatrices;
		// Bumped only when the resulting bone matrices change. cGpuSkinningPass and the
		// CPU fallback in cSubMeshEntity compare it to decide whether to re-skin.
		uint32_t mlBoneMatricesVersion = 0;
		// Bone matrices as 3x4 rows for cGpuSkinningPass. Deferred to
		// graphicsDefer on destruction.
		RISharedPointer<RIBuffer> m_gpuBones;
		size_t m_gpuBonesCapacity = 0;
		uint32_t mlGpuBonesUploadedVersion = 0;
		std::vector<cMatrixf> mvBonePose;

		struct cSocket
		{
			std::unique_ptr<cNode3D> mpNode; // Not a child of the bone: those must all be bone states.
			cBoneState *mpBone;
			cMatrixf m_mtxLocal;
			bool mbRescale;
		};
		std::vector<cSocket> mvSockets;

		const cMatrixf& GetBoneRestLocal(int alIdx);

		bool mbSkeletonPhysics;
		bool mbSkeletonPhysicsFading;
		float mfSkeletonPhysicsFadeSpeed;
		float mfSkeletonPhysicsWeight;

		bool mbSkeletonPhysicsSleeping;
		bool mbSkeletonPhysicsCanSleep;
		
		bool mbSkeletonColliders;

		bool mbNormalizeAnimationWeights;

		bool mbUpdatedBones;
		bool mbHasUpdatedAnimation;

		tNodeStateVec mvNodeStates;
		tNodeStateIndexMap m_mapNodeStateIndices;

		cMesh* mpMesh;
		
		cMeshEntityCallback *mpCallback;

		iPhysicsBody *mpBody;

		void* mpUserData;
	};

	//-----------------------------------------------------------------------


};
#endif // HPL_MESH_ENTITY_H
