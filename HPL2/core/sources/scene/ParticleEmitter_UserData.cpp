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

// NEW
#include "graphics/Graphics.h"
#include "system/Trace.h"
// ---
#include "scene/ParticleEmitter_UserData.h"
// #include "graphics/Mesh.h"
// #include "graphics/SubMesh.h"

#include <tinyxml2.h>

#include <algorithm>
#include <cmath>

#include "resources/LowLevelResources.h"
#include "resources/MaterialManager.h"
#include "resources/Resources.h"
// #include "resources/MeshManager.h"

#include "physics/PhysicsBody.h"
#include "physics/PhysicsWorld.h"

#include "scene/ParticleSystem.h"
#include "scene/World.h"

#include "math/Math.h"
#include "scene/ParticleLifeCurve.h"

#include "system/String.h"

namespace hpl {

//////////////////////////////////////////////////////////////////////////
// LOADER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cParticleEmitterData_UserData::cParticleEmitterData_UserData(
    const tString &asName, cResources *apResources, cGraphics *apGraphics)
    : iParticleEmitterData(asName, apResources, apGraphics) {}

//-----------------------------------------------------------------------

iParticleEmitter *cParticleEmitterData_UserData::Create(tString asName,
                                                        cVector3f avSize) {
  iParticleEmitter *pPE =
      hplNew(cParticleEmitter_UserData,
             (asName, &mvMaterials, avSize, mpGraphics, mpResources, this));

  cMatrixf mtxOffset =
      cMath::MatrixRotate(mvAngleOffset, eEulerRotationOrder_XYZ);
  mtxOffset.SetTranslation(mvPosOffset);
  pPE->SetMatrix(mtxOffset);

  return pPE;
}

//////////////////////////

// NEW
static ePEType GetPEType(const char *apString) {
  if (apString == NULL)
    return ePEType_Normal;
  tString sType = cString::ToLowerCase(apString);

  if (sType == "beam")
    return ePEType_Beam;
  else if (sType == "normal")
    return ePEType_Normal;

  return ePEType_Normal;
}

// ---

/////////////////////////

static ePEStartPosType GetStartPosType(const char *apString) {
  if (apString == NULL)
    return ePEStartPosType_Box;

  tString sType = cString::ToLowerCase(apString);

  if (sType == "box")
    return ePEStartPosType_Box;
  else if (sType == "sphere")
    return ePEStartPosType_Sphere;

  return ePEStartPosType_Box;
}

/////////////////////////

static eParticleEmitterCoordSystem GetCoordSystem(const char *apString) {
  if (apString == NULL)
    return eParticleEmitterCoordSystem_World;

  tString sType = cString::ToLowerCase(apString);

  if (sType == "world")
    return eParticleEmitterCoordSystem_World;
  else if (sType == "local")
    return eParticleEmitterCoordSystem_Local;

  return eParticleEmitterCoordSystem_World;
}

/////////////////////////

static ePEDeathType GetDeathType(const char *apString) {
  if (apString == NULL)
    return ePEDeathType_Age;

  tString sType = cString::ToLowerCase(apString);

  if (sType == "age")
    return ePEDeathType_Age;

  return ePEDeathType_Age;
}

/////////////////////////

static eParticleEmitterType GetDrawType(const char *apString) {
  if (apString == NULL)
    return eParticleEmitterType_DynamicPoint;

  tString sType = cString::ToLowerCase(apString);

  if (sType == "point")
    return eParticleEmitterType_DynamicPoint;
  else if (sType == "line")
    return eParticleEmitterType_Line;
  else if (sType == "axis")
    return eParticleEmitterType_Axis;

  return eParticleEmitterType_DynamicPoint;
}

/////////////////////////

static ePEGravityType GetGravityType(const char *apString) {
  if (apString == NULL)
    return ePEGravityType_None;

  tString sType = cString::ToLowerCase(apString);

  if (sType == "none")
    return ePEGravityType_None;
  else if (sType == "vector")
    return ePEGravityType_Vector;
  else if (sType == "center")
    return ePEGravityType_Center;

  return ePEGravityType_None;
}

/////////////////////////

static ePESubDivType GetSubDivType(const char *apString) {
  if (apString == NULL)
    return ePESubDivType_Random;

  tString sType = cString::ToLowerCase(apString);

  if (sType == "random")
    return ePESubDivType_Random;
  else if (sType == "animation")
    return ePESubDivType_Animation;

  return ePESubDivType_Random;
}

////////////////////////
/// NEW

static ePEPartSpinType GetPartSpinType(const char *apString) {
  if (apString == NULL)
    return ePEPartSpinType_Constant;

  tString sType = cString::ToLowerCase(apString);

  if (sType == "constant")
    return ePEPartSpinType_Constant;
  else if (sType == "movement")
    return ePEPartSpinType_Movement;

  return ePEPartSpinType_Constant;
}

/// ---

/////////////////////////

static eEasing GetEasing(tinyxml2::XMLElement *apElement, const char *asName) {
  return cMath::ToEasing(apElement->Attribute(asName));
}

/////////////////////////

