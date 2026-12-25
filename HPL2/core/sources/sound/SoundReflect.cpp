#include "engine/Interface.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "sound/Sound.h"
#include "sound/SoundChannel.h"
#include "sound/SoundEvent.h"
#include "sound/SoundHandler.h"

namespace hpl {

namespace {
// Scripts keep entries after the sound handler has destroyed them.
bool IsValidEntry(cSoundEntry* e) {
  cEngine* engine = Interface<cEngine>::Get();
  cSoundHandler* handler = engine ? engine->GetSound()->GetSoundHandler() : nullptr;
  return handler && handler->IsValid(e, e->GetId());
}
iSoundChannel* ValidChannel(cSoundEntry* e) { return IsValidEntry(e) ? e->GetChannel() : nullptr; }
} // namespace

void cSoundEntry::Reflect(IReflection& context) {
  auto binding = context.Class<cSoundEntry>("cSoundEntry");
  binding.Method<&cSoundEntry::GetName>("const tString& GetName()");
  binding.Method<&cSoundEntry::GetId>("int GetId()");
  binding.Method<&cSoundEntry::IsFirstTime>("bool IsFirstTime()");
  binding.Method<&cSoundEntry::SetPaused>("void SetPaused(bool abX)");
  binding.Adapter<[](cSoundEntry* e) { return IsValidEntry(e) ? e->GetVolumeMul() : 0.0f; }>("float GetVolumeMul()");
  binding.Adapter<[](cSoundEntry* e) { return IsValidEntry(e) ? e->GetSpeedMul() : 0.0f; }>("float GetSpeedMul()");
  binding.Adapter<[](cSoundEntry* e, const tString& name, float x) { if (auto* c = ValidChannel(e)) c->SetParam(name, x); }>("void SetParam(const tString &in asName, float afValue)");
  binding.Adapter<[](cSoundEntry* e, int idx, float x) {
    auto* c = ValidChannel(e);
    const tString name = c ? c->GetParamName(idx) : tString();
    if (name != "") c->SetParam(name, x);
  }>("void SetParam(int alIdx, float afValue)");
  binding.Method<&cSoundEntry::SetVolumeMul>("void SetVolumeMul(float afMul)");
  binding.Method<&cSoundEntry::SetSpeedMul>("void SetSpeedMul(float afMul)");
  binding.Method<&cSoundEntry::FadeVolumeMulTo>("void FadeVolumeMulTo(float afDestMul, float afSpeed)");
  binding.Method<&cSoundEntry::FadeSpeedMulTo>("void FadeSpeedMulTo(float afDestMul, float afSpeed)");
  binding.Method<&cSoundEntry::FadeOut>("void FadeOut(float afSpeed)");
  binding.Method<&cSoundEntry::FadeIn>("void FadeIn(float afVolumeMul, float afSpeed)");
  binding.Method<&cSoundEntry::SetStopDisabled>("void SetStopDisabled(bool abX)");
  binding.Method<&cSoundEntry::GetStopDisabled>("bool GetStopDisabled()");
  binding.Adapter<[](cSoundEntry* e, bool playEnd) { if (IsValidEntry(e)) e->Stop(playEnd); }>("void Stop(bool abPlayEnd)");
  binding.Adapter<[](cSoundEntry* e) { auto* c = ValidChannel(e); return c && c->IsPlaying(); }>("bool IsPlaying()");
  binding.Adapter<[](cSoundEntry* e, float x) { if (IsValidEntry(e)) e->SetDefaultVolume(x); }>("void SetVolume(float afX)");
  binding.Adapter<[](cSoundEntry* e, float x) { if (IsValidEntry(e)) e->SetDefaultSpeed(x); }>("void SetSpeed(float afX)");
  binding.Adapter<[](cSoundEntry* e) { auto* c = ValidChannel(e); return c ? (float)c->GetElapsedTime() : 0.0f; }>("float GetElapsedTime()");
  binding.Adapter<[](cSoundEntry* e) { auto* c = ValidChannel(e); return c ? (float)c->GetTotalTime() : 0.0f; }>("float GetTotalTime()");
  binding.Adapter<[](cSoundEntry* e, const cVector3f& pos) { if (auto* c = ValidChannel(e)) c->SetPosition(pos); }>("void SetPosition(const cVector3f&in avPosition)");
}

void iSoundChannel::Reflect(IReflection& context) {
  auto binding = context.Class<iSoundChannel>("iSoundChannel");
  binding.Method<&iSoundChannel::Play>("void Play()");
  binding.Method<&iSoundChannel::Stop>("void Stop()");
  binding.Method<&iSoundChannel::SetPaused>("void SetPaused(bool abX)");
  binding.Method<&iSoundChannel::SetSpeed>("void SetSpeed(float afSpeed)");
  binding.Method<&iSoundChannel::SetVolume>("void SetVolume(float afVolume)");
  binding.Method<&iSoundChannel::SetPan>("void SetPan(float afPan)");
  binding.Method<&iSoundChannel::SetPriority>("void SetPriority(int alX)");
  binding.Method<&iSoundChannel::GetPriority>("int GetPriority()");
  binding.Method<&iSoundChannel::SetPosition>("void SetPosition(const cVector3f &in avPos)");
  binding.Method<&iSoundChannel::SetVelocity>("void SetVelocity(const cVector3f &in avVel)");
  binding.Method<&iSoundChannel::GetPosition>("const cVector3f& GetPosition()");
  binding.Method<&iSoundChannel::GetVelocity>("const cVector3f& GetVelocity()");
  binding.Method<&iSoundChannel::SetMinDistance>("void SetMinDistance(float fMin)");
  binding.Method<&iSoundChannel::SetMaxDistance>("void SetMaxDistance(float fMax)");
  binding.Method<&iSoundChannel::IsPlaying>("bool IsPlaying()");
  binding.Adapter<[](iSoundChannel* self) -> float { return self->GetElapsedTime(); }>("float GetElapsedTime()");
  binding.Adapter<[](iSoundChannel* self) -> float { return self->GetTotalTime(); }>("float GetTotalTime()");
  binding.Adapter<[](iSoundChannel* self, float a0) -> void { self->SetElapsedTime(a0); }>("void SetElapsedTime(float afTime)");
  binding.Method<&iSoundChannel::GetPaused>("bool GetPaused()");
  binding.Method<&iSoundChannel::GetSpeed>("float GetSpeed()");
  binding.Method<&iSoundChannel::GetVolume>("float GetVolume()");
  binding.Method<&iSoundChannel::GetPan>("float GetPan()");
  binding.Method<&iSoundChannel::GetMinDistance>("float GetMinDistance()");
  binding.Method<&iSoundChannel::GetMaxDistance>("float GetMaxDistance()");
  binding.Method<&iSoundChannel::GetData>("iSoundData@ GetData()");
}

void iSoundEvent::Reflect(IReflection& context) {
  auto binding = context.Class<iSoundEvent>("iSoundEvent");
  binding.Method<&iSoundEvent::GetName>("const tString& GetName()");
  binding.Method<&iSoundEvent::Start>("void Start()");
  binding.Method<&iSoundEvent::Stop>("void Stop(bool abPlayEnd)");
  binding.Method<&iSoundEvent::IsPlaying>("bool IsPlaying()");
  binding.Method<&iSoundEvent::SetPaused>("void SetPaused(bool abX)");
  binding.Method<&iSoundEvent::SetVolume>("void SetVolume(float afVolume)");
  binding.Method<&iSoundEvent::SetPosition>("void SetPosition(const cVector3f &in avPos)");
  binding.Method<&iSoundEvent::Is3D>("bool Is3D()");
  binding.Method<&iSoundEvent::IsOneShot>("bool IsOneShot()");
  binding.Method<&iSoundEvent::SetParam>("void SetParam(const tString&in asName, float afValue)");
  binding.Method<&iSoundEvent::GetMinDistance>("float GetMinDistance()");
  binding.Method<&iSoundEvent::GetMaxDistance>("float GetMaxDistance()");
}

void ReflectSound(IReflection& context) {
  cSoundEntry::Reflect(context);
  iSoundChannel::Reflect(context);
  iSoundEvent::Reflect(context);
}

} // namespace hpl
