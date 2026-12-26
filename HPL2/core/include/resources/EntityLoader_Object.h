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

#ifndef HPL_ENTITY_LOADER_OBJECT_H
#define HPL_ENTITY_LOADER_OBJECT_H

#include "system/SystemTypes.h"
#include "math/MathTypes.h"
#include "graphics/GraphicsTypes.h"

#include "physics/PhysicsTypes.h"
#include "resources/Resources.h"

namespace tinyxml2 { class XMLElement; }

namespace hpl {

	class iPhysicsBody;
	class iPhysicsJoint;
	class iPhysicsWorld;
	class cMesh;
	class cMeshEntity;
	class cParticleSystem;
	class cBillboard;
	class cLensFlare;
	class cBeam;
	class cSoundEntity;
	class iLight;
	class iHapticShape;
	class cBoneState;

	//--------------------------------------------

	// Reads a <Shape> of an .ent file. False if it has no usable size, offset or type.
	bool LoadEntShape(tinyxml2::XMLElement *apShapeElem, const cVector3f &avScale,
					  eCollideShapeType &aType, cVector3f &avSize, cMatrixf &a_mtxOffset);

	//--------------------------------------------

	class cEntityBodyExtraData
	{
	public:
		cMatrixf m_mtxLocalTransform;
	};


	//--------------------------------------------
	
	class cEntityLoader_Object : public iEntityLoader
	{
	public:
		cEntityLoader_Object(const tString &asName) : iEntityLoader(asName)
		{
			mbLoadAnimations=true;
			mbLoadParticleSystems=true;
			mbLoadBillboards=true;
			mbLoadSounds=true;
			mbLoadLights=true;
			mbLoadAsStatic = false;
		}
		virtual ~cEntityLoader_Object(){}

        iEntity3D* Load(const tString &asName, int alID, bool abActive, tinyxml2::XMLElement *apRootElem,
						const cMatrixf &a_mtxTransform, const cVector3f &avScale, 
						cWorld *apWorld, const tString &asFileName, const tWString &asFullPath, cResourceVarsObject *apInstanceVars);		

		/** Per-instance bone transforms (<Pose>): 7 floats a bone, quaternion w x y z and local
		 * position. False when there are none or they were made for another skeleton. */
		static bool ApplyPose(cMeshEntity *apEntity, const tString& asPose, const tString& asHash);

	protected:
		virtual void BeforeLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars)=0;
		virtual void AfterLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars)=0;
		
		void AttachEntityChild(iEntity3D *apParent, const cMatrixf& a_mtxInvParent, iEntity3D *apChild);
		void AttachBoneChild(cBoneState *apBoneState, const cMatrixf& a_mtxInvParent, iEntity3D *apChild);
		void AttachBoneToBody(iPhysicsBody *apParentBody, const cMatrixf& a_mtxInvParent, cBoneState *apBoneState);
		void ApplyInstancePose(cResourceVarsObject *apInstanceVars);
		std::map<iPhysicsBody*, cMatrixf> m_mapPoseBodyDelta; // posed body * inverse(.ent body), per Load
		void LoadAndAttachChildren(tinyxml2::XMLElement *apMainElem, iEntity3D *apEntityParent, cBoneState *apBoneStateParent,
						std::vector<iEntity3D*>& a_lstChildList, tNodeStateMap &a_mapBoneStates,
									bool abRemoveAttachedChild, bool abIsBody);

		void SetBodyProperties(iPhysicsBody *apBody, tinyxml2::XMLElement *apPhysicsElem);
		void SetJointProperties(iPhysicsJoint *apJoint, tinyxml2::XMLElement *apJointElem,cWorld *apWorld);

		void LoadController(iPhysicsJoint *apJoint,iPhysicsWorld *apPhysicsWorld, tinyxml2::XMLElement *apElem);

		eAnimationEventType GetAnimationEventType(const char* apString);

		void LoadUserVariables(tinyxml2::XMLElement *apRootElem);
		
		tString msSubType;
		int mlID;
		bool mbActive;
		cVector3f mvScale;

		bool mbNodeAnimation;

		tString msFileName;

		tString msEntityType;
		tString msEntitySubType;

		std::vector<iPhysicsBody*> mvBodies;
		std::vector<iPhysicsJoint*> mvJoints;

		std::vector<cEntityBodyExtraData> mvBodyExtraData;

		std::vector<iHapticShape*> mvHapticShapes;
		
		std::vector<iLight*> mvLights;
		std::vector<cParticleSystem*> mvParticleSystems;
		std::vector<cBillboard*> mvBillboards;
		std::vector<cLensFlare*> mvLensFlares;
		std::vector<cBeam*> mvBeams;
		std::vector<cSoundEntity*> mvSoundEntities;
		
		cMeshEntity *mpEntity;
		cMesh *mpMesh;

		bool mbLoadAnimations;
		bool mbLoadParticleSystems;
		bool mbLoadBillboards;
		bool mbLoadSounds;
		bool mbLoadLights;
		bool mbLoadAsStatic;
	};

};
#endif // HPL_ENTITY_LOADER_OBJECT_H
