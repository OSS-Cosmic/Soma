#include "scene/World.h"
#include "LuxMapHandler.h"
#include "LuxProp_Script.h"
#include "LuxStateMachine.h"
#include "LuxPathfinder.h"
#include "LuxAchievementHandler.h"
#include "LuxBase.h"
#include "LuxDialogHandler.h"
#include "LuxEntity.h"
#include "LuxEntityComponent.h"
#include "LuxEntityScript.h"
#include "LuxEffectHandler.h"
#include "LuxGuiHandler.h"
#include "LuxInputHandler.h"
#include "LuxMap.h"
#include "LuxMusicHandler.h"
#include "LuxPlayer.h"
#include "LuxSaveHandler.h"
#include "LuxVoiceHandler.h"
#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"
#include "physics/CharacterBody.h"
#include "scriptarray.h"
#include <cmath>

using namespace hpl;

namespace {
// No spectrum analysis in the port: fill with zeros.
void ZeroSpectrum(asIScriptGeneric *g) {
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  int n = *static_cast<int *>(g->GetAddressOfArg(2));
  if (out == nullptr) return;
  out->Resize(n > 0 ? (asUINT)n : 0);
  for (asUINT i = 0; i < out->GetSize(); ++i) *static_cast<float *>(out->At(i)) = 0.0f;
}

void DialogGetCharactersInSubject(asIScriptGeneric *g) {
  auto *h = static_cast<cLuxDialogHandler *>(g->GetObject());
  const tString &s = **static_cast<tString **>(g->GetAddressOfArg(0));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  if (h && !script::IsNullObject(h)) h->GetCharactersInSubject(s, out);
}
} // namespace

void cLuxCharMover::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxCharMover>("cLuxCharMover");
  binding.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  binding.Method<&cLuxCharMover::PlayAnimation>("int PlayAnimation(const tString&in asName, float afFadeTime=0.3f, bool abLoop=false, bool abPlayTransition=true, const tString&in asCallback=\"\")");
  binding.Method<&cLuxCharMover::SetUseMoveStateAnimations>("void SetUseMoveStateAnimations(bool abX)");
  binding.Method<&cLuxCharMover::GetUseMoveStateAnimations>("bool GetUseMoveStateAnimations()");
  binding.Method<&cLuxCharMover::AddSpeedState>("void AddSpeedState(int alId)");
  binding.Method<&cLuxCharMover::SetSpeedState_Forward>("void SetSpeedState_Forward(float afX)");
  binding.Method<&cLuxCharMover::SetSpeedState>("void SetSpeedState(int alId)");
  binding.Method<&cLuxCharMover::GetMoveSpeed>("float GetMoveSpeed()");
  binding.Method<&cLuxCharMover::SetStoppedToWalkSpeed>("void SetStoppedToWalkSpeed(float afX)");
  binding.Method<&cLuxCharMover::SetWalkToRunSpeed>("void SetWalkToRunSpeed(float afX)");
  binding.Method<&cLuxCharMover::SetWalkToStoppedSpeed>("void SetWalkToStoppedSpeed(float afX)");
  binding.Method<&cLuxCharMover::SetRunToWalkSpeed>("void SetRunToWalkSpeed(float afX)");
  binding.Method<&cLuxCharMover::SetTurnStoppedToWalkSpeed>("void SetTurnStoppedToWalkSpeed(float afX)");
  binding.Method<&cLuxCharMover::SetTurnWalkToStoppedSpeed>("void SetTurnWalkToStoppedSpeed(float afX)");
  binding.Method<&cLuxCharMover::SetMoveSpeedAnimMul>("void SetMoveSpeedAnimMul(float afX)");
  binding.Method<&cLuxCharMover::SetVerticalMoveSpeedExtraAnimMul>("void SetVerticalMoveSpeedExtraAnimMul(float afX)");
  binding.Method<&cLuxCharMover::GetEntity>("iLuxEntity@ GetEntity()");
  binding.Method<&cLuxCharMover::GetType>("eLuxEntityComponentType GetType()");
  binding.Method<&cLuxCharMover::MoveToPos>("void MoveToPos(const cVector3f&in p, bool slow=false)");
  binding.Method<&cLuxCharMover::StopTurning>("void StopTurning()");
  binding.Method<&cLuxCharMover::SetMaxForwardSpeed>("void SetMaxForwardSpeed(float x)");
  binding.Method<&cLuxCharMover::GetCharBody>("iCharacterBody@ GetCharBody()");
  binding.Adapter<[](cLuxCharMover* self, const cVector3f& avFeetPos) {
    if (auto* body = self->GetCharBody()) {
      const auto d = avFeetPos - body->GetFeetPosition();
      if (d.x || d.z) self->TurnToAngle(std::atan2(-d.x, -d.z));
    }
  }>("void TurnToPos(const cVector3f&in avFeetPos)");
  binding.Method<&cLuxCharMover::TurnToAngle>("void TurnToAngle(float x)");
  binding.Method<&cLuxCharMover::LoadFromVariables>("void LoadFromVariables(cResourceVarsObject@ v)");
  binding.Method<&cLuxCharMover::SetTurnSpeedMul>("void SetTurnSpeedMul(float x)");
  binding.Method<&cLuxCharMover::SetTurnMaxSpeed>("void SetTurnMaxSpeed(float x)");
  binding.Method<&cLuxCharMover::SetupWallAvoidance>("void SetupWallAvoidance(float radius, float steer, int samples)");
  binding.Method<&cLuxCharMover::SetupDynamicObjectAvoidance>("void SetupDynamicObjectAvoidance(float distance, float mass, float steer)");
  binding.Method<&cLuxCharMover::SetWallAvoidanceActive>("void SetWallAvoidanceActive(bool x)");
  binding.Method<&cLuxCharMover::SetDynamicObjectAvoidanceActive>("void SetDynamicObjectAvoidanceActive(bool x)");
  context.Function<[](iLuxEntity* apEntity, iCharacterBody* apCharBody) -> cLuxCharMover* {
    if (!apEntity) return nullptr;
    auto* mover = apEntity->GetOrCreateComponent<cLuxCharMover>();
    mover->SetCharacterBody(apCharBody);
    return mover;
  }>("cLuxCharMover@ cLux_CreateEntityComponent_CharMover(iLuxEntity@ apEntity, iCharacterBody@ apCharBody)");
}

