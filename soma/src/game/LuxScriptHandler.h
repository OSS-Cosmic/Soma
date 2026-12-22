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

#ifndef LUX_SCRIPT_HANDLER_H
#define LUX_SCRIPT_HANDLER_H

//----------------------------------------------

#include "LuxBase.h"

//----------------------------------------------

class cLuxScriptHandler : public iLuxUpdateable
{
	// HPL3 (SOMA) script API bindings reuse the Amnesia implementations below.
	friend struct Hpl3ScriptAccess;
public:	
	cLuxScriptHandler();
	~cLuxScriptHandler();

	void OnStart();
	void Update(float afTimeStep);
	void Reset();

	void OnDraw(float afFrameTime);

private:
	iLowLevelSystem *mpLowLevelSystem;

	//////////////////////////////////
	// Amnesia script function bodies, no longer registered with the script
	// engine. Kept for Hpl3ScriptAccess (Hpl3ScriptEntity.cpp).

	// Helpers
	static bool GetEntities(const tString& asName,tLuxEntityList &alstEntities, eLuxEntityType aType, int alSubType);
	static iLuxEntity* GetEntity(const tString& asName, eLuxEntityType aType, int alSubType);

	// Map
	static void __stdcall ChangeMap(std::string& asMapName, std::string& asStartPos, std::string& asStartSound, std::string& asEndSound);

	// Particles and sound
	static void __stdcall CreateParticleSystemAtEntity(std::string& asPSName, std::string& asPSFile, std::string& asEntity, bool abSavePS);
	static void __stdcall CreateParticleSystemAtEntityExt(	std::string& asPSName, std::string& asPSFile, std::string& asEntity, bool abSavePS, float afR, float afG, float afB, float afA,
															bool abFadeAtDistance, float afFadeMinEnd, float afFadeMinStart, float afFadeMaxStart, float afFadeMaxEnd);
	static void __stdcall PlaySoundAtEntity(std::string& asSoundName, std::string& asSoundFile, std::string& asEntity, float afFadeTime, bool abSaveSound);
	static void __stdcall StopSound(std::string& asSoundName, float afFadeTime);

	// Entities
	static void __stdcall SetEntityActive(std::string& asName, bool abActive);
	static void __stdcall SetEntityPlayerLookAtCallback(std::string& asName, std::string& asCallback, bool abRemoveWhenLookedAt);
	static void __stdcall SetEntityPlayerInteractCallback(std::string& asName, std::string& asCallback, bool abRemoveOnInteraction);
	static void __stdcall SetEntityInteractionDisabled(std::string& asName, bool abDisabled);
	static void __stdcall AddEntityCollideCallback(std::string& asParentName, std::string& asChildName, std::string& asFunction, bool abDeleteOnCollide, int alStates);
};

//----------------------------------------------


#endif // LUX_SCRIPT_HANDLER_H
