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

#include <algorithm>
#include "resources/EntityLoader_Object.h"

#include "scene/Decal.h"
#include "scene/World.h"
#include "system/LowLevelSystem.h"
#include "system/String.h"
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "physics/CollideShape.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsController.h"
#include "physics/PhysicsJoint.h"
#include "physics/PhysicsJointBall.h"
#include "physics/PhysicsJointHinge.h"
#include "physics/PhysicsJointScrew.h"
#include "physics/PhysicsJointSlider.h"
#include "physics/PhysicsWorld.h"

#include "math/Math.h"

#include "resources/AnimationManager.h"
#include "resources/EngineFileLoading.h"
#include "resources/FileSearcher.h"
#include "resources/MaterialManager.h"
#include "resources/MeshLoaderHandler.h"
#include "resources/MeshManager.h"

#include "resources/XmlHelper.h"
#include <map>
#include <tinyxml2.h>

#include "graphics/Animation.h"
#include "graphics/Bone.h"
#include "graphics/BoneState.h"
#include "graphics/Mesh.h"
#include "graphics/Skeleton.h"
#include "graphics/SubMesh.h"
#include "scene/AnimationState.h"
#include "scene/BillBoard.h"
#include "scene/LensFlare.h"
#include "scene/MeshEntity.h"
#include "scene/Node3D.h"
#include "scene/ParticleSystem.h"
#include "scene/SoundEntity.h"

#include "scene/Light.h"

#include "haptic/Haptic.h"
#include "haptic/HapticShape.h"
#include "haptic/LowLevelHaptic.h"

