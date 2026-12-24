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

#include "sound/Sound.h"
#include "engine/Interface.h"
#include "engine/Settings.h"
#include "system/LowLevelSystem.h"
#include "sound/LowLevelSound.h"
#include "resources/Resources.h"
#include "sound/SoundHandler.h"
#include "sound/MusicHandler.h"


namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cSound::cSound(iLowLevelSound *apLowLevelSound) : iUpdateable("HPL_Sound")
	{
		mpLowLevelSound = apLowLevelSound;
	}

	//-----------------------------------------------------------------------

	cSound::~cSound()
	{
		HPL_Info("Sound", "Exiting Sound Module");
		HPL_Info("Sound", "--------------------------------------------------------");

		hplDelete(mpSoundHandler);
		hplDelete(mpMusicHandler);

		HPL_Info("Sound", "--------------------------------------------------------\n\n");
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------

	void cSound::Update(float afTimeStep)
	{
		mpSoundHandler->Update(afTimeStep);
		mpMusicHandler->Update(afTimeStep);

		mpLowLevelSound->UpdateSound(afTimeStep);
	}

	//-----------------------------------------------------------------------

	void cSound::Init(cResources *apResources, const cEngineInitVars::cSoundVars& aVars)
	{
		mpResources = apResources;

		HPL_Info("Sound", "Initializing Sound Module");
		HPL_Info("Sound", "--------------------------------------------------------");

		mpLowLevelSound->Init(	aVars.mlSoundDeviceID, aVars.mbUseEnvironmentalAudio, aVars.mbUseHRTF,
								aVars.mlMaxChannels, aVars.mlStreamUpdateFreq, aVars.mbUseThreading,
								aVars.mbUseVoiceManagement, aVars.mlMaxMonoChannelsHint, aVars.mlMaxStereoChannelsHint,
								aVars.mlStreamBufferSize, aVars.mlStreamBufferCount, aVars.mbLowLevelLogging);
		
		if(cSettings *pSettings = Interface<cSettings>::Get())
		{
			mpLowLevelSound->SetVolume(pSettings->sound.volume);
			mSettingsHandler = Event<cSettingsChange&>::Handler([this](cSettingsChange& aChange) {
				if(aChange.Has(eSetting_Volume)) mpLowLevelSound->SetVolume(Interface<cSettings>::Get()->sound.volume);
			});
			mSettingsHandler.Connect(pSettings->OnChanged());
		}

		mpSoundHandler = hplNew( cSoundHandler, (mpLowLevelSound, mpResources) );
		mpMusicHandler = hplNew( cMusicHandler, (mpLowLevelSound, mpResources) );

		HPL_Info("Sound", "--------------------------------------------------------\n\n");
	}
	
	//-----------------------------------------------------------------------

}