void cLuxDialogHandler::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxDialogHandler>("cLuxDialogHandler");
  context.Function<[]() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpDialogHandler : nullptr; }>("cLuxDialogHandler@ cLux_GetDialogHandler()");
  binding.Method<&cLuxDialogHandler::Begin>("void Begin(const tString &in asName)");
  binding.Method<&cLuxDialogHandler::End>("void End(const tString&in asStartBranch)");
  binding.Method<&cLuxDialogHandler::SetCallbackFunc>("void SetCallbackFunc(const tString&in asFunc)");
  binding.Method<&cLuxDialogHandler::AddBranch>("void AddBranch(const tString&in asName, const tString&in asNextBranch)");
  binding.Method<&cLuxDialogHandler::AddBranchSubject>("void AddBranchSubject(const tString&in asSubject, const tString&in asCallback)");
  binding.Method<&cLuxDialogHandler::AddBranchPause>("void AddBranchPause(float afTime, const tString&in asCallback)");
  binding.Method<&cLuxDialogHandler::AddBranchEvent>("void AddBranchEvent(eLuxDialogBranchEvent aType, float afVar, const tString&in asVar, const tString&in asNewBranch, bool abOnlyCheckEndOfSubject)");
  binding.Method<&cLuxDialogHandler::SetResponseTimeLimit>("void SetResponseTimeLimit(float afTime)");
  binding.Method<&cLuxDialogHandler::AddResponseOption>("void AddResponseOption(const tString &in asEntry, const tString&in asBranch, int alId, const tString&in asCallback)");
  binding.Method<&cLuxDialogHandler::AddResponseCondition>("void AddResponseCondition(eLuxDialogOptionCondition aCondition, const tString&in asVarName, int alValue)");
  binding.Method<&cLuxDialogHandler::AddResponseEvent>("void AddResponseEvent(eLuxDialogOptionEvent aEvent, const tString&in asVarName, int alValue)");
  binding.Method<&cLuxDialogHandler::CharacterIsActive>("bool CharacterIsActive(const tString&in asName)");
  binding.Method<&cLuxDialogHandler::Stop>("void Stop(const tString &in asName)");
  binding.Method<&cLuxDialogHandler::StopAll>("void StopAll()");
  binding.Method<&cLuxDialogHandler::GetCharacterScene>("tString GetCharacterScene(const tString&in asCharacterName)");
  binding.Method<&cLuxDialogHandler::ReturnResponseSelectChoice>("void ReturnResponseSelectChoice(int alSelectedOption)");
  binding.Method<&cLuxDialogHandler::SetVar>("void SetVar(const tString&in asName, int alX)");
  binding.Method<&cLuxDialogHandler::IncVar>("void IncVar(const tString&in asName, int alX)");
  binding.Method<&cLuxDialogHandler::GetVar>("int GetVar(const tString&in asName)");
  binding.Generic("void GetCharactersInSubject(const tString&in asSubject, array<tString> &inout avOutCharacters)", &DialogGetCharactersInSubject);
}

