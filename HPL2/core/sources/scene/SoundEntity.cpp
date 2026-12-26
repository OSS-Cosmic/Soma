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

#include "scene/SoundEntity.h"
#include "system/Trace.h"
#include "engine/Interface.h"

#include <algorithm>

#include "sound/SoundHandler.h"
#include "sound/SoundChannel.h"
#include "sound/SoundEntityData.h"
#include "sound/SoundEvent.h"
#include "sound/LowLevelSound.h"
#include "sound/Sound.h"
#include "sound/SoundData.h"
#include "resources/SoundEntityManager.h"
#include "math/Math.h"

#include "engine/Engine.h"
#include "scene/Scene.h"
#include "scene/World.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"

namespace hpl {

	tSoundEntityGlobalCallbackList cSoundEntity::mlstGobalCallbacks;

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cSoundEntity::cSoundEntity(const tString& asName,cSoundEntityData *apData,
								cSoundEntityManager *apSoundEntityManager,
								cWorld *apWorld,
								cSoundHandler *apSoundHandler, bool abRemoveWhenOver, int alCreationID)
		:iEntity3D(asName)
	{
		mbRemoveWhenOver = abRemoveWhenOver;
		mlCreationID = alCreationID;

		//Log("Created sound entity '%s'\n",msName.c_str());

		mpSoundHandler = apSoundHandler;
		mpSoundEntityManager = apSoundEntityManager;
		mpWorld = apWorld;

		mpData = apData;
		mpData->PreloadSounds();

		for(int i=0; i<3; i++)
		{
			mvSoundEntries[i] = NULL;
			mvSoundEntryID[i]=-1;
		}

		mfIntervalCount = mpData->GetInterval();

		mfVolume = mpData->GetVolume();

		mfMinDistance = mpData->GetMinDistance();
		mfMaxDistance = mpData->GetMaxDistance();

		mBoundingVolume.SetSize(mfMaxDistance*2);

		mbStopped = false; //If the sound should be stopped
		mbStarted = false; //If the sound started playing-

		mbSkipStartEnd = false; //If the end and start sounds should be skipped.
		
        mbPrioRemove = false; //If the sounds was removed because too many where playing

		mbFadingOut = false; //If the sound is fading out.

		mbOutOfRange = false; //If the sound is out of range.

		mbLog = false;
		
		mfSleepCount = 0;

		mbForcePlayAsGUISound = false;

		mpSoundCallback = hplNew( cSoundEntityChannelCallback, () );
		mpSoundCallback->mpEntity = this;

		if(mpSoundHandler->GetSilent())
		{
			mbStarted = true;
			mbStopped = true;
			mfVolume =0;
			mbSkipStartEnd = true;
			mbRemoveWhenOver = true;
		}

		//if( mpData->GetName() == "scrape_wood.snt") mbLog = true;
		if(mbLog)HPL_Info("Scene", "Created %d", this);
	}
	
	cSoundEntity::~cSoundEntity()
	{
		if(mbLog)HPL_Info("Scene", "Deleting %d", this);
		if(mpEvent)
		{
			if(iSoundEventSystem *pSystem = Interface<iSoundEventSystem>::Get()) pSystem->DestroyEvent(mpEvent, false);
			mpEvent = NULL;
			hplDelete(mpSoundCallback);
			hplDelete(mpData); // owned, not from the manager
			return;
		}
		for(int i=0; i<3; i++)
		{
			if(mpSoundHandler->IsValid(mvSoundEntries[i], mvSoundEntryID[i]))
			{
				mvSoundEntries[i]->SetCallBack(NULL); //Reset callback, just in case!
				mvSoundEntries[i]->Stop();
			}
		}

		hplDelete(mpSoundCallback);

		//Do _not_ delete sound entity data files now. 
		//Just dec user count and the manager can be cleared of unused files when you want to.
		mpData->DropReference();
	}

