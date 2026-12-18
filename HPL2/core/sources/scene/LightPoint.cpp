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

#include "scene/LightPoint.h"

#include "scene/Camera.h"
#include "math/Math.h"

#include "scene/World.h"
#include "scene/Scene.h"
#include "engine/Engine.h"


#include "scene/LightParameters.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cLightPoint::cLightPoint(tString asName, cResources *apResources) : iLight(asName,apResources)
	{
		mLightType = eLightType_Point;

		UpdateBoundingVolume();
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------
	
	void cLightPoint::SetSourceLength(float afX)
	{
		const float fLength = afX > 0.0f ? afX : 0.0f;
		if(fLength == mfSourceLength) return;
		mfSourceLength = fLength;
		mbUpdateBoundingVolume = true;
		SetTransformUpdated();
	}

	//-----------------------------------------------------------------------

	void cLightPoint::SetSourceBox(const cVector3f &avSize)
	{
		const cVector3f vSize(std::max(avSize.x, 0.0f), std::max(avSize.y, 0.0f), std::max(avSize.z, 0.0f));
		if(vSize == mvSourceBox) return;
		mvSourceBox = vSize;
		if(IsBox()) mfSourceLength = 0.0f;
		mbUpdateBoundingVolume = true;
		SetTransformUpdated();
	}

	//-----------------------------------------------------------------------

	bool cLightPoint::GetWorldSourceBox(cVector3f avAxes[3], cVector3f &avHalf)
	{
		if(IsBox()==false) return false;
		const cMatrixf &mtx = GetWorldMatrix();
		for(int i=0; i<3; ++i)
		{
			cVector3f vCol(mtx.m[0][i], mtx.m[1][i], mtx.m[2][i]);
			const float fScale = vCol.Length();
			avAxes[i] = fScale > 1.0e-6f ? vCol / fScale : cVector3f(i==0?1.0f:0.0f, i==1?1.0f:0.0f, i==2?1.0f:0.0f);
			avHalf.v[i] = mvSourceBox.v[i] * 0.5f * (fScale > 1.0e-6f ? fScale : 1.0f);
		}
		return true;
	}

	//-----------------------------------------------------------------------

	cVector3f cLightPoint::GetEmitterPoint(const cVector3f &avPos)
	{
		const cVector3f vCenter = GetWorldPosition();
		cVector3f vAxes[3], vHalf;
		if(GetWorldSourceBox(vAxes, vHalf))
		{
			const cVector3f vRel = avPos - vCenter;
			cVector3f vOut = vCenter;
			for(int i=0; i<3; ++i)
				vOut += vAxes[i] * cMath::Clamp(cMath::Vector3Dot(vRel, vAxes[i]), -vHalf.v[i], vHalf.v[i]);
			return vOut;
		}
		if(mfSourceLength <= 0.0f) return vCenter;

		const cMatrixf &mtx = GetWorldMatrix();
		cVector3f vAxis(mtx.m[0][0], mtx.m[1][0], mtx.m[2][0]);
		const float fScale = vAxis.Length();
		if(fScale <= 1.0e-6f) return vCenter;
		vAxis = vAxis / fScale;

		const float fHalf = mfSourceLength * fScale * 0.5f;
		const float fT = cMath::Clamp(cMath::Vector3Dot(avPos - vCenter, vAxis), -fHalf, fHalf);
		return vCenter + vAxis * fT;
	}

	//-----------------------------------------------------------------------

	float cLightPoint::GetCapFactor(const cVector3f &avPos)
	{
		if(mbCapEnds==false || mfSourceLength <= 0.0f) return 1.0f;

		const cMatrixf &mtx = GetWorldMatrix();
		cVector3f vAxis(mtx.m[0][0], mtx.m[1][0], mtx.m[2][0]);
		const float fScale = vAxis.Length();
		if(fScale <= 1.0e-6f) return 1.0f;
		vAxis = vAxis / fScale;

		cVector3f vToEmitter = GetEmitterPoint(avPos) - avPos;
		const float fDist = vToEmitter.Length();
		if(fDist <= 1.0e-6f) return 1.0f; // on the tube itself
		return CappedTubeFactor(cMath::Vector3Dot(vToEmitter / fDist, vAxis));
	}

	//-----------------------------------------------------------------------

	void cLightPoint::UpdateBoundingVolume()
	{
		// A tube lights its radius from anywhere along its segment.
		// A box lights its radius from anywhere inside it: grow by its half diagonal.
		const float fSourceExtent = IsBox() ? (mvSourceBox*0.5f).Length() : mfSourceLength*0.5f;
		mBoundingVolume.SetSize((GetRadius() + fSourceExtent)*2);
		mBoundingVolume.SetPosition(GetWorldPosition());
	}
	//-----------------------------------------------------------------------

}