void cLuxEntityComponentIterator::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxEntityComponentIterator>("cLuxEntityComponentIterator");
  binding.Method<&cLuxEntityComponentIterator::HasNext>("bool HasNext()");
  binding.Method<&cLuxEntityComponentIterator::Next>("iLuxEntityComponent@ Next()");
  binding.Method<&cLuxEntityComponentIterator::PeekNext>("iLuxEntityComponent@ PeekNext()");
}

void cLuxGuiHandler::Reflect(ReflectContext& context) {
  context.Class<cLuxGuiHandler>("cLuxGuiHandler");
}

void cLuxHeadTracker::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxHeadTracker>("cLuxHeadTracker");
  binding.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  binding.Method<&cLuxHeadTracker::GetEntity>("iLuxEntity@ GetEntity()");
  binding.Method<&cLuxHeadTracker::GetType>("eLuxEntityComponentType GetType()");
  binding.Adapter<[](cLuxHeadTracker* self, CScriptArray& names, CScriptArray& muls) {
    std::vector<tString> vNames;
    std::vector<float> vMuls;
    for (asUINT i = 0; i < names.GetSize(); ++i) vNames.push_back(*static_cast<tString*>(names.At(i)));
    for (asUINT i = 0; i < muls.GetSize(); ++i) vMuls.push_back(*static_cast<float*>(muls.At(i)));
    self->Setup(vNames, vMuls);
  }>("void Setup(array<tString> &in names, array<float> &in muls)");
  binding.Method<&cLuxHeadTracker::LoadFromVariables>("void LoadFromVariables(cResourceVarsObject@ v)");
  binding.Method<&cLuxHeadTracker::SetMaxAngle>("void SetMaxAngle(float x)");
  binding.Method<&cLuxHeadTracker::SetMoveSpeedMul>("void SetMoveSpeedMul(float x)");
  binding.Method<&cLuxHeadTracker::SetMoveMaxSpeed>("void SetMoveMaxSpeed(float x)");
  binding.Method<&cLuxHeadTracker::SetAngleOffset>("void SetAngleOffset(float x)");
  binding.Method<&cLuxHeadTracker::GetMaxAngle>("float GetMaxAngle()");
  binding.Method<&cLuxHeadTracker::IsActive>("bool IsActive()");
  binding.Method<&cLuxHeadTracker::SetActive>("void SetActive(bool x)");
  binding.Method<&cLuxHeadTracker::SetTrackEntity>("void SetTrackEntity(iLuxEntity@ e)");
  context.Function<[](iLuxEntity* e) -> cLuxHeadTracker* {
    return e ? e->GetOrCreateComponent<cLuxHeadTracker>() : nullptr;
  }>("cLuxHeadTracker@ cLux_CreateEntityComponent_HeadTracker(iLuxEntity@ e)");
}

void cLuxInputHandler::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxInputHandler>("cLuxInputHandler");
  context.Function<[](){ return Interface<cLuxBase>::Get()->mpInputHandler; }>("cLuxInputHandler@ cLux_GetInputHandler()");
  binding.Method<&cLuxInputHandler::SetRumble>("void SetRumble(int alDevice, float afStrength, float afDuration)");
  binding.Method<&cLuxInputHandler::GetSmoothMouse>("bool GetSmoothMouse()");
  binding.Method<&cLuxInputHandler::SetSmoothMouse>("void SetSmoothMouse(bool abX)");
  binding.Method<&cLuxInputHandler::GetMouseSensitivity>("float GetMouseSensitivity()");
  binding.Method<&cLuxInputHandler::SetMouseSensitivity>("void SetMouseSensitivity(float afX)");
  binding.Method<&cLuxInputHandler::ResetSmoothMousePos>("void ResetSmoothMousePos()");
  binding.Method<&cLuxInputHandler::GetSmoothMousePos>("cVector2f GetSmoothMousePos(const cVector2f&in avRelPosMouse)");
}

