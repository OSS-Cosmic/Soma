#include "LuxAchievementHandler.h"
#include "LuxBase.h"
#include "LuxDialogHandler.h"
#include "LuxEntity.h"
#include "LuxEntityComponent.h"
#include "LuxGuiHandler.h"
#include "LuxInputHandler.h"
#include "LuxMap.h"
#include "LuxMusicHandler.h"
#include "LuxPlayer.h"
#include "LuxSaveHandler.h"
#include "LuxVoiceHandler.h"
#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"

using namespace hpl;

void cLuxCharMover::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxCharMover>("cLuxCharMover");
  binding.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  binding.Method<&cLuxCharMover::PlayAnimation>("int PlayAnimation(const tString&in asName, float afFadeTime=0.3f, bool abLoop=false, bool abPlayTransition=true, const tString&in asCallback=\"\")");
  binding.Method<&cLuxCharMover::GetMoveSpeed>("float GetMoveSpeed()");
}

void cLuxDialogHandler::Reflect(ReflectContext& context) {
  context.Class<cLuxDialogHandler>("cLuxDialogHandler");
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
}

void cLuxInputHandler::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxInputHandler>("cLuxInputHandler");
  binding.Method<&cLuxInputHandler::GetSmoothMouse>("bool GetSmoothMouse()");
  binding.Method<&cLuxInputHandler::SetSmoothMouse>("void SetSmoothMouse(bool abX)");
  binding.Method<&cLuxInputHandler::GetMouseSensitivity>("float GetMouseSensitivity()");
  binding.Method<&cLuxInputHandler::SetMouseSensitivity>("void SetMouseSensitivity(float afX)");
  binding.Method<&cLuxInputHandler::ResetSmoothMousePos>("void ResetSmoothMousePos()");
  binding.Method<&cLuxInputHandler::GetSmoothMousePos>("cVector2f GetSmoothMousePos(const cVector2f&in avRelPosMouse)");
}

void cLuxMap::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLuxMap>("cLuxMap");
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
  binding.Method<&cLuxMap::ResetLatestEntity>("void ResetLatestEntity()");
  binding.Method<&cLuxMap::AddTimer>("void AddTimer(const tString&in asName, float afTime, const tString&in asFunction)");
  binding.Method<&cLuxMap::RemoveTimer>("void RemoveTimer(const tString&in asName)");
  binding.Method<&cLuxMap::PlacePlayerAtStartPos>("void PlacePlayerAtStartPos(const tString&in asName)");
  binding.Method<&cLuxMap::AddDissolveEntity>("void AddDissolveEntity(cMeshEntity @apMeshEntity, float afTime)");
  binding.Method<&cLuxMap::IsDeletingAllWorldEntities>("bool IsDeletingAllWorldEntities()");
  binding.Method<&cLuxMap::PreloadEntity>("void PreloadEntity(const tString&in asFile)");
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
  context.Class<cLuxVoiceHandler>("cLuxVoiceHandler");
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

void iLuxEntity::Reflect(ReflectContext& context) {
  auto binding = context.Class<iLuxEntity>("iLuxEntity");
  binding.Method<&iLuxEntity::SetFullGameSave>("void SetFullGameSave(bool abX)");
  binding.Method<&iLuxEntity::GetInteractionDisabled>("bool GetInteractionDisabled()");
  binding.Method<&iLuxEntity::SetConnectionStateChangeCallback>("void SetConnectionStateChangeCallback(const tString &in asCallbackFunc)");
  binding.Method<&iLuxEntity::HasCollideCallbacks>("bool HasCollideCallbacks()");
  binding.Adapter<[](iLuxEntity* self, const std::string& a0) -> void { self->RemoveCollideCallback(a0); }>("void RemoveCollideCallback(const tString&in asEntityName)");
}

void iLuxEntityComponent::Reflect(ReflectContext& context) {
  auto binding = context.Class<iLuxEntityComponent>("iLuxEntityComponent");
  binding.Method<&iLuxEntityComponent::GetEntity>("iLuxEntity@ GetEntity()");
}

void ReflectLux(ReflectContext& context) {
  cLuxCharMover::Reflect(context);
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
