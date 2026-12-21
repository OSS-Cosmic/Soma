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

#include "resources/SoundEntityManager.h"

#include "system/String.h"
#include "sound/Sound.h"
#include "resources/Resources.h"
#include "sound/SoundEntityData.h"
#include "system/LowLevelSystem.h"
#include "sound/SoundHandler.h"
#include "sound/SoundChannel.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cSoundEntityManager::cSoundEntityManager(cSound* apSound,cResources *apResources)
		: iResourceManager(apResources->GetFileSearcher(), apResources->GetLowLevel(),
							apResources->GetLowLevelSystem())
	{
		mpSound = apSound;
		mpResources = apResources;
	}

	cSoundEntityManager::~cSoundEntityManager()
	{
        DestroyAll();

		HPL_Info("Resources", " Done with sound entities");
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	// An extension-less name with no matching .snt is an HPL3 FMOD event path.
	static bool IsFmodEventName(const tString& asName)
	{
		return cString::GetFileExt(asName)=="" && asName.find('/') != tString::npos;
	}

	//-----------------------------------------------------------------------

	void cSoundEntityManager::Preload(const tString& asFile)
	{
		cSoundEntityData *pData = CreateSoundEntity(asFile);
		if(pData == NULL) {
			if(IsFmodEventName(asFile)) return;
			HPL_Warning("Resources", false, "Couldn't preload sound entity '%s'",asFile.c_str());
			return;
		}

		pData->PreloadSounds();
	}

	//-----------------------------------------------------------------------

	cSoundEntityData* cSoundEntityManager::CreateSoundEntity(const tString& asName)
	{
		tWString sPath;
		cSoundEntityData* pSoundEntity;
		tString asNewName;
		
		BeginLoad(asName);

		asNewName = cString::SetFileExt(asName,"snt");
		
		pSoundEntity = static_cast<cSoundEntityData*>(this->FindLoadedResource(asNewName,sPath));

		if(pSoundEntity==NULL && sPath!=_W(""))
		{
			pSoundEntity = hplNew( cSoundEntityData, (asNewName, mpResources,mpSound) );

			if(pSoundEntity->CreateFromFile(sPath))
			{
				AddResource(pSoundEntity);
			}
			else
			{
				hplDelete(pSoundEntity);
				pSoundEntity =NULL;
			}
		}
		
		if(pSoundEntity)pSoundEntity->AddReference();
		else if(sPath==_W("") && IsFmodEventName(asName))
		{
			// SOMA (HPL3) data names FMOD events ("bank/group/event") where HPL2
			// expects .snt files. There is no FMOD backend: say so once.
			static bool bLogged = false;
			if(bLogged==false)
			{
				HPL_Info("Resources", "  Sound '%s' looks like an FMOD event; FMOD sounds are not supported and are skipped", asName.c_str());
				bLogged = true;
			}
		}
		else HPL_Error("Resources", false, "Couldn't create SoundEntity '%s'",asNewName.c_str());
		
		EndLoad();
		return pSoundEntity;
	}

	//-----------------------------------------------------------------------

	void cSoundEntityManager::Unload(iResourceBase* apResource)
	{

	}
	//-----------------------------------------------------------------------

	//-----------------------------------------------------------------------
}
