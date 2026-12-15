// HPL3 script API: cLuxVoiceHandler / cLuxDialogHandler (LuxVoiceHandler.cpp,
// LuxDialogHandler.cpp) and cLuxMap::SetVoiceSource.

#include "Hpl3ScriptApi.h"
#include "impl/ScriptBind.h"

#include <string>

#include <scriptarray.h>

#include "LuxBase.h"
#include "LuxDialogHandler.h"
#include "LuxMap.h"
#include "LuxVoiceHandler.h"

using namespace hpl;

namespace hpl3script {

namespace {

cLuxVoiceHandler *GetVoiceHandler() { return gpBase ? gpBase->mpVoiceHandler : nullptr; }
cLuxDialogHandler *GetDialogHandler() { return gpBase ? gpBase->mpDialogHandler : nullptr; }

bool VPlay(cLuxVoiceHandler *h, const tString & asSubject, int alSpecificLine, const tString & asCallback, int alPrio) { return h ? h->Play(asSubject, alSpecificLine, asCallback, alPrio) : bool(); }
int VGetSubjectLineNumber(cLuxVoiceHandler *h, const tString & asSubject) { return h ? h->GetSubjectLineNumber(asSubject) : int(); }
const tString & VGetSubjectSceneName(cLuxVoiceHandler *h, const tString & asSubject) { static tString sEmpty; return h ? h->GetSubjectSceneName(asSubject) : sEmpty; }
bool VSubjectExists(cLuxVoiceHandler *h, const tString & asSubject) { return h ? h->SubjectExists(asSubject) : bool(); }
void VStopAll(cLuxVoiceHandler *h) { if (h) h->StopAll(); }
void VStop(cLuxVoiceHandler *h, const tString & asScene) { if (h) h->Stop(asScene); }
void VSkipCurrentLine(cLuxVoiceHandler *h, const tString & asScene) { if (h) h->SkipCurrentLine(asScene); }
void VSkipCurrentSound(cLuxVoiceHandler *h, const tString & asScene) { if (h) h->SkipCurrentSound(asScene); }
void VAdvanceFromCurrentSound(cLuxVoiceHandler *h, const tString & asScene) { if (h) h->AdvanceFromCurrentSound(asScene); }
void VSetPaused(cLuxVoiceHandler *h, const tString & asScene, bool abX) { if (h) h->SetPaused(asScene, abX); }
void VSetPausedAll(cLuxVoiceHandler *h, bool abX) { if (h) h->SetPausedAll(abX); }
void VSetFocusScene(cLuxVoiceHandler *h, const tString & asScene) { if (h) h->SetFocusScene(asScene); }
void VFadeSceneVolumeTo(cLuxVoiceHandler *h, const tString & asScene, float afVolume, float afTime) { if (h) h->FadeSceneVolumeTo(asScene, afVolume, afTime); }
bool VCharacterIsSpeaking(cLuxVoiceHandler *h, const tString & asName) { return h ? h->CharacterIsSpeaking(asName) : bool(); }
bool VSubjectIsPlaying(cLuxVoiceHandler *h, const tString & asName) { return h ? h->SubjectIsPlaying(asName) : bool(); }
bool VSceneIsActive(cLuxVoiceHandler *h, const tString & asScene) { return h ? h->SceneIsActive(asScene) : bool(); }
bool VSceneInvolvingCharacterIsActive(cLuxVoiceHandler *h, const tString & asCharacter) { return h ? h->SceneInvolvingCharacterIsActive(asCharacter) : bool(); }
bool VAnySceneIsActive(cLuxVoiceHandler *h) { return h ? h->AnySceneIsActive() : bool(); }
void VAddCharacterSpeakingCallback(cLuxVoiceHandler *h, const tString & asCharacter, const tString & asCallback) { if (h) h->AddCharacterSpeakingCallback(asCharacter, asCallback); }
void VRemoveCharacterSpeakingCallback(cLuxVoiceHandler *h, const tString & asCharacter) { if (h) h->RemoveCharacterSpeakingCallback(asCharacter); }
bool VGetUnderwaterEffectsActive(cLuxVoiceHandler *h) { return h ? h->GetUnderwaterEffectsActive() : bool(); }
void VSetUnderwaterEffectsActive(cLuxVoiceHandler *h, bool abX) { if (h) h->SetUnderwaterEffectsActive(abX); }
void DBegin(cLuxDialogHandler *h, const tString & asName) { if (h) h->Begin(asName); }
void DEnd(cLuxDialogHandler *h, const tString & asStartBranch) { if (h) h->End(asStartBranch); }
void DSetCallbackFunc(cLuxDialogHandler *h, const tString & asFunc) { if (h) h->SetCallbackFunc(asFunc); }
void DAddBranch(cLuxDialogHandler *h, const tString & asName, const tString & asNextBranch) { if (h) h->AddBranch(asName, asNextBranch); }
void DAddBranchSubject(cLuxDialogHandler *h, const tString & asSubject, const tString & asCallback) { if (h) h->AddBranchSubject(asSubject, asCallback); }
void DAddBranchPause(cLuxDialogHandler *h, float afTime, const tString & asCallback) { if (h) h->AddBranchPause(afTime, asCallback); }
void DAddBranchEvent(cLuxDialogHandler *h, int aType, float afVar, const tString & asVar, const tString & asNewBranch, bool abOnlyCheckEndOfSubject) { if (h) h->AddBranchEvent(aType, afVar, asVar, asNewBranch, abOnlyCheckEndOfSubject); }
void DSetResponseTimeLimit(cLuxDialogHandler *h, float afTime) { if (h) h->SetResponseTimeLimit(afTime); }
void DAddResponseOption(cLuxDialogHandler *h, const tString & asEntry, const tString & asBranch, int alId, const tString & asCallback) { if (h) h->AddResponseOption(asEntry, asBranch, alId, asCallback); }
void DAddResponseCondition(cLuxDialogHandler *h, int aCondition, const tString & asVarName, int alValue) { if (h) h->AddResponseCondition(aCondition, asVarName, alValue); }
void DAddResponseEvent(cLuxDialogHandler *h, int aEvent, const tString & asVarName, int alValue) { if (h) h->AddResponseEvent(aEvent, asVarName, alValue); }
bool DCharacterIsActive(cLuxDialogHandler *h, const tString & asName) { return h ? h->CharacterIsActive(asName) : bool(); }
void DStop(cLuxDialogHandler *h, const tString & asName) { if (h) h->Stop(asName); }
void DStopAll(cLuxDialogHandler *h) { if (h) h->StopAll(); }
tString DGetCharacterScene(cLuxDialogHandler *h, const tString & asCharacterName) { return h ? h->GetCharacterScene(asCharacterName) : tString(); }
void DReturnResponseSelectChoice(cLuxDialogHandler *h, int alSelectedOption) { if (h) h->ReturnResponseSelectChoice(alSelectedOption); }
void DSetVar(cLuxDialogHandler *h, const tString & asName, int alX) { if (h) h->SetVar(asName, alX); }
void DIncVar(cLuxDialogHandler *h, const tString & asName, int alX) { if (h) h->IncVar(asName, alX); }
int DGetVar(cLuxDialogHandler *h, const tString & asName) { return h ? h->GetVar(asName) : int(); }

// No spectrum analysis in the port: fill with zeros.
void VGetSpectrum(asIScriptGeneric *g) {
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  int n = *static_cast<int *>(g->GetAddressOfArg(2));
  if (out == nullptr) return;
  out->Resize(n > 0 ? (asUINT)n : 0);
  for (asUINT i = 0; i < out->GetSize(); ++i) *static_cast<float *>(out->At(i)) = 0.0f;
}

void DGetCharactersInSubject(asIScriptGeneric *g) {
  auto *h = static_cast<cLuxDialogHandler *>(g->GetObject());
  const tString &s = **static_cast<tString **>(g->GetAddressOfArg(0));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  if (h && !IsNullObject(h)) h->GetCharactersInSubject(s, out);
}

void MapSetVoiceSource(cLuxMap *, const tString &asCharacter, const tString &asEntity, float afMinDist, float afMaxDist,
                       bool abUse3D, float afMaxListen, float afMinFreq, float afMaxFreq, unsigned int aFlag) {
  if (cLuxVoiceHandler *h = GetVoiceHandler())
    h->SetVoiceSource(asCharacter, asEntity, afMinDist, afMaxDist, abUse3D, afMaxListen, afMinFreq, afMaxFreq, (int)aFlag);
}

} // namespace

void RegisterVoiceFunctions(asIScriptEngine *) {
  RegFunc("cLuxVoiceHandler@ cLux_GetVoiceHandler()", &Gen<&GetVoiceHandler>);
  RegFunc("cLuxDialogHandler@ cLux_GetDialogHandler()", &Gen<&GetDialogHandler>);
  RegMethod("cLuxVoiceHandler", "bool Play(const tString &in asSubject, int alSpecificLine, const tString &in asCallback, int alPrio)", &GenObj<&VPlay>);
  RegMethod("cLuxVoiceHandler", "int GetSubjectLineNumber(const tString &in asSubject)", &GenObj<&VGetSubjectLineNumber>);
  RegMethod("cLuxVoiceHandler", "const tString& GetSubjectSceneName(const tString &in asSubject)", &GenObj<&VGetSubjectSceneName>);
  RegMethod("cLuxVoiceHandler", "bool SubjectExists(const tString &in asSubject)", &GenObj<&VSubjectExists>);
  RegMethod("cLuxVoiceHandler", "void StopAll()", &GenObj<&VStopAll>);
  RegMethod("cLuxVoiceHandler", "void Stop(const tString&in asScene)", &GenObj<&VStop>);
  RegMethod("cLuxVoiceHandler", "void SkipCurrentLine(const tString&in asScene)", &GenObj<&VSkipCurrentLine>);
  RegMethod("cLuxVoiceHandler", "void SkipCurrentSound(const tString&in asScene)", &GenObj<&VSkipCurrentSound>);
  RegMethod("cLuxVoiceHandler", "void AdvanceFromCurrentSound(const tString&in asScene)", &GenObj<&VAdvanceFromCurrentSound>);
  RegMethod("cLuxVoiceHandler", "void SetPaused(const tString&in asScene, bool abX)", &GenObj<&VSetPaused>);
  RegMethod("cLuxVoiceHandler", "void SetPausedAll(bool abX)", &GenObj<&VSetPausedAll>);
  RegMethod("cLuxVoiceHandler", "void SetFocusScene(const tString&in asScene)", &GenObj<&VSetFocusScene>);
  RegMethod("cLuxVoiceHandler", "void FadeSceneVolumeTo(const tString&in asScene, float afVolume, float afTime)", &GenObj<&VFadeSceneVolumeTo>);
  RegMethod("cLuxVoiceHandler", "bool CharacterIsSpeaking(const tString&in asName)", &GenObj<&VCharacterIsSpeaking>);
  RegMethod("cLuxVoiceHandler", "bool SubjectIsPlaying(const tString&in asName)", &GenObj<&VSubjectIsPlaying>);
  RegMethod("cLuxVoiceHandler", "bool SceneIsActive(const tString&in asScene)", &GenObj<&VSceneIsActive>);
  RegMethod("cLuxVoiceHandler", "bool SceneInvolvingCharacterIsActive(const tString&in asCharacter)", &GenObj<&VSceneInvolvingCharacterIsActive>);
  RegMethod("cLuxVoiceHandler", "bool AnySceneIsActive()", &GenObj<&VAnySceneIsActive>);
  RegMethod("cLuxVoiceHandler", "void AddCharacterSpeakingCallback(const tString&in asCharacter, const tString&in asCallback)", &GenObj<&VAddCharacterSpeakingCallback>);
  RegMethod("cLuxVoiceHandler", "void RemoveCharacterSpeakingCallback(const tString&in asCharacter)", &GenObj<&VRemoveCharacterSpeakingCallback>);
  RegMethod("cLuxVoiceHandler", "bool GetUnderwaterEffectsActive()", &GenObj<&VGetUnderwaterEffectsActive>);
  RegMethod("cLuxVoiceHandler", "void SetUnderwaterEffectsActive(bool abX)", &GenObj<&VSetUnderwaterEffectsActive>);
  RegMethod("cLuxVoiceHandler", "void GetSpectrumFromScene(const tString&in asScene, array<float>&out aDestArray, int alNumSamples=64)", &VGetSpectrum);
  RegMethod("cLuxVoiceHandler", "void GetSpectrumFromSpeakingCharacter(const tString&in asCharacter, array<float>&out aDestArray, int alNumSamples=64)", &VGetSpectrum);
  RegMethod("cLuxDialogHandler", "void Begin(const tString &in asName)", &GenObj<&DBegin>);
  RegMethod("cLuxDialogHandler", "void End(const tString&in asStartBranch)", &GenObj<&DEnd>);
  RegMethod("cLuxDialogHandler", "void SetCallbackFunc(const tString&in asFunc)", &GenObj<&DSetCallbackFunc>);
  RegMethod("cLuxDialogHandler", "void AddBranch(const tString&in asName, const tString&in asNextBranch)", &GenObj<&DAddBranch>);
  RegMethod("cLuxDialogHandler", "void AddBranchSubject(const tString&in asSubject, const tString&in asCallback)", &GenObj<&DAddBranchSubject>);
  RegMethod("cLuxDialogHandler", "void AddBranchPause(float afTime, const tString&in asCallback)", &GenObj<&DAddBranchPause>);
  RegMethod("cLuxDialogHandler", "void AddBranchEvent(eLuxDialogBranchEvent aType, float afVar, const tString&in asVar, const tString&in asNewBranch, bool abOnlyCheckEndOfSubject)", &GenObj<&DAddBranchEvent>);
  RegMethod("cLuxDialogHandler", "void SetResponseTimeLimit(float afTime)", &GenObj<&DSetResponseTimeLimit>);
  RegMethod("cLuxDialogHandler", "void AddResponseOption(const tString &in asEntry, const tString&in asBranch, int alId, const tString&in asCallback)", &GenObj<&DAddResponseOption>);
  RegMethod("cLuxDialogHandler", "void AddResponseCondition(eLuxDialogOptionCondition aCondition, const tString&in asVarName, int alValue)", &GenObj<&DAddResponseCondition>);
  RegMethod("cLuxDialogHandler", "void AddResponseEvent(eLuxDialogOptionEvent aEvent, const tString&in asVarName, int alValue)", &GenObj<&DAddResponseEvent>);
  RegMethod("cLuxDialogHandler", "bool CharacterIsActive(const tString&in asName)", &GenObj<&DCharacterIsActive>);
  RegMethod("cLuxDialogHandler", "void Stop(const tString &in asName)", &GenObj<&DStop>);
  RegMethod("cLuxDialogHandler", "void StopAll()", &GenObj<&DStopAll>);
  RegMethod("cLuxDialogHandler", "tString GetCharacterScene(const tString&in asCharacterName)", &GenObj<&DGetCharacterScene>);
  RegMethod("cLuxDialogHandler", "void ReturnResponseSelectChoice(int alSelectedOption)", &GenObj<&DReturnResponseSelectChoice>);
  RegMethod("cLuxDialogHandler", "void SetVar(const tString&in asName, int alX)", &GenObj<&DSetVar>);
  RegMethod("cLuxDialogHandler", "void IncVar(const tString&in asName, int alX)", &GenObj<&DIncVar>);
  RegMethod("cLuxDialogHandler", "int GetVar(const tString&in asName)", &GenObj<&DGetVar>);
  RegMethod("cLuxDialogHandler", "void GetCharactersInSubject(const tString&in asSubject, array<tString> &inout avOutCharacters)", &DGetCharactersInSubject);
  RegMethod("cLuxMap", "void SetVoiceSource(const tString &in asCharacter, const tString &in asEntityName, float afMinDistance, float afMaxDistance, bool abUse3D, float afMaxPlayerListeningRange, float afMinFreq = 22000, float afMaxFreq = 22000, uint aFrequencyFlag = 0)", &GenObj<&MapSetVoiceSource>);
}

} // namespace hpl3script
