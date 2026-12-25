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

#ifndef HPL_SOUND_ENTITY_H
#define HPL_SOUND_ENTITY_H

#include "scene/Entity3D.h"
#include "sound/SoundTypes.h"
#include <map>

namespace hpl {
  class IReflection;

	class cSoundHandler;
	class cSoundEntityData;
	class cSoundEntityManager;
	class cWorld;
	class cSoundEntry;
	class iSoundEvent;

	class cSoundEntity;

	class cSoundEntityChannelCallback : public iSoundEntryCallback
	{
	public:
		void OnPriorityRelease();

		cSoundEntity *mpEntity;
	};

	//------------------------------------------

	class iSoundEntityGlobalCallback
	{
	public:
		virtual void OnStart(cSoundEntity *apSoundEntity)=0;
	};

	typedef std::vector<iSoundEntityGlobalCallback*> tSoundEntityGlobalCallbackList;
	typedef tSoundEntityGlobalCallbackList::iterator tSoundEntityGlobalCallbackListIt;

	//------------------------------------------

	class cSoundEntity : public iEntity3D
	{
	friend class cSoundEntityChannelCallback;
	public:
		static void Reflect(hpl::IReflection& context);
		cSoundEntity(const tString& asName,cSoundEntityData *apData,
						cSoundEntityManager *apSoundEntityManager,
						cWorld *apWorld,
						cSoundHandler *apSoundHandler, bool abRemoveWhenOver, int alCreationID);
		~cSoundEntity();

		//void Setup(const tString& asName,cSoundEntityData *apData, bool abRemoveWhenOver, alCreationID);

		void Play(bool abPlayStart=true);
		void Stop(bool abPlayEnd=true);

		void SetActive(bool abActive) override;

		void FadeIn(float afSpeed);
		void FadeOut(float afSpeed);
		/** Fades the multiplier FadeIn/FadeOut use, without stopping at 0. A speed of 0 sets it at once. */
		void FadeVolumeMul(float afDest, float afSpeed);

		/** Current multiplier, its goal and speed (for save files). */
		void GetFadeState(float &afMul, float &afDest, float &afSpeed);
		void SetFadeState(float afMul, float afDest, float afSpeed);

		bool IsOneShot();

        bool IsStopped();
		bool IsFadingOut();
		bool GetRemoveWhenOver();

		void SetVolume(float afX){ mfVolume = afX;}
		float GetVolume(){ return mfVolume;}

		float GetMinDistance(){ return mfMinDistance;}
		float GetMaxDistance(){ return mfMaxDistance;}
		void SetMinDistance(float afX){ mfMinDistance = afX;}
		void SetMaxDistance(float afX){ mfMaxDistance = afX;}

		void SetForcePlayAsGUISound(bool abX){ mbForcePlayAsGUISound = abX;}
		bool GetForcePlayAsGUISound(){ return mbForcePlayAsGUISound;}
		
		/**
		 * Gets the sound entry. return can be NULL whether validity is checked or not, best is to ALWAYS check validity, unless the entry has been validated in same code block.
		 */
		cSoundEntry* GetSoundEntry(eSoundEntityType aType, bool abCheckEntryValidity);

        //Entity implementation
		void UpdateLogic(float afTimeStep);

		tString GetEntityType(){ return "SoundEntity";}

		cSoundEntityData* GetData(){ return mpData;}

		/** Set when the entity plays an event (SOMA FMOD event) instead of .snt sounds. */
		iSoundEvent* GetEvent(){ return mpEvent;}
		/** Takes ownership of apEvent; apData is an empty data owned by the entity. */
		void SetupEvent(iSoundEvent *apEvent);

		int GetCreationID(){ return mlCreationID; }

		/** Event parameters (HPL3). Ignored for .snt sounds; unset parameters are 0. */
		void SetParam(const tString& asName, float afValue);
		void SetParam(int alIdx, float afValue);
		float GetParam(const tString& asName) const;
		float GetParam(int alIdx) const;

		static void AddGlobalCallback(iSoundEntityGlobalCallback *apCallback);
		static void RemoveGlobalCallback(iSoundEntityGlobalCallback *apCallback);


	private:
		bool CheckIsOutOfRange();

		bool PlaySound(eSoundEntityType aType,bool abLoop);

		float GetListenerSqrLength();
		void UpdateEvent(float afTimeStep);
		void RunStartCallbacks();

		iSoundEvent *mpEvent = NULL;
		float mfEventFadeVolume = 1;  // fade multiplier
		float mfEventFadeTarget = 1;
		float mfEventFadeSpeed = 0;
		bool mbEventStarted = false;
		std::map<tString, float> m_mapParams;

		cSoundEntityManager *mpSoundEntityManager;
		cSoundHandler *mpSoundHandler;
		cSoundEntityData *mpData;
		cWorld *mpWorld;

		cSoundEntry *mvSoundEntries[3];
		int mvSoundEntryID[3];

		int mlCreationID;

		bool mbForcePlayAsGUISound;

		float mfMinDistance;
		float mfMaxDistance;
		
		bool mbStopped;
		bool mbRemoveWhenOver;

		bool mbOutOfRange;

		float mfIntervalCount;

		cSoundEntityChannelCallback *mpSoundCallback;

		bool mbStarted;

		bool mbFadingOut;

		bool mbLog;
	
		float mfVolume;

		bool mbPrioRemove;

		bool mbSkipStartEnd;

		float mfSleepCount;

		static tSoundEntityGlobalCallbackList mlstGobalCallbacks;
	};

	//------------------------------------------

	/** Script iterator over a copy of the world's sound list. */
	class cSoundEntityIterator
	{
	public:
		static void Reflect(hpl::IReflection& context);
		template<class tList> explicit cSoundEntityIterator(const tList& alstSounds) : mvSounds(alstSounds.begin(), alstSounds.end()) {}
		void AddRef(){ ++mlRefs;}
		void Release(){ if(--mlRefs == 0) hplDelete(this);}
		bool HasNext() const { return mlIndex < mvSounds.size();}
		cSoundEntity* Next(){ return HasNext() ? mvSounds[mlIndex++] : NULL;}
		cSoundEntity* PeekNext(){ return HasNext() ? mvSounds[mlIndex] : NULL;}
	private:
		std::vector<cSoundEntity*> mvSounds;
		size_t mlIndex = 0;
		int mlRefs = 1;
	};

};
#endif // HPL_SOUND_ENTITY_H
