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

// Retail SOMA (HPL3) cLuxPlayer.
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
#include "LuxProp.h"
#include "system/Trace.h"

#include "LuxAreaNodes.h"
#include "LuxComponentMath.h"
#include "LuxDebugHandler.h"
#include "LuxEntity.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxScriptObject.h"
#include "LuxScriptPlayerState.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

float cLuxPlayer::GetScreenAspect() const
{
	cVector2f vScreenSize = Interface<cWindow>::Get()->GetSizeF();
	return vScreenSize.x / vScreenSize.y;
}

//-----------------------------------------------------------------------

cLuxPlayerEntityProxy::cLuxPlayerEntityProxy() : iLuxEntity("Player", kID, NULL, eLuxEntityType_LastEnum)
{
	mbIsSaved = false;
}

void cLuxPlayerEntityProxy::Sync()
{
	mpMap = Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : NULL;
	iCharacterBody *pBody = Interface<cLuxBase>::Get()->mpPlayer ? Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody() : NULL;
	if(pBody==NULL) return;
	cMatrixf mtx = cMath::MatrixRotateY(-pBody->GetYaw());
	mtx.SetTranslation(pBody->GetPosition());
	mAttachNode.SetMatrix(mtx);
}

int cLuxPlayerEntityProxy::GetBodyNum()
{
	return Interface<cLuxBase>::Get()->mpPlayer && Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody() ? 1 : 0;
}

iPhysicsBody* cLuxPlayerEntityProxy::GetBody(int alIdx)
{
	iCharacterBody *pBody = Interface<cLuxBase>::Get()->mpPlayer ? Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody() : NULL;
	return pBody && alIdx==0 ? pBody->GetCurrentBody() : NULL;
}

//-----------------------------------------------------------------------

cLuxPlayer::cLuxPlayer() : iLuxUpdateable("LuxPlayer"), iLuxCollideCallbackContainer()
{
	mpCharBody = NULL;
	mpEntityProxy = new cLuxPlayerEntityProxy();
	mbActive = true;
	mfHealth = 1.0f;
	mfLookSpeedMul = 1.0f;
	mfAspectMul = mfAspectMulGoal = 1.0f;
	mfFOVMul = mfFOVMulGoal = 1.0f;
	mfAspectMulSpeed = mfFOVMulSpeed = 0;
	mbFreeCameraActive = false;
	mfFreeCameraSpeed = 0.1f;
	InitMembers();

	mpCamera = Interface<cEngine>::Get()->GetScene()->CreateCamera(eCameraMoveMode_Walk);

	// game.cfg's FOV is the default; the options menu can override it per profile (LoadUserConfig)
	mfDefaultFOVDegrees = Interface<cLuxBase>::Get()->mpGameCfg->GetFloat("Player","FOV", 0);
	if(mfDefaultFOVDegrees <= 0) mfDefaultFOVDegrees = 70.0f;
	mfFOV = cMath::ToRad(mfDefaultFOVDegrees);
	mfUserFOV = mfFOV;

	mpCamera->SetFOV(mfFOV);
	mpCamera->SetAspect(GetScreenAspect());
	mpCamera->SetFarClipPlane(Interface<cLuxBase>::Get()->mpGameCfg->GetFloat("Player","FarClipPlane",0));
	mpCamera->SetNearClipPlane(Interface<cLuxBase>::Get()->mpGameCfg->GetFloat("Player","NearClipPlane",0));
	mpCamera->SetPitchLimits(-cMath::ToRad(90), cMath::ToRad(90) );
}

cLuxPlayer::~cLuxPlayer()
{
	DestroyCollideCallbacks();
	delete mpEntityProxy;
	DestroyStates();
	if(mpScriptPlayer) delete mpScriptPlayer;
	if(mpCharBodyCallback) delete mpCharBodyCallback;
}

//-----------------------------------------------------------------------

void cLuxPlayer::OnStart()
{
	if(mpScriptPlayer==NULL) LoadScript();
	mpScriptPlayer->CallVoid("void OnStart()");
}

void cLuxPlayer::OnDraw(float afFrameTime)
{
	if(Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()==NULL) return;

	// HPL3 VariableUpdate runs once per rendered frame.
	if(Interface<cLuxBase>::Get()->GetGamePaused()==false)
	{
		mpScriptPlayer->CallFloat("void VariableUpdate(float)", afFrameTime);
		if(mpCurrentScriptState) mpCurrentScriptState->VariableUpdate(afFrameTime);
		if(mpCurrentScriptMoveState) mpCurrentScriptMoveState->VariableUpdate(afFrameTime);
	}

	mpScriptPlayer->CallFloat("void OnDraw(float)", afFrameTime);
	if(mpCurrentScriptState) mpCurrentScriptState->OnDraw(afFrameTime);
	if(mpCurrentScriptMoveState) mpCurrentScriptMoveState->OnDraw(afFrameTime);
}

