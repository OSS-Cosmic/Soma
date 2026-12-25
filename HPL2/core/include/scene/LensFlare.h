/// Copyright 2026 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0

#ifndef HPL_LENS_FLARE_H
#define HPL_LENS_FLARE_H

#include "scene/BillBoard.h"
#include "scene/Entity3D.h"

#include <array>
#include <vector>

namespace hpl {

	class IReflection;
	class cLensFlare;

	// Script values, see Hpl3ScriptDeclarations.cpp.
	enum eLensFlareType
	{
		eLensFlareType_AnamorphicFlare,
		eLensFlareType_Halo,
		eLensFlareType_MultiIris,
		eLensFlareType_LastEnum
	};

	//------------------------------------------

	/**
	 * One of the three sprites of a lens flare. It is a halo billboard, so the
	 * renderers already measure how much of the light source is in view.
	 */
	class cLensFlarePart : public cBillboard
	{
	public:
		cLensFlarePart(cLensFlare *apFlare, eLensFlareType aType, cResources *apResources, cGraphics *apGraphics);

		bool IsVisible();
		bool UpdateGraphicsForViewport(cFrustum *apFrustum, float afFrameTime);
		cMatrixf* GetModelMatrix(cFrustum *apFrustum);
		// Culled by the light source: the sprites can be anywhere on screen.
		void SetSource(const cMatrixf& a_mtxLocal, const cVector3f& avSize);

	private:
		void SetQuadColor(int alQuad, const cColor& aColor);
		void CreateIrisBuffer(int alCount);
		void UpdateIris(cFrustum *apFrustum, float afVisibility);

		cLensFlare *mpFlare;
		eLensFlareType mFlareType;
		cMatrixf m_mtxModel;
		int mlIrisCount = 0;

		// Visibility follows the measured value like a damped spring.
		float mfVisibility = 0;
		float mfVisibilitySpeed = 0;
	};

	//------------------------------------------

	/** SOMA's cLensFlare: the flare of a light source on the camera lens. */
	class cLensFlare : public iEntity3D
	{
	friend class cLensFlarePart;
	public:
		static void Reflect(hpl::IReflection& context);
		cLensFlare(const tString& asName, cResources *apResources, cGraphics *apGraphics);
		~cLensFlare();

		tString GetEntityType(){ return "LensFlare";}
		void UpdateLogic(float afTimeStep);

		cLensFlarePart* GetPart(eLensFlareType aType){ return mvParts[aType];}

		void SetVisible(bool abX){ mbVisible = abX;}
		bool IsVisible(){ return mbVisible;}
		void FadeIn(float afTime){ mfFadeSpeed = afTime > 0 ? 1.0f / afTime : 1000.0f;}
		void FadeOut(float afTime){ mfFadeSpeed = afTime > 0 ? -1.0f / afTime : -1000.0f;}

		void SetMaterial(eLensFlareType aType, SharedResourceHandle<cMaterial> apMaterial);
		void SetFlareActive(eLensFlareType aType, bool abX){ if(IsType(aType)) mvTypes[aType].mbActive = abX;}
		bool IsFlareActive(eLensFlareType aType){ return IsType(aType) && mvTypes[aType].mbActive;}
		void SetFlareColor(eLensFlareType aType, cColor aColor){ if(IsType(aType)) mvTypes[aType].mColor = aColor;}
		cColor GetFlareColor(eLensFlareType aType){ return IsType(aType) ? mvTypes[aType].mColor : cColor(0,0);}
		void SetFlareSize(eLensFlareType aType, cVector2f avSize){ if(IsType(aType)) mvTypes[aType].mvSize = avSize;}
		cVector2f GetFlareSize(eLensFlareType aType){ return IsType(aType) ? mvTypes[aType].mvSize : cVector2f(0,0);}
		eLensFlareType GetFirstActiveType();

		void SetFlareSourceSize(cVector3f avSize){ mvSourceSize = avSize; mbSourceUpdated = true;}
		cVector3f GetFlareSourceSize(){ return mvSourceSize;}
		void SetUseParentMeshForOcclusion(bool abX){ mbUseParentMesh = abX; mbSourceUpdated = true;}
		bool GetUseParentMeshForOcclusion(){ return mbUseParentMesh;}
		void SetShrinkWhenOccluded(bool abX){ mbShrinkWhenOccluded = abX;}
		bool GetShrinkWhenOccluded(){ return mbShrinkWhenOccluded;}

		// Full angles in radians.
		void SetInnerFieldOfView(float afAngle);
		float GetInnerFieldOfView();
		void SetOuterFieldOfView(float afAngle);
		float GetOuterFieldOfView();
		void SetAsPointLight(){ mfInnerCos = -1; mfOuterCos = -1;}

