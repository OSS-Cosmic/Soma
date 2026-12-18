#include <cstdlib>
// SOMA (HPL3) script player mode of cLuxPlayer.
//
// Behaviour follows retail Soma.bin.x86_64 (REA/Hopper decompile):
//   cLuxPlayer::LoadScript           0x8e7730
//   cLuxPlayer::Update               0x8ffde0
//   cLuxPlayer::PostUpdate           0x900d60
//   cLuxPlayer::OnAction             0x902070
//   cLuxPlayer::OnAnalogInput        0x9021a0
//   cLuxPlayer::ChangeState          0x8efce0
//   cLuxPlayer::ResetBasicProperties 0x8ef660
//   cLuxPlayer::Reset                0x8ff430
//   cLuxPlayer::CreateWorldEntities  0x901bb0
//   cLuxPlayer::PlaceAtStartNode     0x9022c0
//   cLuxPlayer::GiveDamage           0x8f0340
//   cLuxPlayer::AddHealth            0x8f13a0
//   cLuxPlayer::SetHealth            0x8f1260
//   cLuxPlayer::UpdateCameraPosAdd   0x900370
//   cLuxPlayer::MoveCameraPosAdd     0x8f0730, cLuxMoveVector::Update 0xac8700
//   cLuxPlayer::UpdateCameraPropertyFading 0x900ad0
//
// Camera rotate / automove / tracking are approximations: their retail bodies
// were not decompiled yet.

#include "LuxPlayer.h"

#include "LuxAreaNodes.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxScriptObject.h"
#include "LuxScriptPlayerState.h"

#include <cmath>

//////////////////////////////////////////////////////////////////////////
// SETUP
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxPlayer::ScriptInitMembers() {
  mbScriptMode = false;
  mpScriptPlayer = NULL;
  mpCurrentScriptState = NULL;
  mpCurrentScriptMoveState = NULL;

  mfMaxHealth = 1.0f;
  mfLiquidHeight = -100000.0f;

  mvBaseCameraPosAdd = 0;
  mvCameraPosAddSum = 0;

  mfFOVGoal = -1;
  mfFOVSpeed = 0;
  mbFOVFading = false;

  mbCameraLockActive = false;
  mvCameraLockYaw = 0;
  mvCameraLockPitch = 0;

  mbCameraRotateActive = false;
  mvCameraRotateTarget = 0;
  mbCameraRotateLocal = false;
  mfCameraRotateAcc = 0;
  mfCameraRotateSpeedMul = 0;
  mfCameraRotateMaxSpeed = 0;
  mfCameraRotateSpeed = 0;
  mfCameraRotateDeacc = 0;

  mbAutomoveActive = false;
  mvAutomoveTarget = 0;
  mfAutomoveAcc = 0;
  mfAutomoveSpeedMul = 0;
  mfAutomoveMaxSpeed = 0;
  mfAutomoveSpeed = 0;

  mvAvgSpeedSamples.assign(20, 0.0f);
  mlAvgSpeedCount = 0;
  mlAvgSpeedPos = 0;
  mfAvgMoveSpeed = 0;
  mvAvgDirSamples.assign(20, cVector3f(0));
  mlAvgDirCount = 0;
  mlAvgDirPos = 0;
  mvAvgMoveDir = cVector3f(0, 0, -1);

  mlMaxCameraTracking = 10;
  mvCameraTrackingAvg = 0;
  mvLastCameraAngles = 0;

  mfTimeSincePhysicsInteraction = 99999.0f;
}

//-----------------------------------------------------------------------

bool cLuxPlayer::LoadScript() {
  tString sFile = gpBase->mpGameCfg->GetString("ScriptFiles", "Player", "");
  if (sFile == "") {
    mbScriptMode = false;
    return false;
  }

  ScriptDestroyStates();

  if (mpScriptPlayer == NULL)
    mpScriptPlayer = hplNew(cLuxScriptObject, ());

  // Script mode is on while Init() runs: it calls AddState / AddMoveState.
  mbScriptMode = true;
  if (mpScriptPlayer->Load("LuxPlayer", sFile, "cScrPlayer", "cLuxPlayer",
                           this) == false) {
    Error("Could not load player script '%s'; using the native player.\n",
          sFile.c_str());
    ScriptDestroyStates();
    hplDelete(mpScriptPlayer);
    mpScriptPlayer = NULL;
    mbScriptMode = false;
    return false;
  }

  Log("Loaded script player '%s': %d states, %d move states\n", sFile.c_str(),
      (int)m_mapScriptStates.size(), (int)m_mapScriptMoveStates.size());
  return true;
}