void cLuxMap::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxMap>("cLuxMap");
  binding.Adapter<[](cLuxMap*, const tString& character, const tString& entity, float minDist, float maxDist, bool use3D,
                     float maxListen, float minFreq, float maxFreq, unsigned int flag) {
    if (Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpVoiceHandler)
      Interface<cLuxBase>::Get()->mpVoiceHandler->SetVoiceSource(character, entity, minDist, maxDist, use3D, maxListen, minFreq, maxFreq, (int)flag);
  }>("void SetVoiceSource(const tString &in asCharacter, const tString &in asEntityName, float afMinDistance, float afMaxDistance, bool abUse3D, float afMaxPlayerListeningRange, float afMinFreq = 22000, float afMaxFreq = 22000, uint aFrequencyFlag = 0)");
  binding.Adapter<[](cLuxMap* m){ return Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()==m && m->GetWorld() && m->GetWorld()->IsActive(); }>("bool IsActive()");
  binding.Adapter<[](cLuxMap *map, int type, const tString &name) -> iLuxEntityComponent* {
    if (auto *entity = map->GetEntityByName(name)) {
      for (auto *component : entity->GetComponents())
        if (component->GetType() == type) return component;
    }
    return nullptr;
  }>("iLuxEntityComponent@ GetEntityComponent(eLuxEntityComponentType aType, const tString&in asName)");
  binding.Method<&cLuxMap::GetWorld>("cWorld@ GetWorld()");
  binding.Method<&cLuxMap::GetPhysicsWorld>("iPhysicsWorld@ GetPhysicsWorld()");
  binding.Method<&cLuxMap::GetName>("const tString& GetName()");
  binding.Method<&cLuxMap::GetFileName>("const tString& GetFileName()");
  binding.Method<&cLuxMap::Update>("void Update(float afTimeStep)");
  binding.Method<&cLuxMap::SetDisplayNameEntry>("void SetDisplayNameEntry(const tString&in asEntry)");
  binding.Method<&cLuxMap::GetDisplayNameEntry>("const tString& GetDisplayNameEntry()");
  binding.Method<&cLuxMap::GetMaxInteractDistance>("float GetMaxInteractDistance()");
  binding.Method<&cLuxMap::SetMaxInteractDistance>("void SetMaxInteractDistance(float afX)");
  binding.Adapter<[](cLuxMap* self, const std::string& a0, const std::string& a1, const script::ScriptMatrix& a2, const cVector3f& a3) -> void { self->CreateEntity(a0, a1, a2, a3); }>("void CreateEntity(const tString&in asName, const tString&in asFile, const cMatrixf&in a_mtxTransform, const cVector3f&in avScale)");
  binding.Method<&cLuxMap::EntityWasDestroyed>("bool EntityWasDestroyed()");
  binding.Method<&cLuxMap::GetLatestEntity>("iLuxEntity@ GetLatestEntity()");
  binding.Method<&cLuxMap::GetIsUnderwater>("bool GetIsUnderwater()");
  binding.Method<&cLuxMap::SetIsUnderwater>("void SetIsUnderwater(bool abX)");
  binding.Method<&cLuxMap::ResetLatestEntity>("void ResetLatestEntity()");
  binding.Method<&cLuxMap::AddTimer>("void AddTimer(const tString&in asName, float afTime, const tString&in asFunction)");
  binding.Method<&cLuxMap::RemoveTimer>("void RemoveTimer(const tString&in asName)");
  binding.Method<&cLuxMap::PlacePlayerAtStartPos>("void PlacePlayerAtStartPos(const tString&in asName)");
  binding.Method<&cLuxMap::AddDissolveEntity>("void AddDissolveEntity(cMeshEntity @apMeshEntity, float afTime)");
  binding.Method<&cLuxMap::IsDeletingAllWorldEntities>("bool IsDeletingAllWorldEntities()");
  binding.Method<&cLuxMap::PreloadEntity>("void PreloadEntity(const tString&in asFile)");
  binding.Adapter<[](cLuxMap*, const tString& asFile) { Interface<cLuxBase>::Get()->PreloadParticleSystem(asFile); }>("void PreloadParticleSystem(const tString&in asFile)");
  // Deferred: cLuxMap destroys queued entities after the update.
  binding.Adapter<[](cLuxMap* m, iLuxEntity* e) {
    if (!e) return false;
    m->DestroyEntity(e);
    return true;
  }>("bool DestroyEntity(iLuxEntity @apEntity)");
}

