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

#ifndef HPL_BILLBOARD_H
#define HPL_BILLBOARD_H

#include "math/MathTypes.h"
#include "graphics/GraphicsTypes.h"
#include "system/SystemTypes.h"
#include "resources/ResourceBase.h"

#include "scene/Entity3D.h"
#include "graphics/Renderable.h"

namespace hpl {
  class IReflection;

	class cMaterialManager;
	class cResources;
	class cGraphics;
	class cMaterial;
	class cVertexBuffer;
	class cFrustum;
	
	//------------------------------------------

	class cBillboard : public iRenderable
	{
	public:
		static void Reflect(hpl::IReflection& context);
		cBillboard(const tString asName,const cVector2f& avSize,eBillboardType aType, cResources *apResources,cGraphics *apGraphics);
		~cBillboard();

		void SetMaterial(SharedResourceHandle<cMaterial> apMaterial);

		void SetSize(const cVector2f& avSize);
		cVector2f GetSize(){ return mvSize;}

		eBillboardType GetType(){ return mType;}

		void SetAxis(const cVector3f& avAxis);
		cVector3f GetAxis(){ return mvAxis;}

		void SetForwardOffset(float afOffset);
		float GetForwardOffset(){ return mfForwardOffset;}

		void SetColor(const cColor &aColor);
		const cColor& GetColor(){ return mColor;}

		void SetHaloAlpha(float afX);
		float GetHaloAlpha(){ return mfHaloAlpha;}

		// Map "Brightness": scales colour (rgb) only, never alpha (HPL3 rule).
		void SetBrightness(float afX);
		float GetBrightness(){ return mfBrightness;}

		// Fade out from start to end (max) and fade in from start to end (min),
		// in metres from the camera. An end of 0 or less turns that fade off.
		void SetRangeMax(float afStart, float afEnd){ mfRangeMaxStart = afStart; mfRangeMaxEnd = afEnd;}
		void SetRangeMin(float afStart, float afEnd){ mfRangeMinStart = afStart; mfRangeMinEnd = afEnd;}
		float GetRangeMaxStart(){ return mfRangeMaxStart;}
		float GetRangeMaxEnd(){ return mfRangeMaxEnd;}
		float GetRangeMinStart(){ return mfRangeMinStart;}
		float GetRangeMinEnd(){ return mfRangeMinEnd;}

		/////////////////////////////////
		//Halo stuff
		void SetIsHalo(bool abX);
		bool IsHalo(){ return mbIsHalo;}

		void SetHaloSourceSize(const cVector3f &avSize);
		cVector3f GetHaloSourceSize(){return mvHaloSourceSize;}

		// Fraction of the halo source box's screen rectangle inside the view
		// (legacy getAreaOfScreenSpace); 0 for non-halos and off-screen boxes.
		float GetHaloScreenCoverage(cFrustum *apFrustum);

		/////////////////////////////////
		//Entity implementation
		tString GetEntityType(){ return "Billboard";}

		bool IsVisible();
		
		//Renderable implementations
		cMaterial *GetMaterial(){ return mpMaterial.Get();}
		cVertexBuffer* GetVertexBuffer(){return mpVtxBuffer;}

		// A lamp glow, halo or lens flare sprite, going by its material. Others
		// tied to a light (sparks, lit signs, screens) are things of their own.
		bool IsLightGlow();

		bool UpdateGraphicsForViewport(cFrustum *apFrustum,float afFrameTime);

		cMatrixf* GetModelMatrix(cFrustum *apFrustum);

		int GetMatrixUpdateCount();

		eRenderableType GetRenderType(){ return eRenderableType_Billboard;}

	protected:
		cVertexBuffer* mpVtxBuffer;

	private:
		void UpdateVertexColor();

		cMaterialManager* mpMaterialManager;
		
		SharedResourceHandle<cMaterial> mpMaterial;

		cMatrixf m_mtxTempTransform;

		eBillboardType mType;
		cVector2f mvSize;
		cVector3f mvAxis;

		int mlLastRenderCount;

		bool mbIsHalo;
		cVector3f mvHaloSourceSize;
		cBoundingVolume *mpHaloSourceBV;
		int mbHaloSizeUpdated;
		int mlHaloBVMatrixCount;
		
		float mfForwardOffset;
		cColor mColor;
		float mfHaloAlpha;
		float mfBrightness;

		float mfRangeMaxStart = -1.0f;
		float mfRangeMaxEnd = -1.0f;
		float mfRangeMinStart = -1.0f;
		float mfRangeMinEnd = -1.0f;
		float mfRangeFade = 1.0f;
	};

};
#endif // HPL_BILLBOARD_H