//-----------------------------------------------------------------------

void cLuxPlayer::ScriptDestroyStates() {
  mpCurrentScriptState = NULL;
  mpCurrentScriptMoveState = NULL;
  for (auto &it : m_mapScriptStates)
    hplDelete(it.second);
  for (auto &it : m_mapScriptMoveStates)
    hplDelete(it.second);
  m_mapScriptStates.clear();
  m_mapScriptMoveStates.clear();
}

//-----------------------------------------------------------------------

void cLuxPlayer::AddState(const tString &asName, int alId,
                          const tString &asScriptFile,
                          const tString &asScriptClass) {
  if (m_mapScriptStates.find(alId) != m_mapScriptStates.end()) {
    Error("Player state id %d ('%s') added twice!\n", alId, asName.c_str());
    return;
  }
  cLuxScriptPlayerState *pState = hplNew(
      cLuxScriptPlayerState, (asName, asScriptFile, asScriptClass, alId, this));
  m_mapScriptStates[alId] = pState;
  pState->LoadScript();
}

void cLuxPlayer::AddMoveState(const tString &asName, int alId,
                              const tString &asScriptFile,
                              const tString &asScriptClass) {
  if (m_mapScriptMoveStates.find(alId) != m_mapScriptMoveStates.end()) {
    Error("Player move state id %d ('%s') added twice!\n", alId,
          asName.c_str());
    return;
  }
  cLuxScriptMoveState *pState = hplNew(
      cLuxScriptMoveState, (asName, asScriptFile, asScriptClass, alId, this));
  m_mapScriptMoveStates[alId] = pState;
  pState->LoadScript();
}

//////////////////////////////////////////////////////////////////////////
// STATES
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxPlayer::ChangeState(int alId) {
  auto it = m_mapScriptStates.find(alId);
  if (it == m_mapScriptStates.end()) {
    Error("Could not change to state id %d. It does not exist!\n", alId);
    return;
  }
  cLuxScriptPlayerState *pNew = it->second;
  if (pNew == mpCurrentScriptState)
    return;

  int lPrevId = -1;
  if (mpCurrentScriptState) {
    lPrevId = mpCurrentScriptState->GetId();
    mpCurrentScriptState->OnLeaveState(alId);
  }
  mpCurrentScriptState = pNew;
  mpCurrentScriptState->OnEnterState(lPrevId);
}

int cLuxPlayer::GetCurrentStateId() {
  return mpCurrentScriptState ? mpCurrentScriptState->GetId() : -1;
}

const tString &cLuxPlayer::GetCurrentStateName() {
  static const tString sEmpty;
  return mpCurrentScriptState ? mpCurrentScriptState->GetName() : sEmpty;
}

void cLuxPlayer::ChangeMoveState(int alId) {
  auto it = m_mapScriptMoveStates.find(alId);
  if (it == m_mapScriptMoveStates.end()) {
    Error("Could not change to move state id %d. It does not exist!\n", alId);
    return;
  }
  cLuxScriptMoveState *pNew = it->second;
  if (pNew == mpCurrentScriptMoveState)
    return;

  int lPrevId = -1;
  if (mpCurrentScriptMoveState) {
    lPrevId = mpCurrentScriptMoveState->GetId();
    mpCurrentScriptMoveState->OnLeaveState(alId);
  }
  mpCurrentScriptMoveState = pNew;
  mpCurrentScriptMoveState->OnEnterState(lPrevId);
}

int cLuxPlayer::GetCurrentMoveStateId() {
  return mpCurrentScriptMoveState ? mpCurrentScriptMoveState->GetId() : -1;
}

const tString &cLuxPlayer::GetCurrentMoveStateName() {
  static const tString sEmpty;
  return mpCurrentScriptMoveState ? mpCurrentScriptMoveState->GetName()
                                  : sEmpty;
}

//////////////////////////////////////////////////////////////////////////
// MAIN CALLBACKS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