void cParticleEmitterData_UserData::LoadFromElement(
    tinyxml2::XMLElement *apElement, int alVersion) {
  ///////// GENERAL /////////////
  msName = cString::ToString(apElement->Attribute("Name"), "");

  // NEW

  mPEType = GetPEType(apElement->Attribute("PEType"));

  // ---

  mlMaxParticleNum = cString::ToInt(apElement->Attribute("MaxParticleNum"), 1);

  mbRespawn = cString::ToBool(apElement->Attribute("Respawn"), false);

  mfParticlesPerSecond =
      cString::ToFloat(apElement->Attribute("ParticlesPerSecond"), 1);
  mfStartTimeOffset =
      cString::ToFloat(apElement->Attribute("StartTimeOffset"), 0);

  mfWarmUpTime = cString::ToFloat(apElement->Attribute("WarmUpTime"), 0);
  mfWarmUpStepsPerSec =
      cString::ToFloat(apElement->Attribute("WarmUpStepsPerSec"), 60);
  if (mfWarmUpStepsPerSec < 1)
    mfWarmUpStepsPerSec = 1;

  mfMinPauseLength =
      cString::ToFloat(apElement->Attribute("MinPauseLength"), 0);
  mfMaxPauseLength =
      cString::ToFloat(apElement->Attribute("MaxPauseLength"), 0);

  mfMinPauseInterval =
      cString::ToFloat(apElement->Attribute("MinPauseInterval"), 0);
  mfMaxPauseInterval =
      cString::ToFloat(apElement->Attribute("MaxPauseInterval"), 0);

  mvPosOffset = cString::ToVector3f(apElement->Attribute("PosOffset"), 0);
  mvAngleOffset = cString::ToVector3f(apElement->Attribute("AngleOffset"), 0);
  mvAngleOffset.x = cMath::ToRad(mvAngleOffset.x);
  mvAngleOffset.y = cMath::ToRad(mvAngleOffset.y);
  mvAngleOffset.z = cMath::ToRad(mvAngleOffset.z);

  /////////// MATERIAL  ////////
  int lMaterialNum = cString::ToInt(apElement->Attribute("MaterialNum"), 1);
  float fAnimationLength =
      cString::ToFloat(apElement->Attribute("AnimationLength"), 1);
  tString sMaterial = cString::ToString(apElement->Attribute("Material"), "");

  mvSubDiv = cString::ToVector2l(apElement->Attribute("SubDiv"), 1);
  mSubDivType = GetSubDivType(apElement->Attribute("SubDivType"));

  if (lMaterialNum <= 1) {
    sMaterial = cString::SetFileExt(sMaterial, "mat");
    SharedResourceHandle<cMaterial> pMaterial =
        mpResources->GetMaterialManager()->CreateMaterial(sMaterial);

    // iParticleEmitterData owns its materials as raw pointers (freed in its
    // dtor); hand the reference over via Release().
    if (pMaterial)
      mvMaterials.push_back(pMaterial.Release());
  } else {
    for (int i = 1; i < lMaterialNum + 1; ++i) {
      tString sFileName;
      if (i > 9)
        sFileName = sMaterial + cString::ToString(i);
      else
        sFileName = sMaterial + "0" + cString::ToString(i);

      sFileName = cString::SetFileExt(sFileName, "mat");

      SharedResourceHandle<cMaterial> pMaterial =
          mpResources->GetMaterialManager()->CreateMaterial(sFileName);
      if (pMaterial)
        mvMaterials.push_back(pMaterial.Release());
    }
  }

  // HPL3 takes the atlas grid from the first material's UVSubDivs. The
  // emitter's own SubDiv is only used when the material does not set one.
  if (!mvMaterials.empty()) {
    const cVector2l &vGrid = mvMaterials[0]->GetUvSubDivs();
    if (vGrid.x > 0 && vGrid.y > 0)
      mvSubDiv = vGrid;
  }

  mfFrameStep = 1 / (fAnimationLength / (float)mvMaterials.size());
  mfMaxFrameTime = ((float)mvMaterials.size()) - 0.0001f;

  ///////// START POS //////////
  mStartPosType = GetStartPosType(apElement->Attribute("StartPosType"));

  mvMinStartPos = cString::ToVector3f(apElement->Attribute("MinStartPos"), 0);
  mvMaxStartPos = cString::ToVector3f(apElement->Attribute("MaxStartPos"), 0);

  mvMinStartAngles =
      cString::ToVector2f(apElement->Attribute("MinStartAngles"), 0);
  mvMaxStartAngles =
      cString::ToVector2f(apElement->Attribute("MaxStartAngles"), 0);
  mvMinStartAngles.x = cMath::ToRad(mvMinStartAngles.x);
  mvMinStartAngles.y = cMath::ToRad(mvMinStartAngles.y);
  mvMaxStartAngles.x = cMath::ToRad(mvMaxStartAngles.x);
  mvMaxStartAngles.y = cMath::ToRad(mvMaxStartAngles.y);

  mfMinStartRadius =
      cString::ToFloat(apElement->Attribute("MinStartRadius"), 0);
  mfMaxStartRadius =
      cString::ToFloat(apElement->Attribute("MaxStartRadius"), 0);

  mvMinOffset = cString::ToVector2f(apElement->Attribute("MinOffset"), 0);
  mvMaxOffset = cString::ToVector2f(apElement->Attribute("MaxOffset"), 0);

  // NEW
  //		cMesh *mshTempMesh =
  //mpResources->GetMeshManager()->CreateMesh("character_roach.dae");
  //		mVBMeshData =
  //mshTempMesh->GetSubMeshName("polySurfaceShape38")->GetVertexBuffer();
  //		mpfMeshVtxData =
  //mVBMeshData->GetArray(eVertexElementFlag_Position);

  // ---

  /////////// MOVEMENT ////////
  mStartVelType = GetStartPosType(apElement->Attribute("StartVelType"));

  mvMinStartVel = cString::ToVector3f(apElement->Attribute("MinStartVel"), 0);
  mvMaxStartVel = cString::ToVector3f(apElement->Attribute("MaxStartVel"), 0);

  mvMinStartVelAngles =
      cString::ToVector2f(apElement->Attribute("MinStartVelAngles"), 0);
  mvMaxStartVelAngles =
      cString::ToVector2f(apElement->Attribute("MaxStartVelAngles"), 0);
  mvMinStartVelAngles.x = cMath::ToRad(mvMinStartVelAngles.x);
  mvMinStartVelAngles.y = cMath::ToRad(mvMinStartVelAngles.y);
  mvMaxStartVelAngles.x = cMath::ToRad(mvMaxStartVelAngles.x);
  mvMaxStartVelAngles.y = cMath::ToRad(mvMaxStartVelAngles.y);

  mfMinStartVelSpeed =
      cString::ToFloat(apElement->Attribute("MinStartVelSpeed"), 0);
  mfMaxStartVelSpeed =
      cString::ToFloat(apElement->Attribute("MaxStartVelSpeed"), 0);

  mfMinSpeedMultiply =
      cString::ToFloat(apElement->Attribute("MinSpeedMultiply"), 0);
  mfMaxSpeedMultiply =
      cString::ToFloat(apElement->Attribute("MaxSpeedMultiply"), 0);

  mvMinStartAcc = cString::ToVector3f(apElement->Attribute("MinStartAcc"), 0);
  mvMaxStartAcc = cString::ToVector3f(apElement->Attribute("MaxStartAcc"), 0);

  mfMinVelMaximum = cString::ToFloat(apElement->Attribute("MinVelMaximum"), 0);
  mfMaxVelMaximum = cString::ToFloat(apElement->Attribute("MaxVelMaximum"), 0);

  mbUsesDirection =
      cString::ToBool(apElement->Attribute("UsesDirection"), false);

  mGravityType = GetGravityType(apElement->Attribute("GravityType"));

  mvGravityAcc = cString::ToVector3f(apElement->Attribute("GravityAcc"), 0);

  mCoordSystem = GetCoordSystem(apElement->Attribute("CoordSystem"));

  mvStartRelVelocity =
      cString::ToVector3f(apElement->Attribute("StartRelVelocity"), 1);
  mvMiddleRelVelocity =
      cString::ToVector3f(apElement->Attribute("MiddleRelVelocity"), 1);
  mvEndRelVelocity =
      cString::ToVector3f(apElement->Attribute("EndRelVelocity"), 1);
  mfMiddleRelVelocityTime =
      cString::ToFloat(apElement->Attribute("MiddleRelVelocityTime"), 0);
  mfMiddleRelVelocityLength =
      cString::ToFloat(apElement->Attribute("MiddleRelVelocityLength"), 0);
  mStartToMiddleVelocityEasing =
      GetEasing(apElement, "StartToMiddleVelocityEasing");
  mMiddleToEndVelocityEasing =
      GetEasing(apElement, "MiddleToEndVelocityEasing");

  // NEW

  mbUsePartSpin = cString::ToBool(apElement->Attribute("UsePartSpin"), false);
  mPartSpinType = GetPartSpinType(apElement->Attribute("PartSpinType"));
  mfMinSpinRange = cString::ToFloat(apElement->Attribute("MinSpinRange"), 0);
  mfMaxSpinRange = cString::ToFloat(apElement->Attribute("MaxSpinRange"), 0);

  mbUseRevolution =
      cString::ToBool(apElement->Attribute("UseRevolution"), false);
  mvMinRevVel = cString::ToVector3f(apElement->Attribute("MinRevVel"), 0);
  mvMaxRevVel = cString::ToVector3f(apElement->Attribute("MaxRevVel"), 0);

  // ---

  /////////// LIFESPAN ////////
  mfMinLifeSpan = cString::ToFloat(apElement->Attribute("MinLifeSpan"), 0);
  mfMaxLifeSpan = cString::ToFloat(apElement->Attribute("MaxLifeSpan"), 0);

  mDeathType = GetDeathType(apElement->Attribute("DeathType"));

  msDeathPS = cString::ToString(apElement->Attribute("DeathPS"), "");

  /////////// RENDERING ////////
  mDrawType = GetDrawType(apElement->Attribute("DrawType"));

  // eParticleEmitterType Heading
  // cVector2l subdivisions.

  mvMinStartSize = cString::ToVector2f(apElement->Attribute("MinStartSize"), 1);
  mvMaxStartSize = cString::ToVector2f(apElement->Attribute("MaxStartSize"), 1);

  mbKeepAspectRatio =
      cString::ToBool(apElement->Attribute("KeepAspectRatio"), false);

  if (alVersion == 100) {
    // Legacy files: one uniform scale, linear curve.
    mvStartRelSize = cString::ToFloat(apElement->Attribute("StartRelSize"), 0);
    mvMiddleRelSize =
        cString::ToFloat(apElement->Attribute("MiddleRelSize"), 0);
    mvEndRelSize = cString::ToFloat(apElement->Attribute("EndRelSize"), 0);
    mStartToMiddleSizeEasing = eEasing_Linear;
    mMiddleToEndSizeEasing = eEasing_Linear;
  } else {
    mvStartRelSize =
        cString::ToVector2f(apElement->Attribute("StartRelSize"), 0);
    mvMiddleRelSize =
        cString::ToVector2f(apElement->Attribute("MiddleRelSize"), 0);
    mvEndRelSize = cString::ToVector2f(apElement->Attribute("EndRelSize"), 0);
    mStartToMiddleSizeEasing = GetEasing(apElement, "StartToMiddleSizeEasing");
    mMiddleToEndSizeEasing = GetEasing(apElement, "MiddleToEndSizeEasing");
  }
  mfMiddleRelSizeTime =
      cString::ToFloat(apElement->Attribute("MiddleRelSizeTime"), 0);
  mfMiddleRelSizeLength =
      cString::ToFloat(apElement->Attribute("MiddleRelSizeLength"), 0);

  mbMultiplyRGBWithAlpha =
      cString::ToBool(apElement->Attribute("MultiplyRGBWithAlpha"), false);

  /////////// COLOR  ////////

  mMinStartColor =
      cString::ToColor(apElement->Attribute("MinStartColor"), cColor(1, 1));
  mMaxStartColor =
      cString::ToColor(apElement->Attribute("MaxStartColor"), cColor(1, 1));

  mfMinStartBrightness =
      cString::ToFloat(apElement->Attribute("MinStartBrightness"), 1);
  mfMaxStartBrightness =
      cString::ToFloat(apElement->Attribute("MaxStartBrightness"), 1);
  mbKeepColorDiagonal =
      cString::ToBool(apElement->Attribute("KeepColorDiagonal"), false);
  mbUseHSB = cString::ToBool(apElement->Attribute("UseHSB"), false);

  mStartRelColor =
      cString::ToColor(apElement->Attribute("StartRelColor"), cColor(1, 1));
  mMiddleRelColor =
      cString::ToColor(apElement->Attribute("MiddleRelColor"), cColor(1, 1));
  mfMiddleRelColorTime =
      cString::ToFloat(apElement->Attribute("MiddleRelColorTime"), 0);
  mfMiddleRelColorLength =
      cString::ToFloat(apElement->Attribute("MiddleRelColorLength"), 0);
  mEndRelColor =
      cString::ToColor(apElement->Attribute("EndRelColor"), cColor(1, 1));
  mStartToMiddleColorEasing = GetEasing(apElement, "StartToMiddleColorEasing");
  mMiddleToEndColorEasing = GetEasing(apElement, "MiddleToEndColorEasing");

  /////////// COLLISION  ////////
  mbCollides = cString::ToBool(apElement->Attribute("Collides"), false);

  mfMinBounceAmount =
      cString::ToFloat(apElement->Attribute("MinBounceAmount"), 0);
  mfMaxBounceAmount =
      cString::ToFloat(apElement->Attribute("MaxBounceAmount"), 0);

  mlMinCollisionMax =
      cString::ToInt(apElement->Attribute("MinCollisionMax"), 0);
  mlMaxCollisionMax =
      cString::ToInt(apElement->Attribute("MaxCollisionMax"), 0);

  mlCollisionUpdateRate =
      cString::ToInt(apElement->Attribute("CollisionUpdateRate"), 0);

  // NEW
  ////////// BEAM SPECIFIC //////////

  mbUseBeamNoise = cString::ToBool(apElement->Attribute("UseBeamNoise"), false);

  mlLowFreqPoints = cString::ToInt(apElement->Attribute("LowFreqPoints"), 4);
  mlHighFreqPoints = cString::ToInt(apElement->Attribute("HighFreqPoints"), 5);

  mvMinLowFreqNoise =
      cString::ToVector3f(apElement->Attribute("MinLowFreqNoise"), 0);
  mvMaxLowFreqNoise =
      cString::ToVector3f(apElement->Attribute("MaxLowFreqNoise"), 0);

  mvMinHighFreqNoise =
      cString::ToVector3f(apElement->Attribute("MinHighFreqNoise"), 0);
  mvMaxHighFreqNoise =
      cString::ToVector3f(apElement->Attribute("MaxHighFreqNoise"), 0);

  // ---
}

