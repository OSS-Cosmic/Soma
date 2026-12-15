/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#include "scene/ToneMappingState.h"

#include <cmath>

namespace hpl {

	void cToneMappingState::SetMapSettings(const cMapToneMapping& aSettings)
	{
		mMap = aSettings;
		mbSnap = true;
		msGrading = aSettings.msColorGradingTexture;
		msTargetGrading.clear();
		mbGradingFading = false;
	}

	void cToneMappingState::FadeGrading(const std::string& asFile, float afTime)
	{
		if(!(afTime > 0.0f))
		{
			msGrading = asFile;
			msTargetGrading.clear();
			mbGradingFading = false;
			return;
		}
		msTargetGrading = asFile;
		mfGradingTime = afTime;
		mfGradingElapsed = 0.0f;
		mbGradingFading = true;
	}

	bool cToneMappingState::AreaContains(const cExposureAreaDesc& aArea, const cVector3f& avPos)
	{
		const cVector3f vDelta = avPos - aArea.mvCenter;
		const float vHalf[3] = {aArea.mvHalfSize.x, aArea.mvHalfSize.y, aArea.mvHalfSize.z};
		for(int i=0; i<3; ++i)
		{
			const cVector3f& vAxis = aArea.mvAxis[i];
			const float fDist = vDelta.x*vAxis.x + vDelta.y*vAxis.y + vDelta.z*vAxis.z;
			if(std::fabs(fDist) > vHalf[i]) return false;
		}
		return true;
	}

	int cToneMappingState::FindArea(const cVector3f& avPos) const
	{
		// Nested areas: the smallest one containing the camera wins.
		int lBest = -1;
		float fBestVolume = 0.0f;
		for(size_t i=0; i<mvAreas.size(); ++i)
		{
			if(AreaContains(mvAreas[i], avPos)==false) continue;
			const cVector3f& vHalf = mvAreas[i].mvHalfSize;
			const float fVolume = vHalf.x * vHalf.y * vHalf.z;
			if(lBest < 0 || fVolume < fBestVolume)
			{
				lBest = (int)i;
				fBestVolume = fVolume;
			}
		}
		return lBest;
	}

	void cToneMappingState::StartFade(float afExposure, float afWhiteCut, float afTime)
	{
		mfFromExposure = mfExposure;
		mfFromWhiteCut = mfWhiteCut;
		mfToExposure = afExposure;
		mfToWhiteCut = afWhiteCut;
		mfFadeTime = afTime > 0.0f ? afTime : 0.0f;
		mfFadeElapsed = 0.0f;
		if(mfFadeTime <= 0.0f)
		{
			mfExposure = afExposure;
			mfWhiteCut = afWhiteCut;
		}
	}

	void cToneMappingState::Update(const cVector3f& avCameraPos, float afTimeStep)
	{
		if(mbGradingFading)
		{
			mfGradingElapsed += afTimeStep > 0.0f ? afTimeStep : 0.0f;
			if(mfGradingElapsed >= mfGradingTime)
			{
				msGrading = msTargetGrading;
				msTargetGrading.clear();
				mbGradingFading = false;
			}
		}

		const int lArea = FindArea(avCameraPos);

		if(mbSnap)
		{
			mbSnap = false;
			mlActiveArea = lArea;
			const float fExposure = lArea >= 0 ? mvAreas[lArea].mfExposure : mMap.mfExposure;
			const float fWhiteCut = lArea >= 0 ? mvAreas[lArea].mfWhiteCut : mMap.mfWhiteCut;
			mfExposure = mfToExposure = fExposure;
			mfWhiteCut = mfToWhiteCut = fWhiteCut;
			mfFadeTime = mfFadeElapsed = 0.0f;
			return;
		}

		if(lArea != mlActiveArea)
		{
			// Entering uses the new area's time; leaving to the map (or a
			// bigger area) uses the time of the area being left.
			const float fTime = lArea >= 0 ? mvAreas[lArea].mfTransitionTime
										   : mvAreas[mlActiveArea].mfTransitionTime;
			if(lArea >= 0) StartFade(mvAreas[lArea].mfExposure, mvAreas[lArea].mfWhiteCut, fTime);
			else StartFade(mMap.mfExposure, mMap.mfWhiteCut, fTime);
			mlActiveArea = lArea;
		}

		if(mfFadeTime > 0.0f && mfFadeElapsed < mfFadeTime)
		{
			mfFadeElapsed += afTimeStep > 0.0f ? afTimeStep : 0.0f;
			const float fT = mfFadeElapsed >= mfFadeTime ? 1.0f : mfFadeElapsed / mfFadeTime;
			mfExposure = mfFromExposure + (mfToExposure - mfFromExposure) * fT;
			mfWhiteCut = mfFromWhiteCut + (mfToWhiteCut - mfFromWhiteCut) * fT;
		}
	}

	void cToneMappingState::FadeExposure(float afExposure, float afTime)
	{
		mMap.mfExposure = afExposure;
		if(mlActiveArea < 0 && mbSnap==false) StartFade(afExposure, mfToWhiteCut, afTime);
	}

	void cToneMappingState::FadeWhiteCut(float afWhiteCut, float afTime)
	{
		mMap.mfWhiteCut = afWhiteCut;
		if(mlActiveArea < 0 && mbSnap==false) StartFade(mfToExposure, afWhiteCut, afTime);
	}

	cToneMapFrame cToneMappingState::GetFrame() const
	{
		cToneMapFrame frame;
		frame.mfExposure = mfExposure;
		frame.mfKey = mMap.mfKey;
		frame.mfWhiteCut = mfWhiteCut;
		frame.msGrading = msGrading;
		if(mbGradingFading)
		{
			frame.msTargetGrading = msTargetGrading;
			frame.mfGradingBlend = mfGradingTime > 0.0f ? mfGradingElapsed / mfGradingTime : 1.0f;
			if(frame.mfGradingBlend > 1.0f) frame.mfGradingBlend = 1.0f;
		}
		return frame;
	}
}
