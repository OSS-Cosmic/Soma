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

#ifndef HPL_PROC_ANIMATION_H
#define HPL_PROC_ANIMATION_H

#include <vector>

#include "math/Easing.h"
#include "math/MathTypes.h"
#include "system/SystemTypes.h"

namespace hpl {

	class cSubMeshEntity;

	//---------------------------------------------

	// HPL3 procedural animation: <ProcAnimations> of an .ent file moves sub meshes
	// with eased offsets instead of key frames (sliding doors, fan blades).

	enum eProcAnimationTrackType
	{
		eProcAnimationTrackType_Translate,
		eProcAnimationTrackType_Rotate,
		eProcAnimationTrackType_Scale
	};

	//---------------------------------------------

	/** One animated sub mesh: its rest transform and the offsets added this update. */
	class cProcAnimationEntity
	{
	public:
		cProcAnimationEntity(cSubMeshEntity *apSubMesh);

		void Clear();
		void ApplyTransformations();

		cSubMeshEntity *mpSubMesh;
		cMatrixf m_mtxBase;
		cVector3f mvOffset[3]; // by eProcAnimationTrackType
		bool mbUpdated = false;
	};

	//---------------------------------------------

	class cProcAnimationTrack
	{
	public:
		void Apply(float afTime, float afAmount, cProcAnimationEntity *apEntity) const;

		int mlEntityIndex = 0;
		eProcAnimationTrackType mType = eProcAnimationTrackType_Translate;
		int mlAxes = 1; // bit 0=x, 1=y, 2=z
		float mfOffsetMin = 0;
		float mfOffsetMax = 0;
		bool mbReverseMotion = false;
		eEasing mEasing = eEasing_Linear;
		int mlCycles = 1;
		float mfNoiseAmount = 0;
		int mlNoiseFreq = 10;
		bool mbApplyNoiseBefore = false;

	private:
		float GetNoise(float afTime) const;
	};

	//---------------------------------------------

	class cProcAnimation
	{
	public:
		cProcAnimation(const tString &asName) : msName(asName) {}

		const tString& GetName() const { return msName; }

		/** Advances time and fades, then adds every track's offset to its entity. */
		void Update(float afTimeStep, std::vector<cProcAnimationEntity>& avEntities);

		void SetActive(bool abX) { mbActive = abX; }
		bool IsActive() const { return mbActive; }
		void SetLooping(bool abX) { mbLoop = abX; }
		bool GetLooping() const { return mbLoop; }
		void SetPaused(bool abX) { mbPaused = abX; }
		bool GetPaused() const { return mbPaused; }

		/** 0 to 1 over the length of the animation. */
		void SetTime(float afX);
		float GetTime() const { return mfTime; }

		/** Fraction of the animation played per second; negative plays backwards. */
		void SetSpeed(float afX) { mfSpeed = mfSpeedGoal = afX; }
		float GetSpeed() const { return mfSpeed; }
		void FadeSpeed(float afGoal, float afFadeTime);

		void SetAmount(float afX) { mfAmount = mfAmountGoal = afX; }
		float GetAmount() const { return mfAmount; }
		void FadeAmount(float afGoal, float afFadeTime);

		cProcAnimationTrack& AddTrack(int alEntityIndex);

	private:
		tString msName;
		bool mbActive = false;
		bool mbPaused = false;
		bool mbLoop = false;
		float mfTime = 0;
		float mfSpeed = 1;
		float mfSpeedGoal = 1;
		float mfSpeedStep = 0;
		float mfAmount = 1;
		float mfAmountGoal = 1;
		float mfAmountStep = 0;
		std::vector<cProcAnimationTrack> mvTracks;
	};

	//---------------------------------------------

};
#endif // HPL_PROC_ANIMATION_H