// Retail ResetBasicProperties: health, camera, fades, then state 0 / move state
// 0.
void cLuxPlayer::ResetBasicProperties() {
  mbActive = true;
  mfMaxHealth = 1.0f;
  mfHealth = 1.0f;
  mfTimeSincePhysicsInteraction = 99999.0f;

  mfFOVGoal = -1;
  mfFOVSpeed = 0;
  mbFOVFading = false;
  mfFOV = mfUserFOV;
  if (mpCamera)
    mpCamera->SetFOV(mfFOV);
  mfFOVMul = 1.0f;
  mfFOVMulGoal = 1.0f;
  mfAspectMul = 1.0f;
  mfAspectMulGoal = 1.0f;
  mvCameraRolls.clear();

  mbCameraLockActive = false;
  mbCameraRotateActive = false;
  mbAutomoveActive = false;

  mpCamera->SetRoll(0);
  mpCamera->SetPitch(0);
  mpCamera->SetYaw(0);
  mpCamera->SetFOV(mfFOV * mfFOVMul);
  mpCamera->SetAspect(GetScreenAspect() * mfAspectMul);

  float fPitchMin =
      gpBase->mpGameCfg->GetFloat("Player", "CameraPitchLimit_Min", -70);
  float fPitchMax =
      gpBase->mpGameCfg->GetFloat("Player", "CameraPitchLimit_Max", 70);
  mpCamera->SetPitchLimits(cMath::ToRad(fPitchMin), cMath::ToRad(fPitchMax));

  if (mbScriptMode) {
    // Enter the default states without a leave call (retail does the same).
    mpCurrentScriptState = NULL;
    auto itS = m_mapScriptStates.find(0);
    if (itS != m_mapScriptStates.end()) {
      mpCurrentScriptState = itS->second;
      mpCurrentScriptState->OnEnterState(-1);
    }
    mpCurrentScriptMoveState = NULL;
    auto itM = m_mapScriptMoveStates.find(0);
    if (itM != m_mapScriptMoveStates.end()) {
      mpCurrentScriptMoveState = itM->second;
      mpCurrentScriptMoveState->OnEnterState(-1);
    }
  }

  m_mapVisibilityRangeMul.clear();
  m_mapVisibilityMaxRange.clear();
}

//-----------------------------------------------------------------------

void cLuxPlayer::ScriptReset() {
  mpCharBody = NULL;
  mbIsInWater = false;
  mfLiquidHeight = -100000.0f;
  mfLookSpeedMul = 1.0f;
  mvCameraPosAddSum = 0;
  m_mapCameraPosAdds.clear();
  mlAvgSpeedCount = mlAvgSpeedPos = 0;
  mlAvgDirCount = mlAvgDirPos = 0;
  mfAvgMoveSpeed = 0;
  mlstCameraTracking.clear();
  mvCameraTrackingAvg = 0;
  mbFreeCameraActive = false;
  mfFreeCameraSpeed = 0.1f;

  DestroyCollideCallbacks();

  ResetBasicProperties();

  mpScriptPlayer->CallVoid("void Reset()");
  for (auto &it : m_mapScriptMoveStates)
    it.second->Reset();
  for (auto &it : m_mapScriptStates)
    it.second->Reset();
}

//-----------------------------------------------------------------------

void cLuxPlayer::ScriptUpdate(float afTimeStep) {
  cLuxMap *pMap = gpBase->mpMapHandler->GetCurrentMap();
  if (pMap == NULL)
    return;

  mpScriptPlayer->CallFloat("void Update(float)", afTimeStep);
  if (mpCurrentScriptState)
    mpCurrentScriptState->Update(afTimeStep);
  if (mpCurrentScriptMoveState)
    mpCurrentScriptMoveState->Update(afTimeStep);

  CheckCollisionCallback("Player", pMap);

  UpdateAverageMovement(afTimeStep);

  if (mfTimeSincePhysicsInteraction < 99999.0f)
    mfTimeSincePhysicsInteraction += afTimeStep;

  UpdateCameraPosAdd(afTimeStep);
  UpdateCameraRotate(afTimeStep);
  UpdateAutomoveCharBody(afTimeStep);
  UpdateCameraMovementTracking(afTimeStep);
  UpdateCameraPropertyFading(afTimeStep);
}

void cLuxPlayer::ScriptPostUpdate(float afTimeStep) {
  if (gpBase->mpMapHandler->GetCurrentMap() == NULL)
    return;

  mpScriptPlayer->CallFloat("void PostUpdate(float)", afTimeStep);
  if (mpCurrentScriptState)
    mpCurrentScriptState->PostUpdate(afTimeStep);
  if (mpCurrentScriptMoveState)
    mpCurrentScriptMoveState->PostUpdate(afTimeStep);
}

//-----------------------------------------------------------------------

