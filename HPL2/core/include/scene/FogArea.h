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

#ifndef HPL_FOG_AREA_H
#define HPL_FOG_AREA_H

#include <cmath>
#include "graphics/GraphicsTypes.h"
#include "graphics/Renderable.h"

namespace hpl {
  class IReflection;

	
	//------------------------------------------

	class cCamera;
	class cFrustum;
	class cResources;
	
	//------------------------------------------

	// NoiseStrength, NoiseSize and NoiseTurbulence of a fog area or the map fog.
	struct cFogNoise
	{
		float mfStrength = 0;
		float mfSize = 1;
		cVector3f mvTurbulence = cVector3f(0);

		// How far the noise has drifted (cRendererDeferred::GetFogNoiseTurbulence).
		cVector3f GetDrift(float afTime) const
		{
			const float t = afTime / 16.0f, rise = t * 4.0f;
			auto wave = [t](float x, float afA, float afB, float afC) {
				return std::sin(1.13f * t + 2.5f * x + afA) * 0.125f + std::sin(1.17f * t + x + afB) * 0.25f +
					   std::sin(t + 0.5f * x + afC);
			};
			const float x = wave(rise + 1.0f, 13, 17, 103);
			const float z = wave(rise + 1.0f + x, 103, 13, 113);
			const float fScale = mfSize * 0.25f > 1.0f ? mfSize * 0.25f : 1.0f;
			return cVector3f(x * mvTurbulence.x, rise * mvTurbulence.y, z * mvTurbulence.z) * fScale;
		}
	};

	class cFogArea : public iRenderable
	{
	public:
		static void Reflect(hpl::IReflection& context);
		cFogArea(tString asName, cResources *apResources);
		virtual ~cFogArea();

		//////////////////////////////
		//Properties
		bool GetUnderwater() const { return mbUnderwater; }
		void SetUnderwater(bool value) { mbUnderwater = value; }
		bool GetUseSkybox() const { return mbUseSkybox; }
		void SetUseSkybox(bool value) { mbUseSkybox = value; }
		float GetBrightness() const { return mfBrightness; }
		void SetBrightness(float value) { mfBrightness = value; }

		const cColor& GetColor(){ return mColor; }
		void SetColor(const cColor& aCol){ mColor = aCol; }
		
		const cVector3f& GetSize(){ return mvSize;}
		void SetSize(const cVector3f& avSize);

		void SetStart(float afX){ mfStart = afX;}
		void SetEnd(float afX){ mfEnd = afX;}

		float GetStart(){ return mfStart;}
		float GetEnd(){ return mfEnd;}

		void SetFalloffExp(float afX){ mfFalloffExp = afX;}
		float GetFalloffExp(){ return mfFalloffExp;}

		void SetNoise(const cFogNoise& aNoise){ mNoise = aNoise; }
		const cFogNoise& GetNoise() const { return mNoise; }

		void SetShowBacksideWhenOutside(bool abX){ mbShowBacksideWhenOutside=abX; }
		void SetShowBacksideWhenInside(bool abX){ mbShowBacksideWhenInside=abX; }
		bool GetShowBacksideWhenOutside(){ return mbShowBacksideWhenOutside; }
		bool GetShowBacksideWhenInside(){ return mbShowBacksideWhenInside; }

		//////////////////////////////
		//iEntity implementation
		tString GetEntityType(){ return "cFogArea";}

		///////////////////////////////
		//Renderable implementation:
		cMaterial *GetMaterial(){ return NULL;}
		cVertexBuffer* GetVertexBuffer(){ return NULL;}

		eRenderableType GetRenderType(){ return eRenderableType_FogArea;}

		int GetMatrixUpdateCount(){ return GetTransformUpdateCount();}
		cMatrixf* GetModelMatrix(cFrustum* apFrustum);
		
	private:
		bool mbUnderwater = false;
		bool mbUseSkybox = false;
		float mfBrightness = 1.0f;
		cColor mColor;
		cVector3f mvSize;
		float mfStart;
		float mfEnd;
		float mfFalloffExp;
		cFogNoise mNoise;

		bool mbShowBacksideWhenOutside;
		bool mbShowBacksideWhenInside;

		cMatrixf m_mtxModelOutput;
	};

};
#endif // HPL_FOG_AREA_H