namespace hpl {

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

typedef std::multimap<int, iCollideShape *> tLoaderCollideShapeMap;
typedef tLoaderCollideShapeMap::iterator tLoaderCollideShapeMapIt;

typedef std::multimap<int, iPhysicsBody *> tLoaderPhysicsBodyMap;
typedef tLoaderPhysicsBodyMap::iterator tLoaderPhysicsBodyMapIt;

//-----------------------------------------------------------------------

static iCollideShape *GetBodyShape(tinyxml2::XMLElement *apBodyElem,
                                   iPhysicsWorld *apPhysicsWorld,
                                   tLoaderCollideShapeMap &a_setShapes) {
  ////////////////////////////////////////
  // Get shapes for body
  tCollideShapeVec vShapes;
  for (tinyxml2::XMLElement *pShapeElem = apBodyElem->FirstChildElement();
       pShapeElem != NULL; pShapeElem = pShapeElem->NextSiblingElement()) {
    int lShapeID = GetAttributeInt(pShapeElem, "ID");

    tLoaderCollideShapeMapIt it = a_setShapes.find(lShapeID);
    if (it != a_setShapes.end()) {
      vShapes.push_back(it->second);
      a_setShapes.erase(it);
    }
  }

  ////////////////////////////////////////
  // Create final shape
  if (vShapes.empty())
    return NULL;
  if (vShapes.size() == 1)
    return vShapes[0];

  iCollideShape *pCompound = apPhysicsWorld->CreateCompundShape(vShapes);
  return pCompound;
}

//-----------------------------------------------------------------------

eCollideShapeType ToCollideShape(const tString &asType) {
  tString sLowType = cString::ToLowerCase(asType);

  if (sLowType == "box")
    return eCollideShapeType_Box;
  if (sLowType == "cylinder")
    return eCollideShapeType_Cylinder;
  if (sLowType == "sphere")
    return eCollideShapeType_Sphere;
  if (sLowType == "capsule")
    return eCollideShapeType_Capsule;

  HPL_Error("Resources", false, "CollideShape '%s' does not exist!",
            asType.c_str());

  return eCollideShapeType_Null;
}

bool LoadEntShape(tinyxml2::XMLElement *apShapeElem, const cVector3f &avScale,
                  eCollideShapeType &aType, cVector3f &avSize,
                  cMatrixf &a_mtxOffset) {
  aType = ToCollideShape(GetAttributeString(apShapeElem, "ShapeType"));
  cVector3f vSize = GetAttributeVector3f(apShapeElem, "Scale") * avScale;
  cVector3f vPos =
      GetAttributeVector3f(apShapeElem, "RelativeTranslation") * avScale;
  cVector3f vRot = GetAttributeVector3f(apShapeElem, "RelativeRotation");

  // A NaN/inf shape gives its body a NaN bounding box, which breaks the
  // physics broadphase for every body around it (props fall through the
  // floor). So does a finite but absurd one: the editor has saved offsets
  // of 1e28 m. Drop the shape instead.
  constexpr float kMaxShapeExtent = 10000.0f;
  for (int i = 0; i < 3; ++i) {
    if (std::fabs(vSize.v[i]) <= kMaxShapeExtent &&
        std::fabs(vPos.v[i]) <= kMaxShapeExtent && std::isfinite(vRot.v[i]))
      continue;
    HPL_Error("Resources", false,
              "Collide shape '%s' has an invalid size, offset or rotation; "
              "skipping it",
              GetAttributeString(apShapeElem, "Name").c_str());
    return false;
  }

  avSize = vSize;
  a_mtxOffset = cMath::MatrixRotate(vRot, eEulerRotationOrder_XYZ);
  a_mtxOffset.SetTranslation(vPos);
  if (aType == eCollideShapeType_Cylinder || aType == eCollideShapeType_Capsule)
    a_mtxOffset = cMath::MatrixMul(a_mtxOffset, cMath::MatrixRotateZ(kPi2f));
  return aType != eCollideShapeType_Null;
}

// Newton loses boxes a couple of centimeters thin through mesh floors, continuous
// collision or not: they land and then sink. At 4 cm none do (newton_world.cpp).
static cVector3f PadTinyLooseBox(const cVector3f &avSize) {
  constexpr float kTinyExtent = 0.05f;
  constexpr float kMinExtent = 0.04f;
  // Larger things stay as thin as they are, or they would visibly hover.
  if (std::max({avSize.x, avSize.y, avSize.z}) >= kTinyExtent)
    return avSize;
  return cVector3f(std::max(avSize.x, kMinExtent),
                   std::max(avSize.y, kMinExtent),
                   std::max(avSize.z, kMinExtent));
}

// One dynamic body of one shape, held by nothing: a gib rather than a button.
static bool IsLooseSingleShape(tinyxml2::XMLElement *apModelData) {
  auto single = [&](const char *asList) -> tinyxml2::XMLElement * {
    tinyxml2::XMLElement *pList = apModelData->FirstChildElement(asList);
    tinyxml2::XMLElement *pElem = pList ? pList->FirstChildElement() : NULL;
    return pElem && pElem->NextSiblingElement() == NULL ? pElem : NULL;
  };
  tinyxml2::XMLElement *pJoints = apModelData->FirstChildElement("Joints");
  if (pJoints && pJoints->FirstChildElement())
    return false;
  tinyxml2::XMLElement *pBody = single("Bodies");
  return single("Shapes") && pBody && GetAttributeFloat(pBody, "Mass", 1.0f) > 0;
}

static iCollideShape *CreateCollideShape(tinyxml2::XMLElement *apShapeElem,
                                         iPhysicsWorld *apPhysicsWorld,
                                         const cVector3f &avScale,
                                         bool abLoose) {
  eCollideShapeType type;
  cVector3f vSize;
  cMatrixf mtxOffset;
  if (LoadEntShape(apShapeElem, avScale, type, vSize, mtxOffset) == false)
    return NULL;

  switch (type) {
  case eCollideShapeType_Box:
    return apPhysicsWorld->CreateBoxShape(
        abLoose ? PadTinyLooseBox(vSize) : vSize, &mtxOffset);
  case eCollideShapeType_Sphere:
    return apPhysicsWorld->CreateSphereShape(vSize, &mtxOffset);
  case eCollideShapeType_Cylinder:
    return apPhysicsWorld->CreateCylinderShape(vSize.x, vSize.y, &mtxOffset);
  case eCollideShapeType_Capsule:
    return apPhysicsWorld->CreateCapsuleShape(vSize.x, vSize.y, &mtxOffset);
  }

  return NULL;
}

//-----------------------------------------------------------------------

static iPhysicsBody *FindBody(int alID, tLoaderPhysicsBodyMap &a_setBodies) {
  tLoaderPhysicsBodyMapIt it = a_setBodies.find(alID);
  if (it == a_setBodies.end())
    return NULL;

  return it->second;
}

static ePhysicsJointType ToJointType(const tString &asType) {
  tString sLowType = cString::ToLowerCase(asType);

  if (sLowType == "jointhinge")
    return ePhysicsJointType_Hinge;
  if (sLowType == "jointball")
    return ePhysicsJointType_Ball;
  if (sLowType == "jointslider")
    return ePhysicsJointType_Slider;
  if (sLowType == "joinscrew")
    return ePhysicsJointType_Screw;

  HPL_Error("Resources", false, "Joint type '%s' does not exist!",
            asType.c_str());

  return ePhysicsJointType_Ball;
}

static iPhysicsJoint *
CreateJoint(const tString &asEntityName, tinyxml2::XMLElement *apJointElem,
            iPhysicsWorld *apPhysicsWorld, tLoaderPhysicsBodyMap &a_setBodies,
            const cMatrixf &a_mtxTransform, const cVector3f &avScale,
            const std::map<iPhysicsBody *, cMatrixf> *apPoseBodyDelta) {

  /////////////////////////////
  // Get pin direction and pivot and transform according to entity
  cVector3f vPivot = GetAttributeVector3f(apJointElem, "WorldPos") * avScale;
  cVector3f vPinDir;
  if (apJointElem->Attribute("PinDir")) {
    vPinDir = GetAttributeVector3f(apJointElem, "PinDir");
  } else {
    // HPL3 (SOMA) joints store a Rotation instead of PinDir: the pin is the
    // rotated local Y axis (matches retail CreateJoint).
    cMatrixf mtxRot = cMath::MatrixRotate(
        GetAttributeVector3f(apJointElem, "Rotation"), eEulerRotationOrder_XYZ);
    vPinDir = cVector3f(mtxRot.m[0][1], mtxRot.m[1][1], mtxRot.m[2][1]);
  }

  /////////////////////////////
  // Get the bodies
  int lParentID = GetAttributeInt(apJointElem, "ConnectedParentBodyID");
  int lChildID = GetAttributeInt(apJointElem, "ConnectedChildBodyID");

  iPhysicsBody *pParentBody =
      lParentID > 0 ? FindBody(lParentID, a_setBodies) : NULL;
  iPhysicsBody *pChildBody = FindBody(lChildID, a_setBodies);

  // A posed instance (map <Pose>) moved its bodies: the joint goes along with
  // its child body.
  if (apPoseBodyDelta && pChildBody) {
    std::map<iPhysicsBody *, cMatrixf>::const_iterator it =
        apPoseBodyDelta->find(pChildBody);
    if (it != apPoseBodyDelta->end()) {
      vPivot = cMath::MatrixMul(it->second, vPivot);
      vPinDir = cMath::MatrixMul3x3(it->second, vPinDir);
    }
  }

  vPivot = cMath::MatrixMul(a_mtxTransform, vPivot);
  vPinDir = cMath::MatrixMul3x3(a_mtxTransform, vPinDir);
  if (vPinDir.Length() > 0.0001f)
    vPinDir.Normalize();

  /////////////////////////////
  // Name and type
  tString sJointName =
      asEntityName + "_" + GetAttributeString(apJointElem, "Name");

  ePhysicsJointType jointType = ToJointType(apJointElem->Value());

  if (pChildBody == NULL) {
    HPL_Error("Resources", false,
              "Could not find child body with ID %d for joint '%s'", lChildID,
              sJointName.c_str());
    return NULL;
  }

  ///////////////////////////
  // Hinge
  if (jointType == ePhysicsJointType_Hinge) {
    iPhysicsJointHinge *pJoint = apPhysicsWorld->CreateJointHinge(
        sJointName, vPivot, vPinDir, pParentBody, pChildBody);

    pJoint->SetMinAngle(
        cMath::ToRad(GetAttributeFloat(apJointElem, "MinAngle")));
    pJoint->SetMaxAngle(
        cMath::ToRad(GetAttributeFloat(apJointElem, "MaxAngle")));

    return pJoint;
  }
  ///////////////////////////
  // Ball
  else if (jointType == ePhysicsJointType_Ball) {
    iPhysicsJointBall *pJoint = apPhysicsWorld->CreateJointBall(
        sJointName, vPivot, vPinDir, pParentBody, pChildBody);

    pJoint->SetConeLimits(
        cMath::ToRad(GetAttributeFloat(apJointElem, "MaxConeAngle")),
        cMath::ToRad(GetAttributeFloat(apJointElem, "MaxTwistAngle")));

    return pJoint;
  }
  ///////////////////////////
  // Slider
  else if (jointType == ePhysicsJointType_Slider) {
    iPhysicsJointSlider *pJoint = apPhysicsWorld->CreateJointSlider(
        sJointName, vPivot, vPinDir, pParentBody, pChildBody);

    pJoint->SetMinDistance(GetAttributeFloat(apJointElem, "MinDistance"));
    pJoint->SetMaxDistance(GetAttributeFloat(apJointElem, "MaxDistance"));

    return pJoint;
  }
  ///////////////////////////
  // Screw
  else if (jointType == ePhysicsJointType_Screw) {
    iPhysicsJointScrew *pJoint = apPhysicsWorld->CreateJointScrew(
        sJointName, vPivot, vPinDir, pParentBody, pChildBody);

    pJoint->SetMinDistance(GetAttributeFloat(apJointElem, "MinDistance"));
    pJoint->SetMaxDistance(GetAttributeFloat(apJointElem, "MaxDistance"));

    return pJoint;
  }

  return NULL;
}

//-----------------------------------------------------------------------

static cMatrixf GetMatrixFromVectors(const cVector3f &avPos,
                                     const cVector3f &avRot,
                                     const cVector3f &avScale) {
  cMatrixf mtxOut = cMath::MatrixScale(avScale);
  mtxOut = cMath::MatrixMul(cMath::MatrixRotate(avRot, eEulerRotationOrder_XYZ),
                            mtxOut);
  mtxOut.SetTranslation(avPos);

  return mtxOut;
}

//-----------------------------------------------------------------------

static void LoadProcAnimations(cMeshEntity *apEntity,
                               tinyxml2::XMLElement *apElem) {
  for (tinyxml2::XMLElement *pAnimElem = apElem->FirstChildElement("Animation");
       pAnimElem; pAnimElem = pAnimElem->NextSiblingElement("Animation")) {
    cProcAnimation *pAnim =
        apEntity->CreateProcAnimation(GetAttributeString(pAnimElem, "Name"));
    const float fLength = GetAttributeFloat(pAnimElem, "AnimLength", 1.0f);
    pAnim->SetActive(GetAttributeBool(pAnimElem, "Active", false));
    pAnim->SetLooping(GetAttributeBool(pAnimElem, "Loop", false));
    pAnim->SetAmount(GetAttributeFloat(pAnimElem, "Amount", 1.0f));
    pAnim->SetSpeed(std::fabs(fLength) > 0.001f ? 1.0f / fLength : 9999.0f);
    pAnim->SetTime(fLength > 0 ? 0.0f : 1.0f);

    for (tinyxml2::XMLElement *pTrackElem =
             pAnimElem->FirstChildElement("Track");
         pTrackElem; pTrackElem = pTrackElem->NextSiblingElement("Track")) {
      const tString sSubMesh = GetAttributeString(pTrackElem, "SubMesh");
      const int lEntity = apEntity->GetProcAnimationEntityIndex(sSubMesh);
      if (lEntity < 0) {
        HPL_Warning("Resources", false,
                    "Procedural animation '%s': no sub mesh '%s' in '%s'",
                    pAnim->GetName().c_str(), sSubMesh.c_str(),
                    apEntity->GetName().c_str());
        continue;
      }
      cProcAnimationTrack &track = pAnim->AddTrack(lEntity);

      const tString sType = cString::ToLowerCase(
          GetAttributeString(pTrackElem, "Type", "translate"));
      track.mType = sType == "rotate"  ? eProcAnimationTrackType_Rotate
                    : sType == "scale" ? eProcAnimationTrackType_Scale
                                       : eProcAnimationTrackType_Translate;

      const tString sAxes =
          cString::ToLowerCase(GetAttributeString(pTrackElem, "Axes", "x"));
      track.mlAxes = 0;
      for (int i = 0; i < 3; ++i)
        if (sAxes.find("xyz"[i]) != tString::npos)
          track.mlAxes |= 1 << i;

      track.mfOffsetMin = GetAttributeFloat(pTrackElem, "OffsetMin", 0.0f);
      track.mfOffsetMax = GetAttributeFloat(pTrackElem, "OffsetMax", 0.0f);
      if (track.mType == eProcAnimationTrackType_Rotate) {
        track.mfOffsetMin = cMath::ToRad(track.mfOffsetMin);
        track.mfOffsetMax = cMath::ToRad(track.mfOffsetMax);
      }
      track.mbReverseMotion =
          GetAttributeBool(pTrackElem, "ReverseMotion", false);
      track.mEasing = cMath::ToEasing(
          cString::ToLowerCase(GetAttributeString(pTrackElem, "Easing"))
              .c_str());
      track.mlCycles = GetAttributeInt(pTrackElem, "Cycles", 1);
      track.mfNoiseAmount = GetAttributeFloat(pTrackElem, "NoiseAmount", 0.0f);
      track.mlNoiseFreq = GetAttributeInt(pTrackElem, "NoiseFreq", 10);
      track.mbApplyNoiseBefore =
          GetAttributeBool(pTrackElem, "ApplyNoiseBefore", false);
    }
  }
}

//-----------------------------------------------------------------------

eAnimationEventType ToAnimEventType(const tString &asType) {
  tString sLowType = cString::ToLowerCase(asType);

  if (sLowType == "playsound")
    return eAnimationEventType_PlaySound;
  if (sLowType == "step")
    return eAnimationEventType_Step;
  if (sLowType == "createparticle")
    return eAnimationEventType_CreateParticle;
  if (sLowType == "message")
    return eAnimationEventType_Message;
  if (sLowType == "playloopsound")
    return eAnimationEventType_PlayLoopSound;
  if (sLowType == "stoploopsound")
    return eAnimationEventType_StopLoopSound;

  HPL_Error("Resources", false, "No animation event named '%s'",
            asType.c_str());
  return eAnimationEventType_LastEnum;
}

//-----------------------------------------------------------------------

iEntity3D *cEntityLoader_Object::Load(
    const tString &asName, int alID, bool abActive,
    tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,
    const cVector3f &avScale, cWorld *apWorld, const tString &asFileName,
    const tWString &asFullPath, cResourceVarsObject *apInstanceVars) {
  ////////////////////////////////////////
  // Init
  mvBodies.clear();
  mvJoints.clear();

  mvBodyExtraData.clear();

  mvHapticShapes.clear();

  mvParticleSystems.clear();
  mvBillboards.clear();
  mvLensFlares.clear();
  mvSoundEntities.clear();
  mvLights.clear();
  mvBeams.clear();

  tEntity3DList lstEntities;

  mpEntity = NULL;
  mpMesh = NULL;

  msFileName = asFileName;
  mlID = alID;
  mbActive = abActive;
  mvScale = avScale;

  mbNodeAnimation = false;

  iPhysicsWorld *pPhysicsWorld = apWorld->GetPhysicsWorld();

  ////////////////////////////////////////
  // Load ModelData
  tinyxml2::XMLElement *pModelDataElem =
      apRootElem->FirstChildElement("ModelData");
  if (pModelDataElem == NULL) {
    HPL_Error("Resources", false, "Couldn't load element ModelData");
    return NULL;
  }

  // msName = cString::ToString(pModelDataElem->Attribute("Name"),"");
  // msSubType = cString::ToString(pModelDataElem->Attribute("Subtype"),"");

  //////////////////////////////
  // Before load virtual call.
  BeforeLoad(apRootElem, a_mtxTransform, apWorld, apInstanceVars);

  ////////////////////////////////////////
  // Load Mesh and create entity
  tinyxml2::XMLElement *pMeshElem = NULL;
  {
    pMeshElem = pModelDataElem->FirstChildElement("Mesh");
    if (pMeshElem == NULL) {
      HPL_Error("Resources", false, "Couldn't load element Mesh");
      return NULL;
    }

    // Create mesh
    tString sMeshFile = GetAttributeString(pMeshElem, "Filename");
    if (cString::GetFilePath(sMeshFile).size() < 1) {
      sMeshFile = cString::SetFilePath(
          sMeshFile, cString::To8Char(cString::GetFilePathW(asFullPath)));
    }
    // Log("Mesh: '%s'\n",sMeshFile.c_str());
    mpMesh = apWorld->GetResources()->GetMeshManager()->CreateMesh(sMeshFile);
    if (mpMesh == NULL)
      return NULL;

    // Create entity
    mpEntity = apWorld->CreateMeshEntity(asName, mpMesh, mbLoadAsStatic);
    // Entities take OnEntity decals only, also when loaded static
    // (StaticProp), as in the HPL3 editor. An instance can opt out.
    const bool bAffectedByDecal =
        apInstanceVars == NULL ||
        apInstanceVars->GetVarBool("IsAffectedByDecal", true);
    for (int i = 0; i < mpEntity->GetSubMeshEntityNum(); ++i)
      mpEntity->GetSubMeshEntity(i)->SetDecalReceiverCategory(
          bAffectedByDecal ? eDecalReceiver_Entity : eDecalReceiver_None);

    if (mpMesh->GetSkeleton() != NULL)
      mpEntity->SetMatrix(cMath::MatrixScale(mvScale));

    // Set entity properties
    // TODO...
    mpEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, true); //<- Temp
  }