void cLuxPlayer::LoadUserConfig()
{
	// 0 (or missing) = use the game's default FOV
	float fFOV = Interface<cLuxBase>::Get()->mpUserConfig->GetFloat("Game", "FOV", 0);
	SetFOVDegrees(fFOV > 0 ? fFOV : mfDefaultFOVDegrees);

	mpScriptPlayer->CallVoid("void LoadUserConfig()");
	for(auto& it : m_mapScriptMoveStates) it.second->LoadUserConfig();
	for(auto& it : m_mapScriptStates) it.second->LoadUserConfig();
}

void cLuxPlayer::SaveUserConfig()
{
	// Only store an FOV the player picked, so a mod with its own game.cfg FOV still gets it
	float fFOV = GetFOVDegrees();
	Interface<cLuxBase>::Get()->mpUserConfig->SetFloat("Game", "FOV", cMath::Abs(fFOV - mfDefaultFOVDegrees) < 0.5f ? 0.0f : (float)cMath::RoundToInt(fFOV));

	mpScriptPlayer->CallVoid("void SaveUserConfig()");
	for(auto& it : m_mapScriptMoveStates) it.second->SaveUserConfig();
	for(auto& it : m_mapScriptStates) it.second->SaveUserConfig();
}

//-----------------------------------------------------------------------

const float cLuxPlayer::kfMinFOVDegrees = 40.0f;
const float cLuxPlayer::kfMaxFOVDegrees = 100.0f;

void cLuxPlayer::SetFOVDegrees(float afDegrees)
{
	afDegrees = cMath::Clamp(afDegrees, kfMinFOVDegrees, kfMaxFOVDegrees);
	mfUserFOV = cMath::ToRad(afDegrees);
	if(mbFOVFading) return; // a script FOV fade owns the camera FOV
	mfFOV = mfUserFOV;

	// Keep the current multiplier (zoom effects, flashbacks, ...)
	if(mpCamera) mpCamera->SetFOV(mfFOV * mfFOVMul);
}

float cLuxPlayer::GetFOVDegrees()
{
	return cMath::ToDeg(mfUserFOV);
}

//-----------------------------------------------------------------------

void cLuxPlayer::OnEnterContainer(const tString& asOldContainer)
{
	mpScriptPlayer->CallString("void OnEnterContainer(const tString&in)", asOldContainer);
}

void cLuxPlayer::OnLeaveContainer(const tString& asNewContainer)
{
	mpScriptPlayer->CallString("void OnLeaveContainer(const tString&in)", asNewContainer);
}

//-----------------------------------------------------------------------

// Debug window "God mode". Retail only lets scripts read the flag, which leaves
// steam, electricity and other direct damage deadly, so health honours it here.
static bool GodModeActive()
{
	cLuxDebugHandler *pDebug = Interface<cLuxBase>::Get()->mpDebugHandler;
	return pDebug && pDebug->GetGodModeActivated();
}

// Retail 0x8f1260: clamp to max, dead callback when crossing zero.
void cLuxPlayer::SetHealth(float afX)
{
	// Scripts still set health for story scenes, but cannot kill. In exploration
	// mode zero is how they end a fall into the abyss, which must reload.
	if(afX <= 0 && !mbExplorationMode && GodModeActive()) return;

	float fPrev = mfHealth;
	mfHealth = cMath::Min(afX, mfMaxHealth);
	if(mfHealth <= 0 && fPrev > 0) CallPlayerDeadCallback(-1, "");
}

