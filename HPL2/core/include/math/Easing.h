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

#ifndef HPL_MATH_EASING_H
#define HPL_MATH_EASING_H

namespace hpl {

	// Easing curves shared by ImGui fades and particle curves. The order is
	// the HPL3 order: .ps files and scripts store the names, and script code
	// passes the values.
	enum eEasing
	{
		eEasing_Linear,
		eEasing_SineIn, eEasing_SineOut, eEasing_SineInOut,
		eEasing_QuadIn, eEasing_QuadOut, eEasing_QuadInOut,
		eEasing_CubicIn, eEasing_CubicOut, eEasing_CubicInOut,
		eEasing_QuartIn, eEasing_QuartOut, eEasing_QuartInOut,
		eEasing_QuintIn, eEasing_QuintOut, eEasing_QuintInOut,
		eEasing_ExpoIn, eEasing_ExpoOut, eEasing_ExpoInOut,
		eEasing_CircIn, eEasing_CircOut, eEasing_CircInOut,
		eEasing_BackIn, eEasing_BackOut, eEasing_BackInOut,
		eEasing_ElasticIn, eEasing_ElasticOut, eEasing_ElasticInOut,
		eEasing_BounceIn, eEasing_BounceOut, eEasing_BounceInOut,
		eEasing_LastEnum
	};

} // namespace hpl

#endif // HPL_MATH_EASING_H