  ////////////////////////////////////////
  // Load sub meshes
  {
    bool bHasSkeleton = mpMesh->GetSkeleton() != NULL;
    for (tinyxml2::XMLElement *pSubMeshElem = pMeshElem->FirstChildElement();
         pSubMeshElem != NULL;
         pSubMeshElem = pSubMeshElem->NextSiblingElement()) {
      //////////////////////////
      // Load the sub entity
      tString sName = GetAttributeString(pSubMeshElem, "Name");

      cSubMeshEntity *pSubEntity = mpEntity->GetSubMeshEntityName(sName);
      if (pSubEntity == NULL) {
        HPL_Warning("Resources", false,
                    "Sub mesh '%s' does not exist in mesh '%s'!", sName.c_str(),
                    mpMesh->GetName().c_str());
        continue;
      }
      if (bHasSkeleton == false)
        lstEntities.push_back(pSubEntity);

      //////////////////////////
      // Get transform matrix
      if (bHasSkeleton == false) {
        // The placement scale follows the entity's axes, as it does for the
        // shapes: apply it after the sub mesh's own rotation.
        cMatrixf mtxLocalTransform =
            GetMatrixFromVectors(GetAttributeVector3f(pSubMeshElem, "WorldPos"),
                                 GetAttributeVector3f(pSubMeshElem, "Rotation"),
                                 GetAttributeVector3f(pSubMeshElem, "Scale"));
        mtxLocalTransform =
            cMath::MatrixMul(cMath::MatrixScale(mvScale), mtxLocalTransform);

        pSubEntity->SetWorldMatrix(mtxLocalTransform);
      }

      //////////////////////////
      // Set the variables
      int lID = GetAttributeInt(pSubMeshElem, "ID", -1);
      if (lID < 0)
        lID = GetAttributeInt(pSubMeshElem,
                              "SubMeshID"); // To support older files!

      pSubEntity->SetUniqueID(lID);

      //////////////////////////
      // Set material
      // A .ent can give a sub mesh another material than its mesh has
      // (HPL3 "Material", HPL2 "MaterialFile"), e.g. one mesh shared by
      // several ID cards. Only differing materials become custom ones.
      tString sMaterialFile = GetAttributeString(pSubMeshElem, "Material");
      if (sMaterialFile == "")
        sMaterialFile = GetAttributeString(pSubMeshElem, "MaterialFile");
      if (sMaterialFile != "") {
        cMaterial *pMeshMaterial = pSubEntity->GetSubMesh()->GetMaterial();
        const tString sOverride =
            cString::ToLowerCase(cString::GetFileName(sMaterialFile));
        const bool bSame =
            pMeshMaterial && cString::ToLowerCase(cString::GetFileName(
                                 pMeshMaterial->GetName())) == sOverride;
        if (bSame == false) {
          SharedResourceHandle<cMaterial> pMaterial =
              apWorld->GetResources()->GetMaterialManager()->CreateMaterial(
                  sMaterialFile);
          if (pMaterial)
            pSubEntity->SetCustomMaterial(std::move(pMaterial));
          else
            HPL_Warning(
                "Resources", false,
                "Could not load material '%s' for sub mesh '%s' in '%ls'",
                sMaterialFile.c_str(), sName.c_str(), asFullPath.c_str());
        }
      }
    }
  }

  ////////////////////////////////////////
  // Animations
  tinyxml2::XMLElement *pAnimationsElem =
      pModelDataElem->FirstChildElement("Animations");
  if (mbLoadAnimations && mpEntity && pAnimationsElem) {
    for (tinyxml2::XMLElement *pAnimElem = pAnimationsElem->FirstChildElement();
         pAnimElem != NULL; pAnimElem = pAnimElem->NextSiblingElement()) {
      tString sFile = GetAttributeString(pAnimElem, "File");
      tString sName = GetAttributeString(pAnimElem, "Name");
      float fSpeed = GetAttributeFloat(pAnimElem, "Speed", 1.0f);
      float fSpecialEventTime =
          GetAttributeFloat(pAnimElem, "SpecialEventTime", 0.0f);

      if (cString::GetFilePath(sFile).length() <= 1)
        sFile = cString::SetFilePath(
            sFile, cString::To8Char(cString::GetFilePathW(asFullPath)));

      // cAnimationState (created by AddAnimation) becomes the owner and
      // Destroys this animation via its manager back-pointer; hand it the raw
      // reference.
      cAnimation *pAnim = apWorld->GetResources()
                              ->GetAnimationManager()
                              ->CreateAnimation(sFile)
                              .Release();

      if (pAnim) {
        cAnimationState *pState = mpEntity->AddAnimation(pAnim, sName, fSpeed);
        pState->SetSpecialEventTime(fSpecialEventTime);
        pState->SetLayer(GetAttributeString(pAnimElem, "Layer",
                                            cAnimationState::kDefaultLayer));

        ///////////////////////////////
        // Load events
        // Only <Event>: HPL3 (SOMA) animations also carry <Transition>
        // children, which are not events.
        for (tinyxml2::XMLElement *pEventElem =
                 pAnimElem->FirstChildElement("Event");
             pEventElem != NULL;
             pEventElem = pEventElem->NextSiblingElement("Event")) {
          cAnimationEvent *pEvent = pState->CreateEvent();
          pEvent->mfTime = GetAttributeFloat(pEventElem, "Time");
          pEvent->mType =
              ToAnimEventType(GetAttributeString(pEventElem, "Type"));
          pEvent->msValue = GetAttributeString(pEventElem, "Value");
          pEvent->msDestSocket = GetAttributeString(pEventElem, "DestSocket");
        }
      }
    }

    ///////////////////////////////
    // Transitions (HPL3): <Transition Anim PrevAnim MinTime MaxTime> under the
    // target animation. Resolved after every animation exists, since they
    // reference each other by name.
    for (tinyxml2::XMLElement *pAnimElem = pAnimationsElem->FirstChildElement();
         pAnimElem != NULL; pAnimElem = pAnimElem->NextSiblingElement()) {
      cAnimationState *pState = mpEntity->GetAnimationStateFromName(
          GetAttributeString(pAnimElem, "Name"));
      if (pState == NULL)
        continue;
      for (tinyxml2::XMLElement *pTransElem =
               pAnimElem->FirstChildElement("Transition");
           pTransElem != NULL;
           pTransElem = pTransElem->NextSiblingElement("Transition")) {
        int lAnim = mpEntity->GetAnimationStateIndex(
            GetAttributeString(pTransElem, "Anim"));
        if (lAnim < 0)
          continue;
        tString sPrev = GetAttributeString(pTransElem, "PrevAnim");
        int lPrev =
            sPrev.empty() ? -1 : mpEntity->GetAnimationStateIndex(sPrev);
        if (!sPrev.empty() && lPrev < 0)
          continue;
        pState->AddTransition(lAnim, lPrev,
                              GetAttributeFloat(pTransElem, "MinTime", -1.0f),
                              GetAttributeFloat(pTransElem, "MaxTime", -1.0f));
      }
    }
  }

