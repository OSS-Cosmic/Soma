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

 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef HPL_PARTICLE_LIFE_CURVE_H
#define HPL_PARTICLE_LIFE_CURVE_H

#include "graphics/Color.h"
#include "math/Math.h"

namespace hpl {

	// Retail converts the interpolated colour and the system tint independently.
	// Start brightness is stored as sqrt(brightness) in the authored RGB.
	inline cColor ParticleLinearColor(cColor color, float brightness = 1.0f)
	{
		color.r *= color.r * brightness;
		color.g *= color.g * brightness;
		color.b *= color.b * brightness;
		return color;
	}

	// A light linked to a particle system (map ConnectLight) scales the system's
	// own colour (UpdateGraphicsForViewport, 0x100703bb0). aLight is the light's
	// linear colour times its brightness; its alpha is not used. Additive
	// particles take it as it is. Other blend modes turn a light below full
	// strength into coverage, so a dim lamp fades its dust instead of
	// blackening it.
	inline cColor ParticleApplyConnectedLight(const cColor& aColor, const cColor& aLight, bool abAdditive)
	{
		const float fMax = cMath::Max(aLight.r, cMath::Max(aLight.g, aLight.b));
		if(abAdditive || fMax > 1.0f)
			return cColor(aColor.r * aLight.r, aColor.g * aLight.g, aColor.b * aLight.b, aColor.a);
		if(!(fMax > 0.0f))
			return cColor(0, 0, 0, 0);
		return cColor(aColor.r * aLight.r / fMax, aColor.g * aLight.g / fMax,
					  aColor.b * aLight.b / fMax, aColor.a * fMax);
	}

	// Retail sizes a particle by its system's world scale: width by the mean of
	// the X and Z scales, height by the Y scale.
	inline cVector2f ParticleWorldSizeScale(const cMatrixf& a_mtxWorld)
	{
		auto AxisLength = [&](int c) {
			return cVector3f(a_mtxWorld.m[0][c], a_mtxWorld.m[1][c], a_mtxWorld.m[2][c]).Length();
		};
		return cVector2f((AxisLength(0) + AxisLength(2)) * 0.5f, AxisLength(1));
	}

	// Start -> middle -> end curve over a particle's normalized age afT (0..1),
	// as used for size, colour and velocity. The middle value holds from
	// afMiddleTime for afMiddleLength; each ramp is eased on its own.
	template<class T>
	T EvalParticleLifeCurve(float afT, const T& aStart, const T& aMiddle, const T& aEnd,
							float afMiddleTime, float afMiddleLength,
							eEasing aStartToMiddle, eEasing aMiddleToEnd)
	{
		if(afT < afMiddleTime)
		{
			const float fE = cMath::Easing(aStartToMiddle, afT / afMiddleTime);
			return aStart * (1 - fE) + aMiddle * fE;
		}
		const float fMiddleEnd = afMiddleTime + afMiddleLength;
		if(afT < fMiddleEnd)
			return aMiddle;

		const float fEndLength = 1 - fMiddleEnd;
		const float fE = fEndLength > 0 ? cMath::Easing(aMiddleToEnd, (afT - fMiddleEnd) / fEndLength) : 1.0f;
		return aMiddle * (1 - fE) + aEnd * fE;
	}

} // namespace hpl

#endif // HPL_PARTICLE_LIFE_CURVE_H
