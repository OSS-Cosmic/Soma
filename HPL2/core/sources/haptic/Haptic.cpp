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

#include "haptic/Haptic.h"
#include "system/LowLevelSystem.h"
#include "haptic/LowLevelHaptic.h"


namespace hpl {

	bool cHaptic::mbIsUsed = false;

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cHaptic::cHaptic(iLowLevelHaptic *apLowLevelHaptic) : iUpdateable("HPL_Haptic")
	{
		mpLowLevelHaptic = apLowLevelHaptic;
	}

	//-----------------------------------------------------------------------

	cHaptic::~cHaptic()
	{
		HPL_Info("Haptic", "Exiting Haptic Module");
		HPL_Info("Haptic", "--------------------------------------------------------");

		HPL_Info("Haptic", "--------------------------------------------------------\n\n");
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cHaptic::Update(float afTimeStep)
	{
		if(mbIsUsed==false) return;

		mpLowLevelHaptic->Update(afTimeStep);
	}

	//-----------------------------------------------------------------------

	void cHaptic::Init(cResources *apResources)
	{
		if(mbIsUsed==false) return;

		HPL_Info("Haptic", "Initializing Haptic Module");
		HPL_Info("Haptic", "--------------------------------------------------------");

		if(mpLowLevelHaptic->Init(apResources)==false)
		{
			SetIsUsed(false);
		}
		
		HPL_Info("Haptic", "--------------------------------------------------------\n\n");
	}

	//-----------------------------------------------------------------------

}
