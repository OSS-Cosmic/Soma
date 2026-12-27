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

#ifndef HPL_ENGINE_FILE_LOADING_H
#define HPL_ENGINE_FILE_LOADING_H

#include "system/SystemTypes.h"
#include "math/MathTypes.h"
#include "graphics/GraphicsTypes.h"
#include "resources/ResourcesTypes.h"

namespace tinyxml2 { class XMLElement; }

namespace hpl {

	//----------------------------

	class iEntity3D;
	class iLight;
	class cBillboard;
	class cLensFlare;
	class cSoundEntity;
	class cParticleSystem;
	class cWorld;
	class cResources;
	struct cFogNoise;
	class cFogArea;
	class cLightExcludeBox;
	class cGraphics;
	class cMesh;

	//----------------------------

	//----------------------------

	// Typed reads of one light element's attributes, for
	// cEngineFileLoading::LoadLight. Named Get* so none of them collide with
	// the Bool / Color macros X11 headers drag in.
	class cLightElementAttributes
	{
	public:
		cLightElementAttributes(tinyxml2::XMLElement* apElement);

		bool		Has(const tString& asName) const;
		tString		GetStr(const tString& asName, const tString& asDefault="") const;
		float		GetFloat(const tString& asName, float afDefault=0) const;
		int			GetInt(const tString& asName, int alDefault=0) const;
		bool		GetBool(const tString& asName, bool abDefault=false) const;
		cColor		GetColor(const tString& asName, const cColor& aDefault=cColor(0,0)) const;
		cVector3f	GetVec3(const tString& asName, const cVector3f& avDefault=cVector3f(0)) const;

		// Warns about every Re_ attribute but Re_SourceRadius: nothing reads them,
		// so a file from before the Re_ photometry was dropped lights differently.
		void	WarnAboutUnusedOverrides(const tString& asLightName) const;

	private:
		tinyxml2::XMLElement* mpElement;
	};

	//----------------------------

	class cEngineFileLoading
	{
	public:
		static cFogNoise LoadFogNoise(tinyxml2::XMLElement* apElement);
		static cFogArea* LoadFogArea(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld, bool abStatic);
		// <LightExclude>: an axis-aligned world box (WorldPos centre, Scale size)
		// and the lights it excludes from shadow and/or GI bounce.
		static cLightExcludeBox* LoadLightExclude(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld);
		static cParticleSystem* LoadParticleSystem(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld,
											tEFL_LightBillboardConnectionList *apLightConnections=NULL);
		static cSoundEntity* LoadSound(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld);
		static cLensFlare* LoadLensFlare(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld, cResources *apResources);

		static cBillboard* LoadBillboard(	tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld, cResources *apResources, bool abStatic,
											tEFL_LightBillboardConnectionList *apLightBillboardList=NULL);
		static iLight* LoadLight(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld, cResources *apResources, bool abStatic);

		static cMesh* LoadDecalMeshHelper(tinyxml2::XMLElement* apElement, cGraphics* apGraphics, cResources* apResources, const tString& asName, const tString& asMaterial, const cColor& aColor);

	private:
		static void SetupWorldEntity(iEntity3D *apEntity, tinyxml2::XMLElement* apElement);
		
	};
};
#endif // HPL_ENGINE_FILE_LOADING_H