void cLuxPlayer::SetFreeCamActive(bool abX)
{
	mbFreeCameraActive = abX;
	if(mpCharBody) mpCharBody->SetCamera(abX ? NULL : mpCamera);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SETUP
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxPlayer::InitMembers() {
  mlParentAttachId = -1;
  mbParentAttachUseRotation = false;
  m_mtxParentAttachPrev = cMatrixf::Identity;

  mpScriptPlayer = NULL;
  mpCurrentScriptState = NULL;
  mpCurrentScriptMoveState = NULL;

  mfMaxHealth = 1.0f;
  mlLiquidCheckCount = 0;
  mpCharBodyCallback = NULL;

  mvBaseCameraPosAdd = 0;
  mvCameraPosAddSum = 0;

  mfFOVGoal = -1;
  mfFOVSpeed = 0;
  mbFOVFading = false;

  mbCameraLockActive = false;

  mbCameraRotateActive = false;
  mvCameraRotateTarget = 0;
  mbCameraRotateLocal = false;
  mfCameraRotateAcc = 0;
  mfCameraRotateSpeedMul = 0;
  mfCameraRotateMaxSpeed = 0;
  mvCameraRotateSpeed = 0;

  mbAutomoveActive = false;
  mvAutomoveTarget = 0;
  mfAutomoveAcc = 0;
  mfAutomoveSpeedMul = 0;
  mfAutomoveMaxSpeed = 0;

  mvAvgSpeedSamples.assign(20, 0.0f);
  mlAvgSpeedCount = 0;
  mlAvgSpeedPos = 0;
  mfAvgMoveSpeed = 0;
  mvAvgDirSamples.assign(20, cVector3f(0));
  mlAvgDirCount = 0;
  mlAvgDirPos = 0;
  mvAvgMoveDir = cVector3f(0, 0, -1);

  mvCameraTracking.assign(10, cVector2f(0));
  mlCameraTrackingCount = 0;
  mlCameraTrackingPos = 0;
  mvCameraTrackingAvg = 0;
  mvLastCameraAngles = 0;

  mfTimeSincePhysicsInteraction = 99999.0f;
}

//-----------------------------------------------------------------------

bool cLuxPlayer::LoadScript() {
  tString sFile = Interface<cLuxBase>::Get()->mpGameCfg->GetString("ScriptFiles", "Player", "");
  if (sFile == "")
    HPL_Fatal("Game", "game.cfg has no ScriptFiles/Player entry.");

  DestroyStates();

  if (mpScriptPlayer == NULL)
    mpScriptPlayer = new cLuxScriptObject();

  // Init() calls AddState / AddMoveState.
  if (mpScriptPlayer->Load("LuxPlayer", sFile, "cScrPlayer", "cLuxPlayer",
                           this) == false)
    HPL_Fatal("Game", "Could not load player script '%s'.", sFile.c_str());

  HPL_Info("Game", "Loaded script player '%s': %d states, %d move states", sFile.c_str(),
      (int)m_mapScriptStates.size(), (int)m_mapScriptMoveStates.size());
  return true;
}

//-----------------------------------------------------------------------

void cLuxPlayer::DestroyStates() {
  mpCurrentScriptState = NULL;
  mpCurrentScriptMoveState = NULL;
  for (auto &it : m_mapScriptStates)
    delete it.second;
  for (auto &it : m_mapScriptMoveStates)
    delete it.second;
  m_mapScriptStates.clear();
  m_mapScriptMoveStates.clear();
}

//-----------------------------------------------------------------------

void cLuxPlayer::AddState(const tString &asName, int alId,
                          const tString &asScriptFile,
                          const tString &asScriptClass) {
  if (m_mapScriptStates.find(alId) != m_mapScriptStates.end()) {
    HPL_Error("Game", false, "Player state id %d ('%s') added twice!", alId, asName.c_str());
    return;
  }
  cLuxScriptPlayerState *pState =
      new cLuxScriptPlayerState(asName, asScriptFile, asScriptClass, alId, this);
  m_mapScriptStates[alId] = pState;
  pState->LoadScript();
}

void cLuxPlayer::AddMoveState(const tString &asName, int alId,
                              const tString &asScriptFile,
                              const tString &asScriptClass) {
  if (m_mapScriptMoveStates.find(alId) != m_mapScriptMoveStates.end()) {
    HPL_Error("Game", false, "Player move state id %d ('%s') added twice!", alId,
          asName.c_str());
    return;
  }
  cLuxScriptMoveState *pState =
      new cLuxScriptMoveState(asName, asScriptFile, asScriptClass, alId, this);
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
    HPL_Error("Game", false, "Could not change to state id %d. It does not exist!", alId);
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
    HPL_Error("Game", false, "Could not change to move state id %d. It does not exist!", alId);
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
      Interface<cLuxBase>::Get()->mpGameCfg->GetFloat("Player", "CameraPitchLimit_Min", -70);
  float fPitchMax =
      Interface<cLuxBase>::Get()->mpGameCfg->GetFloat("Player", "CameraPitchLimit_Max", 70);
  mpCamera->SetPitchLimits(cMath::ToRad(fPitchMin), cMath::ToRad(fPitchMax));

  EnterDefaultStates();

  m_mapVisibilityRangeMul.clear();
  m_mapVisibilityMaxRange.clear();
}

// Enter state 0 and move state 0 without a leave call (retail does the same).
void cLuxPlayer::EnterDefaultStates() {
  if (mpScriptPlayer == NULL)
    return;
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

// Retail 0x8ff510: runs on Reset and at the start of OnMapEnter.
void cLuxPlayer::ResetMapSpecifics() {
  DetachFromParent();
  mvUsedLiquidAreas.clear();
  mlCameraTrackingCount = mlCameraTrackingPos = 0;
  mvCameraTrackingAvg = 0;
  mfFOVMul = mfFOVMulGoal = 1.0f;
  mfAspectMul = mfAspectMulGoal = 1.0f;
  mvCameraRolls.clear();
  m_mapVisibilityRangeMul.clear();
  m_mapVisibilityMaxRange.clear();
  EnterDefaultStates();
  mbAutomoveActive = false;
}

//-----------------------------------------------------------------------

void cLuxPlayer::Reset() {
  if (mpScriptPlayer == NULL)
    LoadScript();
  mpCharBody = NULL;
  mfLookSpeedMul = 1.0f;
  mvCameraPosAddSum = 0;
  m_mapCameraPosAdds.clear();
  mlAvgSpeedCount = mlAvgSpeedPos = 0;
  mlAvgDirCount = mlAvgDirPos = 0;
  mfAvgMoveSpeed = 0;
  mbFreeCameraActive = false;
  mfFreeCameraSpeed = 0.1f;

  DestroyCollideCallbacks();

  ResetBasicProperties();
  ResetMapSpecifics();

  mpScriptPlayer->CallVoid("void Reset()");
  for (auto &it : m_mapScriptMoveStates)
    it.second->Reset();
  for (auto &it : m_mapScriptStates)
    it.second->Reset();
}

//-----------------------------------------------------------------------

void cLuxPlayer::Update(float afTimeStep) {
  cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
  if (pMap == NULL || Interface<cLuxBase>::Get()->GetGamePaused())
    return;

  mpScriptPlayer->CallFloat("void Update(float)", afTimeStep);
  if (mpCurrentScriptState)
    mpCurrentScriptState->Update(afTimeStep);
  if (mpCurrentScriptMoveState)
    mpCurrentScriptMoveState->Update(afTimeStep);

  // Scripted cameras (seats, camera animations) detach the camera and may leave the
  // body inside furniture; collision can push it through a wall. Don't let it fall:
  // sounds, triggers and voices use the body's position.
  if (mpCharBody)
    mpCharBody->SetGravitySuspended(mpCharBody->GetCamera() == NULL);

  UpdateParentAttach();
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

bool cLuxPlayer::AttachToParent(iLuxEntity *apParent,
                                const tString &asParentBody,
                                bool abUseRotation, bool abSnapToParent) {
  iPhysicsBody *pBody = iLuxProp::FindParentAttachBody(apParent, asParentBody);
  if (pBody == NULL)
    return false;
  mlParentAttachId = apParent->GetID();
  msParentAttachBody = asParentBody;
  mbParentAttachUseRotation = abUseRotation;
  m_mtxParentAttachPrev = pBody->GetLocalMatrix();
  if (abSnapToParent && mpCharBody)
    mpCharBody->SetPosition(m_mtxParentAttachPrev.GetTranslation());
  return true;
}

void cLuxPlayer::UpdateParentAttach() {
  if (mlParentAttachId < 0 || mpCharBody == NULL)
    return;

  cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
  iPhysicsBody *pBody = iLuxProp::FindParentAttachBody(
      pMap->GetEntityByID(mlParentAttachId), msParentAttachBody);
  if (pBody == NULL) {
    DetachFromParent();
    return;
  }

  const cMatrixf mtxPrev = m_mtxParentAttachPrev;
  const cMatrixf mtxNow = pBody->GetLocalMatrix();
  m_mtxParentAttachPrev = mtxNow;

  // Standing on the parent: the character body already follows it.
  if (mpCharBody->GetGravityAttachedBody() == pBody || mtxNow == mtxPrev)
    return;

  cVector3f vPos = mpCharBody->GetPosition();
  if (mbParentAttachUseRotation)
    vPos = cMath::MatrixMul(
        cMath::MatrixMul(mtxNow, cMath::MatrixInverse(mtxPrev)), vPos);
  else
    vPos += mtxNow.GetTranslation() - mtxPrev.GetTranslation();
  mpCharBody->MoveWithParent(vPos - mpCharBody->GetPosition());
}

void cLuxPlayer::PostUpdate(float afTimeStep) {
  if (Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() == NULL ||
      Interface<cLuxBase>::Get()->GetGamePaused())
    return;

  // The physics step has moved the parent since Update, as for props (cLuxMap::PostUpdate).
  UpdateParentAttach();

  mpScriptPlayer->CallFloat("void PostUpdate(float)", afTimeStep);
  if (mpCurrentScriptState)
    mpCurrentScriptState->PostUpdate(afTimeStep);
  if (mpCurrentScriptMoveState)
    mpCurrentScriptMoveState->PostUpdate(afTimeStep);
}

//-----------------------------------------------------------------------

void cLuxPlayer::OnMapEnter(cLuxMap *apMap) {
  ResetMapSpecifics();
  mpScriptPlayer->CallObject("void OnMapEnter(cLuxMap@)", apMap);
  for (auto &it : m_mapScriptMoveStates)
    it.second->OnMapEnter(apMap);
  for (auto &it : m_mapScriptStates)
    it.second->OnMapEnter(apMap);
}

void cLuxPlayer::OnMapLeave(cLuxMap *apMap) {
  mpScriptPlayer->CallObject("void OnMapLeave(cLuxMap@)", apMap);
  for (auto &it : m_mapScriptMoveStates)
    it.second->OnMapLeave(apMap);
  for (auto &it : m_mapScriptStates)
    it.second->OnMapLeave(apMap);

  DestroyCollideCallbacks();
  // A transfer keeps the crouch, so its camera offset has to stay too.
  if (Interface<cLuxBase>::Get()->mpMapHandler->MapChangeIsTransfer() == false)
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
void cLuxPlayer::CreateWorldEntities(cLuxMap *apMap) {
  mpScriptPlayer->CallObject("void PreloadData(cLuxMap@)", apMap);
  mpScriptPlayer->CallObject("void CreateWorldEntities(cLuxMap@)", apMap);
  if (mpCurrentScriptState)
    mpCurrentScriptState->CreateWorldEntities(apMap);
  if (mpCurrentScriptMoveState)
    mpCurrentScriptMoveState->CreateWorldEntities(apMap);

  if (mpCharBody == NULL)
    HPL_Error("Game", false, "Player script created no character body!");
  else
    mpCharBody->SetCollideFlags(apMap->GetCollideFlag("+player"));
}

void cLuxPlayer::DestroyWorldEntities(cLuxMap *apMap) {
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
void cLuxPlayer::PlaceAtStartNode(cLuxNode_PlayerStart *apNode) {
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
  if (mpScriptPlayer == NULL || mbActive == false) {
    return;
  }
  // Releases still arrive: a key let go in the menu must not stay held.
  if (abPressed && Interface<cLuxBase>::Get()->GetGamePaused())
    return;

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
  if (mpScriptPlayer == NULL || mbActive == false ||
      Interface<cLuxBase>::Get()->GetGamePaused())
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
  if (mpScriptPlayer == NULL)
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
  if (GodModeActive()) {
    // The end of a fall into the abyss (fatal, no damage type): the screen is
    // already black and only the death reloads the game.
    constexpr int kDamageTypeNone = 0; // script eDamageType_None
    if (aType == kDamageTypeNone && afMinHealth <= 0 && afAmount >= mfHealth) {
      mfHealth = 0;
      CallPlayerDeadCallback(-1, "");
    }
    return;
  }
  if (mpScriptPlayer)
    mpScriptPlayer->CallFloatIntString(
        "void OnDamageTaken(float, int, const tString&in)", afAmount, aType,
        asSource);
  AddHealth(-afAmount, afMinHealth);
}

void cLuxPlayer::AddHealth(float afX, float afMinHealth) {
  if (afX < 0 && GodModeActive())
    return;
  float fPrev = mfHealth;
  float fHealth = mfHealth + afX;
  if (mbExplorationMode)
    fHealth = cMath::Max(fHealth, 0.8f); // retail 0x10018bda0
  mfHealth = cMath::Max(afMinHealth, fHealth);
  if (mfHealth > mfMaxHealth)
    mfHealth = mfMaxHealth;
  if (mfHealth <= 0 && fPrev > 0)
    CallPlayerDeadCallback(-1, "");
}

void cLuxPlayer::CallPlayerDeadCallback(int alType, const tString &asSource) {
  if (mpScriptPlayer)
    mpScriptPlayer->CallIntString("void OnPlayerDead(int, const tString&in)",
                                  alType, asSource);
  // Retail 0x100197020 tells every active entity, so that monsters stop hunting.
  cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
  if (pMap == nullptr)
    return;
  for (iLuxEntity *pEntity : pMap->GetEntityList())
    if (pEntity->IsActive())
      pEntity->BroadcastMessage(cLuxEntityMessage(eLuxEntityMessage_PlayerDead));
}

//////////////////////////////////////////////////////////////////////////
// BODY / COLLISION
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

// Retail cLuxPlayer_CharBodyCallback (0x8e57c0, 0x8e5990): the player script,
// then the current state, then the current move state.
class cLuxPlayer_CharBodyCallback : public iCharacterBodyCallback {
public:
  cLuxPlayer_CharBodyCallback(cLuxPlayer *apPlayer) : mpPlayer(apPlayer) {}

  void OnGravityCollide(iCharacterBody *apCharBody, iPhysicsBody *apBody,
                        cCollideData *apCollideData) override {
    using A = cLuxScriptObject::cArg;
    A vArgs[] = {A::O(apCharBody), A::O(apBody), A::O(apCollideData)};
    Call("void CharBody_GravityCollide(iCharacterBody@, iPhysicsBody@, "
         "cCollideData@)",
         vArgs, 3);
  }
  void OnHitGround(iCharacterBody *apCharBody,
                   const cVector3f &avVel) override {
    using A = cLuxScriptObject::cArg;
    A vArgs[] = {A::O(apCharBody), A::O(&avVel)};
    Call("void CharBody_HitGround(iCharacterBody@, const cVector3f&in)", vArgs,
         2);
  }

private:
  void Call(const char *asDecl, const cLuxScriptObject::cArg *apArgs,
            int alNum) {
    if (mpPlayer->GetScriptPlayer() == NULL)
      return;
    mpPlayer->GetScriptPlayer()->CallArgs(asDecl, apArgs, alNum);
    if (cLuxScriptPlayerState *pState = mpPlayer->GetCurrentScriptState())
      pState->GetScript()->CallArgs(asDecl, apArgs, alNum);
    if (cLuxScriptMoveState *pState = mpPlayer->GetCurrentScriptMoveState())
      pState->GetScript()->CallArgs(asDecl, apArgs, alNum);
  }
  cLuxPlayer *mpPlayer;
};

void cLuxPlayer::SetCharacterBody(iCharacterBody *apBody) {
  mpCharBody = apBody;
  if (mpCharBody == NULL)
    return;
  mpCharBody->SetCamera(mpCamera);
  if (mpCharBodyCallback == NULL)
    mpCharBodyCallback = new cLuxPlayer_CharBodyCallback(this);
  mpCharBody->SetCallback(mpCharBodyCallback);
}

//-----------------------------------------------------------------------

void cLuxPlayer::AddUsedLiquidArea(iLuxEntity *apArea) {
  if (apArea && GetIsLiquidAreaUsed(apArea) == false)
    mvUsedLiquidAreas.push_back(apArea->GetID());
}

void cLuxPlayer::RemoveUsedLiquidArea(iLuxEntity *apArea) {
  if (apArea)
    std::erase(mvUsedLiquidAreas, apArea->GetID());
}

bool cLuxPlayer::GetIsLiquidAreaUsed(iLuxEntity *apArea) {
  return apArea && std::find(mvUsedLiquidAreas.begin(), mvUsedLiquidAreas.end(),
                             apArea->GetID()) != mvUsedLiquidAreas.end();
}

// Retail 0x8ef080: true while the first used area is active. Areas that are
// gone or inactive are dropped; every 100th call also drops areas the body no
// longer touches.
bool cLuxPlayer::IsInLiquid() {
  cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
  if (pMap == NULL)
    return false;

  bool bCheckBounds = mlLiquidCheckCount >= 100;
  mlLiquidCheckCount = mlLiquidCheckCount > 99 ? 0 : mlLiquidCheckCount + 1;

  while (mvUsedLiquidAreas.empty() == false) {
    iLuxEntity *pArea =
        pMap->GetEntityByID(mvUsedLiquidAreas.front(), eLuxEntityType_Area);
    bool bKeep = pArea && pArea->IsActive();
    if (bKeep && bCheckBounds && mpCharBody && pArea->GetBodyNum() > 0) {
      bKeep = cMath::CheckBVIntersection(
          *mpCharBody->GetCurrentBody()->GetBoundingVolume(),
          *pArea->GetBody(0)->GetBoundingVolume());
    }
    if (bKeep)
      return true;
    mvUsedLiquidAreas.front() = mvUsedLiquidAreas.back();
    mvUsedLiquidAreas.pop_back();
  }
  return false;
}

// Retail 0x8ef400
float cLuxPlayer::GetLiquidHeight() {
  cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
  if (pMap == NULL || mpCharBody == NULL)
    return 0;

  float fSurface = -100000.0f;
  for (int lID : mvUsedLiquidAreas) {
    iLuxEntity *pArea = pMap->GetEntityByID(lID, eLuxEntityType_Area);
    if (pArea == NULL || pArea->GetBodyNum() <= 0)
      continue;
    iPhysicsBody *pBody = pArea->GetBody(0);
    fSurface = cMath::Max(fSurface, pBody->GetLocalPosition().y +
                                        pBody->GetShape()->GetSize().y * 0.5f);
  }
  return fSurface - mpCharBody->GetFeetPosition().y;
}

//-----------------------------------------------------------------------

bool cLuxPlayer::CheckEntityCollision(iLuxEntity *apEntity) {
  cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
  return apEntity && pMap && mpCharBody && CheckEntityCollision(apEntity, pMap);
}

bool cLuxPlayer::CheckBodyCollision(iPhysicsBody *apBody, cLuxMap *apMap) {
  if (apMap == NULL)
    apMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
  if (apBody == NULL || apMap == NULL || mpCharBody == NULL)
    return false;
  iPhysicsBody *pOwn = mpCharBody->GetCurrentBody();
  if (cMath::CheckBVIntersection(*pOwn->GetBoundingVolume(),
                                 *apBody->GetBoundingVolume()) == false)
    return false;
  cCollideData collideData;
  collideData.SetMaxSize(1);
  return apMap->GetPhysicsWorld()->CheckShapeCollision(
      pOwn->GetShape(), pOwn->GetLocalMatrix(), apBody->GetShape(),
      apBody->GetLocalMatrix(), collideData, 1, false);
}

bool cLuxPlayer::CheckCharacterCollision(iCharacterBody *apBody,
                                         cLuxMap *apMap) {
  return apBody && CheckBodyCollision(apBody->GetCurrentBody(), apMap);
}

//-----------------------------------------------------------------------

void cLuxPlayer::MoveToPosition(const cVector3f &avPos, float afAngle,
                                bool abCrouching) {
  mpScriptPlayer->CallVector3FloatBool(
      "void SetupStartPos(const cVector3f&in, float, bool)", avPos, afAngle,
      abCrouching);
}

void cLuxPlayer::OnUnderwaterEffectActive(bool abX,
                                          bool abUseStartAndEndEffects) {
  if (mpScriptPlayer == NULL)
    return;
  using A = cLuxScriptObject::cArg;
  A vArgs[] = {A::B(abX), A::B(abUseStartAndEndEffects)};
  mpScriptPlayer->CallArgs("void OnUnderwaterEffectActive(bool, bool)", vArgs,
                           2);
}

int cLuxPlayer::GetCharacterState() {
  int lState = 0;
  if (mpScriptPlayer)
    mpScriptPlayer->CallArgs("int GetCharacterState()", NULL, 0, NULL, &lState);
  return lState;
}

void cLuxPlayer::SetCharacterState(int alState) {
  if (mpScriptPlayer)
    mpScriptPlayer->CallInt("void SetCharacterState(int)", alState);
}

// Retail 0x9011d0
void cLuxPlayer::OnGui(float afTimeStep) {
  if (mpScriptPlayer == NULL || mbActive == false)
    return;
  mpScriptPlayer->CallFloat("void OnGui(float)", afTimeStep);
  if (mpCurrentScriptState)
    mpCurrentScriptState->OnGui(afTimeStep);
  if (mpCurrentScriptMoveState)
    mpCurrentScriptMoveState->OnGui(afTimeStep);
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
  float fStep = mfAcc * afTimeStep;
  if (mfSlowdownDist > fDist && mfSlowdownDist > 0) {
    fWantedSpeed = fDist / mfSlowdownDist * mfMaxSpeed;
    // Close to the goal retail ignores the acceleration (0xac8787).
    if (mfMaxSpeed > fWantedSpeed)
      fStep = mfMaxSpeed - fWantedSpeed;
  }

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

// Retail 0x8f0850: limits are relative to the current angles; a 0,0 pair
// leaves that axis alone.
void cLuxPlayer::EnableCameraLock(float afLocalYawMin, float afLocalYawMax,
                                  float afLocalPitchMin,
                                  float afLocalPitchMax) {
  mbCameraLockActive = true;
  if (afLocalYawMin != 0 || afLocalYawMax != 0)
    mpCamera->SetYawLimits(mpCamera->GetYaw() + afLocalYawMin,
                           mpCamera->GetYaw() + afLocalYawMax);
  if (afLocalPitchMin != 0 || afLocalPitchMax != 0)
    mpCamera->SetPitchLimits(mpCamera->GetPitch() + afLocalPitchMin,
                             mpCamera->GetPitch() + afLocalPitchMax);
}

// Retail 0x8f08c0: pitch limits return to the config values, yaw is unlimited.
void cLuxPlayer::DisableCameraLock() {
  mbCameraLockActive = false;
  float fPitchMin =
      Interface<cLuxBase>::Get()->mpGameCfg->GetFloat("Player", "CameraPitchLimit_Min", -70);
  float fPitchMax =
      Interface<cLuxBase>::Get()->mpGameCfg->GetFloat("Player", "CameraPitchLimit_Max", 70);
  mpCamera->SetPitchLimits(cMath::ToRad(fPitchMin), cMath::ToRad(fPitchMax));
  mpCamera->SetYawLimits(0, 0);
}

//-----------------------------------------------------------------------

void cLuxPlayer::RotateCameraTowards(float afAcc, float afSpeedMul,
                                     float afMaxSpeed,
                                     const cVector3f &avLookAtPos,
                                     bool abLocalCoord) {
  mbCameraRotateActive = true;
  mfCameraRotateAcc = afAcc;
  mfCameraRotateSpeedMul = afSpeedMul;
  mfCameraRotateMaxSpeed = afMaxSpeed;
  SetRotateCameraTarget(avLookAtPos, abLocalCoord);
}

void cLuxPlayer::SetRotateCameraTarget(const cVector3f &avLookAtPos,
                                       bool abLocalCoord) {
  mvCameraRotateTarget = avLookAtPos;
  mbCameraRotateLocal = abLocalCoord;
}

// Pitch (x) and yaw (y) still to turn before the camera looks at the target.
static cVector2f CameraRotateDistance(cCamera *apCamera,
                                      const cVector3f &avTarget, bool abLocal) {
  cVector3f vTarget = abLocal ? apCamera->GetPosition() + avTarget : avTarget;
  cVector3f vAngle =
      cMath::GetAngleFromPoints3D(apCamera->GetPosition(), vTarget);
  return cVector2f(
      cMath::GetAngleDistanceRad(apCamera->GetPitch(), vAngle.x),
      cMath::GetAngleDistanceRad(apCamera->GetYaw(), vAngle.y));
}

// Retail 0x8f0cf0
float cLuxPlayer::GetRotateCameraTargetDistance() {
  return CameraRotateDistance(mpCamera, mvCameraRotateTarget,
                              mbCameraRotateLocal)
      .Length();
}

// Retail 0x8f0dd0: the speed then falls to zero by afDeacc per update.
void cLuxPlayer::StopCameraRotate(float afDeacc) {
  mfCameraRotateAcc = afDeacc;
  mbCameraRotateActive = false;
  if (afDeacc == 0)
    mvCameraRotateSpeed = 0;
}

// Retail 0x9004d0. The acceleration is applied per update, not per second.
void cLuxPlayer::UpdateCameraRotate(float afTimeStep) {
  if (mpCharBody == NULL)
    return;

  cVector2f vGoal(0);
  if (mbCameraRotateActive) {
    vGoal = luxcomponent::CameraRotateGoal(
        CameraRotateDistance(mpCamera, mvCameraRotateTarget,
                             mbCameraRotateLocal),
        mfCameraRotateSpeedMul, mfCameraRotateMaxSpeed);
  } else if (mvCameraRotateSpeed.x == 0 && mvCameraRotateSpeed.y == 0) {
    return;
  }

  mvCameraRotateSpeed.x =
      cMath::IncreaseTo(mvCameraRotateSpeed.x, mfCameraRotateAcc, vGoal.x);
  mvCameraRotateSpeed.y =
      cMath::IncreaseTo(mvCameraRotateSpeed.y, mfCameraRotateAcc, vGoal.y);

  mpCamera->AddPitch(mvCameraRotateSpeed.x * afTimeStep);
  if (mpCharBody->GetCamera() == mpCamera)
    mpCharBody->AddYaw(mvCameraRotateSpeed.y * afTimeStep);
  else
    mpCamera->AddYaw(mvCameraRotateSpeed.y * afTimeStep);

  if (mbCameraRotateActive == false && mvCameraRotateSpeed.SqrLength() < 0.001f)
    mvCameraRotateSpeed = 0;
}

//-----------------------------------------------------------------------

// Retail 0x8f1190
void cLuxPlayer::AutomoveCharBodyTo(float afAcc, float afSpeedMul,
                                    float afMaxSpeed,
                                    const cVector3f &avPosition) {
  if (mpCharBody == NULL)
    return;
  mbAutomoveActive = true;
  mfAutomoveAcc = afAcc;
  mfAutomoveSpeedMul = afSpeedMul;
  mfAutomoveMaxSpeed = afMaxSpeed;
  mvAutomoveTarget = avPosition;
}

// Retail 0x8f1210 returns the squared XZ distance.
float cLuxPlayer::GetAutoMoveTargetDistance() {
  if (mpCharBody == NULL)
    return 0;
  return cMath::Vector2DistSqrXZ(mpCharBody->GetPosition(), mvAutomoveTarget);
}

// Retail 0x900710: steers the body's XZ velocity, leaves Y to gravity.
void cLuxPlayer::UpdateAutomoveCharBody(float afTimeStep) {
  if (mbAutomoveActive == false || mpCharBody == NULL)
    return;

  const cVector3f &vPos = mpCharBody->GetPosition();
  float vGoal[2];
  if (luxcomponent::AutomoveGoalVelocity(
          mvAutomoveTarget.x - vPos.x, mvAutomoveTarget.z - vPos.z,
          mfAutomoveSpeedMul, mfAutomoveMaxSpeed, vGoal) == false) {
    mbAutomoveActive = false;
    return;
  }

  cVector3f vVel = mpCharBody->GetVelocity(afTimeStep);
  mpCharBody->SetForceVelocity(
      cVector3f(cMath::IncreaseTo(vVel.x, mfAutomoveAcc, vGoal[0]), vVel.y,
                cMath::IncreaseTo(vVel.z, mfAutomoveAcc, vGoal[1])));
}

//-----------------------------------------------------------------------

// Retail 0x9031e0
void cLuxPlayer::SetMaxCameraTrackingAmount(int alSize) {
  if (alSize <= 0 || (size_t)alSize == mvCameraTracking.size())
    return;
  mvCameraTracking.assign(alSize, cVector2f(0));
  mlCameraTrackingCount = 0;
  mlCameraTrackingPos = 0;
}

// Retail 0x900980: average yaw/pitch speed over the last samples.
void cLuxPlayer::UpdateCameraMovementTracking(float afTimeStep) {
  cVector2f vAngles(mpCamera->GetYaw(), mpCamera->GetPitch());
  if (afTimeStep <= 0)
    return;
  mvCameraTracking[mlCameraTrackingPos] =
      (vAngles - mvLastCameraAngles) / afTimeStep;
  mvLastCameraAngles = vAngles;

  if (mlCameraTrackingCount < mvCameraTracking.size())
    ++mlCameraTrackingCount;
  mlCameraTrackingPos = (mlCameraTrackingPos + 1) % mvCameraTracking.size();

  cVector2f vSum(0);
  for (size_t i = 0; i < mlCameraTrackingCount; ++i)
    vSum += mvCameraTracking[i];
  mvCameraTrackingAvg = vSum / (float)mlCameraTrackingCount;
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