  ////////////////////////////////////////
  // Procedural animations (HPL3)
  tinyxml2::XMLElement *pProcAnimationsElem =
      pModelDataElem->FirstChildElement("ProcAnimations");
  if (mbLoadAnimations && mpEntity && pProcAnimationsElem)
    LoadProcAnimations(mpEntity, pProcAnimationsElem);

  ////////////////////////////////////////
  // Load World entities
  {
    // List that contain light and billboard connections
    tEFL_LightBillboardConnectionList lstLightBillboardListConnections;
    // Lights with BakeSource, and the baked light made from each ("" for none).
    std::map<tString, tString> mapReplacedLights;
    // Glow sprites and lens flares grow with the entity, by the mean of its three
    // scales (retail cEntityLoader_Object::Load, 0xd122e2).
    const float fEffectScale = (mvScale.x + mvScale.y + mvScale.z) / 3.0f;

    tinyxml2::XMLElement *pEntitiesElem =
        pModelDataElem->FirstChildElement("Entities");
    if (pEntitiesElem) {
      ////////////////////////
      // Iterate entities
      for (tinyxml2::XMLElement *pEntityElem =
               pEntitiesElem->FirstChildElement();
           pEntityElem != NULL;
           pEntityElem = pEntityElem->NextSiblingElement()) {
        const tString sEntityType = pEntityElem->Value();
        iEntity3D *pEntity = NULL;

        /////////////////////////
        // Particle System
        if (sEntityType == "ParticleSystem") {
          if (mbLoadParticleSystems) {
            cParticleSystem *pPS = cEngineFileLoading::LoadParticleSystem(
                pEntityElem, asName + "_", apWorld,
                &lstLightBillboardListConnections);
            if (pPS)
              mvParticleSystems.push_back(pPS);
            pEntity = pPS;
          }
        }
        /////////////////////////
        // Billboard
        else if (sEntityType == "Billboard") {
          if (mbLoadBillboards) {
            cBillboard *pBillboard = cEngineFileLoading::LoadBillboard(
                pEntityElem, asName + "_", apWorld, apWorld->GetResources(),
                mbLoadAsStatic, &lstLightBillboardListConnections);
            if (pBillboard) {
              pBillboard->SetSize(pBillboard->GetSize() * fEffectScale);
              mvBillboards.push_back(pBillboard);
            }
            pEntity = pBillboard;
          }
        }
        /////////////////////////
        // Sound
        else if (sEntityType == "Sound") {
          if (mbLoadSounds) {
            cSoundEntity *pSound = cEngineFileLoading::LoadSound(
                pEntityElem, asName + "_", apWorld);
            if (pSound)
              mvSoundEntities.push_back(pSound);
            pEntity = pSound;
          }
        }
        /////////////////////////
        // Light
        else if (cString::GetLastStringPos(sEntityType, "Light") > 0) {
          if (mbLoadLights) {
            const tString sLightName =
                asName + "_" + GetAttributeString(pEntityElem, "Name");
            if (GetAttributeBool(pEntityElem, "BakeSource", false))
              mapReplacedLights.insert(std::make_pair(sLightName, tString()));
            if (sEntityType == "BakedLight")
              mapReplacedLights[asName + "_" +
                                GetAttributeString(pEntityElem,
                                                   "GlassSource")] = sLightName;

            iLight *pLight = cEngineFileLoading::LoadLight(
                pEntityElem, asName + "_", apWorld, apWorld->GetResources(),
                mbLoadAsStatic);
            if (pLight)
              mvLights.push_back(pLight);
            pEntity = pLight;
          }
        }
        /////////////////////////
        // Lens flare
        else if (sEntityType == "LensFlare") {
          if (mbLoadBillboards) {
            cLensFlare *pFlare = cEngineFileLoading::LoadLensFlare(
                pEntityElem, asName + "_", apWorld, apWorld->GetResources());
            for (int i = 0; i < eLensFlareType_LastEnum; ++i) {
              const eLensFlareType type = (eLensFlareType)i;
              pFlare->SetFlareSize(type,
                                   pFlare->GetFlareSize(type) * fEffectScale);
            }
            mvLensFlares.push_back(pFlare);
            pEntity = pFlare;
          }
        }
        /////////////////////////
        // Unknown
        else {
          HPL_Error("Resources", false,
                    "Entity world entity type '%s' is unknown!",
                    sEntityType.c_str());
        }

        /////////////////////////
        // Add to list and scale!
        if (pEntity) {
          // Scale the local position accoringly!
          cVector3f vPos = pEntity->GetLocalPosition();
          pEntity->SetPosition(vPos * mvScale);

          // A baked light is a part of the mesh, so its shape takes the
          // scale the entity is placed with as well. The renderer reads
          // it from the light's matrix.
          if (cString::ToLowerCase(sEntityType) == "bakedlight" &&
              mvScale != cVector3f(1))
            pEntity->SetMatrix(cMath::MatrixMul(
                cMath::MatrixScale(mvScale),
                cMath::MatrixMul(cMath::MatrixTranslate(vPos),
                                 pEntity->GetLocalMatrix().GetRotation())));

          lstEntities.push_back(pEntity);
        }
      }
    }

    /////////////////////////////////////
    // Baked lights: find the sub mesh each one is the glass of. The name
    // decides; the index does when the name is empty, gone or not unique.
    for (iLight *pLight : mvLights) {
      if (pLight->IsBaked() == false)
        continue;

      const tString &sName = pLight->GetBakedSubMeshName();
      cSubMeshEntity *pByIndex =
          pLight->GetBakedSubMeshIndex() < 0
              ? NULL
              : mpEntity->GetSubMeshEntity(pLight->GetBakedSubMeshIndex());
      cSubMeshEntity *pSub =
          pByIndex && pByIndex->GetSubMesh()->GetName() == sName ? pByIndex
                                                                 : NULL;
      if (pSub == NULL && sName != "")
        pSub = mpEntity->GetSubMeshEntityName(sName);
      if (pSub == NULL) {
        HPL_Warning("Resources", false,
                    "Sub mesh '%s' (%d) of baked light '%s' does not exist in "
                    "mesh '%s': bake it again",
                    sName.c_str(), pLight->GetBakedSubMeshIndex(),
                    pLight->GetName().c_str(), mpMesh->GetName().c_str());
        continue;
      }
      pLight->SetBakedSubMeshSlot(pSub->GetEmitterSlot());
      if (pLight->GetEmissivePatch() >= 0)
        pLight->SetEmitterOwnerId(mpEntity->GetEmitterOwnerId());
    }

    /////////////////////////////////////
    // Set up light and billboard connections
    for (tEFL_LightBillboardConnectionListIt connIt =
             lstLightBillboardListConnections.begin();
         connIt != lstLightBillboardListConnections.end(); ++connIt) {
      cEFL_LightBillboardConnection &lightConnect = *connIt;

      cBillboard *pBB = NULL;
      for (size_t i = 0; i < mvBillboards.size() && pBB == NULL; ++i)
        if (mvBillboards[i]->GetUniqueID() == lightConnect.msBillboardID)
          pBB = mvBillboards[i];
      iLight *pLight = NULL;
      for (size_t i = 0; i < mvLights.size() && pLight == NULL; ++i)
        if (mvLights[i]->GetName() == lightConnect.msLightName)
          pLight = mvLights[i];

      if (pBB == NULL && lightConnect.mpParticleSystem == NULL)
        continue;

      // A light a glass bake replaced: its baked light, or the lamp's first
      // one.
      if (pLight == NULL) {
        const auto itBaked = mapReplacedLights.find(lightConnect.msLightName);
        if (itBaked != mapReplacedLights.end()) {
          for (iLight *pOther : mvLights)
            if (pOther->IsBaked() &&
                (pLight == NULL || pOther->GetName() == itBaked->second))
              pLight = pOther;
        }
      }

      // Every light is created regardless of its renderer mask, so a
      // missing one is a genuinely broken reference.
      if (lightConnect.mpParticleSystem) {
        if (pLight)
          pLight->AttachParticleSystem(lightConnect.mpParticleSystem);
        else
          HPL_Warning(
              "Resources", false,
              "Light '%s' connected to particle system '%s' does not exist!",
              lightConnect.msLightName.c_str(),
              lightConnect.mpParticleSystem->GetName().c_str());
        continue;
      }
      if (pLight == NULL) {
        HPL_Warning(
            "Resources", false,
            "Light '%s' connected to billboard with id '%d' does not exist!",
            lightConnect.msLightName.c_str(), lightConnect.msBillboardID);
        continue;
      }

      pLight->AttachBillboard(pBB, pBB->GetColor(), pBB->GetBrightness());
    }
  }

