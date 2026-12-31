#include "scene/World.h"
#include "Hpl3ScriptApi.h"
#include "LuxMapHandler.h"
#include "LuxProp_Script.h"
#include "LuxCritter.h"
#include "LuxStateMachine.h"
#include "LuxPathfinder.h"
#include "LuxAchievementHandler.h"
#include "LuxBase.h"
#include "LuxDialogHandler.h"
#include "LuxEntity.h"
#include "LuxEntityComponent.h"
#include "LuxAIComponents.h"
#include "LuxEntityScript.h"
#include "LuxEffectHandler.h"
#include "LuxGuiHandler.h"
#include "ScriptStringSet.h"
#include "LuxGamepadMapping.h"
#include "LuxInputHandler.h"
#include "LuxMap.h"
#include "LuxMusicHandler.h"
#include "LuxPlayer.h"
#include "LuxSaveHandler.h"
#include "LuxScriptPlayerState.h"
#include "LuxUserModule.h"
#include "LuxVoiceHandler.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "physics/CharacterBody.h"
#include "scriptarray.h"
#include <cmath>

using namespace hpl;

namespace {
// The array is left alone when nothing is said, scripts check its length.
template <auto Getter>
void VoiceSpectrum(asIScriptGeneric *g) {
  auto *h = static_cast<cLuxVoiceHandler *>(g->GetObject());
  const tString &name = **static_cast<tString **>(g->GetAddressOfArg(0));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  const int n = *static_cast<int *>(g->GetAddressOfArg(2));
  std::vector<float> values;
  if (out == nullptr || h == nullptr || script::IsNullObject(h) || !(h->*Getter)(name, values, n)) return;
  out->Resize((asUINT)values.size());
  for (asUINT i = 0; i < out->GetSize(); ++i) *static_cast<float *>(out->At(i)) = values[i];
}

void DialogGetCharactersInSubject(asIScriptGeneric *g) {
  auto *h = static_cast<cLuxDialogHandler *>(g->GetObject());
  const tString &s = **static_cast<tString **>(g->GetAddressOfArg(0));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  if (h && !script::IsNullObject(h)) h->GetCharactersInSubject(s, out);
}

// Retail lists the profile's saves in a thread (false = not ready yet); here they are always ready.
void GetSaveFiles(asIScriptGeneric *g) {
  auto *self = static_cast<cLuxSaveHandler *>(g->GetObject());
  tWStringVec names, files;
  tStringVec dates;
  if (self && !script::IsNullObject(self)) self->GetSaveFiles(names, dates, files);
  auto fill = [g](int arg, auto &values) {
    auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(arg));
    if (!out) return;
    out->Resize(0);
    for (auto &x : values) out->InsertLast(&x);
  };
  fill(0, names);
  fill(1, dates);
  fill(2, files);
  g->SetReturnByte(1);
}
} // namespace