void cLuxMusicHandler::Reflect(ReflectContext& context) {
  context.Class<cLuxMusicHandler>("cLuxMusicHandler");
}

void cLuxPlayer::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxPlayer>("cLuxPlayer");
  binding.Method<&cLuxPlayer::SetActive>("void SetActive(bool abX)");
  binding.Method<&cLuxPlayer::IsActive>("bool IsActive()");
  binding.Method<&cLuxPlayer::GetCamera>("cCamera@ GetCamera()");
  binding.Method<&cLuxPlayer::GetCharacterBody>("iCharacterBody@ GetCharacterBody()");
  binding.Method<&cLuxPlayer::SetCharacterBody>("void SetCharacterBody(iCharacterBody@ apBody)");
  binding.Method<&cLuxPlayer::GetCameraCollideShape>("iCollideShape@ GetCameraCollideShape()");
  binding.Method<&cLuxPlayer::IsInLiquid>("bool IsInLiquid()");
  binding.Method<&cLuxPlayer::GetLiquidHeight>("float GetLiquidHeight()");
  binding.Method<&cLuxPlayer::AddUsedLiquidArea>("void AddUsedLiquidArea(cLuxLiquidArea@ apArea)");
  binding.Method<&cLuxPlayer::RemoveUsedLiquidArea>("void RemoveUsedLiquidArea(cLuxLiquidArea@ apArea)");
  binding.Method<&cLuxPlayer::GetIsLiquidAreaUsed>("bool GetIsLiquidAreaUsed(cLuxLiquidArea@ apArea)");
  binding.Adapter<[](cLuxPlayer* self, ::iLuxEntity* a0) -> bool { return self->CheckEntityCollision(a0); }>("bool CheckEntityCollision(iLuxEntity@ apEntity)");
  binding.Method<&cLuxPlayer::CheckBodyCollision>("bool CheckBodyCollision(iPhysicsBody @apBody, cLuxMap @apMap)");
  binding.Method<&cLuxPlayer::CheckCharacterCollision>("bool CheckCharacterCollision(iCharacterBody @apBody, cLuxMap @apMap)");
  binding.Method<&cLuxPlayer::ResetBasicProperties>("void ResetBasicProperties()");
  binding.Method<&cLuxPlayer::GetAverageMoveSpeed>("float GetAverageMoveSpeed()");
  binding.Method<&cLuxPlayer::GetAverageMoveDirection>("const cVector3f& GetAverageMoveDirection()");
  binding.Adapter<[](cLuxPlayer* self, int a0) -> void { self->ChangeState(a0); }>("void ChangeState(int alId)");
  binding.Method<&cLuxPlayer::GetCurrentStateId>("int GetCurrentStateId()");
  binding.Method<&cLuxPlayer::GetCurrentStateName>("const tString& GetCurrentStateName()");
  binding.Adapter<[](cLuxPlayer* self, int a0) -> void { self->ChangeMoveState(a0); }>("void ChangeMoveState(int alId)");
  binding.Method<&cLuxPlayer::GetCurrentMoveStateId>("int GetCurrentMoveStateId()");
  binding.Method<&cLuxPlayer::GetCurrentMoveStateName>("const tString& GetCurrentMoveStateName()");
  binding.Method<&cLuxPlayer::AddState>("void AddState(const tString&in asName, int alId, const tString&in asScriptFile, const tString&in asScriptClass)");
  binding.Method<&cLuxPlayer::AddMoveState>("void AddMoveState(const tString&in asName, int alId, const tString&in asScriptFile, const tString&in asScriptClass)");
  binding.Adapter<[](cLuxPlayer* self, float a0, int a1, int a2, float a3, const std::string& a4) -> void { self->GiveDamage(a0, a1, a2, a3, a4); }>("void GiveDamage(float afAmount, int alStrength, int aType, float afMinHealth, const tString&in asSource)");
  binding.Method<&cLuxPlayer::SetBaseCameraPosAdd>("void SetBaseCameraPosAdd(const cVector3f&in avVec)");
  binding.Method<&cLuxPlayer::GetBaseCameraPosAdd>("const cVector3f& GetBaseCameraPosAdd()");
  binding.Method<&cLuxPlayer::SetCameraPosAdd>("void SetCameraPosAdd(int alType, const cVector3f&in avVector)");
  binding.Adapter<[](cLuxPlayer* self, int a0) -> const cVector3f& { return self->GetCameraPosAdd(a0); }>("const cVector3f& GetCameraPosAdd(int alType)");
  binding.Method<&cLuxPlayer::GetCameraPosAddGoal>("const cVector3f& GetCameraPosAddGoal(int alType)");
  binding.Method<&cLuxPlayer::GetCameraPosAddSum>("const cVector3f& GetCameraPosAddSum()");
  binding.Method<&cLuxPlayer::MoveCameraPosAdd>("void MoveCameraPosAdd(int alType, const cVector3f&in avGoal, float afAcc, float afSpeed, float afSlowdownDist)");
  binding.Method<&cLuxPlayer::EnableCameraLock>("void EnableCameraLock(float afLocalYawMin, float afLocalYawMax, float afLocalPitchMin, float afLocalPitchMax)");
  binding.Method<&cLuxPlayer::DisableCameraLock>("void DisableCameraLock()");
  binding.Method<&cLuxPlayer::RotateCameraTowards>("void RotateCameraTowards(float afAcc, float afSpeedMul, float afMaxSpeed, const cVector3f&in avLookAtPos, bool abLocalCoord)");
  binding.Method<&cLuxPlayer::SetRotateCameraTarget>("void SetRotateCameraTarget(const cVector3f&in avLookAtPos, bool abLocalCoord)");
  binding.Method<&cLuxPlayer::GetRotateCameraTargetDistance>("float GetRotateCameraTargetDistance()");
  binding.Method<&cLuxPlayer::IsCameraRotateActive>("bool IsCameraRotateActive()");
  binding.Method<&cLuxPlayer::StopCameraRotate>("void StopCameraRotate(float afDeacc)");
  binding.Method<&cLuxPlayer::FadeCameraFOVMulTo>("void FadeCameraFOVMulTo(float afX, float afSpeed)");
  binding.Method<&cLuxPlayer::FadeCameraAspectMulTo>("void FadeCameraAspectMulTo(float afX, float afSpeed)");
  binding.Method<&cLuxPlayer::FadeCameraRollTo>("void FadeCameraRollTo(int alId, float afX, float afSpeedMul, float afMaxSpeed)");
  binding.Method<&cLuxPlayer::SetCameraRoll>("void SetCameraRoll(int alId, float afX)");
  binding.Method<&cLuxPlayer::GetDefaultFOV>("float GetDefaultFOV()");
  binding.Method<&cLuxPlayer::FadeCameraFOVTo>("void FadeCameraFOVTo(float afTargetFOV, float afSpeed)");
  binding.Method<&cLuxPlayer::AutomoveCharBodyTo>("void AutomoveCharBodyTo(float afAcc, float afSpeedMul, float afMaxSpeed, const cVector3f&in avPosition)");
  binding.Method<&cLuxPlayer::SetAutomoveCharBodyTarget>("void SetAutomoveCharBodyTarget(const cVector3f&in avPosition)");
  binding.Method<&cLuxPlayer::GetAutoMoveTargetDistance>("float GetAutoMoveTargetDistance()");
  binding.Method<&cLuxPlayer::IsAutomoveCharBodyActive>("bool IsAutomoveCharBodyActive()");
  binding.Method<&cLuxPlayer::StopAutomoveCharBody>("void StopAutomoveCharBody()");
  binding.Method<&cLuxPlayer::SetHealth>("void SetHealth(float afX)");
  binding.Method<&cLuxPlayer::GetHealth>("float GetHealth()");
  binding.Method<&cLuxPlayer::SetMaxHealth>("void SetMaxHealth(float afX)");
  binding.Method<&cLuxPlayer::GetMaxHealth>("float GetMaxHealth()");
  binding.Adapter<[](cLuxPlayer* self, float a0, float a1) -> void { self->AddHealth(a0, a1); }>("void AddHealth(float afX, float afMinHealth)");
  binding.Method<&cLuxPlayer::IsDead>("bool IsDead()");
  binding.Method<&cLuxPlayer::HasCollideCallbacks>("bool HasCollideCallbacks()");
  binding.Adapter<[](cLuxPlayer* self, ::iLuxEntity* a0, const std::string& a1) -> void { self->AddCollideCallback(a0, a1); }>("void AddCollideCallback(iLuxEntity @apEntity, const tString&in asCallbackFunc)");
  binding.Adapter<[](cLuxPlayer* self, const std::string& a0) -> void { self->RemoveCollideCallback(a0); }>("void RemoveCollideCallback(const tString&in asEntityName)");
  binding.Method<&cLuxPlayer::SetMaxCameraTrackingAmount>("void SetMaxCameraTrackingAmount(int alSize)");
  binding.Method<&cLuxPlayer::GetCameraTrackingAvgMovement>("const cVector2f& GetCameraTrackingAvgMovement()");
  binding.Method<&cLuxPlayer::GetVisibilityRangeMul>("float GetVisibilityRangeMul()");
  binding.Method<&cLuxPlayer::SetVisibilityRangeMul>("void SetVisibilityRangeMul(int alId, float afX)");
  binding.Method<&cLuxPlayer::SetVisibilityMaxRange>("void SetVisibilityMaxRange(int alId, float afX)");
  binding.Method<&cLuxPlayer::GetVisibilityMaxRange>("float GetVisibilityMaxRange()");
  binding.Method<&cLuxPlayer::GetTimeSincePhysicsObjectInteraction>("float GetTimeSincePhysicsObjectInteraction()");
  binding.Method<&cLuxPlayer::ResetTimeSincePhysicsObjectInteraction>("void ResetTimeSincePhysicsObjectInteraction()");
}