void cLuxPlayer::ScriptOnMapEnter(cLuxMap *apMap) {
  mbIsInWater = false;
  mpScriptPlayer->CallObject("void OnMapEnter(cLuxMap@)", apMap);
  for (auto &it : m_mapScriptMoveStates)
    it.second->OnMapEnter(apMap);
  for (auto &it : m_mapScriptStates)
    it.second->OnMapEnter(apMap);
}

void cLuxPlayer::ScriptOnMapLeave(cLuxMap *apMap) {
  mpScriptPlayer->CallObject("void OnMapLeave(cLuxMap@)", apMap);
  for (auto &it : m_mapScriptMoveStates)
    it.second->OnMapLeave(apMap);
  for (auto &it : m_mapScriptStates)
    it.second->OnMapLeave(apMap);

  DestroyCollideCallbacks();
  m_mapCameraPosAdds.clear();
  mvCameraRolls.clear();
  mfFOVMul = mfFOVMulGoal = 1.0f;
  mfAspectMul = mfAspectMulGoal = 1.0f;
  mpCamera->SetRoll(0);
  mpCamera->SetFOV(mfFOV * mfFOVMul);
  mpCamera->SetAspect(GetScreenAspect() * mfAspectMul);
}

//-----------------------------------------------------------------------

// The script creates the character body (cScrPlayer.CreateWorldEntities ->
// SetCharacterBody); then the states run, then the body gets player collide
// flags.
void cLuxPlayer::ScriptCreateWorldEntities(cLuxMap *apMap) {
  mpScriptPlayer->CallObject("void PreloadData(cLuxMap@)", apMap);
  mpScriptPlayer->CallObject("void CreateWorldEntities(cLuxMap@)", apMap);
  if (mpCurrentScriptState)
    mpCurrentScriptState->CreateWorldEntities(apMap);
  if (mpCurrentScriptMoveState)
    mpCurrentScriptMoveState->CreateWorldEntities(apMap);

  if (mpCharBody == NULL)
    Error("Player script created no character body!\n");
}

void cLuxPlayer::ScriptDestroyWorldEntities(cLuxMap *apMap) {
  mpScriptPlayer->CallObject("void DestroyWorldEntities(cLuxMap@)", apMap);
  for (auto &it : m_mapScriptMoveStates)
    it.second->DestroyWorldEntities(apMap);
  for (auto &it : m_mapScriptStates)
    it.second->DestroyWorldEntities(apMap);

  if (mpCharBody) {
    apMap->GetPhysicsWorld()->DestroyCharacterBody(mpCharBody);
    mpCharBody = NULL;
  }
}

//-----------------------------------------------------------------------

// Retail calls cScrPlayer.SetupStartPos(pos, angle, crouching); the script
// places the body.
void cLuxPlayer::ScriptPlaceAtStartNode(cLuxNode_PlayerStart *apNode) {
  cVector3f vPos = apNode->GetPosition();
  float fAngle = apNode->GetAngle();

  mpCamera->SetPitch(0);
  if (mpScriptPlayer->CallVector3FloatBool(
          "void SetupStartPos(const cVector3f&in, float, bool)", vPos, fAngle,
          apNode->GetCrouching()) == false) {
    if (mpCharBody) {
      mpCharBody->SetFeetPosition(vPos, false);
      mpCharBody->SetYaw(fAngle);
      mpCharBody->Update(0);
    }
  }
  mpCamera->SetYaw(fAngle);
}

//////////////////////////////////////////////////////////////////////////
// INPUT
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

// Chain of responsibility: state, move state, player script. Each step returns
// true to pass the input on.
void cLuxPlayer::OnAction(int alAction, bool abPressed) {
  if (mbScriptMode == false || mbActive == false) {
    return;
  }

  if (mpCurrentScriptState &&
      mpCurrentScriptState->OnSubAction(alAction, abPressed) == false) {
    return;
  }
  if (mpCurrentScriptMoveState &&
      mpCurrentScriptMoveState->OnSubAction(alAction, abPressed) == false) {
    return;
  }
  mpScriptPlayer->CallIntBool("void OnAction(int, bool)", alAction, abPressed);
}

void cLuxPlayer::OnAnalogInput(int alAnalogId, const cVector3f &avAmount) {
  if (mbScriptMode == false || mbActive == false)
    return;

  if (mpCurrentScriptState &&
      mpCurrentScriptState->OnSubAnalogInput(alAnalogId, avAmount) == false)
    return;
  if (mpCurrentScriptMoveState &&
      mpCurrentScriptMoveState->OnSubAnalogInput(alAnalogId, avAmount) == false)
    return;
  mpScriptPlayer->CallIntVector3("void OnAnalogInput(int, const cVector3f&in)",
                                 alAnalogId, avAmount);
}