void cLuxDialogHandler::Reflect(IReflection& context) {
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

void cLuxEntityComponentIterator::Reflect(IReflection& context) {
  auto binding = context.Class<cLuxEntityComponentIterator>("cLuxEntityComponentIterator", asOBJ_REF);
  binding.Behaviour(asBEHAVE_ADDREF, "void f()", &script::GenObj<+[](cLuxEntityComponentIterator* it) { it->AddRef(); }>);
  binding.Behaviour(asBEHAVE_RELEASE, "void f()", &script::GenObj<+[](cLuxEntityComponentIterator* it) { it->Release(); }>);
  binding.Method<&cLuxEntityComponentIterator::HasNext>("bool HasNext()");
  binding.Method<&cLuxEntityComponentIterator::Next>("iLuxEntityComponent@ Next()");
  binding.Method<&cLuxEntityComponentIterator::PeekNext>("iLuxEntityComponent@ PeekNext()");
}

void cLuxGuiHandler::Reflect(IReflection& context) {
  auto binding = context.Class<cLuxGuiHandler>("cLuxGuiHandler");
  binding.Method<&cLuxGuiHandler::SetGameHudInputFocus>("void SetGameHudInputFocus(bool abX)");
  binding.Method<&cLuxGuiHandler::GetGameHudInputFocus>("bool GetGameHudInputFocus()");
  binding.Method<&cLuxGuiHandler::CreateCameraTexture>("void CreateCameraTexture(const tString&in asName, const cVector2l&in avSize, uint alFrameRate, float afFOV, float afNearPlane, float afFarPlane)");
  binding.Method<&cLuxGuiHandler::SetCameraTextureSettings>("void SetCameraTextureSettings(const tString&in asName, float afFOV, float afNearPlane, float afFarPlane)");
  binding.Adapter<[](cLuxGuiHandler* self, const tString& name, const hpl::script::ScriptMatrix& mtx) {
    self->SetCameraTextureMatrix(name, mtx);
  }>("void SetCameraTextureMatrix(const tString&in asName, const cMatrixf&in a_mtxCamera)");
  binding.Method<&cLuxGuiHandler::DestroyCameraTexture>("void DestroyCameraTexture(const tString&in asName)");
  binding.Method<&cLuxGuiHandler::AttachCameraTextureToEntity>("void AttachCameraTextureToEntity(const tString&in asName, iLuxEntity@ apEnt)");
}

void cLuxHeadTracker::Reflect(IReflection& context) {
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

void cLuxInputHandler::Reflect(IReflection& context) {
  auto binding = context.Class<cLuxInputHandler>("cLuxInputHandler");
  context.Function<[](){ return Interface<cLuxBase>::Get()->mpInputHandler; }>("cLuxInputHandler@ cLux_GetInputHandler()");
  binding.Method<&cLuxInputHandler::SetRumble>("void SetRumble(int alDevice, float afStrength, float afDuration)");
  binding.Method<&cLuxInputHandler::LoadKeyConfig>("void LoadKeyConfig()");
  // Look input reaches the scripts with the player's inversion applied; states that
  // move an object with the mouse ask this to undo it.
  binding.Method<&cLuxInputHandler::GetInvertMouse>("bool IsYAxisInverted()");
  binding.Method<&cLuxInputHandler::GetGamepadWasLastDeviceUsed>("bool GetGamepadWasLastDeviceUsed()");
  binding.Method<&cLuxInputHandler::WasAnalogueInputFromPad>("bool WasAnalogueInputFromPad()");
#ifdef USE_GAMEPAD
  // Retail answers for any connected gamepad. The scripts only ask to show the menus'
  // button icons, which are for the player holding one.
  binding.Method<&cLuxInputHandler::IsGamepadActive>("bool IsGamepadConnected()");
#endif
  // The controller page of the options menu.
  binding.Adapter<[](cLuxInputHandler*, const tString&, const tString& preset, const tString& control, tString& actions) {
    actions = luxpad::GetActions(preset, control);
  }>("void GetActionsAssociatedToGamepadControl(const tString &in asProfile, const tString &in asPreset, const tString &in asControl, tString &out asActions)");
  binding.Adapter<[](cLuxInputHandler*, const tString& control, tString& prefix, tString& layout) {
    prefix = "x360";
    layout = luxpad::GetLayout(control);
  }>("void FetchGamepadInputLayoutString(const tString &in asInputName, tString &out asPrefixName, tString &out asLayoutString)");
  binding.Method<&cLuxInputHandler::GetSmoothMouse>("bool GetSmoothMouse()");
  binding.Method<&cLuxInputHandler::GetLatestKeyPressed>("const tString& GetLatestKeyPressed()");
  binding.Method<&cLuxInputHandler::SetSmoothMouse>("void SetSmoothMouse(bool abX)");
  binding.Method<&cLuxInputHandler::GetMouseSensitivity>("float GetMouseSensitivity()");
  binding.Method<&cLuxInputHandler::SetMouseSensitivity>("void SetMouseSensitivity(float afX)");
  binding.Method<&cLuxInputHandler::ResetSmoothMousePos>("void ResetSmoothMousePos()");
  binding.Method<&cLuxInputHandler::GetSmoothMousePos>("cVector2f GetSmoothMousePos(const cVector2f&in avRelPosMouse)");
}

void cLuxMusicHandler::Reflect(IReflection& context) {
  auto binding = context.Class<cLuxMusicHandler>("cLuxMusicHandler");
  // HPL3 adds frequency and its fade time; the port's handler has neither.
  binding.Adapter<[](cLuxMusicHandler* h, const tString& file, bool loop, float volume, float, float volumeFadeTime, float, int prio, bool resume, bool specialEffect) {
    h->Play(file, loop, volume, volumeFadeTime, prio, resume, specialEffect);
  }>("void Play(const tString &in asFile, bool abLoop, float afVolume, float afFreq, float afVolumeFadeTime, "
     "float afFreqFadeTime, int alPrio, bool abResume, bool abSpecialEffect)");
  binding.Method<&cLuxMusicHandler::Stop>("void Stop(float afFadeTime, int alPrio)");
  binding.Adapter<[](cLuxMusicHandler* h, script::tID id, int trackPrio, int musicPrio, const tString& file, float volume, float fadeIn, float fadeOut) {
    cLuxMusicDynamicTrack track;
    track.mlEntityID = (int)id.mlValue;
    track.mlTrackPrio = trackPrio;
    track.mlMusicPrio = musicPrio;
    track.msFile = file;
    track.mfVolume = volume;
    track.mfFadeInTime = fadeIn;
    track.mfFadeOutTime = fadeOut;
    h->AddDynamicTrack(track);
  }>("void AddDynamicTrack(tID a_idEntity, int alTrackPrio, int alMusicPrio, const tString&in asFile, float afVolume, float afFadeInTime, float afFadeOutTime)");
  binding.Adapter<[](cLuxMusicHandler* h, script::tID id) { h->RemoveDynamicTrack((int)id.mlValue); }>("void RemoveDynamicTrack(tID a_idEntity)");
}

void cLuxPlayer::Reflect(IReflection& context) {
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
  binding.Adapter<[](cLuxPlayer* p) {
    cLuxScriptMoveState* state = p->GetCurrentScriptMoveState();
    return state ? state->GetScriptHandle() : nullptr;
  }>("cLuxMoveState@ GetCurrentMoveState()");
}

void cLuxSaveHandler::Reflect(IReflection& context) {
  auto binding = context.Class<cLuxSaveHandler>("cLuxSaveHandler");
  context.Function<[]() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpSaveHandler : nullptr; }>("cLuxSaveHandler@ cLux_GetSaveHandler()");
  // A script is running, so also the direct ones wait for the next update.
  binding.Adapter<[](cLuxSaveHandler* self, const std::wstring& a0) -> void { self->DelayedSaveGameToFile(a0, false); }>("void SaveGameToFile(const tWString&in asSaveFile)");
  binding.Adapter<[](cLuxSaveHandler* self, const std::wstring& a0) -> void { self->DelayedLoadGameFromFile(a0, "", "", false, false); }>("void LoadGameFromFile(const tWString&in asSaveFile)");
  binding.Method<&cLuxSaveHandler::ScriptAutoSave>("bool AutoSave(bool abSaveCheckpoint, bool abDelayed=true)");
  binding.Adapter<[](cLuxSaveHandler* self) { return self->GetThreadClass()->IsRunning(); }>("bool GetSaveThreadActive()");
  binding.Method<&cLuxSaveHandler::HasLoadError>("bool HasLoadError(tString&out asError)");
  binding.Method<&cLuxSaveHandler::DelayedLoadGameFromFile>("void DelayedLoadGameFromFile(const tWString&in asSaveFile, const tString&in asCallbackObject, const tString&in asCallbackFunction, bool abWaitAfterHeader, bool abWaitAfterLoad)");
  binding.Method<&cLuxSaveHandler::DelayedSaveGameToFile>("void DelayedSaveGameToFile(const tWString&in asSaveFile, bool abSaveAsCheckpoint)");
  binding.Method<&cLuxSaveHandler::DeleteSaveFile>("void DeleteSaveFile(const tWString&in asSaveFile)");
  binding.Method<&cLuxSaveHandler::IsDoneLoadingHeader>("bool IsDoneLoadingHeader()");
  binding.Method<&cLuxSaveHandler::ContinueLoading>("void ContinueLoading(bool abDisableWaits)");
  binding.Method<&cLuxSaveHandler::IsDoneLoadingSavedGame>("bool IsDoneLoadingSavedGame()");
  binding.Method<&cLuxSaveHandler::StartLoadedGame>("void StartLoadedGame()");
  binding.Generic("bool GetSaveFiles(array<tWString> &inout avNames, array<tString> &inout avDates, array<tWString> &inout avFiles)", &::GetSaveFiles);
}

void cLuxUserModule::Reflect(IReflection& context) {
  using M = cLuxUserModule;
  auto binding = context.Class<M>("cLuxUserModule");
  binding.Method<&M::TimerClearAll>("void Timer_ClearAll()");
  binding.Adapter<[](M* m, uint64_t id, float time, const tString& func, bool createIfExist, bool repeat) {
    m->TimerAdd(NumericTimerId(id), true, id, time, func, createIfExist, repeat);
  }>("void Timer_Add(uint64 alID, float afTime, const tString&in asFunc=\"\", bool abCreateIfExist=true, bool abRepeat=false)");
  binding.Adapter<[](M* m, uint64_t id) { m->TimerRemove(NumericTimerId(id)); }>("void Timer_Remove(uint64 alID)");
  binding.Adapter<[](M* m, uint64_t id) { return m->TimerExists(NumericTimerId(id)); }>("bool Timer_Exists(uint64 alID)");
  binding.Adapter<[](M* m, uint64_t id) { return m->TimerGetTimeLeft(NumericTimerId(id)); }>("float Timer_GetTimeLeft(uint64 alID)");
  binding.Adapter<[](M* m, uint64_t id, bool x) { m->TimerSetPaused(NumericTimerId(id), x); }>("void Timer_SetPaused(uint64 alID, bool abX)");
  binding.Adapter<[](M* m, uint64_t id, float length) { return m->TimerTimeHasPassed(NumericTimerId(id), true, id, length); }>("bool Timer_TimeHasPassed(uint64 alID, float afLength)");
  binding.Adapter<[](M* m, uint64_t id, float min, float max, int easing, bool abs) {
    return m->TimerGetValue(NumericTimerId(id), min, max, static_cast<eEasing>(easing), abs);
  }>("float Timer_GetValue(uint64 alID, float afMin=0, float afMax=1, eEasing aEasing=eEasing_Linear, bool abAbsValue=false)");
  binding.Adapter<[](M* m, const tString& id, float time, const tString& func, bool createIfExist, bool repeat) {
    m->TimerAdd(id, false, 0, time, func, createIfExist, repeat);
  }>("void Timer_Add(const tString&in asID, float afTime, const tString&in asFunc=\"\", bool abCreateIfExist=true, bool abRepeat=false)");
  binding.Adapter<[](M* m, const tString& id) { m->TimerRemove(id); }>("void Timer_Remove(const tString&in asID)");
  binding.Adapter<[](M* m, const tString& id) { return m->TimerExists(id); }>("bool Timer_Exists(const tString&in asID)");
  binding.Adapter<[](M* m, const tString& id) { return m->TimerGetTimeLeft(id); }>("float Timer_GetTimeLeft(const tString&in asID)");
  binding.Adapter<[](M* m, const tString& id, bool x) { m->TimerSetPaused(id, x); }>("void Timer_SetPaused(const tString&in asID, bool abX)");
  binding.Adapter<[](M* m, const tString& id, float length) { return m->TimerTimeHasPassed(id, false, 0, length); }>("bool Timer_TimeHasPassed(const tString&in asID, float afLength)");
  binding.Adapter<[](M* m, const tString& id, float min, float max, int easing, bool abs) {
    return m->TimerGetValue(id, min, max, static_cast<eEasing>(easing), abs);
  }>("float Timer_GetValue(const tString&in asID, float afMin=0, float afMax=1, eEasing aEasing=eEasing_Linear, bool abAbsValue=false)");
}

void cLuxVoiceHandler::Reflect(IReflection& context) {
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
  binding.Generic("void GetSpectrumFromScene(const tString&in asScene, array<float>&out aDestArray, int alNumSamples=64)", &VoiceSpectrum<&cLuxVoiceHandler::GetSpectrumFromScene>);
  binding.Generic("void GetSpectrumFromSpeakingCharacter(const tString&in asCharacter, array<float>&out aDestArray, int alNumSamples=64)", &VoiceSpectrum<&cLuxVoiceHandler::GetSpectrumFromSpeakingCharacter>);
  context.Function<[](){Interface<cLuxBase>::Get()->mpVoiceHandler->AddUnderwaterUser();}>("void cLux_IncUnderwaterEffectUserCount()");
  context.Function<[](){Interface<cLuxBase>::Get()->mpVoiceHandler->RemoveUnderwaterUser();}>("void cLux_DecUnderwaterEffectUserCount()");
  context.Function<[](){return Interface<cLuxBase>::Get()->mpVoiceHandler->HasUnderwaterUsers();}>("bool cLux_HasUnderwaterEffectUsers()");
  context.Function<[](){return Interface<cLuxBase>::Get()->mpVoiceHandler->GetUnderwaterEffectsActive();}>("bool cLux_GetUnderwaterEffectsActive()");
  context.Function<[](bool active,bool transitions){Interface<cLuxBase>::Get()->mpVoiceHandler->SwitchUnderwater(active,transitions);}>("void cLux_SetUnderwaterEffectsActive(bool abX, bool abUseStartAndEndEffects)");
}

void iLuxAchievementHandler::Reflect(IReflection& context) {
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

void iLuxEntityComponent::Reflect(IReflection& context) {
  auto binding = context.Class<iLuxEntityComponent>("iLuxEntityComponent");
  binding.Method<&iLuxEntityComponent::GetEntity>("iLuxEntity@ GetEntity()");
  binding.Method<&iLuxEntityComponent::GetType>("eLuxEntityComponentType GetType()");
}

void ReflectLux(IReflection& context) {
  cLuxCharMover::Reflect(context);
  cLuxSoundListener::Reflect(context);
  cLuxLightSensor::Reflect(context);
  cLuxForceEmitter::Reflect(context);
  cLuxBarkMachine::Reflect(context);
  cLuxEdgeGlow::Reflect(context);
  ReflectLuxAI(context);
  cLuxEntityScript::Reflect(context);
  cLuxEffectHandler::Reflect(context);
  cLuxStateMachine::Reflect(context);
  cLuxPathfinder::Reflect(context);
  cLuxProp_Script::ReflectAgent(context);
  cLuxDialogHandler::Reflect(context);
  cLuxEntityComponentIterator::Reflect(context);
  cLuxGuiHandler::Reflect(context);
  {
    using hpl3script::cScriptStringSet;
    auto binding = context.Existing<cScriptStringSet>("cScriptStringSet");
    binding.Adapter<[](cScriptStringSet* s, const tString& x) { s->values.insert(x); }>("void Add(const tString &in asStr)");
    binding.Adapter<[](cScriptStringSet* s, const tString& x) { s->values.erase(x); }>("void Erase(const tString &in asStr)");
    binding.Adapter<[](cScriptStringSet* s, const tString& x) { return s->values.contains(x); }>("bool Exists(const tString &in asStr)");
    binding.Adapter<[](cScriptStringSet* s, const tString& x) { return (int)s->values.count(x); }>("int Count(const tString &in asStr)");
    binding.Adapter<[](cScriptStringSet* s) { s->values.clear(); }>("void Clear()");
    binding.Adapter<[](cScriptStringSet* s) { return (int)s->values.size(); }>("int Size()");
  }
  cLuxHeadTracker::Reflect(context);
  cLuxCritter::Reflect(context);
  cLuxBackboneTail::Reflect(context);
  cLuxInputHandler::Reflect(context);
  cLuxMap::Reflect(context);
  hpl3script::ReflectXml(context);
  cLuxMusicHandler::Reflect(context);
  cLuxPlayer::Reflect(context);
  cLuxSaveHandler::Reflect(context);
  cLuxUserModule::Reflect(context);
  cLuxVoiceHandler::Reflect(context);
  iLuxAchievementHandler::Reflect(context);
  iLuxEntity::Reflect(context);
  iLuxEntityComponent::Reflect(context);
}