  ////////////////////////////////////////
  // Copy entity list to other list
  tEntity3DList lstTempEntities = lstEntities;

  ////////////////////////////////////////
  // Load Bones
  tNodeStateMap mapBoneStates;
  if (mpMesh->GetSkeleton()) {
    tinyxml2::XMLElement *pBonesElem =
        pModelDataElem->FirstChildElement("Bones");
    if (pBonesElem) {
      //////////////////////////
      // Iterate bones
      for (tinyxml2::XMLElement *pBoneElem = pBonesElem->FirstChildElement();
           pBoneElem != NULL; pBoneElem = pBoneElem->NextSiblingElement()) {
        int lID = GetAttributeInt(pBoneElem, "ID");
        tString sName = GetAttributeString(pBoneElem, "Name");

        cBoneState *pBoneState = mpEntity->GetBoneStateFromName(sName);
        if (pBoneState == NULL) {
          HPL_Error("Resources", false,
                    "Could not find bone '%s' in model '%s'", sName.c_str(),
                    cString::To8Char(asFullPath).c_str());
          continue;
        }

        /////////////////////////////
        // Add bones to list
        mapBoneStates.insert(tNodeStateMap::value_type(lID, pBoneState));

        /////////////////////////////
        // Add children to bone
        LoadAndAttachChildren(pBoneElem, NULL, pBoneState, lstTempEntities,
                              mapBoneStates, true, false);

        /////////////////////////////
        // Add sockets, placed in the bind pose of the model
        if (tinyxml2::XMLElement *pSocketsElem =
                pBoneElem->FirstChildElement("Sockets")) {
          const cMatrixf mtxInvBone =
              cMath::MatrixInverse(pBoneState->GetWorldMatrix());
          for (tinyxml2::XMLElement *pSocketElem =
                   pSocketsElem->FirstChildElement("Socket");
               pSocketElem != NULL;
               pSocketElem = pSocketElem->NextSiblingElement("Socket")) {
            const cMatrixf mtxSocket = GetMatrixFromVectors(
                GetAttributeVector3f(pSocketElem, "WorldPos") * mvScale,
                GetAttributeVector3f(pSocketElem, "Rotation"),
                GetAttributeVector3f(pSocketElem, "Scale", 1));
            mpEntity->AddSocket(GetAttributeString(pSocketElem, "Name"), sName,
                                cMath::MatrixMul(mtxInvBone, mtxSocket));
          }
        }
      }
    }
  }

  ////////////////////////////////////////
  // Load Shapes
  tLoaderCollideShapeMap setShapes;

  if (pPhysicsWorld) {
    tinyxml2::XMLElement *pShapesElem =
        pModelDataElem->FirstChildElement("Shapes");
    if (pShapesElem) {
      const bool bLoose = IsLooseSingleShape(pModelDataElem);
      for (tinyxml2::XMLElement *pBodyShapeElem =
               pShapesElem->FirstChildElement();
           pBodyShapeElem != NULL;
           pBodyShapeElem = pBodyShapeElem->NextSiblingElement()) {
        iCollideShape *pCollideShape =
            CreateCollideShape(pBodyShapeElem, pPhysicsWorld, mvScale, bLoose);
        if (pCollideShape == NULL) {
          HPL_Warning("Resources", false, "  in entity '%s' (%ls)",
                      asName.c_str(), asFullPath.c_str());
          continue;
        }
        int lID = GetAttributeInt(pBodyShapeElem, "ID");

        setShapes.insert(
            tLoaderCollideShapeMap::value_type(lID, pCollideShape));
      }
    }
  }

  ////////////////////////////////////////
  // Load Bodies
  tLoaderPhysicsBodyMap setBodies;

  if (pPhysicsWorld) {
    ////////////////////////
    // Iterate the bodies elements
    tinyxml2::XMLElement *pBodiesElem =
        pModelDataElem->FirstChildElement("Bodies");
    if (pBodiesElem) {
      for (tinyxml2::XMLElement *pBodyElem = pBodiesElem->FirstChildElement();
           pBodyElem != NULL; pBodyElem = pBodyElem->NextSiblingElement()) {
        /////////////////////
        // Init
        int lID = GetAttributeInt(pBodyElem, "ID");
        tString sBodyName = GetAttributeString(pBodyElem, "Name");

        /////////////////////
        // Get shape
        iCollideShape *pShape =
            GetBodyShape(pBodyElem, pPhysicsWorld, setShapes);
        if (pShape == NULL) {
          HPL_Error("Resources", false, "No shapes found for body '%s'",
                    sBodyName.c_str());
          continue;
        }

        /////////////////////
        // Create body and set up properties
        iPhysicsBody *pBody =
            pPhysicsWorld->CreateBody(asName + "_" + sBodyName, pShape);
        SetBodyProperties(pBody, pBodyElem);

        // Material
        iPhysicsMaterial *pPhysicsMat = pPhysicsWorld->GetMaterialFromName(
            GetAttributeString(pBodyElem, "Material"));
        if (pPhysicsMat)
          pBody->SetMaterial(pPhysicsMat);

        setBodies.insert(tLoaderPhysicsBodyMap::value_type(lID, pBody));
        mvBodies.push_back(pBody);

        /////////////////////
        // Add extra properties
        size_t lIdx = mvBodies.size() - 1;
        mvBodyExtraData.push_back(cEntityBodyExtraData());

        mvBodyExtraData[lIdx].m_mtxLocalTransform = pBody->GetLocalMatrix();

        /////////////////////
        // Attach children
        LoadAndAttachChildren(pBodyElem, pBody, NULL, lstTempEntities,
                              mapBoneStates, true, true);
      }
    }

    ////////////////////////
    // If no bones got attached to bodies, then add the entire entity to be
    // attached. (Luis: this comment does not make much sense given the code
    // below, not sure what the point is)
    if (mpMesh->GetSkeleton()) {
      if (mapBoneStates.size() != mpEntity->GetBoneStateNum()) {
        HPL_Error("Resources", false,
                  "Loading entity %s: Skeletons in mesh file (%ls) and .ent "
                  "file (%ls) differ! Probably caused by .ent not being up to "
                  "date with mesh",
                  asName.c_str(), mpMesh->GetFullPath().c_str(),
                  asFullPath.c_str());
      } else
        lstTempEntities.push_back(mpEntity);
    }

    ////////////////////////
    // Destroy any left over shapes
    tLoaderCollideShapeMapIt shapeSetIt = setShapes.begin();
    for (; shapeSetIt != setShapes.end(); ++shapeSetIt) {
      pPhysicsWorld->DestroyShape(shapeSetIt->second);
    }
  }

  ////////////////////////////////////////
  // HPL3 per-instance pose (map <Pose>): local bone transforms in skeleton bone
  // order. Bodies driven by bones are moved along so skeleton physics starts
  // posed.
  ApplyInstancePose(apInstanceVars);

  ////////////////////////////////////////
  // Add all remaining entities directly to first body
  if (mvBodies.empty() == false) {
    // A baked light is the glass of its sub mesh, so it rides on the body
    // that carries that sub mesh unless the .ent attached it elsewhere.
    for (tEntity3DListIt it = lstTempEntities.begin();
         it != lstTempEntities.end();) {
      iLight *pLight = (*it)->GetEntityType() == "iLight"
                           ? static_cast<iLight *>(*it)
                           : NULL;
      cSubMeshEntity *pSub =
          pLight && pLight->GetBakedSubMeshSlot() != 0
              ? mpEntity->GetSubMeshEntity(pLight->GetBakedSubMeshSlot() - 1)
              : NULL;
      iPhysicsBody *pCarrier = NULL;
      for (size_t i = 0; pSub && i < mvBodies.size(); ++i)
        if (pSub->GetEntityParent() == mvBodies[i])
          pCarrier = mvBodies[i];
      if (pCarrier == NULL) {
        ++it;
        continue;
      }

      AttachEntityChild(
          pCarrier, cMath::MatrixInverse(pCarrier->GetLocalMatrix()), pLight);
      it = lstTempEntities.erase(it);
    }

    iPhysicsBody *pMainBody = mvBodies[0];
    cMatrixf mtxInvParent = cMath::MatrixInverse(pMainBody->GetLocalMatrix());

    for (tEntity3DListIt it = lstTempEntities.begin();
         it != lstTempEntities.end(); ++it) {
      iEntity3D *pEntity = *it;

      if (pEntity->GetEntityType() == "SubMesh" &&
          mpMesh->GetSkeleton() == NULL && mpMesh->GetAnimationNum() > 0) {
        mbNodeAnimation = true;
        continue;
      } else {
        AttachEntityChild(pMainBody, mtxInvParent, pEntity);
      }
    }

    if (mbNodeAnimation) {
      /////////////
      // Attach the whole entity to the body
      AttachEntityChild(pMainBody, mtxInvParent, mpEntity);
    }
  }

