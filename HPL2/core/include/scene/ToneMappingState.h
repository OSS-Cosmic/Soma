/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#ifndef HPL_TONE_MAPPING_STATE_H
#define HPL_TONE_MAPPING_STATE_H

#include "math/MathTypes.h"

#include <string>
#include <vector>

namespace hpl {

	//------------------------------------------------------------------------
	// SOMA (HPL3) per-map tone mapping, from GlobalSettings/PostEffects:
	//   ToneMappingExposure  exposure in stops (0 = unchanged)
	//   ToneMappingKey       scene key, 0.5 in nearly every map
	//   ToneMappingWhiteCut  HDR level mapped to display white
	//   ColorGradingTexture  16^3 grading LUT applied in display space
	//
	// Applied by cPostEffect_ToneMap with HPL3's operator (ToneMapCurve.h).
	// Defaults match kDefaultToneMapKey / kDefaultToneMapWhiteCut.
	struct cMapToneMapping
	{
		float mfExposure = 0.0f;
		float mfKey = 0.5f;
		float mfWhiteCut = 3.5f;
		std::string msColorGradingTexture;
	};

	// What the tone map pass needs this frame.
	struct cToneMapFrame
	{
		float mfExposure = 0.0f;	// stops, faded
		float mfKey = 0.5f;
		float mfWhiteCut = 3.5f;	// faded
		std::string msGrading;		// current LUT ("" = none)
		std::string msTargetGrading;	// LUT being faded to ("" = none)
		float mfGradingBlend = 0.0f;	// 0 = msGrading, 1 = msTargetGrading
	};

	// A SOMA ExposureArea: inside its (oriented) box the exposure and white cut
	// fade to the area's values over TransitionTime seconds, and back to the
	// map's when the camera leaves.
	struct cExposureAreaDesc
	{
		std::string msName;
		cVector3f mvCenter = cVector3f(0.0f);
		cVector3f mvAxis[3] = {cVector3f(1,0,0), cVector3f(0,1,0), cVector3f(0,0,1)}; // unit box axes
		cVector3f mvHalfSize = cVector3f(0.5f);
		float mfExposure = 0.0f;
		float mfWhiteCut = 3.5f;
		float mfTransitionTime = 1.0f;
	};

	class cToneMappingState
	{
	public:
		void SetMapSettings(const cMapToneMapping& aSettings);
		const cMapToneMapping& GetMapSettings() const { return mMap; }

		void AddExposureArea(const cExposureAreaDesc& aArea) { mvAreas.push_back(aArea); }
		// A world reused across map loads (the level editor) starts each map clean.
		void ClearExposureAreas() { mvAreas.clear(); }
		const std::vector<cExposureAreaDesc>& GetExposureAreas() const { return mvAreas; }

		// Moves the fade toward the target the camera position asks for. The
		// first update after SetMapSettings snaps instead of fading.
		void Update(const cVector3f& avCameraPos, float afTimeStep);

		// HPL3 FadeGradingTexture: blends from the current LUT to asFile over
		// afTime seconds (0 = switch now). "" fades to no grading.
		void FadeGrading(const std::string& asFile, float afTime);

		// HPL3 cWorld script API. Exposure / white cut change the map's base
		// values (fading there unless an exposure area is in charge); the key
		// applies at once.
		void SetKey(float afKey) { mMap.mfKey = afKey; }
		float GetKey() const { return mMap.mfKey; }
		void FadeExposure(float afExposure, float afTime);
		void FadeWhiteCut(float afWhiteCut, float afTime);
		float GetFadeTime() const { return mfFadeTime; }
		// Default grading table: what the map starts with and what Reset returns to.
		void SetDefaultGrading(const std::string& asFile) { mMap.msColorGradingTexture = asFile; FadeGrading(asFile, 0.0f); }
		const std::string& GetDefaultGrading() const { return mMap.msColorGradingTexture; }

		// Current (faded) values.
		float GetExposure() const { return mfExposure; }
		float GetWhiteCut() const { return mfWhiteCut; }
		cToneMapFrame GetFrame() const;

		// Index of the area the camera is in, or -1.
		int GetActiveArea() const { return mlActiveArea; }

		// Everything but the areas, which are the map's.
		template <class A> void SerializeState(A& ar)
		{
			ar.Var("MapExposure", mMap.mfExposure);
			ar.Var("MapKey", mMap.mfKey);
			ar.Var("MapWhiteCut", mMap.mfWhiteCut);
			ar.Var("MapGrading", mMap.msColorGradingTexture);
			ar.Var("Exposure", mfExposure);
			ar.Var("WhiteCut", mfWhiteCut);
			ar.Var("FromExposure", mfFromExposure);
			ar.Var("FromWhiteCut", mfFromWhiteCut);
			ar.Var("ToExposure", mfToExposure);
			ar.Var("ToWhiteCut", mfToWhiteCut);
			ar.Var("FadeTime", mfFadeTime);
			ar.Var("FadeElapsed", mfFadeElapsed);
			ar.Var("ActiveArea", mlActiveArea);
			ar.Var("Snap", mbSnap);
			ar.Var("Grading", msGrading);
			ar.Var("TargetGrading", msTargetGrading);
			ar.Var("GradingTime", mfGradingTime);
			ar.Var("GradingElapsed", mfGradingElapsed);
			ar.Var("GradingFading", mbGradingFading);
		}

		static bool AreaContains(const cExposureAreaDesc& aArea, const cVector3f& avPos);

	private:
		int FindArea(const cVector3f& avPos) const;
		void StartFade(float afExposure, float afWhiteCut, float afTime);

		cMapToneMapping mMap;
		std::vector<cExposureAreaDesc> mvAreas;

		float mfExposure = 0.0f;
		float mfWhiteCut = 3.5f;
		float mfFromExposure = 0.0f, mfFromWhiteCut = 3.5f;
		float mfToExposure = 0.0f, mfToWhiteCut = 3.5f;
		float mfFadeTime = 0.0f, mfFadeElapsed = 0.0f;
		int mlActiveArea = -1;
		bool mbSnap = true;

		std::string msGrading, msTargetGrading;
		float mfGradingTime = 0.0f, mfGradingElapsed = 0.0f;
		bool mbGradingFading = false;
	};
}

#endif // HPL_TONE_MAPPING_STATE_H
