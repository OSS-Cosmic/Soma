#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"
#include "sound/SoundChannel.h"
#include "sound/SoundEvent.h"
#include "sound/SoundHandler.h"

namespace hpl {

void cSoundEntry::Reflect(ReflectContext& context) {
  auto binding = context.Class<cSoundEntry>("cSoundEntry");
  binding.Method<&cSoundEntry::GetName>("const tString& GetName()");
  binding.Method<&cSoundEntry::GetId>("int GetId()");
  binding.Method<&cSoundEntry::IsFirstTime>("bool IsFirstTime()");
  binding.Method<&cSoundEntry::SetPaused>("void SetPaused(bool abX)");
  binding.Method<&cSoundEntry::SetVolumeMul>("void SetVolumeMul(float afMul)");
  binding.Method<&cSoundEntry::SetSpeedMul>("void SetSpeedMul(float afMul)");
  binding.Method<&cSoundEntry::FadeVolumeMulTo>("void FadeVolumeMulTo(float afDestMul, float afSpeed)");
  binding.Method<&cSoundEntry::FadeSpeedMulTo>("void FadeSpeedMulTo(float afDestMul, float afSpeed)");
  binding.Method<&cSoundEntry::FadeOut>("void FadeOut(float afSpeed)");
  binding.Method<&cSoundEntry::FadeIn>("void FadeIn(float afVolumeMul, float afSpeed)");
  binding.Method<&cSoundEntry::SetStopDisabled>("void SetStopDisabled(bool abX)");
  binding.Method<&cSoundEntry::GetStopDisabled>("bool GetStopDisabled()");
}

void iSoundChannel::Reflect(ReflectContext& context) {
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

void iSoundEvent::Reflect(ReflectContext& context) {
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

void ReflectSound(ReflectContext& context) {
  cSoundEntry::Reflect(context);
  iSoundChannel::Reflect(context);
  iSoundEvent::Reflect(context);
}

} // namespace hpl