void cLuxPlayer::OnExitPressed() {
  if (mbScriptMode == false)
    return;
  if (mpCurrentScriptState && mpCurrentScriptState->OnSubExitPressed() == false)
    return;
  mpScriptPlayer->CallVoid("void OnExitPressed()");
}

//////////////////////////////////////////////////////////////////////////
// HEALTH
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxPlayer::GiveDamage(float afAmount, int alStrength, int aType,
                            float afMinHealth, const tString &asSource) {
  if (mfHealth <= 0)
    return;
  if (mpScriptPlayer)
    mpScriptPlayer->CallFloatIntString(
        "void OnDamageTaken(float, int, const tString&in)", afAmount, aType,
        asSource);
  AddHealth(-afAmount, afMinHealth);
}

void cLuxPlayer::AddHealth(float afX, float afMinHealth) {
  float fPrev = mfHealth;
  mfHealth = cMath::Max(afMinHealth, mfHealth + afX);
  if (mfHealth > mfMaxHealth)
    mfHealth = mfMaxHealth;
  if (mfHealth <= 0 && fPrev > 0)
    CallPlayerDeadCallback(-1, "");
}

void cLuxPlayer::CallPlayerDeadCallback(int alType, const tString &asSource) {
  if (mpScriptPlayer)
    mpScriptPlayer->CallIntString("void OnPlayerDead(int, const tString&in)",
                                  alType, asSource);
}

//////////////////////////////////////////////////////////////////////////
// BODY / COLLISION
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxPlayer::SetCharacterBody(iCharacterBody *apBody) {
  mpCharBody = apBody;
  if (mpCharBody)
    mpCharBody->SetCamera(mpCamera);
}

void cLuxPlayer::AddCollideCallback(iLuxEntity *apEntity,
                                    const tString &asCallbackFunc) {
  AddCollideCallback(apEntity, asCallbackFunc, false, 0);
}

//////////////////////////////////////////////////////////////////////////
// CAMERA
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxPlayer::cScriptMoveVector::Update(float afTimeStep) {
  if (mbMoving == false)
    return;

  cVector3f vDelta = mvGoal - mvPos;
  float fDist = vDelta.Length();

  float fWantedSpeed = mfMaxSpeed;
  if (mfSlowdownDist > fDist && mfSlowdownDist > 0)
    fWantedSpeed = fDist / mfSlowdownDist * mfMaxSpeed;

  float fStep = mfAcc * afTimeStep;
  if (mfSpeed < fWantedSpeed) {
    mfSpeed += fStep;
    if (mfSpeed > fWantedSpeed)
      mfSpeed = fWantedSpeed;
  } else {
    mfSpeed -= fStep;
    if (mfSpeed < fWantedSpeed)
      mfSpeed = fWantedSpeed;
  }

  if (fDist > 0)
    mvPos += vDelta / fDist * mfSpeed * afTimeStep;

  if (fDist < 0.001f) {
    mbMoving = false;
    mvPos = mvGoal;
  }
}

void cLuxPlayer::SetCameraPosAdd(int alType, const cVector3f &avVector) {
  cScriptMoveVector &vec = m_mapCameraPosAdds[alType];
  vec.mvPos = avVector;
  vec.mbMoving = false;
}

const cVector3f &cLuxPlayer::GetCameraPosAdd(int alType) {
  return m_mapCameraPosAdds[alType].mvPos;
}

const cVector3f &cLuxPlayer::GetCameraPosAddGoal(int alType) {
  return m_mapCameraPosAdds[alType].mvGoal;
}

void cLuxPlayer::MoveCameraPosAdd(int alType, const cVector3f &avGoal,
                                  float afAcc, float afSpeed,
                                  float afSlowdownDist) {
  cScriptMoveVector &vec = m_mapCameraPosAdds[alType];
  vec.mbMoving = true;
  vec.mvGoal = avGoal;
  vec.mfAcc = afAcc;
  vec.mfMaxSpeed = afSpeed;
  vec.mfSlowdownDist = afSlowdownDist;
}

