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

#ifndef HPL_SOUND_CHANNEL_H
#define HPL_SOUND_CHANNEL_H

#include <vector>
#include "math/MathTypes.h"


namespace hpl {
  class IReflection;

	class iSoundData;
	class cSoundManager;
	
	//--------------------------------------------

	class iSoundChannel
	{
	public:
		static void Reflect(hpl::IReflection& context);
		iSoundChannel(iSoundData* apData,cSoundManager* apSoundManger);
		virtual ~iSoundChannel();

		virtual void Play()=0;
		virtual void Stop()=0;
		/** Stop, but let the sound play its ending if it has one (sound events). */
		virtual void StopWithEnd(){ Stop(); }
		/** Parameter of a sound event; sound files have none. */
		virtual void SetParam(const tString& asName, float afValue){}
		virtual tString GetParamName(int alIdx){ return tString();}
		
		virtual void SetPaused(bool abX)=0;
		virtual void SetSpeed(float afSpeed)=0;
		virtual void SetVolume (float afVolume)=0; 
		virtual void SetLooping (bool abLoop)=0;
		virtual void SetPan (float afPan)=0;
		virtual void Set3D(bool ab3D)=0;

		/** The type whose global volume applies; a sound event has its own. */
		virtual int GetVolumeType(int alEntryType){ return alEntryType; }

		virtual void SetPriority(int alX)=0;
		virtual int GetPriority()=0;

		void SetPriorityModifier(int alX){ 
			mlPriorityModifier = alX;
			SetPriority(GetPriority());
		}
		int GetPriorityModifier(){ return mlPriorityModifier;}

		virtual void SetPositionIsRelative(bool abRelative)=0;
		virtual void SetPosition(const cVector3f &avPos)=0;
		void SetRelPosition(const cVector3f &avPos){ mvRelPosition = avPos;}

		virtual void SetVelocity(const cVector3f &avVel)=0;
		
		virtual void SetMinDistance(float fMin)=0;
		virtual void SetMaxDistance(float fMax)=0;

		virtual bool IsPlaying()=0;
		virtual bool IsBufferUnderrun()=0;
		virtual double GetElapsedTime()=0;
		virtual double GetTotalTime()=0;
		virtual void SetElapsedTime(double afTime)=0;

		bool GetPaused(){return mbPaused;}
		float GetSpeed(){return mfSpeed;}
		float GetVolume (){return mfVolume;} 
		bool GetLooping (){return mbLooping;}
		float GetPan (){return mfPan;}
		bool Get3D (){return mb3D;}

		bool GetStopUsed(){ return mbStopUsed;}

		bool GetBlockable(){ return mbBlockable;}
		void SetBlockable(bool abX){ mbBlockable = abX;}
		void SetBlockVolumeMul(float afX){ mfBlockVolumeMul = afX;}
		float GetBlockVolumeMul(){ return mfBlockVolumeMul;}

		bool GetPositionIsRelative(){return mbPositionRelative;}
		
		const cVector3f& GetRelPosition(){ return mvRelPosition;}
		const cVector3f& GetPosition(){ return mvPosition;}
		const cVector3f& GetVelocity (){ return mvVelocity;}
		
		float GetMinDistance(){ return mfMinDistance;} 
		float GetMaxDistance(){ return mfMaxDistance;} 

		/** NULL for a sound event. */
		iSoundData* GetData(){return mpData;}

		//virtual void SetFiltering ( iFilter* apFilter, int alFlags ) = 0;
		virtual void SetAffectedByEnv ( bool abAffected )  { mbAffectedByEnv = abAffected; }
		virtual void SetFiltering ( bool abEnabled, int alFlags ) = 0;
		virtual void SetFilterGain(float afGain) =0;
		virtual void SetFilterGainHF(float afGainHF)=0;

		/** Low and high pass in Hz, 0 is off. For streams. */
		virtual void SetCutoffs(float afLowPass, float afHighPass){}
		/** How loud the global reverb is for this sound: 0 none, 1 as the reverb is set, 0.1 less is 5 dB down. */
		virtual void SetReverbAmount(float afAmount){}
		/** Angle in radians a 3D sound comes from. */
		virtual void SetSpeakerSpread(float afAngle){}
		/** Tells a 3D sound how far away the listener is now. */
		virtual void SetListenerDistance(float afDist){}
		/** Loudness of alBands frequency bands of what is heard now, 0 to 1 (see cSoundSpectrum). Zeros if it can't be measured: only streams can. */
		virtual void GetAverageSpectrum(std::vector<float>& avOut, int alBands){ avOut.assign(alBands > 0 ? alBands : 0, 0.0f); }
		
	protected:
		void DestroyData();

		iSoundData* mpData;
		cSoundManager* mpSoundManger;

		bool mbLooping;
		bool mbPaused;
		bool mbPositionRelative;
		bool mb3D;

		float mfSpeed;
		float mfVolume;
		float mfPan;
		float mfMaxDistance;
		float mfMinDistance;

		cVector3f mvVelocity;
		cVector3f mvPosition;
		cVector3f mvRelPosition;

		bool mbBlockable;
		float mfBlockVolumeMul;

		bool mbAffectedByEnv;
        

		int mlPriority;
		int mlPriorityModifier;

		bool mbStopUsed;
	};

	typedef std::vector<iSoundChannel*> tSoundChannelList;
	typedef tSoundChannelList::iterator tSoundChannelListIt;
};
#endif // HPL_SOUND_CHANNEL_H