void cLuxSaveHandler::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxSaveHandler>("cLuxSaveHandler");
  binding.Adapter<[](cLuxSaveHandler* self, const std::wstring& a0) -> void { self->SaveGameToFile(a0); }>("void SaveGameToFile(const tWString&in asSaveFile)");
  binding.Adapter<[](cLuxSaveHandler* self, const std::wstring& a0) -> void { self->LoadGameFromFile(a0); }>("void LoadGameFromFile(const tWString&in asSaveFile)");
}

void cLuxVoiceHandler::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxVoiceHandler>("cLuxVoiceHandler");
  context.Function<[]() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpVoiceHandler : nullptr; }>("cLuxVoiceHandler@ cLux_GetVoiceHandler()");
  binding.Method<static_cast<bool (cLuxVoiceHandler::*)(const tString&, int, const tString&, int)>(&cLuxVoiceHandler::Play)>("bool Play(const tString &in asSubject, int alSpecificLine, const tString &in asCallback, int alPrio)");
  binding.Method<&cLuxVoiceHandler::GetSubjectLineNumber>("int GetSubjectLineNumber(const tString &in asSubject)");
  binding.Method<&cLuxVoiceHandler::GetSubjectSceneName>("const tString& GetSubjectSceneName(const tString &in asSubject)");
  binding.Method<&cLuxVoiceHandler::SubjectExists>("bool SubjectExists(const tString &in asSubject)");
  binding.Method<&cLuxVoiceHandler::StopAll>("void StopAll()");
  binding.Method<&cLuxVoiceHandler::Stop>("void Stop(const tString&in asScene)");
  binding.Method<&cLuxVoiceHandler::SkipCurrentLine>("void SkipCurrentLine(const tString&in asScene)");
  binding.Method<&cLuxVoiceHandler::SkipCurrentSound>("void SkipCurrentSound(const tString&in asScene)");
  binding.Method<&cLuxVoiceHandler::AdvanceFromCurrentSound>("void AdvanceFromCurrentSound(const tString&in asScene)");
  binding.Method<&cLuxVoiceHandler::SetPaused>("void SetPaused(const tString&in asScene, bool abX)");
  binding.Method<&cLuxVoiceHandler::SetPausedAll>("void SetPausedAll(bool abX)");
  binding.Method<&cLuxVoiceHandler::SetFocusScene>("void SetFocusScene(const tString&in asScene)");
  binding.Method<&cLuxVoiceHandler::FadeSceneVolumeTo>("void FadeSceneVolumeTo(const tString&in asScene, float afVolume, float afTime)");
  binding.Method<&cLuxVoiceHandler::CharacterIsSpeaking>("bool CharacterIsSpeaking(const tString&in asName)");
  binding.Method<&cLuxVoiceHandler::SubjectIsPlaying>("bool SubjectIsPlaying(const tString&in asName)");
  binding.Method<&cLuxVoiceHandler::SceneIsActive>("bool SceneIsActive(const tString&in asScene)");
  binding.Method<&cLuxVoiceHandler::SceneInvolvingCharacterIsActive>("bool SceneInvolvingCharacterIsActive(const tString&in asCharacter)");
  binding.Method<&cLuxVoiceHandler::AnySceneIsActive>("bool AnySceneIsActive()");
  binding.Method<&cLuxVoiceHandler::AddCharacterSpeakingCallback>("void AddCharacterSpeakingCallback(const tString&in asCharacter, const tString&in asCallback)");
  binding.Method<&cLuxVoiceHandler::RemoveCharacterSpeakingCallback>("void RemoveCharacterSpeakingCallback(const tString&in asCharacter)");
  binding.Method<&cLuxVoiceHandler::GetUnderwaterEffectsActive>("bool GetUnderwaterEffectsActive()");
  binding.Method<&cLuxVoiceHandler::SetUnderwaterEffectsActive>("void SetUnderwaterEffectsActive(bool abX)");
  binding.Generic("void GetSpectrumFromScene(const tString&in asScene, array<float>&out aDestArray, int alNumSamples=64)", &ZeroSpectrum);
  binding.Generic("void GetSpectrumFromSpeakingCharacter(const tString&in asCharacter, array<float>&out aDestArray, int alNumSamples=64)", &ZeroSpectrum);
  context.Function<[](){Interface<cLuxBase>::Get()->mpVoiceHandler->AddUnderwaterUser();}>("void cLux_IncUnderwaterEffectUserCount()");
  context.Function<[](){Interface<cLuxBase>::Get()->mpVoiceHandler->RemoveUnderwaterUser();}>("void cLux_DecUnderwaterEffectUserCount()");
  context.Function<[](){return Interface<cLuxBase>::Get()->mpVoiceHandler->HasUnderwaterUsers();}>("bool cLux_HasUnderwaterEffectUsers()");
  context.Function<[](){return Interface<cLuxBase>::Get()->mpVoiceHandler->GetUnderwaterEffectsActive();}>("bool cLux_GetUnderwaterEffectsActive()");
  context.Function<[](bool active,bool transitions){Interface<cLuxBase>::Get()->mpVoiceHandler->SwitchUnderwater(active,transitions);}>("void cLux_SetUnderwaterEffectsActive(bool abX, bool abUseStartAndEndEffects)");
}