  ////////////////////////////////////////
  // Set matrix on entity if there are no bodies.
  if (mvBodies.size() <= 0) {
    // With no body to carry them, the remaining lights, billboards,
    // particle systems and sounds ride on the mesh entity; otherwise
    // they stay at their .ent-local position near the world origin.
    // Attached before the entity is placed, so the .ent transform
    // becomes the child's local offset.
    cMatrixf mtxInvParent = cMath::MatrixInverse(mpEntity->GetLocalMatrix());
    for (tEntity3DListIt it = lstTempEntities.begin();
         it != lstTempEntities.end(); ++it) {
      iEntity3D *pEntity = *it;
      if (pEntity == mpEntity)
        continue;
      if (pEntity->GetEntityType() == "SubMesh")
        continue;
      if (pEntity->GetEntityParent())
        continue;

      AttachEntityChild(mpEntity, mtxInvParent, pEntity);
    }

    if (mpMesh->GetSkeleton())
      mpEntity->SetMatrix(
          cMath::MatrixMul(a_mtxTransform, cMath::MatrixScale(avScale)));
    else
      mpEntity->SetMatrix(a_mtxTransform);

    // to make sure everything is in place.
    mpEntity->UpdateLogic(0);
  } else {
    for (size_t i = 0; i < mvBodies.size(); ++i) {
      iPhysicsBody *pBody = mvBodies[i];

      pBody->SetMatrix(
          cMath::MatrixMul(a_mtxTransform, pBody->GetLocalMatrix()));
    }
  }

  if (pPhysicsWorld)
  ////////////////////////////////////////
  // Load Joints
  {
    tinyxml2::XMLElement *JointsElem =
        pModelDataElem->FirstChildElement("Joints");
    if (JointsElem) {
      for (tinyxml2::XMLElement *pJointElem = JointsElem->FirstChildElement();
           pJointElem != NULL; pJointElem = pJointElem->NextSiblingElement()) {
        iPhysicsJoint *pJoint =
            CreateJoint(asName, pJointElem, pPhysicsWorld, setBodies,
                        a_mtxTransform, mvScale, &m_mapPoseBodyDelta);
        if (pJoint) {
          SetJointProperties(pJoint, pJointElem, apWorld);

          mvJoints.push_back(pJoint);
        }
      }
    }
  }

  ////////////////////////////////////////
  // Reset the unique ID (will mess with other entities otherwise)
  // Do not want to do this with bodies!
  for (tEntity3DListIt it = lstEntities.begin(); it != lstEntities.end();
       ++it) {
    iEntity3D *pEntity = *it;
    pEntity->SetUniqueID(-1);
  }

  ////////////////////////////////////////
  // Final setup, start animation or go to ragdoll mode is possible
  if (mpEntity->GetAnimationStateNum() > 0) {
    mpEntity->Play(0, true, true);
  } else if (mpEntity->GetMesh()->GetSkeleton() && mvBodies.size() > 0) {
    mpEntity->SetSkeletonPhysicsActive(true);
  }

  ////////////////////////////////////////
  // Load user variables();
  LoadUserVariables(apRootElem);

  // After load virtual call.
  // This is where the user adds extra stuff.
  AfterLoad(apRootElem, a_mtxTransform, apWorld, apInstanceVars);

