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

#include "scene/ProcAnimation.h"

#include <algorithm>
#include <cmath>

#include "math/Math.h"
#include "scene/SubMeshEntity.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// ANIMATED SUB MESH
	//////////////////////////////////////////////////////////////////////////

	cProcAnimationEntity::cProcAnimationEntity(cSubMeshEntity *apSubMesh)
		: mpSubMesh(apSubMesh), m_mtxBase(apSubMesh->GetLocalMatrix())
	{
		Clear();
	}

	void cProcAnimationEntity::Clear()
	{
		mvOffset[eProcAnimationTrackType_Translate] = cVector3f(0);
		mvOffset[eProcAnimationTrackType_Rotate] = cVector3f(0);
		mvOffset[eProcAnimationTrackType_Scale] = cVector3f(1);
		mbUpdated = false;
	}

	void cProcAnimationEntity::ApplyTransformations()
	{
		if(mbUpdated == false) return;

		cMatrixf mtxOffset = cMath::MatrixMul(
			cMath::MatrixRotate(mvOffset[eProcAnimationTrackType_Rotate], eEulerRotationOrder_XYZ),
			cMath::MatrixScale(mvOffset[eProcAnimationTrackType_Scale]));
		mtxOffset.SetTranslation(mvOffset[eProcAnimationTrackType_Translate]);
		// A finished animation keeps its last pose: do not mark the sub mesh as moved again.
		const cMatrixf mtx = cMath::MatrixMul(m_mtxBase, mtxOffset);
		if(!(mtx == mpSubMesh->GetLocalMatrix())) mpSubMesh->SetMatrix(mtx);
	}

	//////////////////////////////////////////////////////////////////////////
	// TRACK
	//////////////////////////////////////////////////////////////////////////

	// Repeatable value in -1..1 for each step of the noise.
	static float StepNoise(int alSeed)
	{
		unsigned int lX = (unsigned int)alSeed * 0x9E3779B1u;
		lX = (lX ^ (lX >> 15)) * 0x85EBCA77u;
		lX ^= lX >> 13;
		return (float)(lX & 0xFFFFFF) / (float)0xFFFFFF * 2.0f - 1.0f;
	}

	float cProcAnimationTrack::GetNoise(float afTime) const
	{
		const int lFreq = std::max(mlNoiseFreq, 1);
		const float fStep = afTime * (float)lFreq;
		const float fFloor = std::floor(fStep);
		const int lStep = (int)fFloor;
		const float fT = (1.0f - std::cos((fStep - fFloor) * kPif)) * 0.5f;
		return StepNoise(lStep % lFreq) * (1.0f - fT) + StepNoise((lStep + 1) % lFreq) * fT;
	}

	void cProcAnimationTrack::Apply(float afTime, float afAmount, cProcAnimationEntity *apEntity) const
	{
		if(mlCycles > 1 && afTime > 0 && afTime < 1)
			afTime = cMath::Wrap((float)mlCycles * afTime, 0, 1);
		if(mbReverseMotion)
		{
			afTime *= 2;
			if(afTime > 1) afTime = 2 - afTime;
		}

		if(mfNoiseAmount > 0 && mbApplyNoiseBefore)
			afTime = cMath::Wrap(afTime + GetNoise(afTime) * mfNoiseAmount, 0, 1);

		float fValue = 0;
		if(mfOffsetMin != 0 || mfOffsetMax != 0)
			fValue = cMath::Easing(mEasing, afTime, mfOffsetMin, mfOffsetMax);

		if(mfNoiseAmount > 0 && mbApplyNoiseBefore == false)
			fValue += GetNoise(afTime) * mfNoiseAmount;

		for(int i=0; i<3; ++i)
			if(mlAxes & (1 << i)) apEntity->mvOffset[mType].v[i] += fValue * afAmount;
		apEntity->mbUpdated = true;
	}

	//////////////////////////////////////////////////////////////////////////
	// ANIMATION
	//////////////////////////////////////////////////////////////////////////

	// Step per second towards a goal. No fade time means the goal is reached in one update.
	static float GetFadeStep(float afCurrent, float afGoal, float afFadeTime)
	{
		return afFadeTime > 0 ? (afGoal - afCurrent) / afFadeTime : (afGoal - afCurrent) * 9999.0f;
	}

	static void UpdateFade(float &afValue, float afGoal, float afStep, float afTimeStep)
	{
		if(afValue == afGoal) return;
		afValue += afStep * afTimeStep;
		if((afStep >= 0 && afValue > afGoal) || (afStep <= 0 && afValue < afGoal)) afValue = afGoal;
	}

	void cProcAnimation::SetTime(float afX)
	{
		mfTime = cMath::Clamp(afX, 0.0f, 1.0f);
	}

	void cProcAnimation::FadeSpeed(float afGoal, float afFadeTime)
	{
		mfSpeedGoal = afGoal;
		mfSpeedStep = GetFadeStep(mfSpeed, afGoal, afFadeTime);
	}

	void cProcAnimation::FadeAmount(float afGoal, float afFadeTime)
	{
		mfAmountGoal = afGoal;
		mfAmountStep = GetFadeStep(mfAmount, afGoal, afFadeTime);
	}

	cProcAnimationTrack& cProcAnimation::AddTrack(int alEntityIndex)
	{
		mvTracks.emplace_back();
		mvTracks.back().mlEntityIndex = alEntityIndex;
		return mvTracks.back();
	}

	void cProcAnimation::Update(float afTimeStep, std::vector<cProcAnimationEntity>& avEntities)
	{
		if(mbActive == false) return;

		UpdateFade(mfSpeed, mfSpeedGoal, mfSpeedStep, afTimeStep);

		const bool bFadingOut = mfAmount > 0 && mfAmountGoal == 0;
		UpdateFade(mfAmount, mfAmountGoal, mfAmountStep, afTimeStep);
		if(bFadingOut && mfAmount == 0) mbActive = false;

		if(mbPaused == false)
		{
			mfTime += mfSpeed * afTimeStep;
			mfTime = mbLoop ? cMath::Wrap(mfTime, 0, 1) : cMath::Clamp(mfTime, 0.0f, 1.0f);
		}

		for(const cProcAnimationTrack &track : mvTracks)
			track.Apply(mfTime, mfAmount, &avEntities[track.mlEntityIndex]);
	}

}