void iLuxAchievementHandler::Reflect(ReflectContext& context) {
  auto binding = context.Class<iLuxAchievementHandler>("iLuxAchievementHandler");
  binding.Method<&iLuxAchievementHandler::CreateAchievement>("void CreateAchievement(int alID, const tString&in asName)");
  binding.Method<&iLuxAchievementHandler::UnlockAchievement>("void UnlockAchievement(int alID)");
  binding.Method<&iLuxAchievementHandler::RegisterAchievements>("void RegisterAchievements()");
  binding.Method<&iLuxAchievementHandler::GetAchievementUnlocked>("bool GetAchievementUnlocked(int alID)");
  binding.Method<&iLuxAchievementHandler::GetAchievementDisplayName>("tString GetAchievementDisplayName(int alID)");
  binding.Method<&iLuxAchievementHandler::GetAchievementDescription>("tString GetAchievementDescription(int alID)");
  binding.Method<&iLuxAchievementHandler::GetAchievementIcon>("int GetAchievementIcon(int alID)");
  binding.Method<&iLuxAchievementHandler::GetAchievementName>("tString GetAchievementName(int alID)");
}

void iLuxEntityComponent::Reflect(ReflectContext& context) {
  auto binding = context.Class<iLuxEntityComponent>("iLuxEntityComponent");
  binding.Method<&iLuxEntityComponent::GetEntity>("iLuxEntity@ GetEntity()");
}

void ReflectLux(ReflectContext& context) {
  cLuxCharMover::Reflect(context);
  cLuxEntityScript::Reflect(context);
  cLuxEffectHandler::Reflect(context);
  cLuxStateMachine::Reflect(context);
  cLuxPathfinder::Reflect(context);
  cLuxProp_Script::ReflectAgent(context);
  cLuxDialogHandler::Reflect(context);
  cLuxEntityComponentIterator::Reflect(context);
  cLuxGuiHandler::Reflect(context);
  cLuxHeadTracker::Reflect(context);
  cLuxInputHandler::Reflect(context);
  cLuxMap::Reflect(context);
  cLuxMusicHandler::Reflect(context);
  cLuxPlayer::Reflect(context);
  cLuxSaveHandler::Reflect(context);
  cLuxVoiceHandler::Reflect(context);
  iLuxAchievementHandler::Reflect(context);
  iLuxEntity::Reflect(context);
  iLuxEntityComponent::Reflect(context);
}
