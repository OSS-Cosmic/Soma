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

#include "scene/LightArea.h"

#include <cmath>
#include "graphics/Image.h"

#include "resources/XmlHelper.h"
#include "resources/TextureManager.h"
#include "resources/Resources.h"
#include "math/Math.h"

#include "scene/World.h"
#include "scene/Scene.h"
#include "engine/Engine.h"


namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cLightArea::cLightArea(tString asName, cResources *apResources) : iLight(asName,apResources)
	{
		mLightType = eLightType_Area;

		mfWidth = 1.0f;
		mfHeight = 1.0f;
		mfBarnDoorAngle = cMath::ToRad(45.0f);
		mfBarnDoorLength = 0.0f;

		UpdateBoundingVolume();
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cLightArea::SetWidth(float afX)
	{
		mfWidth = afX;
		mbUpdateBoundingVolume = true;
		SetTransformUpdated();
	}

	//-----------------------------------------------------------------------

	void cLightArea::SetHeight(float afX)
	{
		mfHeight = afX;
		mbUpdateBoundingVolume = true;
		SetTransformUpdated();
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cLightArea::ExtraXMLProperties(tinyxml2::XMLElement *apMainElem)
	{
		SetDisk(GetAttributeBool(apMainElem, "Disk", false));
		mfWidth = GetAttributeFloat(apMainElem, "SourceWidth", mfWidth);
		mfHeight = GetAttributeFloat(apMainElem, "SourceHeight", mfHeight);
		mfBarnDoorAngle = GetAttributeFloat(apMainElem, "BarnDoorAngle", mfBarnDoorAngle);
		mfBarnDoorLength = GetAttributeFloat(apMainElem, "BarnDoorLength", mfBarnDoorLength);
		mfBeamSpread = GetAttributeFloat(apMainElem, "BeamSpread", mfBeamSpread);
		mfPatternBlur = GetAttributeFloat(apMainElem, "PatternBlur", mfPatternBlur);

		// Optional source texture — stored in the base gobo slot (a generic 2D Image
		// resolved to a bindless slot in the renderer's area-light upload). Tints the
		// emission; does not affect shadows.
		tString sSourceTex = GetAttributeString(apMainElem, "SourceTexture");
		if(sSourceTex != "")
		{
			SharedResourceHandle<Image> pImage = mpTextureManager->Create2DImage(sSourceTex,true);
			if(pImage)
				SetGoboTexture(pImage.Release());
		}

		mbUpdateBoundingVolume = true;
	}

	//-----------------------------------------------------------------------

	void cLightArea::UpdateBoundingVolume()
	{
		// The reach is measured from the nearest point of the panel, so the cull
		// volume is the reach plus half the panel's diagonal. A scaled parent
		// scales the panel (BuildRectLight).
		const cMatrixf &world = GetWorldMatrix();
		const float fWidth = mfWidth * cVector3f(world.m[0][1], world.m[1][1], world.m[2][1]).Length();
		const float fHeight = mfHeight * cVector3f(world.m[0][2], world.m[1][2], world.m[2][2]).Length();
		const float fHalfSpan = 0.5f * std::sqrt(fWidth*fWidth + fHeight*fHeight);
		mBoundingVolume.SetSize((GetRadius() + fHalfSpan)*2.0f);
		mBoundingVolume.SetPosition(GetWorldPosition());
	}

	//-----------------------------------------------------------------------

}