		void SetMultiIrisTextureAtlasGrid(cVector2l avGrid){ mvIrisGrid = avGrid;}
		cVector2l GetMultiIrisTextureAtlasGrid(){ return mvIrisGrid;}
		void SetMultiIrisSeed(int alSeed){ mlIrisSeed = alSeed;}
		int GetMultiIrisSeed(){ return mlIrisSeed;}
		void SetMultiIrisCount(int alCount){ mlIrisCount = alCount;}
		int GetMultiIrisCount(){ return mlIrisCount;}

		// Distances from the camera; an end of 0 or less turns the fade off.
		void SetRangeMax(float afStart, float afEnd){ mvRangeMax = cVector2f(afStart, afEnd);}
		cVector2f GetRangeMax(){ return mvRangeMax;}
		void SetRangeMin(float afStart, float afEnd){ mvRangeMin = cVector2f(afStart, afEnd);}
		cVector2f GetRangeMin(){ return mvRangeMin;}
		void SetGlareRange(float afStart, float afEnd){ mvGlareRange = cVector2f(afStart, afEnd);}
		cVector2f GetGlareRange(){ return mvGlareRange;}

		void SetGlareBrightness(float afX){ mfGlareBrightness = afX;}
		float GetGlareBrightness(){ return mfGlareBrightness;}
		void SetGlareFieldOfView(float afAngle);
		float GetGlareFieldOfView();
		void SetGlareStareAt(float afX){ mfGlareStareAt = afX;}
		void SetMultiplyGlareWithMultiIris(bool abX){ mbMulIrisWithGlare = abX;}
		bool GetMultiplyGlareWithMultiIris(){ return mbMulIrisWithGlare;}

		void SetSizeChangeBasedOnDistance(float afX);
		float GetSizeChangeBasedOnDistance(){ return mfSizeChange;}
		void SetBrightness(float afX){ mfBrightness = afX;}
		float GetBrightness(){ return mfBrightness;}

		// Tint from the prop the flare belongs to; black when its lamp is off.
		void SetEffectColor(const cColor& aColor){ mEffectColor = aColor;}

	private:
		struct cView
		{
			cVector3f mvToCamera;
			cVector3f mvViewPos;	// view space
			cVector3f mvScreenPos;	// normalized device coordinates
			float mfDistance;
			float mfFacing;		// cosine between the flare's direction and the camera
			float mfFovAmount;
			float mfScale;
		};
		static bool IsType(int alType){ return alType >= 0 && alType < eLensFlareType_LastEnum;}
		bool GetView(cFrustum *apFrustum, cView& aView);
		// 0-1: sprites shrink and fade out where they would cross the screen edge.
		float GetEdgeFade(const cView& aView, float afSizeDiv, const cVector2f& avSize);
		cColor CalcColor(eLensFlareType aType, const cView& aView, float afVisibility);
		cColor CalcGlare(const cView& aView, cFrustum *apFrustum);
		void UpdateSource();

		struct cTypeData
		{
			bool mbActive = false;
			cColor mColor = cColor(1,1);
			cVector2f mvSize = cVector2f(0.125f, 0.125f);
		};
		std::array<cTypeData, eLensFlareType_LastEnum> mvTypes;
		std::array<cLensFlarePart*, eLensFlareType_LastEnum> mvParts;

		bool mbVisible = true;
		cVector3f mvSourceSize = cVector3f(0.5f);
		bool mbSourceUpdated = true;
		bool mbUseParentMesh = true;
		bool mbShrinkWhenOccluded = true;
		bool mbMulIrisWithGlare = false;
		cVector2l mvIrisGrid = cVector2l(1,1);
		int mlIrisSeed = 1;
		int mlIrisCount = 16;
		float mfInnerCos = -1;
		float mfOuterCos = -1;
		float mfGlareCos = 1;
		float mfGlareBrightness = 0.5f;
		float mfGlareStareAt = 0.2f;
		cVector2f mvRangeMax = cVector2f(-1,-1);
		cVector2f mvRangeMin = cVector2f(-1,-1);
		cVector2f mvGlareRange = cVector2f(-1,-1);
		float mfSizeChange = 0.5f;
		float mfFade = 1;
		float mfFadeSpeed = 1;
		float mfBrightness = 1;
		cColor mEffectColor = cColor(1,1);
	};

	//------------------------------------------

	/** Held by handle in scripts. */
	class cLensFlareIterator
	{
	public:
		static void Reflect(hpl::IReflection& context);
		explicit cLensFlareIterator(const std::vector<cLensFlare*>& avFlares) : mvFlares(avFlares) {}
		void AddRef(){ ++mlRefs;}
		void Release(){ if(--mlRefs == 0) hplDelete(this);}
		bool HasNext(){ return mlIndex < mvFlares.size();}
		cLensFlare* Next(){ return HasNext() ? mvFlares[mlIndex++] : NULL;}
		cLensFlare* PeekNext(){ return HasNext() ? mvFlares[mlIndex] : NULL;}

	private:
		std::vector<cLensFlare*> mvFlares;
		size_t mlIndex = 0;
		int mlRefs = 1;
	};

};
#endif // HPL_LENS_FLARE_H