	///////////////////////////////////////
	//DEBUG when using pooling test
	/*void cSoundEntity::Setup(const tString& asName,cSoundEntityData *apData, bool abRemoveWhenOver)
	{
		/////////////////////////////
		// Entity
		msName = asName;
		mbIsActive = true;

		mpParentNode = NULL;

		m_mtxLocalTransform = cMatrixf::Identity;
		m_mtxWorldTransform = cMatrixf::Identity;

		mbTransformUpdated = true;

		mlCount = 0;

		msSourceFile = "";

		mbApplyTransformToBV = true;
		mbUpdateBoundingVolume = true;

		mpParent = NULL;

		mlIteratorCount =-1;

		mbIsSaved = true;
		mlUniqueID = -1;

		/////////////////////////////
		// Sound ENtityh 
		mbRemoveWhenOver = abRemoveWhenOver;

		mpData = apData;
		mpData->PreloadSounds();

		for(int i=0; i<3; i++)
		{
			mvSoundEntries[i] = NULL;
			mvSoundEntryID[i]=-1;
		}

		mfIntervalCount = mpData->GetInterval();

		mfVolume = mpData->GetVolume();

		mfMinDistance = mpData->GetMinDistance();
		mfMaxDistance = mpData->GetMaxDistance();

		mBoundingVolume.SetSize(mfMaxDistance*2);

		mbStopped = false; //If the sound should be stopped
		mbStarted = false; //If the sound started playing-

		mbSkipStartEnd = false; //If the end and start sounds should be skipped.

		mbPrioRemove = false; //If the sounds was removed because too many where playing

		mbFadingOut = false; //If the sound is fading out.

		mbOutOfRange = false; //If the sound is out of range.

		mbLog = false;

		mfSleepCount = 0;

		mbForcePlayAsGUISound = false;

		mpSoundCallback->mpEntity = this;

		if(mpSoundHandler->GetSilent())
		{
			mbStarted = true;
			mbStopped = true;
			mfVolume =0;
			mbSkipStartEnd = true;
			mbRemoveWhenOver = true;
		}

		//if( mpData->GetName() == "scrape_wood.snt") mbLog = true;
		if(mbLog)Log("Created %d\n", this);
	}*/
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CALLABCK
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------

