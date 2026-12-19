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

#ifndef HPL_LIGHT_POINT_H
#define HPL_LIGHT_POINT_H

#include "scene/Light.h"

namespace hpl {
  class ReflectContext;

	//------------------------------------------

	// A point light. It carries BOTH backends' tuning and resolves one per
	// query, so there is no separate legacy/ray-traced class any more.
	class cLightPoint : public iLight
	{
	public:
		static void Reflect(hpl::ReflectContext& context);
		cLightPoint(tString asName, cResources *apResources);

		// Cylinder (tube) light: length of the emitter segment along the light's
		// local X axis, centred on its position (world units). 0 = a point light.
		// The tube's radius is the light's SourceRadius; the reach (Radius) is
		// measured from the segment, so the lit volume is a capsule.
		void SetSourceLength(float afX);
		inline float GetSourceLength() const { return mfSourceLength; }
		inline bool IsCylinder() const { return mfSourceLength > 0.0f; }

		// Cylinder only: when set, the tube's end discs do not emit — only its
		// side, so the light fades toward the axis past each end (see
		// CappedTubeFactor). Off: the ends shine like a capsule's.
		void SetCapEnds(bool abX) { mbCapEnds = abX; }
		inline bool GetCapEnds() const { return mbCapEnds; }
		// Light scale at avPos from the capped ends: 1 for an uncapped tube or a
		// point light, else sin of the angle between the tube axis and the
		// direction to its emitter point (CappedTubeFactor).
		float GetCapFactor(const cVector3f &avPos);

		// Box emitter light: full size of an oriented box in the light's local
		// axes, centred on its position. Every face emits (a light panel or a
		// glowing block). Zero = no box. Scales with the entity like a tube's
		// length. Exclusive with SourceLength: setting a box clears the tube.
		void SetSourceBox(const cVector3f &avSize);
		inline const cVector3f &GetSourceBox() const { return mvSourceBox; }
		inline bool IsBox() const { return mvSourceBox.x > 0.0f && mvSourceBox.y > 0.0f && mvSourceBox.z > 0.0f; }
		// World-space box: unit axes (columns of the light's world matrix) and
		// half extents with the entity scale applied. False when not a box.
		bool GetWorldSourceBox(cVector3f avAxes[3], cVector3f &avHalf);

		// World-space point the light shines from as seen from avPos: its
		// position, for a tube the closest point on its segment, for a box the
		// closest point in the box. Mirrors PointLight.emitterPoint in
		// ILight.slang.
		cVector3f GetEmitterPoint(const cVector3f &avPos);

	protected:
		void UpdateBoundingVolume() override;

		float mfSourceLength = 0.0f;
		bool mbCapEnds = false;
		cVector3f mvSourceBox = cVector3f(0.0f);
	};

	// The shape used to be split into an interface plus two classes; plenty of
	// code still spells the pointer this way.
	typedef cLightPoint iLightPoint;

};
#endif // HPL_LIGHT_POINT_H