void cLuxPlayer::UpdateCameraPosAdd(float afTimeStep) {
  if (mpCharBody == NULL || mpCharBody->GetCamera() == NULL)
    return;

  cVector3f vSum = mvBaseCameraPosAdd;
  for (auto &it : m_mapCameraPosAdds) {
    it.second.Update(afTimeStep);
    vSum += it.second.mvPos;
  }
  mvCameraPosAddSum = vSum - mvBaseCameraPosAdd;
  mpCharBody->SetCameraPosAdd(vSum);
}

//-----------------------------------------------------------------------

void cLuxPlayer::FadeCameraRollTo(int alId, float afX, float afSpeedMul,
                                  float afMaxSpeed) {
  if (alId < 0)
    return;
  if ((size_t)alId >= mvCameraRolls.size())
    mvCameraRolls.resize(alId + 1);
  mvCameraRolls[alId].mfGoal = afX;
  mvCameraRolls[alId].mfSpeedMul = afSpeedMul;
  mvCameraRolls[alId].mfMaxSpeed = afMaxSpeed;
}

void cLuxPlayer::SetCameraRoll(int alId, float afX) {
  if (alId < 0)
    return;
  if ((size_t)alId >= mvCameraRolls.size())
    mvCameraRolls.resize(alId + 1);
  mvCameraRolls[alId].mfRoll = afX;
  mvCameraRolls[alId].mfGoal = afX;
}

void cLuxPlayer::UpdateCameraPropertyFading(float afTimeStep) {
  // Base FOV (FadeCameraFOVTo: radians, -1 = the user's FOV; speed in radians
  // per second)
  bool bSetFOV = false;
  if (mbFOVFading) {
    const float fGoal = mfFOVGoal < 0 ? mfUserFOV : mfFOVGoal;
    const float fStep = mfFOVSpeed * afTimeStep;
    if (cMath::Abs(fGoal - mfFOV) <= fStep || mfFOVSpeed <= 0) {
      mfFOV = fGoal;
      if (mfFOVGoal < 0)
        mbFOVFading = false;
    } else
      mfFOV += fGoal > mfFOV ? fStep : -fStep;
    bSetFOV = true;
  }

  // FOV multiplier
  if (mfFOVMul != mfFOVMulGoal) {
    float fNew =
        mfFOVMul + (mfFOVMulGoal - mfFOVMul) * mfFOVMulSpeed * afTimeStep;
    mfFOVMul = cMath::Abs(mfFOVMulGoal - fNew) < 0.004f ? mfFOVMulGoal : fNew;
    bSetFOV = true;
  }
  if (bSetFOV)
    mpCamera->SetFOV(mfFOV * mfFOVMul);

  // Aspect multiplier
  if (mfAspectMul != mfAspectMulGoal) {
    float fNew = mfAspectMul + (mfAspectMulGoal - mfAspectMul) *
                                   mfAspectMulSpeed * afTimeStep;
    mfAspectMul =
        cMath::Abs(mfAspectMulGoal - fNew) < 0.004f ? mfAspectMulGoal : fNew;
    mpCamera->SetAspect(GetScreenAspect() * mfAspectMul);
  }

  // Roll channels, summed
  float fRoll = 0;
  for (cScriptRoll &roll : mvCameraRolls) {
    if (roll.mfRoll != roll.mfGoal) {
      float fSpeed = cMath::Clamp((roll.mfGoal - roll.mfRoll) * roll.mfSpeedMul,
                                  -roll.mfMaxSpeed, roll.mfMaxSpeed);
      roll.mfRoll += fSpeed * afTimeStep;
      if (cMath::Abs(roll.mfGoal - roll.mfRoll) < 0.0001f)
        roll.mfRoll = roll.mfGoal;
    }
    fRoll += roll.mfRoll;
  }
  mpCamera->SetRoll(fRoll);
}

//-----------------------------------------------------------------------

void cLuxPlayer::EnableCameraLock(float afLocalYawMin, float afLocalYawMax,
                                  float afLocalPitchMin,
                                  float afLocalPitchMax) {
  mbCameraLockActive = true;
  mvCameraLockYaw = cVector2f(afLocalYawMin, afLocalYawMax);
  mvCameraLockPitch = cVector2f(afLocalPitchMin, afLocalPitchMax);
  // TODO: retail applies these as local yaw/pitch limits around the lock
  // direction.
}

void cLuxPlayer::DisableCameraLock() { mbCameraLockActive = false; }

//-----------------------------------------------------------------------

static void DirToYawPitch(const cVector3f &avDir, float &afYaw,
                          float &afPitch) {
  afYaw = std::atan2(-avDir.x, -avDir.z);
  float fHoriz = std::sqrt(avDir.x * avDir.x + avDir.z * avDir.z);
  afPitch = std::atan2(avDir.y, fHoriz);
}

