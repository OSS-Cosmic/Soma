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

#ifndef HPL_MOUSE_H
#define HPL_MOUSE_H

#include "input/InputTypes.h"
#include "input/InputDevice.h"
#include "math/MathTypes.h"

namespace hpl {
  class IReflection;

	class iMouse : public iInputDevice
	{
	public:
		static void Reflect(hpl::IReflection& context);
		iMouse(tString asName);
		virtual ~iMouse(){}

		/**
		 * Check if a mouse button is down
		 * \param eMouseButton the button to check
		 * \return 
		 */
		virtual bool ButtonIsDown(eMouseButton)=0;
		/**
		 * Get the absolute pos of the mouse.
		 * \return 
		 */
		virtual cVector2l GetAbsPosition()=0;
		/**
		 * Move the mouse to an absolute pos in the window. Pending relative movement is dropped.
		 */
		virtual void SetAbsPosition(const cVector2l& avPos)=0;
		/**
		 * Get the relative movement.
		 * \return 
		 */
		virtual cVector2l GetRelPosition()=0;
		/**
		 * How far the player moved the mouse in the last update. Unlike GetRelPosition() reading it
		 * does not clear it, and movement made by SetAbsPosition() is left out.
		 */
		virtual cVector2f GetMovement()=0;
		/**
		 * \param eMouseButton The button to change to string.
		 * \return The name of the button as a string. 
		 */
		virtual tString ButtonToString(eMouseButton);
		/**
		 * \param tString Name of the button
		 * \return enum of the button.
		 */
		virtual eMouseButton StringToButton(const tString&);
	};

};

#endif // HPL_MOUSE_H