	void cSoundEntityChannelCallback::OnPriorityRelease()
	{
		if(mpEntity->mbStopped || mpEntity->mbFadingOut) return;

		mpEntity->mbPrioRemove = true;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cSoundEntry* cSoundEntity::GetSoundEntry(eSoundEntityType aType, bool abCheckEntryValidity)
	{
		if(abCheckEntryValidity && mvSoundEntries[aType])
		{
			if(mpSoundHandler->IsValid(mvSoundEntries[aType], mvSoundEntryID[aType])==false)
			{
				return NULL;
			}
		}

		return mvSoundEntries[aType];
	}

	//-----------------------------------------------------------------------
	void cSoundEntity::Play(bool abPlayStart)
	{
		if(mpSoundHandler->GetSilent())	return;
		if(mpEvent)
		{
			mbStopped = false;
			mbFadingOut = false;
			mfEventFadeVolume = mfEventFadeTarget = 1;
			mfEventFadeSpeed = 0;
			if(mpEvent->IsPlaying()==false) mpEvent->Start();
			mbEventStarted = true;
			UpdateEvent(0);
			return;
		}

		if(mbLog)HPL_Info("Scene", "Playing %d", this);
		mbStopped =false;
		mbOutOfRange = false;
		mbFadingOut = false;
		
		//Play start sound if settings allow
		if(abPlayStart && mbSkipStartEnd==false)
		{
			if(mpData->GetLoop() && mpData->HasSound(eSoundEntityType_Start))
			{
				PlaySound(eSoundEntityType_Start,false);
				mbStarted = false;
			}
		}
		
		//If start is not playing, play main sound directly.
		if(	mvSoundEntries[eSoundEntityType_Main]==NULL && 
			mvSoundEntries[eSoundEntityType_Start]==NULL && 
			(mpData->GetLoop()== false || mpData->GetInterval()==0))
		{
			PlaySound(eSoundEntityType_Main,mpData->GetLoop());
			mbStarted = true;
		}
	
	}

	//-----------------------------------------------------------------------

	void cSoundEntity::Stop(bool abPlayEnd)
	{
		if(mbStopped) return;

		mbStopped = true;
		mbOutOfRange = false;

		if(mpEvent)
		{
			mpEvent->Stop(abPlayEnd==false);
			return;
		}
		
		if(mvSoundEntries[eSoundEntityType_Main]==NULL) return;

		if(mbLog)HPL_Info("Scene", "Stopping %d", this);

		if(mpData->GetLoop())
		{
			if(abPlayEnd  && mbSkipStartEnd==false)
			{
				PlaySound(eSoundEntityType_Stop, false);
			}
			
			if(mpSoundHandler->IsValid(mvSoundEntries[eSoundEntityType_Main], mvSoundEntryID[eSoundEntityType_Main]))
			{
				mvSoundEntries[eSoundEntityType_Main]->Stop();
			}
		}
		else
		{
			if(mpSoundHandler->IsValid(mvSoundEntries[eSoundEntityType_Main], mvSoundEntryID[eSoundEntityType_Main]))
			{
				mvSoundEntries[eSoundEntityType_Main]->Stop();
			}
		}

		mvSoundEntries[eSoundEntityType_Main] = NULL;
	}
	
	//-----------------------------------------------------------------------

	void cSoundEntity::FadeIn(float afSpeed)
	{
		if(mpSoundHandler->GetSilent())	return;

        if(mbLog)HPL_Info("Scene", "Fade in %d", this);

		if(mpEvent)
		{
			// Retail 0x734dd0: a sound that is already playing fades from where it is.
			const float fStart = mbEventStarted && mbStopped==false && mpEvent->IsPlaying() ? mfEventFadeVolume : 0;
			Play(false);
			if(afSpeed > 0)
			{
				mfEventFadeVolume = fStart;
				mfEventFadeTarget = 1;
				mfEventFadeSpeed = afSpeed;
				UpdateEvent(0);
			}
			return;
		}

		Play(false);
		cSoundEntry* pEntry = GetSoundEntry(eSoundEntityType_Main, false);
		if(pEntry)
		{
			pEntry->FadeIn(1, afSpeed);
		}
	}

	//-----------------------------------------------------------------------

	
	void cSoundEntity::FadeOut(float afSpeed)
	{
		mbFadingOut = true;
	
		if(mpSoundHandler->GetSilent())	return;

		if(mbLog)HPL_Info("Scene", "Fading out %d", this);

		if(mpEvent)
		{
			if(afSpeed <= 0 || mbStopped){ Stop(false); return; }
			mfEventFadeTarget = 0;
			mfEventFadeSpeed = afSpeed;
			return;
		}

		if(mvSoundEntries[eSoundEntityType_Main]==NULL)
		{
			mbStopped = true;
			return;
		}

		cSoundEntry* pEntry = GetSoundEntry(eSoundEntityType_Main, true);
		if(pEntry)
		{
			pEntry->FadeOut(afSpeed);
		}
		else
		{
			mvSoundEntries[eSoundEntityType_Main] = NULL;
			mbStopped = true;
		}
	}

	//-----------------------------------------------------------------------


	// Retail 0x734fd0: the playing entry's multiplier; no longer a fade out.
	void cSoundEntity::FadeVolumeMul(float afDest, float afSpeed)
	{
		if(cSoundEntry *pEntry = mpEvent ? NULL : GetSoundEntry(eSoundEntityType_Main, true))
		{
			if(afSpeed > 0) pEntry->FadeVolumeMulTo(afDest, afSpeed);
			else pEntry->SetVolumeMul(afDest);
			return;
		}
		// Events read these; a .snt sound that is not playing takes them when it starts.
		mbFadingOut = false;
		mfEventFadeTarget = afDest;
		mfEventFadeSpeed = afSpeed;
		if(afSpeed <= 0) mfEventFadeVolume = afDest;
	}

	void cSoundEntity::GetFadeState(float &afMul, float &afDest, float &afSpeed)
	{
		cSoundEntry *pEntry = mpEvent ? NULL : GetSoundEntry(eSoundEntityType_Main, true);
		afMul = pEntry ? pEntry->GetVolumeMul() : mfEventFadeVolume;
		afDest = pEntry ? pEntry->GetVolumeFadeDest() : mfEventFadeTarget;
		afSpeed = pEntry ? cMath::Abs(pEntry->GetVolumeFadeSpeed()) : mfEventFadeSpeed;
	}

	void cSoundEntity::SetFadeState(float afMul, float afDest, float afSpeed)
	{
		if(cSoundEntry *pEntry = mpEvent ? NULL : GetSoundEntry(eSoundEntityType_Main, true))
		{
			pEntry->SetVolumeMul(afMul);
			if(afMul != afDest && afSpeed > 0) pEntry->FadeVolumeMulTo(afDest, afSpeed);
			return;
		}
		mfEventFadeVolume = afMul;
		mfEventFadeTarget = afDest;
		mfEventFadeSpeed = afSpeed;
	}

	bool cSoundEntity::IsOneShot()
	{
		return mpEvent ? mpEvent->IsOneShot() : mpData->GetLoop()==false;
	}

	//-----------------------------------------------------------------------

	bool cSoundEntity::IsStopped()
	{
		if(mpEvent) return mbStopped;
		if(mbStopped && mvSoundEntries[eSoundEntityType_Stop]==NULL)
		{
			return true;
		}

		return false;
	}

	bool cSoundEntity::IsFadingOut()
	{
		return mbFadingOut;
	}

	//-----------------------------------------------------------------------

	
	bool cSoundEntity::GetRemoveWhenOver()
	{
		return mbRemoveWhenOver;
	}
	
	//-----------------------------------------------------------------------

	void cSoundEntity::UpdateLogic(float afTimeStep)
	{
		if(mpSoundHandler->GetSilent())
		{
			return;
		}

		if(mpEvent)
		{
			UpdateEvent(afTimeStep);
			return;
		}

		if(mfSleepCount >0){
			mfSleepCount -= afTimeStep;
			return;
		}

		//////////////////////////////////////////////
		//If out of range check if it is inside range.
		if(mbOutOfRange && mbStopped==false)
		{
			if(CheckIsOutOfRange()==false)
			{
				if(mbLog)HPL_Info("Scene", "%d Inside range stop!", this);
				Play(false);
				mbOutOfRange = false;
			}
			else
			{
				return;
			}
		}

		
		/////////////////////////////////////////////////
		//Go through all sounds and check if they are playing, 
		//if so update their positions else remove.
		for(int i=0; i<3; i++)
		{
			if(mvSoundEntries[i])
			{
				if(mpSoundHandler->IsValid(mvSoundEntries[i], mvSoundEntryID[i])==false)
				{
					mvSoundEntries[i] = NULL;
					
					//if the sound has stopped due to priority try starting again
					if(mbPrioRemove && i == (int)eSoundEntityType_Main)
					{
						if(mbStopped==false)
						{
							mbStarted = false;
							mfSleepCount = 0.3f;
						}
					}
					//If the sound has already started, stop it.
					else if((mpData->GetInterval()==0 || mpData->GetLoop()==false) && 
							mbStarted)
					{
						mbStopped = true;
					}
				}
				else
				{
					if(mbPrioRemove)
					{
						//Might wanna do some ouput here since it is not good..
					}
					
					if(mvSoundEntries[i] && !mvSoundEntries[i]->GetChannel()->GetPositionIsRelative())
					{
						mvSoundEntries[i]->GetChannel()->SetPosition(GetWorldPosition());
					}
				}
			}
		}

		//////////////////////////////////////////////
		//Check if sound is playing, and if so update it.
		if(mbStopped==false)
		{
			/////////////////////////////////////////////////////////////////////////
			//Sound is not playing, start it and since it has not been invoked by Play 
			//no need to play start sound. Only do this if interval is 0 or non looping else it might
			//be a deliberate pause.
			if(	mvSoundEntries[eSoundEntityType_Main]==NULL && 
				mvSoundEntries[eSoundEntityType_Start]==NULL && 
				(mpData->GetLoop()== false || mpData->GetInterval()==0))
			{

				if(PlaySound(eSoundEntityType_Main, mpData->GetLoop()))
				{
					mbStarted = true;
					mbPrioRemove = false;

					RunStartCallbacks();
				}
				//If sound is not started because of priority. Sleep before trying to start it again.
				else if(mbPrioRemove)
				{
					mfSleepCount = 0.3f;
				}
				
			}

			///////////////////////////////////////////////////////////
			//Check if looping and interval is not 0.
			//then there needs to be some updating.
			if(	mpData->GetLoop() && 
				mpData->GetInterval()>0 && 
				mvSoundEntries[eSoundEntityType_Start]==NULL && 
				mvSoundEntries[eSoundEntityType_Main]==NULL)
			{
				mfIntervalCount += afTimeStep;
				
				//if the interval time has elapsed the sound might be played again.
				if(mfIntervalCount >= mpData->GetInterval())
				{
					//Check random and if rand is right play the sound.
					if(cMath::RandRectf(0,1) <= mpData->GetRandom() || 
						mpData->GetRandom()==0)
					{
						PlaySound(eSoundEntityType_Main,false);
					}
					mfIntervalCount =0;
				}
			}

			//////////////////////////////////////////////
			// If the sound is looped and out of range, stop it
			if(	mvSoundEntries[eSoundEntityType_Start]==NULL && mpData->GetLoop() && mpData->GetUse3D())
			{
				if(CheckIsOutOfRange() && !mpData->GetKeepPlayingOutOfRange())
				{
					//////////////////////
					//If fading out, then just stop the sound directly
					if(mbFadingOut)
					{
						Stop(false);
					}
					//////////////////////
					//If not fading, stop the sound and then set out of range as true. This will check if in range every update.
					else
					{
						if(mvSoundEntries[eSoundEntityType_Main])
						{
							if(mpSoundHandler->IsValid(mvSoundEntries[eSoundEntityType_Main], mvSoundEntryID[eSoundEntityType_Main]))
							{
								if(mbLog)HPL_Info("Scene", "%d Out of range stop!", this);
								mvSoundEntries[eSoundEntityType_Main]->Stop();
							}
							
							mvSoundEntries[eSoundEntityType_Main] = NULL;
						}

						mbOutOfRange = true;
					}
				}
			}
		}
	}

	//-----------------------------------------------------------------------

	void cSoundEntity::AddGlobalCallback(iSoundEntityGlobalCallback *apCallback)
	{
		mlstGobalCallbacks.push_back(apCallback);
	}

	//-----------------------------------------------------------------------

	void cSoundEntity::RemoveGlobalCallback(iSoundEntityGlobalCallback *apCallback)
	{
		tSoundEntityGlobalCallbackListIt it = mlstGobalCallbacks.begin();
		for(; it != mlstGobalCallbacks.end(); ++it)
		{
			if(apCallback == *it){
				mlstGobalCallbacks.erase(it);
				return;
			}
		}
	}
	
	//-----------------------------------------------------------------------


	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------

	bool cSoundEntity::CheckIsOutOfRange()
	{
		if(mpWorld->IsSoundEmitter()==false) return true;

		float fRange = GetListenerSqrLength();
		float fMaxRange = mfMaxDistance * mfMaxDistance;
		
		return fRange >= fMaxRange;
	}

	//-----------------------------------------------------------------------

	bool cSoundEntity::PlaySound(eSoundEntityType aType,bool abLoop)
	{
		tString sSoundName = mpData->GetRandomSoundName(aType,true); //TODO: Add a var instead of null!
		if(sSoundName == "") return false;

		bool bNotEnoughChannels = false;

		if(mbForcePlayAsGUISound)
		{
			mvSoundEntries[aType] = mpSoundHandler->Play3D(
										sSoundName, abLoop,
										mfVolume, cVector3f(0,0,1),
										100.0f, 200.0f,	//Just set something so that sound is always inside min.
										eSoundEntryType_Gui,true, mpData->GetPriority(),
										mpData->GetStream(), &bNotEnoughChannels);
		}
		else
		{
			if(mpData->GetUse3D())
			{
				mvSoundEntries[aType] = mpSoundHandler->Play3D(
										sSoundName, abLoop,
										mfVolume, GetWorldPosition(),
										mfMinDistance, mfMaxDistance,
										eSoundEntryType_World,false, mpData->GetPriority(),
										mpData->GetStream(), &bNotEnoughChannels);
			}
			else
			{
				mvSoundEntries[aType] = mpSoundHandler->Play3D(
										sSoundName, abLoop,
										mfVolume, cVector3f(0,0,1),
										100.0f, 200.0f,	//Just set something so that sound is always inside min.
										eSoundEntryType_World,true, mpData->GetPriority(),
										mpData->GetStream(), &bNotEnoughChannels);
			}
		}

		/////////////////////////////////
		// Sound entry Not created!
		if(mvSoundEntries[aType]==NULL)
		{
			// Sound entry could not be loaded
			if(bNotEnoughChannels==false)
				HPL_Error("Scene", false, "Couldn't play sound '%s' for sound entity %s",sSoundName.c_str(),msName.c_str());
			
			//If could not be loaded and main or not enough channels and non loop: Stop the entity!
			if(	(aType == eSoundEntityType_Main && bNotEnoughChannels==false) ||
				(bNotEnoughChannels && abLoop==false))
			{
				mbStopped = true;

				//Keep the sound, as a sound that is not removed when over should always be available!
				//if(bNotEnoughChannels==false)
				//	mbRemoveWhenOver = true;
			}
		
			return false;
		}
		/////////////////////////////////
		// Sound entry Successfully created
		else
		{
			//if(mbLog) Log("	-Setting up sound\n");

			mvSoundEntryID[aType] = mvSoundEntries[aType]->GetId();

			iSoundChannel *pChannel = mvSoundEntries[aType]->GetChannel();
			pChannel->SetBlockable(mpData->GetBlockable());
			pChannel->SetBlockVolumeMul(mpData->GetBlockVolumeMul());
			pChannel->SetPriorityModifier(mpData->GetPriority());

			if(aType==eSoundEntityType_Main)
			{
				mvSoundEntries[aType]->SetCallBack(mpSoundCallback);

				// Volume fade asked for before the sound played.
				if(mfEventFadeVolume != 1 || mfEventFadeTarget != 1)
				{
					const float fMul = mfEventFadeVolume, fDest = mfEventFadeTarget, fSpeed = mfEventFadeSpeed;
					mfEventFadeVolume = mfEventFadeTarget = 1;
					mfEventFadeSpeed = 0;
					mvSoundEntries[aType]->SetVolumeMul(fMul);
					if(fMul != fDest) mvSoundEntries[aType]->FadeVolumeMulTo(fDest, fSpeed);
				}
			}
		}

		return true;

		//for(int i=0; i<3; ++i) mvSoundEntries[i] = NULL;
	}

	//-----------------------------------------------------------------------

	// The world only updates active entities: an event sound has to stop with its
	// entity, and start over (as at load) when the entity is activated again.
	void cSoundEntity::SetActive(bool abActive)
	{
		if(mpEvent && abActive != IsActive())
		{
			if(abActive)
			{
				mbStopped = false;
				mbFadingOut = false;
				mbEventStarted = false;
				mfEventFadeVolume = mfEventFadeTarget = 1;
				mfEventFadeSpeed = 0;
			}
			else
			{
				mpEvent->Stop(true);
			}
		}
		iEntity3D::SetActive(abActive);
	}

	void cSoundEntity::SetupEvent(iSoundEvent *apEvent)
	{
		mpEvent = apEvent;
		mfMinDistance = apEvent->GetMinDistance();
		mfMaxDistance = apEvent->GetMaxDistance();
		mBoundingVolume.SetSize(mfMaxDistance*2);
	}

	void cSoundEntity::RunStartCallbacks()
	{
		for(size_t i=0; i<mlstGobalCallbacks.size(); ++i) mlstGobalCallbacks[i]->OnStart(this);
	}

	//-----------------------------------------------------------------------

	void cSoundEntity::SetParam(const tString& asName, float afValue)
	{
		if(mpEvent==NULL) return;
		m_mapParams[asName] = afValue;
		mpEvent->SetParam(asName, afValue);
	}

	void cSoundEntity::SetParam(int alIdx, float afValue)
	{
		tString sName = mpEvent ? mpEvent->GetParamName(alIdx) : tString();
		if(sName != "") SetParam(sName, afValue);
	}

	float cSoundEntity::GetParam(const tString& asName) const
	{
		auto it = m_mapParams.find(asName);
		return it == m_mapParams.end() ? 0.0f : it->second;
	}

	float cSoundEntity::GetParam(int alIdx) const
	{
		return mpEvent ? GetParam(mpEvent->GetParamName(alIdx)) : 0.0f;
	}

	//-----------------------------------------------------------------------

	void cSoundEntity::UpdateEvent(float afTimeStep)
	{
		if(mfEventFadeVolume != mfEventFadeTarget)
		{
			float fStep = mfEventFadeSpeed * afTimeStep;
			if(mfEventFadeVolume < mfEventFadeTarget) mfEventFadeVolume = std::min(mfEventFadeVolume + fStep, mfEventFadeTarget);
			else mfEventFadeVolume = std::max(mfEventFadeVolume - fStep, mfEventFadeTarget);

			if(mbFadingOut && mfEventFadeVolume <= 0){ Stop(false); return; }
		}

		if(mbStopped) return;

		// Entities start playing on their own, like .snt entities do in UpdateLogic.
		if(mbEventStarted==false)
		{
			// Position first: the start callbacks and the first mixed block use it.
			if(mpEvent->Is3D() && mbForcePlayAsGUISound==false) mpEvent->SetPosition(GetWorldPosition());
			mpEvent->Start();
			mbEventStarted = true;
			if(mpEvent->IsPlaying()) RunStartCallbacks();
		}
		else if(mpEvent->IsPlaying()==false)
		{
			// One shot over (or the instance was stolen).
			mbStopped = true;
			return;
		}

		if(mpEvent->Is3D() && mbForcePlayAsGUISound==false) mpEvent->SetPosition(GetWorldPosition());
		mpEvent->SetVolume(mfVolume * mfEventFadeVolume);
	}

	//-----------------------------------------------------------------------

	float cSoundEntity::GetListenerSqrLength()
	{
		cVector3f vListenerPos = mpWorld->GetSound()->GetLowLevel()->GetListenerPosition();
		return cMath::Vector3DistSqr(vListenerPos,GetWorldPosition());
	}

	//-----------------------------------------------------------------------

}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

void cSoundEntity::Reflect(IReflection& context) {
  auto binding = context.Class<cSoundEntity>("cSoundEntity");
  binding.Adapter<[](cSoundEntity* p) { return script::tID::FromAddress(p); }>("tID GetID()");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cSoundEntity::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cSoundEntity::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cSoundEntity* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cSoundEntity::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cSoundEntity::HasParent>("bool HasParent()");
  binding.Method<&cSoundEntity::IsActive>("bool IsActive() const");
  binding.Method<&cSoundEntity::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cSoundEntity::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cSoundEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cSoundEntity::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cSoundEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cSoundEntity::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cSoundEntity* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cSoundEntity::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cSoundEntity* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cSoundEntity::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cSoundEntity::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cSoundEntity::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cSoundEntity::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cSoundEntity::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cSoundEntity::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Adapter<[](cSoundEntity* self) -> void { self->Play(); }>("void Play()");
  binding.Method<&cSoundEntity::Stop>("void Stop(bool abPlayEndSound)");
  binding.Method<&cSoundEntity::FadeIn>("void FadeIn(float afSpeed)");
  binding.Method<&cSoundEntity::FadeOut>("void FadeOut(float afSpeed)");
  binding.Method<&cSoundEntity::FadeVolumeMul>("void FadeVolumeMul(float afDest, float afSpeed)");
  binding.Method<&cSoundEntity::IsOneShot>("bool IsOneShot()");
  binding.Method<&cSoundEntity::IsStopped>("bool IsStopped()");
  binding.Method<&cSoundEntity::IsFadingOut>("bool IsFadingOut()");
  binding.Method<&cSoundEntity::GetRemoveWhenOver>("bool GetRemoveWhenOver()");
  binding.Method<&cSoundEntity::SetVolume>("void SetVolume(float afX)");
  binding.Method<&cSoundEntity::GetVolume>("float GetVolume()");
  binding.Method<&cSoundEntity::GetMinDistance>("float GetMinDistance()");
  binding.Method<&cSoundEntity::GetMaxDistance>("float GetMaxDistance()");
  binding.Method<&cSoundEntity::GetCreationID>("int GetCreationID()");
  binding.Adapter<[](cSoundEntity* self, const tString& name, float value) { self->SetParam(name, value); }>("void SetParam(const tString&in asName, float afValue)");
  binding.Adapter<[](cSoundEntity* self, int idx, float value) { self->SetParam(idx, value); }>("void SetParam(int alIdx, float afValue)");
  binding.Adapter<[](cSoundEntity* self, const tString& name) { return self->GetParam(name); }>("float GetParam(const tString&in asName)");
  binding.Adapter<[](cSoundEntity* self, int idx) { return self->GetParam(idx); }>("float GetParam(int alIdx)");
  // Overload HPL2 lacks.
  binding.Adapter<[](cSoundEntity* self, float speed, float targetVolume) {
    self->SetVolume(targetVolume);
    self->FadeIn(speed);
  }>("void FadeIn(float afSpeed, float afTargetVol)");
  binding.Adapter<[](cSoundEntity*, bool) {}>("void SetScriptableIsSaved(bool abX)");
}

void cSoundEntityIterator::Reflect(IReflection& context) {
  auto binding = context.Class<cSoundEntityIterator>("cSoundEntityIterator", asOBJ_REF);
  binding.Behaviour(asBEHAVE_ADDREF, "void f()", &script::GenObj<+[](cSoundEntityIterator* it) { it->AddRef(); }>);
  binding.Behaviour(asBEHAVE_RELEASE, "void f()", &script::GenObj<+[](cSoundEntityIterator* it) { it->Release(); }>);
  binding.Method<&cSoundEntityIterator::HasNext>("bool HasNext()");
  binding.Method<&cSoundEntityIterator::Next>("cSoundEntity@ Next()");
  binding.Method<&cSoundEntityIterator::PeekNext>("cSoundEntity@ PeekNext()");
}

} // namespace hpl
