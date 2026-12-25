// HPL3 script API: cSound_ globals and the cSoundEntry methods the HPL2
// sound handler can serve.
//
// HPL3 sound types are bits World 1, WorldClean 2, Gui 4, GuiWorld 8; the
// engine's eSoundEntryType uses the same bits, so they pass straight through.
// They must stay separate: scripts mute GuiWorld (voices) while Gui plays on.
// Event (FMOD) projects do not exist here; their preload calls are no-ops.

#include "Hpl3ScriptApi.h"
#include "impl/ScriptBind.h"

#include <string>

#include "LuxBase.h"
#include "engine/Engine.h"
#include "engine/EngineTypes.h"
#include "sound/MusicHandler.h"
#include "sound/Sound.h"
#include "sound/SoundChannel.h"
#include "sound/SoundHandler.h"
#include "sound/SoundEvent.h"
#include "engine/Interface.h"
#include "scene/SoundEntity.h"

using namespace hpl;

namespace hpl3script {

namespace {

cSoundHandler *Handler() {
  return Interface<cLuxBase>::Get() && Interface<cEngine>::Get() ? Interface<cEngine>::Get()->GetSound()->GetSoundHandler() : nullptr;
}

tFlag ToHplTypes(unsigned aTypes) { return tFlag(aTypes); }

eSoundEntryType ToHplType(int aType) { return eSoundEntryType(aType); }

// cSoundHandler::GetEntry is private; same lookup (names are stored lower case).
cSoundEntry *FindEntry(const std::string &asName) {
  cSoundHandler *h = Handler();
  if (!h) return nullptr;
  tString sLow = cString::ToLowerCase(asName);
  for (cSoundEntry *e : *h->GetEntryList())
    if (e->GetName() == sLow) return e;
  return nullptr;
}

cSoundEntry *Play(const std::string &asName, bool abLoop, float afVolume, const cVector3f &avPos, float afMin,
                  float afMax, int aType, bool abRelative, bool ab3D, int alPrio, bool abStream, bool) {
  cSoundHandler *h = Handler();
  return h ? h->Play(asName, abLoop, afVolume, avPos, afMin, afMax, ToHplType(aType), abRelative, ab3D, alPrio,
                     abStream)
           : nullptr;
}
cSoundEntry *PlayGuiStream(const std::string &asName, bool abLoop, float afVolume, const cVector3f &avPos, int aType) {
  cSoundHandler *h = Handler();
  return h ? h->PlayGuiStream(asName, abLoop, afVolume, avPos, ToHplType(aType)) : nullptr;
}
cSoundEntry *PlayGui(const std::string &asName, bool abLoop, float afVolume, const cVector3f &avPos, int aType) {
  cSoundHandler *h = Handler();
  return h ? h->PlayGui(asName, abLoop, afVolume, avPos, ToHplType(aType)) : nullptr;
}
cSoundEntry *PlaySoundEntityGui(const std::string &asName, bool abLoop, float afVolume, int aType,
                                const cVector3f &avPos) {
  cSoundHandler *h = Handler();
  iSoundEventSystem *es = Interface<iSoundEventSystem>::Get();
  if (h && es && cString::GetFileExt(asName) == "" && es->EventExists(asName))
    return h->PlayGui(asName, abLoop, afVolume, avPos, ToHplType(aType));
  return h ? h->PlaySoundEntityGui(asName, abLoop, afVolume, ToHplType(aType), avPos) : nullptr;
}
cSoundEntry *GetEntry(const std::string &asName) { return FindEntry(asName); }
void SetSilent(bool abX) { if (cSoundHandler *h = Handler()) h->SetSilent(abX); }
bool GetSilent() { cSoundHandler *h = Handler(); return h && h->GetSilent(); }
bool Stop(const std::string &asName, bool abPlayEnd) { cSoundHandler *h = Handler(); return h && h->Stop(asName, abPlayEnd); }
void StopAll(unsigned aTypes, bool) { if (cSoundHandler *h = Handler()) h->StopAll(ToHplTypes(aTypes)); }
void PauseAll(unsigned aTypes) { if (cSoundHandler *h = Handler()) h->PauseAll(ToHplTypes(aTypes)); }
void ResumeAll(unsigned aTypes) { if (cSoundHandler *h = Handler()) h->ResumeAll(ToHplTypes(aTypes)); }
void FadeOutAll(unsigned aTypes, float afSpeed, bool abDisableStop) {
  if (cSoundHandler *h = Handler()) h->FadeOutAll(ToHplTypes(aTypes), afSpeed, abDisableStop);
}
bool IsPlaying(const std::string &asName) { cSoundHandler *h = Handler(); return h && h->IsPlaying(asName); }
bool IsValid(cSoundEntry *apEntry, int alId) { cSoundHandler *h = Handler(); return h && apEntry && h->IsValid(apEntry, alId); }
int SetGlobalVolume(float afVolume, unsigned aTypes, int alId) {
  cSoundHandler *h = Handler();
  return h ? h->SetGlobalVolume(afVolume, ToHplTypes(aTypes), alId) : alId;
}
int SetGlobalSpeed(float afSpeed, unsigned aTypes, int alId) {
  cSoundHandler *h = Handler();
  return h ? h->SetGlobalSpeed(afSpeed, ToHplTypes(aTypes), alId) : alId;
}
int FadeGlobalVolume(float afDest, float afSpeed, unsigned aTypes, int alId, bool abDestroy) {
  cSoundHandler *h = Handler();
  return h ? h->FadeGlobalVolume(afDest, afSpeed, ToHplTypes(aTypes), alId, abDestroy) : alId;
}
int FadeGlobalSpeed(float afDest, float afSpeed, unsigned aTypes, int alId, bool abDestroy) {
  cSoundHandler *h = Handler();
  return h ? h->FadeGlobalSpeed(afDest, afSpeed, ToHplTypes(aTypes), alId, abDestroy) : alId;
}
float GetGlobalVolume(int aType) { cSoundHandler *h = Handler(); return h ? h->GetGlobalVolume(ToHplType(aType)) : 1.0f; }
float GetGlobalSpeed(int aType) { cSoundHandler *h = Handler(); return h ? h->GetGlobalSpeed(ToHplType(aType)) : 1.0f; }
float SettingFromId(cMultipleSettingsHandler *apSettings, int alId) {
  if (!apSettings || alId < 0) return 1.0f;
  cMultipleSettingsHandler::cGSEntry *e = apSettings->GetEntry(alId, false);
  return e ? e->GetVal() : 1.0f;
}
float GetGlobalVolumeFromId(int alId) {
  cSoundHandler *h = Handler();
  return h ? SettingFromId(h->GetGlobalVolumeSettingsHandler(), alId) : 1.0f;
}
float GetGlobalSpeedFromId(int alId) {
  cSoundHandler *h = Handler();
  return h ? SettingFromId(h->GetGlobalSpeedSettingsHandler(), alId) : 1.0f;
}
bool CheckSoundIsBlocked(const cVector3f &avPos) { cSoundHandler *h = Handler(); return h && h->CheckSoundIsBlocked(avPos); }
void PreloadProject(const std::string &asName, bool) {
  if (iSoundEventSystem *es = Interface<iSoundEventSystem>::Get()) es->PreloadProject(asName);
}
void PreloadGroup(const std::string &, bool, bool) {}

cMusicHandler *Music() { return Interface<cEngine>::Get() ? Interface<cEngine>::Get()->GetSound()->GetMusicHandler() : nullptr; }
float GetMusicVolumeMul() { cMusicHandler *m = Music(); return m ? m->GetVolumeMul() : 1.0f; }
void SetMusicVolumeMul(float afMul) { if (cMusicHandler *m = Music()) m->SetVolumeMul(afMul); }
void FadeMusicVolumeMul(float afDest, float afSpeed) { if (cMusicHandler *m = Music()) m->FadeVolumeMul(afDest, afSpeed); }

} // namespace

void RegisterSoundFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("cSoundEntry@ cSound_Play( const tString&in asName, bool abLoop, float afVolume, const cVector3f&in avPos, float afMinDist, float afMaxDist, eSoundEntryType aEntryType, bool abRelative, bool ab3D, int alPriorityModifier, bool abStream, bool abNonBlockedLoad)",
          &Gen<&Play>);
  reflection.RegFunc("cSoundEntry@ cSound_PlayGuiStream( const tString&in asFileName, bool abLoop, float afVolume, const cVector3f&in avPos, eSoundEntryType aEntryType)",
          &Gen<&PlayGuiStream>);
  reflection.RegFunc("cSoundEntry@ cSound_PlayGui(const tString&in asName, bool abLoop, float afVolume, const cVector3f&in avPos, eSoundEntryType aEntryType)",
          &Gen<&PlayGui>);
  reflection.RegFunc("cSoundEntry@ cSound_PlaySoundEntityGui(const tString&in asName, bool abLoop, float afVolume, eSoundEntryType aEntryType, const cVector3f&in avPos)",
          &Gen<&PlaySoundEntityGui>);
  reflection.RegFunc("cSoundEntry@ cSound_GetEntry(const tString&in asName)", &Gen<&GetEntry>);
  reflection.RegFunc("void cSound_SetSilent(bool abX)", &Gen<&SetSilent>);
  reflection.RegFunc("bool cSound_GetSilent()", &Gen<&GetSilent>);
  reflection.RegFunc("bool cSound_Stop(const tString&in asName, bool abPlayEnd)", &Gen<&Stop>);
  reflection.RegFunc("void cSound_StopAll(uint mTypes, bool abPlayEnd)", &Gen<&StopAll>);
  reflection.RegFunc("void cSound_PauseAll(uint mTypes)", &Gen<&PauseAll>);
  reflection.RegFunc("void cSound_ResumeAll(uint mTypes)", &Gen<&ResumeAll>);
  reflection.RegFunc("void cSound_FadeOutAll(uint mTypes, float afFadeSpeed, bool abDisableStop)", &Gen<&FadeOutAll>);
  reflection.RegFunc("bool cSound_IsPlaying(const tString&in asName)", &Gen<&IsPlaying>);
  reflection.RegFunc("bool cSound_IsValid(cSoundEntry @apEntry, int alID)", &Gen<&IsValid>);
  reflection.RegFunc("int cSound_SetGlobalVolume(float afVolume, uint mAffectedTypes, int alId)", &Gen<&SetGlobalVolume>);
  reflection.RegFunc("int cSound_SetGlobalSpeed(float afSpeed, uint mAffectedTypes, int alId)", &Gen<&SetGlobalSpeed>);
  reflection.RegFunc("int cSound_FadeGlobalVolume(float afDestVolume, float afSpeed, uint mAffectedTypes, int alId, bool abDestroyIdAtDest)",
          &Gen<&FadeGlobalVolume>);
  reflection.RegFunc("int cSound_FadeGlobalSpeed(float afDestSpeed, float afSpeed, uint mAffectedTypes, int alId, bool abDestroyIdAtDest)",
          &Gen<&FadeGlobalSpeed>);
  reflection.RegFunc("float cSound_GetGlobalVolume(eSoundEntryType aType)", &Gen<&GetGlobalVolume>);
  reflection.RegFunc("float cSound_GetGlobalSpeed(eSoundEntryType aType)", &Gen<&GetGlobalSpeed>);
  reflection.RegFunc("float cSound_GetGlobalVolumeFromId(int alId)", &Gen<&GetGlobalVolumeFromId>);
  reflection.RegFunc("float cSound_GetGlobalSpeedFromId(int alId)", &Gen<&GetGlobalSpeedFromId>);
  reflection.RegFunc("float cSound_GetMusicVolumeMul()", &Gen<&GetMusicVolumeMul>);
  reflection.RegFunc("void cSound_SetMusicVolumeMul(float afMul)", &Gen<&SetMusicVolumeMul>);
  reflection.RegFunc("void cSound_FadeMusicVolumeMul(float afDest, float afSpeed)", &Gen<&FadeMusicVolumeMul>);
  reflection.RegFunc("bool cSound_CheckSoundIsBlocked(const cVector3f&in avSoundPosition)", &Gen<&CheckSoundIsBlocked>);
  reflection.RegFunc("void cSound_PreloadProject(const tString&in asName, bool abNonBlockingLoad)", &Gen<&PreloadProject>);
  reflection.RegFunc("void cSound_PreloadGroup(const tString&in asInternalPath, bool abNonBlockingLoad, bool abSubGroups)",
          &Gen<&PreloadGroup>);
}

} // namespace hpl3script