void cLuxPlayer::RotateCameraTowards(float afAcc, float afSpeedMul,
                                     float afMaxSpeed,
                                     const cVector3f &avLookAtPos,
                                     bool abLocalCoord) {
  mbCameraRotateActive = true;
  mfCameraRotateAcc = afAcc;
  mfCameraRotateSpeedMul = afSpeedMul;
  mfCameraRotateMaxSpeed = afMaxSpeed;
  mfCameraRotateDeacc = 0;
  SetRotateCameraTarget(avLookAtPos, abLocalCoord);
}

void cLuxPlayer::SetRotateCameraTarget(const cVector3f &avLookAtPos,
                                       bool abLocalCoord) {
  mvCameraRotateTarget = avLookAtPos;
  mbCameraRotateLocal = abLocalCoord;
}

float cLuxPlayer::GetRotateCameraTargetDistance() {
  cVector3f vTarget = mbCameraRotateLocal
                          ? mpCamera->GetPosition() + mvCameraRotateTarget
                          : mvCameraRotateTarget;
  cVector3f vDir = vTarget - mpCamera->GetPosition();
  if (vDir.SqrLength() < 1e-8f)
    return 0;
  float fYaw, fPitch;
  DirToYawPitch(vDir, fYaw, fPitch);
  float fYawDist = cMath::GetAngleDistanceRad(mpCamera->GetYaw(), fYaw);
  float fPitchDist = fPitch - mpCamera->GetPitch();
  return std::sqrt(fYawDist * fYawDist + fPitchDist * fPitchDist);
}

void cLuxPlayer::StopCameraRotate(float afDeacc) {
  if (afDeacc <= 0) {
    mbCameraRotateActive = false;
    mfCameraRotateSpeed = 0;
    return;
  }
  mfCameraRotateDeacc = afDeacc;
}

void cLuxPlayer::UpdateCameraRotate(float afTimeStep) {
  if (mbCameraRotateActive == false)
    return;

  if (mfCameraRotateDeacc > 0) {
    mfCameraRotateSpeed -= mfCameraRotateDeacc * afTimeStep;
    if (mfCameraRotateSpeed <= 0) {
      mfCameraRotateSpeed = 0;
      mbCameraRotateActive = false;
      return;
    }
  }

  cVector3f vTarget = mbCameraRotateLocal
                          ? mpCamera->GetPosition() + mvCameraRotateTarget
                          : mvCameraRotateTarget;
  cVector3f vDir = vTarget - mpCamera->GetPosition();
  if (vDir.SqrLength() < 1e-8f)
    return;

  float fYaw, fPitch;
  DirToYawPitch(vDir, fYaw, fPitch);
  float fYawDist = cMath::GetAngleDistanceRad(mpCamera->GetYaw(), fYaw);
  float fPitchDist = fPitch - mpCamera->GetPitch();
  float fDist = std::sqrt(fYawDist * fYawDist + fPitchDist * fPitchDist);
  if (fDist < 0.0001f)
    return;

  if (mfCameraRotateDeacc <= 0) {
    float fWanted =
        cMath::Min(fDist * mfCameraRotateSpeedMul, mfCameraRotateMaxSpeed);
    mfCameraRotateSpeed = cMath::Min(
        mfCameraRotateSpeed + mfCameraRotateAcc * afTimeStep, fWanted);
  }

  float fStep = cMath::Min(mfCameraRotateSpeed * afTimeStep, fDist);
  float fYawAdd = fYawDist / fDist * fStep;
  float fPitchAdd = fPitchDist / fDist * fStep;
  if (mpCharBody)
    mpCharBody->AddYaw(fYawAdd);
  else
    mpCamera->AddYaw(fYawAdd);
  mpCamera->AddPitch(fPitchAdd);
}

//-----------------------------------------------------------------------

void cLuxPlayer::AutomoveCharBodyTo(float afAcc, float afSpeedMul,
                                    float afMaxSpeed,
                                    const cVector3f &avPosition) {
  mbAutomoveActive = true;
  mfAutomoveAcc = afAcc;
  mfAutomoveSpeedMul = afSpeedMul;
  mfAutomoveMaxSpeed = afMaxSpeed;
  mfAutomoveSpeed = 0;
  mvAutomoveTarget = avPosition;
}