  return mpEntity;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cEntityLoader_Object::AttachEntityChild(iEntity3D *apParent,
                                             const cMatrixf &a_mtxInvParent,
                                             iEntity3D *apChild) {
  // Calculate local matrix
  cMatrixf mtxLocalTransform =
      cMath::MatrixMul(a_mtxInvParent, apChild->GetWorldMatrix());
  apChild->SetMatrix(mtxLocalTransform);

  // Add the entity to parent and remove it from any other hierarchy it might be
  // in.
  if (apChild->GetEntityParent())
    apChild->GetEntityParent()->RemoveChild(apChild);
  apParent->AddChild(apChild);
}

//-----------------------------------------------------------------------

void cEntityLoader_Object::AttachBoneChild(cBoneState *apBoneState,
                                           const cMatrixf &a_mtxInvParent,
                                           iEntity3D *apChild) {
  // Calculate local matrix
  cMatrixf mtxLocalTransform =
      cMath::MatrixMul(a_mtxInvParent, apChild->GetWorldMatrix());

  apChild->SetMatrix(mtxLocalTransform);

  // Add the entity to parent and remove it from any other hierarchy it might be
  // in.
  if (apChild->GetParent())
    apChild->GetParent()->RemoveEntity(apChild);
  apBoneState->AddEntity(apChild);
}

//-----------------------------------------------------------------------

// Retail cString::GetHash_Legacy (0xe6c7e0), Paul Hsieh's hash. Not
// cString::GetHash, which reads wchar_t sized units and differs on Linux.
static uint32_t GetLegacyHash(const tString &asStr) {
  const char *pData = asStr.data();
  uint32_t lHash = (uint32_t)asStr.size();
  if (lHash == 0)
    return 0;

  auto get16 = [](const char *apData) {
    int16_t lVal;
    memcpy(&lVal, apData, sizeof(lVal));
    return (uint32_t)(int32_t)lVal;
  };
  auto get8 = [](const char *apData) {
    return (uint32_t)(int32_t)(signed char)*apData;
  };

  for (size_t i = asStr.size() / 4; i > 0; --i, pData += 4) {
    lHash += get16(pData);
    lHash = (lHash << 16) ^ ((get16(pData + 2) << 11) ^ lHash);
    lHash += lHash >> 11;
  }

  switch (asStr.size() & 3) {
  case 3:
    lHash += get16(pData);
    lHash ^= lHash << 16;
    lHash ^= get8(pData + 2) << 18;
    lHash += lHash >> 11;
    break;
  case 2:
    lHash += get16(pData);
    lHash ^= lHash << 11;
    lHash += lHash >> 17;
    break;
  case 1:
    lHash += get8(pData);
    lHash ^= lHash << 10;
    lHash += lHash >> 1;
    break;
  }

  lHash ^= lHash << 3;
  lHash += lHash >> 5;
  lHash ^= lHash << 4;
  lHash += lHash >> 17;
  lHash ^= lHash << 25;
  lHash += lHash >> 6;
  return lHash;
}

// Retail cEngineFileLoading::GetSkeletonHash (0xf46dd0).
static uint32_t GetSkeletonHash(cSkeleton *apSkeleton) {
  tString sNames;
  for (int i = 0; i < apSkeleton->GetBoneNum(); ++i)
    sNames += apSkeleton->GetBoneByIndex(i)->GetName();
  return GetLegacyHash(sNames);
}

bool cEntityLoader_Object::ApplyPose(cMeshEntity *apEntity,
                                     const tString &asPose,
                                     const tString &asHash) {
  if (asPose.empty() || apEntity->GetMesh()->GetSkeleton() == NULL)
    return false;

  tFloatVec vValues;
  cString::GetFloatVec(asPose, vValues, NULL);

  // A pose made for another skeleton is ignored.
  const uint32_t lPoseHash = (uint32_t)strtoul(asHash.c_str(), NULL, 10);
  const uint32_t lSkeletonHash =
      GetSkeletonHash(apEntity->GetMesh()->GetSkeleton());
  const size_t lBoneNum = (size_t)apEntity->GetBoneStateNum();
  if (lPoseHash != lSkeletonHash || vValues.size() / 7 != lBoneNum) {
    HPL_Warning("Resources", false,
                "Ignoring pose of '%s': made for skeleton %u with %d bones, "
                "mesh has %u with %d",
                apEntity->GetName().c_str(), lPoseHash,
                (int)(vValues.size() / 7), lSkeletonHash, (int)lBoneNum);
    return false;
  }

  for (size_t i = 0; i < lBoneNum; ++i) {
    const float *pV = &vValues[i * 7];
    cQuaternion qRot(pV[0], pV[1], pV[2], pV[3]);
    qRot.Normalize();

    // The pose has no scale: the bone keeps its own (a root bone may hold the
    // mesh's unit conversion).
    const cMatrixf &mtxRest = apEntity->GetBoneState((int)i)->GetLocalMatrix();
    const float fScale = cMath::Min(
        mtxRest.GetRight().Length(),
        cMath::Min(mtxRest.GetUp().Length(), mtxRest.GetForward().Length()));

    cMatrixf mtxLocal = cMath::MatrixMul(cMath::MatrixScale(fScale),
                                         cMath::MatrixQuaternion(qRot));
    mtxLocal.SetTranslation(cVector3f(pV[4], pV[5], pV[6]));
    apEntity->SetBonePoseLocal((int)i, mtxLocal);
  }
  return true;
}

// Retail cEntityLoader_Object::Load (0xd1d8d1).
void cEntityLoader_Object::ApplyInstancePose(
    cResourceVarsObject *apInstanceVars) {
  m_mapPoseBodyDelta.clear();
  if (apInstanceVars == NULL)
    return;
  tString *pPose = apInstanceVars->GetUserVariable(kEntityPoseVarName);
  tString *pHash = apInstanceVars->GetUserVariable(kEntityPoseHashVarName);
  if (pPose == NULL ||
      ApplyPose(mpEntity, *pPose, pHash ? *pHash : tString("")) == false)
    return;

  for (int i = 0; i < mpEntity->GetBoneStateNum(); ++i) {
    cBoneState *pState = mpEntity->GetBoneState(i);
    iPhysicsBody *pBody = pState->GetBody();
    if (pBody == NULL)
      continue;
    cMatrixf mtxPosed =
        cMath::MatrixMul(pState->GetWorldMatrix(), pState->GetBodyMatrix());
    m_mapPoseBodyDelta[pBody] = cMath::MatrixMul(
        mtxPosed, cMath::MatrixInverse(pBody->GetLocalMatrix()));
    pBody->SetMatrix(mtxPosed);
  }
}

//-----------------------------------------------------------------------

void cEntityLoader_Object::AttachBoneToBody(iPhysicsBody *apParentBody,
                                            const cMatrixf &a_mtxInvParent,
                                            cBoneState *apBoneState) {
  cMatrixf mtxInvBone = cMath::MatrixInverse(apBoneState->GetWorldMatrix());
  cMatrixf mtxBoneToBody =
      cMath::MatrixMul(mtxInvBone, apParentBody->GetWorldMatrix());

  // Attaching work differently for bones since they rely on base matrix and
  // animations. This sets up the basic properties and then the skeletal physics
  // needs to be turned on the mesh entity.
  apBoneState->SetBody(apParentBody);
  apBoneState->SetBodyMatrix(mtxBoneToBody);

  apParentBody->SetIsRagDoll(true);
  // apParentBody->SetCollideRagDoll(false);

  /////////////////////////////////////
  // Create collider body
  /*
  iPhysicsBody *pColliderBody =
  mpPhysicsWorld->CreateBody(apEntity->GetName()+"_collider_"+pBoneState->GetName(),pShape);
  pColliderBody->SetMass(0);
  pColliderBody->SetActive(false);
  pColliderBody->SetCollideCharacter(false);

  pBoneState->SetColliderBody(pColliderBody);
  */
}

//-----------------------------------------------------------------------

void cEntityLoader_Object::LoadAndAttachChildren(
    tinyxml2::XMLElement *apMainElem, iEntity3D *apEntityParent,
    cBoneState *apBoneStateParent, tEntity3DList &a_lstChildList,
    tNodeStateMap &a_mapBoneStates, bool abRemoveAttachedChild, bool abIsBody) {
  tinyxml2::XMLElement *pChildrenElem =
      apMainElem->FirstChildElement("Children");
  if (pChildrenElem == NULL)
    return;

  cMatrixf mtxInvParent;
  if (apEntityParent)
    mtxInvParent = cMath::MatrixInverse(apEntityParent->GetLocalMatrix());
  else
    mtxInvParent = cMath::MatrixInverse(apBoneStateParent->GetWorldMatrix());

  ///////////////////////////////
  // Iterate the children elements
  for (tinyxml2::XMLElement *pChildElem = pChildrenElem->FirstChildElement();
       pChildElem != NULL; pChildElem = pChildElem->NextSiblingElement()) {
    int lID = GetAttributeInt(pChildElem, "ID");

    //////////////////////////////////
    // Search for child entity
    bool bFound = false;
    for (tEntity3DListIt it = a_lstChildList.begin();
         it != a_lstChildList.end(); ++it) {
      //////////////////////////
      // If found attach and remove from list if set
      iEntity3D *pEntity = *it;
      if (pEntity->GetUniqueID() != lID)
        continue;

      // Attach
      if (apEntityParent) {
        if (pEntity->GetEntityType() == "SubMesh" &&
            mpMesh->GetSkeleton() == NULL && mpMesh->GetAnimationNum() > 0) {
          mbNodeAnimation = true;
          continue;
        } else {
          AttachEntityChild(apEntityParent, mtxInvParent, pEntity);
        }
      } else
        AttachBoneChild(apBoneStateParent, mtxInvParent, pEntity);

      // Final stuff
      if (abRemoveAttachedChild)
        a_lstChildList.erase(it);
      bFound = true;
      break;
    }

    //////////////////////////////////
    // Search for child bone
    if (abIsBody && bFound == false) {
      tNodeStateMapIt it = a_mapBoneStates.find(lID);
      if (it != a_mapBoneStates.end()) {
        iPhysicsBody *pParentBody = static_cast<iPhysicsBody *>(apEntityParent);

        cBoneState *pBoneState = it->second;
        AttachBoneToBody(pParentBody, mtxInvParent, pBoneState);
        bFound = true;

        a_mapBoneStates.erase(it);
      }
    }

    if (bFound == false) {
      if (apEntityParent)
        HPL_Warning("Resources", false,
                    "Could not find child with unique ID %d to attach to "
                    "entity '%s' in '%s'",
                    lID, apEntityParent->GetName().c_str(), msFileName.c_str());
      else
        HPL_Warning("Resources", false,
                    "Could not find child with unique ID %d to attach to bone "
                    "'%s' in '%s'",
                    lID, apBoneStateParent->GetName().c_str(),
                    msFileName.c_str());
    }
  }
}

//-----------------------------------------------------------------------

void cEntityLoader_Object::SetBodyProperties(iPhysicsBody *apBody,
                                             tinyxml2::XMLElement *apElem) {
  apBody->SetMatrix(
      GetMatrixFromVectors(GetAttributeVector3f(apElem, "WorldPos") * mvScale,
                           GetAttributeVector3f(apElem, "Rotation"), 1.0f));

  apBody->SetMass(GetAttributeFloat(apElem, "Mass", 1.0f));

  apBody->SetAngularDamping(GetAttributeFloat(apElem, "AngularDamping"));
  apBody->SetLinearDamping(GetAttributeFloat(apElem, "LinearDamping"));

  apBody->SetBlocksSound(GetAttributeBool(apElem, "BlocksSound", false));
  apBody->SetCollideCharacter(
      GetAttributeBool(apElem, "CollideCharacter", true));
  apBody->SetBlocksPathfinding(
      GetAttributeBool(apElem, "BlocksPathfinding", false));
  apBody->SetCollide(GetAttributeBool(apElem, "CollideNonCharacter", true));

  apBody->SetGravity(GetAttributeBool(apElem, "HasGravity", true));
  apBody->SetBuoyancyDensityMul(
      GetAttributeFloat(apElem, "BuoyancyDensityMul", 1.0));

  apBody->SetMaxAngularSpeed(GetAttributeFloat(apElem, "MaxAngularSpeed", 0));
  apBody->SetMaxLinearSpeed(GetAttributeFloat(apElem, "MaxLinearSpeed", 0));

  apBody->SetContinuousCollision(
      GetAttributeBool(apElem, "ContinuousCollision", true));

  apBody->SetPushedByCharacterGravity(
      GetAttributeBool(apElem, "PushedByCharacterGravity", false));

  apBody->SetVolatile(GetAttributeBool(apElem, "Volatile", false));

  apBody->SetUseSurfaceEffects(
      GetAttributeBool(apElem, "UseSurfaceEffects", true));

  apBody->SetGravityCanAttachCharacter(
      GetAttributeBool(apElem, "CanAttachCharacter", false));

  apBody->SetUniqueID(GetAttributeInt(apElem, "ID", -1));
}

//-----------------------------------------------------------------------

void cEntityLoader_Object::SetJointProperties(iPhysicsJoint *pJoint,
                                              tinyxml2::XMLElement *apJointElem,
                                              cWorld *apWorld) {
  tString t = GetAttributeString(apJointElem, "MoveSound", "");
  pJoint->SetMoveSound(t);
  pJoint->SetMinMoveSpeed(GetAttributeFloat(apJointElem, "MinMoveSpeed", 0.5f));
  pJoint->SetMinMoveFreq(GetAttributeFloat(apJointElem, "MinMoveFreq", 0.9f));
  pJoint->SetMinMoveVolume(
      GetAttributeFloat(apJointElem, "MinMoveVolume", 0.3f));
  pJoint->SetMinMoveFreqSpeed(
      GetAttributeFloat(apJointElem, "MinMoveFreqSpeed", 0.9f));
  pJoint->SetMaxMoveFreq(GetAttributeFloat(apJointElem, "MaxMoveFreq", 1.1f));
  pJoint->SetMaxMoveVolume(
      GetAttributeFloat(apJointElem, "MaxMoveVolume", 1.0f));
  pJoint->SetMaxMoveFreqSpeed(
      GetAttributeFloat(apJointElem, "MaxMoveFreqSpeed", 1.1f));
  pJoint->SetMiddleMoveSpeed(
      GetAttributeFloat(apJointElem, "MiddleMoveSpeed", 1.0f));
  pJoint->SetMiddleMoveVolume(
      GetAttributeFloat(apJointElem, "MiddleMoveVolume", 1.0f));
  pJoint->SetMoveSpeedType(cString::ToLowerCase(GetAttributeString(
                               apJointElem, "MoveType", "Linear")) == "angular"
                               ? ePhysicsJointSpeed_Angular
                               : ePhysicsJointSpeed_Linear);

  pJoint->SetStickyMinLimit(
      GetAttributeBool(apJointElem, "StickyMinLimit", false));
  pJoint->SetStickyMaxLimit(
      GetAttributeBool(apJointElem, "StickyMaxLimit", false));

  pJoint->SetBreakable(GetAttributeBool(apJointElem, "Breakable", false));
  pJoint->SetBreakForce(GetAttributeFloat(apJointElem, "BreakForce", 1000));
  pJoint->SetBreakSound(GetAttributeString(apJointElem, "BreakSound", ""));

  pJoint->SetLimitAutoSleep(
      GetAttributeBool(apJointElem, "LimitAutoSleep", false));
  pJoint->SetLimitAutoSleepDist(
      GetAttributeFloat(apJointElem, "LimitAutoSleepDist", 0.02f));
  pJoint->SetLimitAutoSleepNumSteps(
      GetAttributeInt(apJointElem, "LimitAutoSleepNumSteps", 10));

  pJoint->SetCollideBodies(
      GetAttributeBool(apJointElem, "CollideBodies", true));

  pJoint->GetMaxLimit()->msSound =
      GetAttributeString(apJointElem, "MaxLimitSound", "");
  pJoint->GetMaxLimit()->mfMaxSpeed =
      GetAttributeFloat(apJointElem, "MaxLimitMaxSpeed", 10.0f);
  pJoint->GetMaxLimit()->mfMinSpeed =
      GetAttributeFloat(apJointElem, "MaxLimit_MinSpeed", 20.0f);
  if (pJoint->GetMaxLimit()->mfMaxSpeed <= 0)
    pJoint->GetMaxLimit()->mfMaxSpeed = 0.01f;

  pJoint->GetMinLimit()->msSound =
      GetAttributeString(apJointElem, "MinLimitSound", "");
  pJoint->GetMinLimit()->mfMaxSpeed =
      GetAttributeFloat(apJointElem, "MinLimitMaxSpeed", 10.0f);
  pJoint->GetMinLimit()->mfMinSpeed =
      GetAttributeFloat(apJointElem, "MinLimitMinSpeed", 20.0f);
  if (pJoint->GetMinLimit()->mfMaxSpeed <= 0)
    pJoint->GetMinLimit()->mfMaxSpeed = 0.01f;

  pJoint->SetUniqueID(GetAttributeInt(apJointElem, "ID", -1));

  /////////////////////////////
  // Load all controllers
  // TODO!
  /*TiXmlElement *pControllerElem = pJointElem->FirstChildElement("Controller");
  for(; pControllerElem != NULL; pControllerElem =
  pControllerElem->NextSiblingElement("Controller"))
  {
          LoadController(pJoint,apWorld->GetPhysicsWorld(),pControllerElem);
  }*/
}

//-----------------------------------------------------------------------

ePhysicsControllerType GetControllerType(const char *apString) {
  if (apString == NULL)
    return ePhysicsControllerType_LastEnum;

  tString sName = apString;

  if (sName == "Pid")
    return ePhysicsControllerType_Pid;
  else if (sName == "Spring")
    return ePhysicsControllerType_Spring;

  return ePhysicsControllerType_LastEnum;
}

/////////////////////////

static ePhysicsControllerInput GetControllerInput(const char *apString) {
  if (apString == NULL)
    return ePhysicsControllerInput_LastEnum;

  tString sName = apString;

  if (sName == "JointAngle")
    return ePhysicsControllerInput_JointAngle;
  else if (sName == "JointDist")
    return ePhysicsControllerInput_JointDist;
  else if (sName == "LinearSpeed")
    return ePhysicsControllerInput_LinearSpeed;
  else if (sName == "AngularSpeed")
    return ePhysicsControllerInput_AngularSpeed;

  return ePhysicsControllerInput_LastEnum;
}

/////////////////////////

static ePhysicsControllerOutput GetControllerOutput(const char *apString) {
  if (apString == NULL)
    return ePhysicsControllerOutput_LastEnum;

  tString sName = apString;

  if (sName == "Force")
    return ePhysicsControllerOutput_Force;
  else if (sName == "Torque")
    return ePhysicsControllerOutput_Torque;

  return ePhysicsControllerOutput_LastEnum;
}

/////////////////////////

static ePhysicsControllerAxis GetControllerAxis(const char *apString) {
  if (apString == NULL)
    return ePhysicsControllerAxis_LastEnum;

  tString sName = apString;

  if (sName == "X")
    return ePhysicsControllerAxis_X;
  else if (sName == "Y")
    return ePhysicsControllerAxis_Y;
  else if (sName == "Z")
    return ePhysicsControllerAxis_Z;

  return ePhysicsControllerAxis_LastEnum;
}

/////////////////////////

static ePhysicsControllerEnd GetControllerEnd(const char *apString) {
  if (apString == NULL)
    return ePhysicsControllerEnd_Null;

  tString sName = apString;

  if (sName == "OnMax")
    return ePhysicsControllerEnd_OnMax;
  else if (sName == "OnMin")
    return ePhysicsControllerEnd_OnMin;
  else if (sName == "OnDest")
    return ePhysicsControllerEnd_OnDest;

  return ePhysicsControllerEnd_Null;
}

/////////////////////////

void cEntityLoader_Object::LoadController(iPhysicsJoint *apJoint,
                                          iPhysicsWorld *apPhysicsWorld,
                                          tinyxml2::XMLElement *apElem) {
  //////////////////////////////
  // Get the properties
  /*tString sName = cString::ToString(apElem->Attribute("Name"),"");
  bool bActive = cString::ToBool(apElem->Attribute("Active"),false);

  ePhysicsControllerType CtrlType =
  GetControllerType(apElem->Attribute("Type")); float fA=
  cString::ToFloat(apElem->Attribute("A"),0); float fB=
  cString::ToFloat(apElem->Attribute("B"),0); float fC=
  cString::ToFloat(apElem->Attribute("C"),0); int lIntegralSize =
  cString::ToInt(apElem->Attribute("IntegralSize"),1);

  ePhysicsControllerInput CtrlInput =
  GetControllerInput(apElem->Attribute("Input")); ePhysicsControllerAxis
  CtrlInputAxis = GetControllerAxis(apElem->Attribute("InputAxis")); float
  fDestValue = cString::ToFloat(apElem->Attribute("DestValue"),0); float
  fMaxOutput = cString::ToFloat(apElem->Attribute("MaxOutput"),0);

  ePhysicsControllerOutput CtrlOutput =
  GetControllerOutput(apElem->Attribute("Output")); ePhysicsControllerAxis
  CtrlOutputAxis = GetControllerAxis(apElem->Attribute("OutputAxis")); bool
  bMulMassWithOutput =
  cString::ToBool(apElem->Attribute("MulMassWithOutput"),false);

  ePhysicsControllerEnd CtrlEnd =
  GetControllerEnd(apElem->Attribute("EndType")); tString sNextCtrl =
  cString::ToString(apElem->Attribute("NextController"),"");

  bool bLogInfo = cString::ToBool(apElem->Attribute("LogInfo"),false);

  //Convert degrees to radians.
  if(CtrlInput == ePhysicsControllerInput_JointAngle) {
          fDestValue = cMath::ToRad(fDestValue);
  }

  //////////////////////////////
  // Create the controller
  iPhysicsController *pController =apPhysicsWorld->CreateController(sName);

  pController->SetType(CtrlType);

  pController->SetA(fA);
  pController->SetB(fB);
  pController->SetC(fC);

  pController->SetPidIntegralSize(lIntegralSize);

  pController->SetActive(bActive);
  pController->SetInputType(CtrlInput,CtrlInputAxis);
  pController->SetDestValue(fDestValue);

  pController->SetOutputType(CtrlOutput,CtrlOutputAxis);
  pController->SetMaxOutput(fMaxOutput);
  pController->SetMulMassWithOutput(bMulMassWithOutput);

  pController->SetEndType(CtrlEnd);
  pController->SetNextController(sNextCtrl);

  pController->SetLogInfo(bLogInfo);

  apJoint->AddController(pController);

  //Log("Controller: %s active: %d val: %f %f %f input: %d %d output: %d %d\n",
  //	sName.c_str(),bActive, fA,fB,fC, (int)CtrlInput, (int)CtrlInputAxis,
  (int)CtrlOutput,(int)CtrlOutputAxis);*/
}

//-----------------------------------------------------------------------

eAnimationEventType
cEntityLoader_Object::GetAnimationEventType(const char *apString) {
  if (apString == NULL)
    return eAnimationEventType_LastEnum;

  tString sName = apString;
  sName = cString::ToLowerCase(sName);

  if (sName == "playsound") {
    return eAnimationEventType_PlaySound;
  }

  HPL_Warning("Resources", false, "Animation event type '%s' does not exist!",
              apString);
  return eAnimationEventType_LastEnum;
}

//-----------------------------------------------------------------------

void cEntityLoader_Object::LoadUserVariables(tinyxml2::XMLElement *apRootElem) {
  tinyxml2::XMLElement *pVarRootElem =
      apRootElem->FirstChildElement("UserDefinedVariables");
  if (pVarRootElem == NULL) {
    HPL_Warning("Resources", false,
                "Can not find a use variable root element!");
    return;
  }

  msEntityType = GetAttributeString(pVarRootElem, "EntityType");
  msEntitySubType = GetAttributeString(pVarRootElem, "EntitySubType");

  LoadVariables(pVarRootElem);
}

//-----------------------------------------------------------------------
} // namespace hpl
