/*
 * Event based sound (HPL3 / SOMA). SOMA's sounds are FMOD Designer events
 * named "<project>/<group>/.../<event>" instead of .snt sound entity files.
 * The engine only knows this interface; the game installs a backend (the
 * FMOD Ex event runtime shipped with the game) by registering it with
 * Interface<iSoundEventSystem>. Get() is NULL when no backend is installed.
 * cWorld::CreateSoundEntity falls back to an event when no .snt exists.
 */

#ifndef HPL_SOUND_EVENT_H
#define HPL_SOUND_EVENT_H

#include "math/MathTypes.h"
#include "system/SystemTypes.h"

#include <vector>

namespace hpl {
  class IReflection;

	class iSoundEvent
	{
	public:
		static void Reflect(hpl::IReflection& context);
		virtual ~iSoundEvent(){}

		virtual void Start()=0;
		virtual void Stop(bool abImmediate)=0;
		/** True while starting/playing. False once stopped, finished or stolen. */
		virtual bool IsPlaying()=0;
		virtual bool IsOneShot()=0;
		virtual bool Is3D()=0;

		virtual void SetPosition(const cVector3f& avPos)=0;
		/** Volume before global (entry type) and master volume. */
		virtual void SetVolume(float afVolume)=0;
		/** False when the owner already multiplies in the entry type's global volume (default true). */
		virtual void SetGlobalVolumeUsed(bool abX)=0;
		virtual void SetPaused(bool abX)=0;
		/** Playback speed, 1 is normal. */
		virtual void SetSpeed(float afSpeed)=0;
		/** eSoundEntryType the event was made as; its volume and reverb follow that. */
		virtual int GetType()=0;
		virtual void SetParam(const tString& asName, float afValue)=0;
		/** Name of the event's parameter at an index, "" when there is none. */
		virtual tString GetParamName(int alIdx)=0;

		virtual float GetMinDistance()=0;
		virtual float GetMaxDistance()=0;
		virtual const tString& GetName()=0;
		/** See iSoundChannel::GetAverageSpectrum. */
		virtual void GetAverageSpectrum(std::vector<float>& avOut, int alBands){ avOut.assign(alBands > 0 ? alBands : 0, 0.0f); }
	};

	class iSoundEventSystem
	{
	public:
		virtual ~iSoundEventSystem(){}

		/** A new event instance, or NULL when no event has this name. abGui: 2D, gui volume. */
		virtual iSoundEvent* CreateEvent(const tString& asName, bool abGui)=0;
		/** Delete an event created with CreateEvent (stops it unless abKeepPlaying). */
		virtual void DestroyEvent(iSoundEvent* apEvent, bool abKeepPlaying)=0;
		virtual bool EventExists(const tString& asName)=0;
		virtual void PreloadProject(const tString& asName)=0;
		/** Fire and forget, e.g. cSound_PlayGui. */
		virtual bool PlayOneShot(const tString& asName, float afVolume, bool abGui, const cVector3f& avPos)=0;
		virtual void StopAll()=0;
		/** Pauses every playing event. Gui events started after this still play (menus). */
		virtual void SetGamePaused(bool abX)=0;
	};
}

#endif // HPL_SOUND_EVENT_H