float cLuxPlayer::GetAutoMoveTargetDistance() {
  if (mpCharBody == NULL)
    return 0;
  cVector3f vDelta = mvAutomoveTarget - mpCharBody->GetFeetPosition();
  vDelta.y = 0;
  return vDelta.Length();
}

void cLuxPlayer::UpdateAutomoveCharBody(float afTimeStep) {
  if (mbAutomoveActive == false || mpCharBody == NULL)
    return;

  cVector3f vDelta = mvAutomoveTarget - mpCharBody->GetFeetPosition();
  vDelta.y = 0;
  float fDist = vDelta.Length();
  if (fDist < 0.01f) {
    mbAutomoveActive = false;
    return;
  }

  float fWanted = cMath::Min(fDist * mfAutomoveSpeedMul, mfAutomoveMaxSpeed);
  mfAutomoveSpeed =
      cMath::Min(mfAutomoveSpeed + mfAutomoveAcc * afTimeStep, fWanted);
  float fStep = cMath::Min(mfAutomoveSpeed * afTimeStep, fDist);
  mpCharBody->SetFeetPosition(
      mpCharBody->GetFeetPosition() + vDelta / fDist * fStep, true);
}

//-----------------------------------------------------------------------

void cLuxPlayer::UpdateCameraMovementTracking(float afTimeStep) {
  cVector2f vAngles(mpCamera->GetYaw(), mpCamera->GetPitch());
  cVector2f vMove(cMath::GetAngleDistanceRad(mvLastCameraAngles.x, vAngles.x),
                  vAngles.y - mvLastCameraAngles.y);
  mvLastCameraAngles = vAngles;

  mlstCameraTracking.push_back(vMove);
  while ((int)mlstCameraTracking.size() > mlMaxCameraTracking)
    mlstCameraTracking.erase(mlstCameraTracking.begin());

  mvCameraTrackingAvg = 0;
  for (const cVector2f &v : mlstCameraTracking)
    mvCameraTrackingAvg += v;
  mvCameraTrackingAvg = mvCameraTrackingAvg / (float)mlstCameraTracking.size();
}

//-----------------------------------------------------------------------

// Ring buffers of body speed and direction (retail Update 0x8ffde0).
void cLuxPlayer::UpdateAverageMovement(float afTimeStep) {
  if (mpCharBody == NULL)
    return;

  cVector3f vVel = mpCharBody->GetVelocity(afTimeStep);
  float fSpeed = vVel.Length();

  mvAvgSpeedSamples[mlAvgSpeedPos] = fSpeed;
  if (mlAvgSpeedCount < mvAvgSpeedSamples.size())
    ++mlAvgSpeedCount;
  mlAvgSpeedPos = (mlAvgSpeedPos + 1) % mvAvgSpeedSamples.size();
  float fSum = 0;
  for (size_t i = 0; i < mlAvgSpeedCount; ++i)
    fSum += mvAvgSpeedSamples[i];
  mfAvgMoveSpeed = fSum / (float)mlAvgSpeedCount;

  cVector3f vDir = fSpeed > 1e-5f ? vVel / fSpeed : mpCharBody->GetForward();
  mvAvgDirSamples[mlAvgDirPos] = vDir;
  if (mlAvgDirCount < mvAvgDirSamples.size())
    ++mlAvgDirCount;
  mlAvgDirPos = (mlAvgDirPos + 1) % mvAvgDirSamples.size();
  cVector3f vSum = 0;
  for (size_t i = 0; i < mlAvgDirCount; ++i)
    vSum += mvAvgDirSamples[i];
  mvAvgMoveDir = vSum / (float)mlAvgDirCount;
}

//////////////////////////////////////////////////////////////////////////
// VISIBILITY
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

float cLuxPlayer::GetVisibilityRangeMul() {
  float fMul = 1.0f;
  for (auto &it : m_mapVisibilityRangeMul)
    fMul *= it.second;
  return fMul;
}

void cLuxPlayer::SetVisibilityRangeMul(int alId, float afX) {
  m_mapVisibilityRangeMul[alId] = afX;
}

void cLuxPlayer::SetVisibilityMaxRange(int alId, float afX) {
  if (afX < 0)
    m_mapVisibilityMaxRange.erase(alId);
  else
    m_mapVisibilityMaxRange[alId] = afX;
}

float cLuxPlayer::GetVisibilityMaxRange() {
  float fMax = -1;
  for (auto &it : m_mapVisibilityMaxRange)
    if (fMax < 0 || it.second < fMax)
      fMax = it.second;
  return fMax;
}