//-----------------------------------------------------------------------

bool cParticleEmitterData_UserData::OnIntersect(iPhysicsBody *pBody,
                                                cPhysicsRayParams *apParams) {
  if (pBody->IsActive() == false || pBody->GetCollide() == false ||
      pBody->IsCharacter()) {
    return true;
  }

  if (mfShortestDist > apParams->mfDist) {
    mbIntersected = true;
    mfShortestDist = apParams->mfDist;
    *mpIntersectPos = apParams->mvPoint;
    *mpIntersectNormal = apParams->mvNormal;
  }

  return true;
}

bool cParticleEmitterData_UserData::CheckCollision(
    const cVector3f &avStart, const cVector3f &avEnd,
    iPhysicsWorld *apPhysicsWorld, cVector3f *apNormalVec,
    cVector3f *apPosVec) {
  cVector3f vNormal;
  mfShortestDist = 99999.0f;
  mbIntersected = false;

  mpIntersectPos = apPosVec;
  mpIntersectNormal = apNormalVec;

  if (apPhysicsWorld == nullptr)
    return false;

  apPhysicsWorld->CastRay(this, avStart, avEnd, true, true, true);

  return mbIntersected;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cParticleEmitter_UserData::cParticleEmitter_UserData(
    tString asName, tMaterialVec *apMaterials, cVector3f avSize,
    cGraphics *apGraphics, cResources *apResources,
    cParticleEmitterData_UserData *apData)
    : iParticleEmitter(asName, apMaterials, apData->mlMaxParticleNum, avSize,
                       apGraphics, apResources) {
  mpData = apData;

  mvDrawSize = 1;

  mfTime = 0;

  mfCreateCount = 0;

  mfPauseCount = 0;
  mfPauseWaitCount = 0;
  mbPaused = false;

  mfCollideCount = 1.0f / (float)std::max(mpData->mlCollisionUpdateRate, 1);

  mCoordSystem = apData->mCoordSystem;

  mbMultiplyRGBWithAlpha = apData->mbMultiplyRGBWithAlpha;

  mDrawType = apData->mDrawType;

  mbUsesDirection = apData->mbUsesDirection;

  // mbDying = !apData->mbRespawn;
  mbRespawn = apData->mbRespawn;

  SetSubDivUV(mpData->mvSubDiv);

  // NEW
  mbUsePartSpin = apData->mbUsePartSpin;
  mbUseRevolution = apData->mbUseRevolution;

  mPEType = apData->mPEType;

  // Calculate max size of particles.
  // Calculate max size of particles. Eased curves stay within their end
  // points except the overshooting ones (Back, Elastic); allow for those.
  cVector2f vSizeMul(
      std::max({apData->mvStartRelSize.x, apData->mvMiddleRelSize.x,
                apData->mvEndRelSize.x}),
      std::max({apData->mvStartRelSize.y, apData->mvMiddleRelSize.y,
                apData->mvEndRelSize.y}));
  auto Overshoots = [](eEasing aE) {
    return aE >= eEasing_BackIn && aE <= eEasing_ElasticInOut;
  };
  if (Overshoots(apData->mStartToMiddleSizeEasing) ||
      Overshoots(apData->mMiddleToEndSizeEasing))
    vSizeMul = vSizeMul * 1.5f;
  // The billboard offset moves the quad by up to offset * size.
  const float fOffset = std::max(
      {std::fabs(apData->mvMinOffset.x), std::fabs(apData->mvMaxOffset.x),
       std::fabs(apData->mvMinOffset.y), std::fabs(apData->mvMaxOffset.y)});
  mvMaxDrawSize = apData->mvMaxStartSize * vSizeMul * (1 + fOffset);

  /*		int i = 0;
                  int j = 0;
                  int k = 0;
                  switch ( mPEType )
                  {
                          case ePEType_Beam:
                                  hplDelete(mpVtxBuffer);
     // Destroy the current Vertex Buffer, as it's filled with quads we don't
     need now :)

                  if ( apData->mbUseBeamNoise )
                                  {
                      // Calculate the Frequency Points Lookup Table, this is
     needed to create the Vertex Buffer.It is also needed by every beam particle
     created,
                                          // as it needs to know the type and
     index of each when updating. while ( (i < apData->mlLowFreqPoints)  && (j <
     apData->mlHighFreqPoints) )
                                          {
                                                  float fLowRelPos = (float) i /
     (apData->mlLowFreqPoints -1 ); float fHighRelPos = (float) j /
     (apData->mlHighFreqPoints -1 ); float fLastLowRelPos = 0.0f;

                                                  tBeamNoisePoint tempBNP;

                          //			tempBNP.lLowFreqNoiseIdx = i;
                          //			tempBNP.lHighFreqNoiseIdx = j;
                                                  tempBNP.fRelToBendPos =
     (fHighRelPos-fLastLowRelPos)/(fLowRelPos-fLastLowRelPos);

                                                  if ( fLowRelPos <= fHighRelPos
     )
                                                  {
                                                          if ( fLowRelPos ==
     fHighRelPos )
                                                          {
                                                                  tempBNP.noiseType
     = ePENoiseType_Both;
                                                                  ++i;
                                                                  ++j;
                                                          }
                                                          else
                                                          {
                                                                  tempBNP.noiseType
     = ePENoiseType_LowFreq;
                                                                  ++i;
                                                          }

                                                          tempBNP.fRelToBeamPos
     = fLowRelPos; apData->mvLFIndices.push_back (k);

                                                  }
                                                  else
                                                  {
                                                          tempBNP.fRelToBeamPos
     = fHighRelPos; tempBNP.noiseType = ePENoiseType_HighFreq;
                                                          ++j;
                                                  }

                                                  fLastLowRelPos = fLowRelPos;


                                                  mpData->mvBeamNoisePoints.push_back(tempBNP);
                                                  ++k;
                                          }
                                  }
                                  else
                                  {
                      tBeamNoisePoint tempBNP;

                                          tempBNP.fRelToBeamPos = 0.0f;
                                          tempBNP.fRelToBendPos = 0.0f;
                                          tempBNP.noiseType = ePENoiseType_None;

                                          mpData->mvBeamNoisePoints.push_back(tempBNP);

                                          tempBNP.fRelToBeamPos = 1.0f;
                                          tempBNP.fRelToBendPos = 1.0f;
                                          tempBNP.noiseType = ePENoiseType_None;

                                          mpData->mvBeamNoisePoints.push_back(tempBNP);
                                  }

                                  mpVtxBuffer = new cVertexBuffer (
     eVertexElementFlag_Position,		// Now that we know how many
     points we have, we create the Vertex Buffer eVertexBufferDrawType_Tri,
     eVertexBufferUsageType_Stream,
                                                  mlMaxParticles*mpData->mvBeamNoisePoints.size()*2,
     mlMaxParticles*(mpData->mvBeamNoisePoints.size()-1)*6);

                                  for ( int i = 0; i < (int) mlMaxParticles; ++i
     )
                                  {
                                          for ( int j = 0; j < (int)
     mpData->mvBeamNoisePoints.size()-1; ++j )
                                          {
                                                  int lStart = j*2;
                                                  mpVtxBuffer->AddIndex(lStart);
     // Half quad ( tri ) mpVtxBuffer->AddIndex(lStart+1);
                                                  mpVtxBuffer->AddIndex(lStart+3);

                                                  mpVtxBuffer->AddIndex(lStart+3);
     // The other half mpVtxBuffer->AddIndex(lStart+2);
                                                  mpVtxBuffer->AddIndex(lStart);
                                          }

                                  }

                                  for ( int i = 0; i < (int) mlMaxParticles; ++i
     )
                                  {
                                          for (int j = 0; j < (int)
     mpData->mvBeamNoisePoints.size(); ++j )
                                          {
                                                  mpVtxBuffer->AddVertex(eVertexElementFlag_Texture0,
     cVector2f(mpData->mvBeamNoisePoints[j].fRelToBeamPos,1));
                                                  mpVtxBuffer->AddVertex(eVertexElementFlag_Texture0,
     cVector2f(mpData->mvBeamNoisePoints[j].fRelToBeamPos,0));
                                          }
                                  }

                                  for ( int i = 0; i < (int) mlMaxParticles; ++i
     )
                                  {
                                          for (int j = 0; j < (int)
     mpData->mvBeamNoisePoints.size()*2; ++j )
                                          {
                          mpVtxBuffer->AddVertex(eVertexElementFlag_Position,
     0); mpVtxBuffer->AddColor(eVertexElementFlag_Color0, cColor(1,1));
                                          }
                                  }

                                  mpVtxBuffer->Compile(0);





                                  break;
                          case ePEType_Normal:
                                  break;
                          default:
                                  break;
                          }
  */
  // ---
}

//-----------------------------------------------------------------------

cParticleEmitter_UserData::~cParticleEmitter_UserData() {}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

bool cParticleEmitter_UserData::IsDying() {
  if (mbRespawn == false || mbDying)
    return true;

  return false;
}

//-----------------------------------------------------------------------

void cParticleEmitter_UserData::Kill() { mbRespawn = false; }

//-----------------------------------------------------------------------

float cParticleEmitter_UserData::GetMaxParticleLife() {
  return mpData->mfMaxLifeSpan;
}

//-----------------------------------------------------------------------

void cParticleEmitter_UserData::SpawnSubParticles() {
  if (mvDeathPositions.empty())
    return;
  if (mpWorld == NULL || mpData->msDeathPS.empty()) {
    mvDeathPositions.clear();
    return;
  }

  // Swap out first: creating systems may re-enter particle code.
  std::vector<cVector3f> vPositions;
  vPositions.swap(mvDeathPositions);

  for (const cVector3f &vPos : vPositions) {
    cParticleSystem *pPS = mpWorld->CreateParticleSystem(
        GetName() + "_Death", mpData->msDeathPS, cVector3f(1, 1, 1));
    if (pPS == NULL)
      continue;
    pPS->SetPosition(vPos);

    // A death system that respawns would live forever, once per dead particle.
    if (pPS->GetData() && pPS->GetData()->HasRespawningEmitters()) {
      HPL_Warning(
          "Scene", false,
          "Death particle system '%s' has respawning emitters; not spawned.",
          mpData->msDeathPS.c_str());
      pPS->KillInstantly();
    }
  }
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cMatrixf cParticleEmitter_UserData::GetStartMatrix() {
  // Local particles live in the emitter's own space (rendering applies
  // the emitter's world matrix), so they start from its origin.
  if (mpData->mCoordSystem == eParticleEmitterCoordSystem_World)
    return GetWorldMatrix();
  return cMatrixf::Identity;
}

//-----------------------------------------------------------------------

namespace {
float AgeOf(const cParticle *apParticle) {
  if (apParticle->mfStartLife <= 0)
    return 1;
  return 1.0f - apParticle->mfLife / apParticle->mfStartLife;
}
} // namespace

//-----------------------------------------------------------------------

void cParticleEmitter_UserData::SetParticleDefaults(cParticle *apParticle) {
  ///////////////////////////////////
  // Start Color
  //  Brightness scales rgb only, by its square root, so it acts on
  //  perceived intensity.
  if (mpData->mbUseHSB) {
    cVector3f vMinHSB = cMath::RGBToHSB(mpData->mMinStartColor);
    cVector3f vMaxHSB = cMath::RGBToHSB(mpData->mMaxStartColor);
    // Go the short way round the hue circle.
    const float fHueDiff = vMaxHSB.x - vMinHSB.x;
    if (fHueDiff > 180)
      vMaxHSB.x -= 360;
    else if (fHueDiff < -180)
      vMaxHSB.x += 360;

    cVector3f vHSB;
    float fBrightness, fAlpha;
    if (mpData->mbKeepColorDiagonal) {
      const float fT = cMath::RandRectf(0, 1);
      vHSB = vMinHSB * (1 - fT) + vMaxHSB * fT;
      fBrightness = mpData->mfMinStartBrightness * (1 - fT) +
                    mpData->mfMaxStartBrightness * fT;
      fAlpha =
          mpData->mMinStartColor.a * (1 - fT) + mpData->mMaxStartColor.a * fT;
    } else {
      vHSB = cMath::RandRectVector3f(vMinHSB, vMaxHSB);
      fBrightness = cMath::RandRectf(mpData->mfMinStartBrightness,
                                     mpData->mfMaxStartBrightness);
      fAlpha =
          cMath::RandRectf(mpData->mMinStartColor.a, mpData->mMaxStartColor.a);
    }
    vHSB.x = cMath::Wrap(vHSB.x, 0, 360);

    const float fBrightMul = std::sqrt(std::max(fBrightness, 0.0f));
    const cColor rgb = cMath::HSBToRGB(vHSB);
    apParticle->mStartColor = cColor(rgb.r * fBrightMul, rgb.g * fBrightMul,
                                     rgb.b * fBrightMul, fAlpha);
  } else {
    cColor col;
    float fBrightness;
    if (mpData->mbKeepColorDiagonal) {
      const float fT = cMath::RandRectf(0, 1);
      col = mpData->mMinStartColor * (1 - fT) + mpData->mMaxStartColor * fT;
      fBrightness = mpData->mfMinStartBrightness * (1 - fT) +
                    mpData->mfMaxStartBrightness * fT;
    } else {
      fBrightness = cMath::RandRectf(mpData->mfMinStartBrightness,
                                     mpData->mfMaxStartBrightness);
      col =
          cMath::RandRectColor(mpData->mMinStartColor, mpData->mMaxStartColor);
    }
    const float fBrightMul = std::sqrt(std::max(fBrightness, 0.0f));
    col.r *= fBrightMul;
    col.g *= fBrightMul;
    col.b *= fBrightMul;
    apParticle->mStartColor = col;
  }
  apParticle->mColor =
      ParticleLinearColor(apParticle->mStartColor * mpData->mStartRelColor);

  ///////////////////////////////////
  // Start Size
  if (mpData->mvMinStartSize.y == 0 && mpData->mvMaxStartSize.y == 0) {
    apParticle->mvStartSize =
        cMath::RandRectf(mpData->mvMinStartSize.x, mpData->mvMaxStartSize.x);
  } else if (mpData->mbKeepAspectRatio) {
    const float fT = cMath::RandRectf(0, 1);
    apParticle->mvStartSize =
        mpData->mvMinStartSize * (1 - fT) + mpData->mvMaxStartSize * fT;
  } else {
    apParticle->mvStartSize =
        cMath::RandRectVector2f(mpData->mvMinStartSize, mpData->mvMaxStartSize);
  }
  apParticle->mvSize = apParticle->mvStartSize * mpData->mvStartRelSize;

  ////////////////////////////////////
  // Start sub division
  if (mvSubDivUV.size() > 1) {
    if (mpData->mSubDivType == ePESubDivType_Animation) {
      apParticle->mlSubDivNum = 0;
    } else {
      apParticle->mlSubDivNum = cMath::RandRectl(0, (int)mvSubDivUV.size() - 1);
    }
  }

  ////////////////////////////////////
  // Start collision
  apParticle->mfBounceAmount =
      cMath::RandRectf(mpData->mfMinBounceAmount, mpData->mfMaxBounceAmount);
  apParticle->mlBounceCount =
      cMath::RandRectl(mpData->mlMinCollisionMax, mpData->mlMaxCollisionMax);

  ////////////////////////////////////
  // Start Position
  const cMatrixf mtxStart = GetStartMatrix();

  if (mpData->mStartPosType == ePEStartPosType_Box) {
    apParticle->mvPos =
        mtxStart.GetTranslation() +
        cMath::RandRectVector3f(mpData->mvMinStartPos, mpData->mvMaxStartPos);
  } else if (mpData->mStartPosType == ePEStartPosType_Sphere) {
    apParticle->mvPos = mtxStart.GetTranslation() +
                        cMath::RandomSphereRangeInsidePoint(
                            mpData->mvMinStartAngles, mpData->mvMaxStartAngles,
                            mpData->mfMinStartRadius, mpData->mfMaxStartRadius);
  }

  apParticle->mvLastPos = apParticle->mvPos;
  apParticle->mvLastCollidePos = apParticle->mvPos;

  ////////////////////////////////////
  // Start Velocity
  cVector3f vVel(0);
  if (mpData->mStartVelType == ePEStartPosType_Box) {
    vVel =
        cMath::RandRectVector3f(mpData->mvMinStartVel, mpData->mvMaxStartVel);
  } else if (mpData->mStartVelType == ePEStartPosType_Sphere) {
    vVel = cMath::RandomSphereRangeInsidePoint(
        mpData->mvMinStartVelAngles, mpData->mvMaxStartVelAngles,
        mpData->mfMinStartVelSpeed, mpData->mfMaxStartVelSpeed);
  }

  apParticle->mfMaxSpeed =
      cMath::RandRectf(mpData->mfMinVelMaximum, mpData->mfMaxVelMaximum);
  apParticle->mfSpeedMul =
      cMath::RandRectf(mpData->mfMinSpeedMultiply, mpData->mfMaxSpeedMultiply);

  ////////////////////////////////////
  // Start Acceleration
  apParticle->mvAcc =
      cMath::RandRectVector3f(mpData->mvMinStartAcc, mpData->mvMaxStartAcc);

  ////////////////////////////////////
  // Start Spin Velocity
  if (mpData->mPartSpinType == ePEPartSpinType_Constant) {
    apParticle->mfSpinVel =
        cMath::RandRectf(mpData->mfMinSpinRange, mpData->mfMaxSpinRange);
  } else if (mpData->mPartSpinType == ePEPartSpinType_Movement) {
    apParticle->mfSpinFactor =
        cMath::RandRectf(mpData->mfMinSpinRange, mpData->mfMaxSpinRange);
    apParticle->mfSpinVel = 0.0f;
  }
  apParticle->mfSpin = cMath::RandRectf(0.0f, k2Pif);

  ////////////////////////////////////
  // Start Revolution Velocity
  apParticle->mvRevolutionVel =
      cMath::RandRectVector3f(mpData->mvMinRevVel, mpData->mvMaxRevVel);

  ///////////////////////////////////
  // Life Span
  apParticle->mfStartLife =
      cMath::RandRectf(mpData->mfMinLifeSpan, mpData->mfMaxLifeSpan);
  apParticle->mfLife = apParticle->mfStartLife;

  ////////////////////////////////////
  // Velocity curve and offset
  apParticle->mbUseVelocityCurve = true;
  apParticle->mvStartRelVel = mpData->mvStartRelVelocity * vVel;
  apParticle->mvMiddleRelVel = mpData->mvMiddleRelVelocity * vVel;
  apParticle->mvEndRelVel = mpData->mvEndRelVelocity * vVel;
  apParticle->mvOffset =
      cMath::RandRectVector2f(mpData->mvMinOffset, mpData->mvMaxOffset);

  // If it uses the direction, the whole curve follows the emitter.
  if (mpData->mbUsesDirection &&
      mpData->mCoordSystem == eParticleEmitterCoordSystem_World) {
    apParticle->mvStartRelVel =
        cMath::MatrixMul3x3(mtxStart, apParticle->mvStartRelVel);
    apParticle->mvMiddleRelVel =
        cMath::MatrixMul3x3(mtxStart, apParticle->mvMiddleRelVel);
    apParticle->mvEndRelVel =
        cMath::MatrixMul3x3(mtxStart, apParticle->mvEndRelVel);
  }
  apParticle->mvVel = apParticle->mvStartRelVel;
  apParticle->mvCurveVel = apParticle->mvStartRelVel;
}

//-----------------------------------------------------------------------

void cParticleEmitter_UserData::UpdateMotion(float afTimeStep) {
  ///////////////////////////////////////////
  // Check if the emitter is ready to start.
  if (mfTime < mpData->mfStartTimeOffset) {
    mfTime += afTimeStep;
    return;
  }

  ///////////////////////////////////////////
  // Delay check
  if (mbPaused) {
    mfPauseCount -= afTimeStep;
    if (mfPauseCount <= 0) {
      mbPaused = false;

      mfPauseWaitCount = cMath::RandRectf(mpData->mfMinPauseInterval,
                                          mpData->mfMaxPauseInterval);
    }
  } else if (mpData->mfMinPauseLength > 0 && mpData->mfMinPauseInterval > 0) {
    mfPauseWaitCount -= afTimeStep;
    if (mfPauseWaitCount <= 0) {
      mfPauseCount =
          cMath::RandRectf(mpData->mfMinPauseLength, mpData->mfMaxPauseLength);
      mbPaused = true;
    }
  }

  ///////////////////////////////////////////
  // Particle creation
  if (mbPaused == false && mlNumOfParticles < mlMaxParticles) {
    mfCreateCount += mpData->mfParticlesPerSecond * afTimeStep;

    while (mfCreateCount >= 0.99999f && (mlNumOfParticles < mlMaxParticles)) {
      SetParticleDefaults(CreateParticle());
      mfCreateCount -= 1.0f;
    }
  }

  ///////////////////////////////////////////
  // Collision Update
  bool bColliding = false;
  if (mpData->mbCollides && mpWorld && mpWorld->GetPhysicsWorld()) {
    mfCollideCount -= afTimeStep;
    if (mfCollideCount <= 0) {
      // Jittered so emitters spawned together don't all raycast on the same
      // frame.
      mfCollideCount = cMath::RandRectf(1, 3) /
                       (float)std::max(mpData->mlCollisionUpdateRate, 1);
      bColliding = true;
    }
  }
  const bool bLocal = mpData->mCoordSystem == eParticleEmitterCoordSystem_Local;
  cMatrixf mtxCollideToWorld, mtxCollideFromWorld;
  if (bColliding && bLocal) {
    mtxCollideToWorld = GetWorldMatrix();
    mtxCollideFromWorld = cMath::MatrixInverse(mtxCollideToWorld);
  }

  // Death positions are only kept while there is a death system to spawn
  // and the emitter isn't being pre-simulated.
  const bool bRecordDeaths = !mbWarmingUp && !mpData->msDeathPS.empty();

  ///////////////////////////////////////////
  // Particle update
  for (unsigned int i = 0; i < mlNumOfParticles; ++i) {
    cParticle *pParticle = mvParticles[i];
    const float fAge = AgeOf(pParticle);

    ////////////
    // Position Update
    pParticle->mvLastPos = pParticle->mvPos;

    pParticle->mvPos += pParticle->mvVel * afTimeStep;

    ////////////
    // Speed Update
    pParticle->mvVel += pParticle->mvAcc * afTimeStep;

    // gravity
    switch (mpData->mGravityType) {
    case ePEGravityType_None:
      break;
    case ePEGravityType_Vector:
      pParticle->mvVel += mpData->mvGravityAcc * afTimeStep;
      break;
    case ePEGravityType_Center: {
      // Local particles are already relative to the emitter.
      cVector3f vDir =
          bLocal ? pParticle->mvPos
                 : pParticle->mvPos - GetWorldMatrix().GetTranslation();
      vDir.Normalize();
      pParticle->mvVel += vDir * mpData->mvGravityAcc.y * afTimeStep;
      break;
    }
    default:
      break;
    }

    ////////////
    // Velocity curve: apply the change in target so the integrated
    // forces above are kept.
    if (pParticle->mbUseVelocityCurve) {
      const cVector3f vTarget = EvalParticleLifeCurve(
          fAge, pParticle->mvStartRelVel, pParticle->mvMiddleRelVel,
          pParticle->mvEndRelVel, mpData->mfMiddleRelVelocityTime,
          mpData->mfMiddleRelVelocityLength,
          mpData->mStartToMiddleVelocityEasing,
          mpData->mMiddleToEndVelocityEasing);
      pParticle->mvVel += vTarget - pParticle->mvCurveVel;
      pParticle->mvCurveVel = vTarget;
    }

    if (pParticle->mfMaxSpeed > 0) {
      float fSpeed = pParticle->mvVel.Length();
      if (fSpeed > pParticle->mfMaxSpeed) {
        pParticle->mvVel = (pParticle->mvVel / fSpeed) * pParticle->mfMaxSpeed;
      }
    }

    if (pParticle->mfSpeedMul != 0 && pParticle->mfSpeedMul != 1) {
      pParticle->mvVel =
          pParticle->mvVel * pow(pParticle->mfSpeedMul, afTimeStep);
    }

    ///////////
    // Spin Update
    if (mpData->mbUsePartSpin) {
      pParticle->mfSpin += pParticle->mfSpinVel * afTimeStep;

      if (mpData->mPartSpinType == ePEPartSpinType_Movement)
        pParticle->mfSpinVel =
            pParticle->mvVel.Length() * pParticle->mfSpinFactor;

      if (pParticle->mfSpin >= k2Pif)
        pParticle->mfSpin -= k2Pif;
      else if (pParticle->mfSpin <= -k2Pif)
        pParticle->mfSpin += k2Pif;
    }

    // Revolution
    if (mbUseRevolution) {
      cMatrixf mtxRotationMatrix = cMath::MatrixRotate(
          pParticle->mvRevolutionVel * afTimeStep, eEulerRotationOrder_XYZ);
      pParticle->mvPos = cMath::MatrixMul(mtxRotationMatrix, pParticle->mvPos);
      pParticle->mvVel = cMath::MatrixMul(mtxRotationMatrix, pParticle->mvVel);
    }

    ////////////
    // Collison update
    if (bColliding) {
      cVector3f vPos, vNormal;
      cVector3f vStart = pParticle->mvLastCollidePos;
      cVector3f vEnd = pParticle->mvPos;
      if (bLocal) {
        vStart = cMath::MatrixMul(mtxCollideToWorld, vStart);
        vEnd = cMath::MatrixMul(mtxCollideToWorld, vEnd);
      }

      if (mpData->CheckCollision(vStart, vEnd, mpWorld->GetPhysicsWorld(),
                                 &vNormal, &vPos)) {
        if (bLocal) {
          vPos = cMath::MatrixMul(mtxCollideFromWorld, vPos);
          vNormal = cMath::MatrixMul3x3(mtxCollideFromWorld, vNormal);
        }

        pParticle->mlBounceCount--;
        if (pParticle->mlBounceCount <= 0) {
          pParticle->mfLife = 0;
        } else {
          pParticle->mvPos = vPos;

          float fSpeed = pParticle->mvVel.Length();
          cVector3f vReflection =
              pParticle->mvVel -
              (vNormal * 2 * cMath::Vector3Dot(pParticle->mvVel, vNormal));
          vReflection.Normalize();
          pParticle->mvVel = vReflection * (fSpeed * pParticle->mfBounceAmount);
          // The curve described the free flight; stop steering after a bounce.
          pParticle->mbUseVelocityCurve = false;
        }
      }

      pParticle->mvLastCollidePos = pParticle->mvPos;
    }

    ////////////
    // Subdiv Update
    if (mpData->mSubDivType == ePESubDivType_Animation) {
      const int lLastSubDiv = std::max((int)mvSubDivUV.size(), 1) - 1;
      pParticle->mlSubDivNum = std::clamp(
          (int)(fAge * (float)mvSubDivUV.size() - 0.0001f), 0, lLastSubDiv);
    }

    ////////////
    // Color Update
    pParticle->mColor = EvalParticleLifeCurve(
        fAge, pParticle->mStartColor * mpData->mStartRelColor,
        pParticle->mStartColor * mpData->mMiddleRelColor,
        pParticle->mStartColor * mpData->mEndRelColor,
        mpData->mfMiddleRelColorTime, mpData->mfMiddleRelColorLength,
        mpData->mStartToMiddleColorEasing, mpData->mMiddleToEndColorEasing);

    if (mpData->mbMultiplyRGBWithAlpha) {
      pParticle->mColor.r *= pParticle->mColor.a;
      pParticle->mColor.g *= pParticle->mColor.a;
      pParticle->mColor.b *= pParticle->mColor.a;
    }
    pParticle->mColor = ParticleLinearColor(pParticle->mColor);

    ////////////
    // Size Update
    pParticle->mvSize = EvalParticleLifeCurve(
        fAge, pParticle->mvStartSize * mpData->mvStartRelSize,
        pParticle->mvStartSize * mpData->mvMiddleRelSize,
        pParticle->mvStartSize * mpData->mvEndRelSize,
        mpData->mfMiddleRelSizeTime, mpData->mfMiddleRelSizeLength,
        mpData->mStartToMiddleSizeEasing, mpData->mMiddleToEndSizeEasing);

    ////////////
    // Life Update
    pParticle->mfLife -= afTimeStep;

    if (pParticle->mfLife <= 0) {
      if (bRecordDeaths) {
        cVector3f vDeathPos = pParticle->mvPos;
        if (bLocal)
          vDeathPos = cMath::MatrixMul(GetWorldMatrix(), vDeathPos);
        mvDeathPositions.push_back(vDeathPos);
      }

      if (mbRespawn) {
        if (mbPaused)
          SwapRemove(i);
        else
          SetParticleDefaults(pParticle);
      } else {
        SwapRemove(i);
        mlMaxParticles--;

        if (mlMaxParticles <= 0) {
          mbDying = true;
        }
      }
    }
  }

  ///////////////////////////////////////////
  // Frame Update
  if (mvMaterials->size() > 1) {
    mfFrame += mpData->mfFrameStep * afTimeStep;
    if (mfFrame >= mpData->mfMaxFrameTime) {
      mfFrame = 0;
    }
  }
}

//-----------------------------------------------------------------------
} // namespace hpl
