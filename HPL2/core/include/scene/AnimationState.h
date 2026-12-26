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

#ifndef HPL_ANIMATION_STATE_H
#define HPL_ANIMATION_STATE_H

#include "math/MathTypes.h"
#include "system/SystemTypes.h"
#include "graphics/GraphicsTypes.h"

#include "engine/SaveGame.h"

namespace hpl {
  class IReflection;

	class cAnimation;
	class cAnimationManager;

	//---------------------------------------------
	
	class cAnimationEvent
	{
	public:
		float mfTime;
		eAnimationEventType mType;
		tString msValue;
		tString msDestSocket; // What the sound or particle system follows, "" for the skeleton root
	};

	//---------------------------------------------

	class cAnimationTransition
	{
	public:
		cAnimationTransition(){}
		cAnimationTransition(int alAnimId, int alPreviousAnimId, float afMinTime, float afMaxTime) :
		mlPreviousAnimId(alPreviousAnimId), mlAnimId(alAnimId), mfMinTime(afMinTime), mfMaxTime(afMaxTime){}

		int mlPreviousAnimId;	//-1= default! The animation that is played before, for this to be used.
		int mlAnimId; //The transitional animation.
		float mfMinTime;
		float mfMaxTime;
	};

	//---------------------------------------------

	class cAnimationState
	{
	public:
		static void Reflect(hpl::IReflection& context);
		cAnimationState(cAnimation* apAnimation,const tString &asName,
						cAnimationManager *apAnimationManager);
		~cAnimationState();

        const tString& GetName(){ return msName;}

		void Update(float afTimeStep);

		bool DataIsInMeshFile(){return mpAnimationManager==NULL;}

		bool IsFading();
		bool IsFadingOut(){ return mfFadeStep<0;}

		/**
		 * If the animation has reached the end.
		 */
		bool IsOver();

		/** With no fade time the state is fully faded at once. */
		void FadeIn(float afTime);
		void FadeOut(float afTime);

		/**
		 * Fades the playback speed (not the weight) to 1 or 0, used to
		 * pause/resume an animation smoothly.
		 */
		void FadeInSpeed(float afTime);
		void FadeOutSpeed(float afTime);

		void SetLength(float afLength);
		float GetLength();

		void SetWeight(float afWeight);
		float GetWeight();

        void SetSpeed(float afSpeed);
		float GetSpeed();

		void SetBaseSpeed(float afSpeed);
		float GetBaseSpeed();

		void SetTimePosition(float afPosition);
        float GetTimePosition();
		float GetPreviousTimePosition();

		/**
		 * Set the relative postion. 0 = start, 1 = end
		 * \param afPosition
		 */
		void SetRelativeTimePosition(float afPosition);

		/**
		* Get the relative postion. 0 = start, 1 = end
		*/
		float GetRelativeTimePosition();

		bool IsActive();
		void SetActive(bool abActive);

		bool IsLooping();
		void SetLoop(bool abLoop);

		bool IsPaused();
		void SetPaused(bool abPaused);

		void SetSpecialEventTime(float afT){ mfSpecialEventTime = afT;}
		float GetSpecialEventTime(){ return mfSpecialEventTime;}
		bool IsAfterSpecialEvent();
		bool IsBeforeSpecialEvent();

		void AddTimePosition(float afAdd);

		cAnimation* GetAnimation();

		cAnimationEvent *CreateEvent();
		cAnimationEvent *GetEvent(int alIdx);
		int GetEventNum();

		/**
		  * If either time is -1 then no limits are checked.
		  */
		void AddTransition(int alAnimId, int alPreviousAnimId, float afMinTime, float afMaxTime);
		cAnimationTransition* GetTransitionFromPrevAnim(int alPreviousAnimId, float afPreviousTimePos);
		cAnimationTransition* GetTransition(int alIdx);
		int GetTransitionNum();

		float GetFadeStep(){ return mfFadeStep;}
		void SetFadeStep(float afX){ mfFadeStep = afX;}

		/**
		 * A state that can't blend is played solo: while it is active the
		 * mesh entity applies only this state to the skeleton.
		 */
		bool CanBlend() { return mbCanBlend; }
		void SetCanBlend( bool abCanBlend ) { mbCanBlend = abCanBlend; }

		/**
		 * Animations are blended within their layer, and the layers are then applied on top
		 * of each other in name order. Starting an animation only fades out its own layer.
		 */
		static constexpr const char* kDefaultLayer = "Default";
		static constexpr const char* kLipsyncLayer = "Lipsync"; // See cActorAnimController
		const tString& GetLayer() const { return msLayer; }
		void SetLayer(const tString& asLayer) { msLayer = asLayer; }

		/**
		 * World transform kept for the skeleton's root bones while this (local space)
		 * state fades out under a global space animation: the mesh matrix is then reset
		 * to scale only, so the root bones get the old mesh position and rotation instead.
		 * Retail cAnimationState +0x84 (flag), +0x88 (position), +0x94 (rotation).
		 */
		void SetRootOffset(const cVector3f& avPos, const cQuaternion& aqRot) { mbHasRootOffset = true; mvRootOffsetPos = avPos; mqRootOffsetRot = aqRot; }
		void ClearRootOffset() { mbHasRootOffset = false; }
		bool HasRootOffset() const { return mbHasRootOffset; }
		const cVector3f& GetRootOffsetPos() const { return mvRootOffsetPos; }
		const cQuaternion& GetRootOffsetRot() const { return mqRootOffsetRot; }

	private:
		tString msName;
		tString msLayer = kDefaultLayer;

		cAnimationManager *mpAnimationManager;

		cAnimation* mpAnimation;

		std::vector<cAnimationEvent*> mvEvents;

		std::vector<cAnimationTransition> mvTransitions;

		//Properties of the animation
		float mfLength;
		float mfWeight;
		float mfSpeed;
		float mfTimePos;
		float mfPrevTimePos;

		float mfBaseSpeed;

		float mfSpecialEventTime;

		bool mbActive;
		bool mbLoop;
		bool mbPaused;
		bool mbCanBlend;

		bool mbHasRootOffset = false;
		cVector3f mvRootOffsetPos = 0;
		cQuaternion mqRootOffsetRot = cQuaternion::Identity;

		//properties for update
		float mfFadeStep;
		float mfFadeSpeed;
	};

};
#endif // HPL_ANIMATION_STATE_H
