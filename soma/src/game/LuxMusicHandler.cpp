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

#include "LuxMusicHandler.h"

#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxPlayer.h"


//////////////////////////////////////////////////////////////////////////
// MUSIC
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxMusic::cLuxMusic()
{
	Reset();
}

void cLuxMusic::Reset()
{
	msFile = "";
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxMusicHandler::cLuxMusicHandler() : iLuxUpdateable("LuxMusicHandler")
{
	mpMusicHandler = Interface<cEngine>::Get()->GetSound()->GetMusicHandler();

	mlMaxPrio = 10;
	mfVolumeMul = Interface<cLuxBase>::Get()->mpGameCfg->GetFloat("Sound","InGameMusicVolume",1.0f);

	mvGameMusic.resize(mlMaxPrio+1);

}

//-----------------------------------------------------------------------

cLuxMusicHandler::~cLuxMusicHandler()
{
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMusicHandler::OnStart()
{
	
}

//-----------------------------------------------------------------------

void cLuxMusicHandler::Reset()
{
	for(size_t i=0; i< mvGameMusic.size(); ++i)
	{
		mvGameMusic[i].Reset();
	}

	mlCurrentMaxPrio = -1;

	mvDynamicTracks.clear();
	mPlayingTrack = cLuxMusicDynamicTrack();
	mpMusicHandler->SetVolumeMul(1.0f);

	Interface<cEngine>::Get()->GetSound()->GetMusicHandler()->ResetResumeData();

}

//-----------------------------------------------------------------------

void cLuxMusicHandler::Update(float afTimeStep)
{
	if(Interface<cLuxBase>::Get()->mpPlayer->IsDead()) return;

	UpdateDynamicTracks();

	///////////////////////////////////
	//Check if current song is over
	if(mlCurrentMaxPrio >=0)
	{
		if(mpMusicHandler->GetCurrentSong()==NULL)
		{
			mvGameMusic[mlCurrentMaxPrio].msFile = "";
			mlCurrentMaxPrio = -1;
			PlayHighestPriority();
		}
	}
}


//-----------------------------------------------------------------------

void cLuxMusicHandler::Play(const tString &asFile, bool abLoop,float afVolume, float afFadeTime, int alPrio, bool abResume, bool abSpecialEffect)
{
	if(alPrio> mlMaxPrio) alPrio = mlMaxPrio;

	if(mvGameMusic[alPrio].msFile == asFile) return;

	float fVolume = afVolume * mfVolumeMul;

	//If higher or equal to song playing, start playing
	if(mlCurrentMaxPrio <= alPrio)
	{
		float fFadeSpeed = fVolume / afFadeTime;
		mpMusicHandler->Play(asFile,fVolume,fFadeSpeed,abLoop, abResume);
		mlCurrentMaxPrio = alPrio;
	}

	//Set game music properites
	mvGameMusic[alPrio].mbSpecialEffect = abSpecialEffect;
	mvGameMusic[alPrio].mbLoop = abLoop;
	mvGameMusic[alPrio].mbResume = abResume;
	mvGameMusic[alPrio].mfVolume = fVolume;
	mvGameMusic[alPrio].msFile = asFile;
}

//-----------------------------------------------------------------------

void cLuxMusicHandler::Stop(float afFadeTime, int alPrio)
{
	if(alPrio> mlMaxPrio) alPrio = mlMaxPrio;

	//Check if there is any song playing at this prio
	if(mvGameMusic[alPrio].msFile != "")
	{
		mvGameMusic[alPrio].msFile = "";

		//Check the current song playing is this
		if(alPrio == mlCurrentMaxPrio)
		{
			float fFadeSpeed = mvGameMusic[alPrio].mfVolume / afFadeTime;
			mpMusicHandler->Stop(fFadeSpeed);

			//Play next song in priority if there is any.
			mlCurrentMaxPrio = -1;
			PlayHighestPriority();
		}
	}
}

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

void cLuxMusicHandler::OnMapEnter(cLuxMap *apMap)
{
	for(int i=8; i<mlMaxPrio; ++i) Stop(2.0f, i);

	//Update(2.0f);
}

void cLuxMusicHandler::OnMapLeave(cLuxMap *apMap)
{
	for(int i=8; i<mlMaxPrio; ++i) Stop(2.0f, i);


	// Entity ids belong to the map.
	mvDynamicTracks.clear();

	for(int i=0; i<60; ++i)Update(0.1f);
}

//-----------------------------------------------------------------------

void cLuxMusicHandler::AddDynamicTrack(const cLuxMusicDynamicTrack& aTrack)
{
	for(cLuxMusicDynamicTrack& track : mvDynamicTracks)
	{
		if(track.mlEntityID == aTrack.mlEntityID)
		{
			track = aTrack;
			return;
		}
	}
	mvDynamicTracks.push_back(aTrack);
}

//-----------------------------------------------------------------------

void cLuxMusicHandler::RemoveDynamicTrack(int alEntityID)
{
	for(size_t i=0; i<mvDynamicTracks.size(); ++i)
	{
		if(mvDynamicTracks[i].mlEntityID == alEntityID)
		{
			mvDynamicTracks.erase(mvDynamicTracks.begin()+i);
			return;
		}
	}
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

// Retail cLuxMusicHandler::VariableUpdate (0x178c10).
void cLuxMusicHandler::UpdateDynamicTracks()
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	const cLuxMusicDynamicTrack *pBest = NULL;
	for(size_t i=0; i<mvDynamicTracks.size(); )
	{
		const int lID = mvDynamicTracks[i].mlEntityID;
		if(lID >= 0)
		{
			iLuxEntity *pEntity = pMap ? pMap->GetEntityByID(lID) : NULL;
			if(pEntity==NULL || pEntity->GetDestroyMe())
			{
				mvDynamicTracks.erase(mvDynamicTracks.begin()+i);
				continue;
			}
		}
		++i;
	}
	// The latest one wins between equal priorities.
	for(const cLuxMusicDynamicTrack& track : mvDynamicTracks)
		if(pBest==NULL || track.mlTrackPrio >= pBest->mlTrackPrio) pBest = &track;

	if(pBest==NULL)
	{
		if(mPlayingTrack.msFile != "")
		{
			Stop(mPlayingTrack.mfFadeOutTime, mPlayingTrack.mlMusicPrio);
			mPlayingTrack = cLuxMusicDynamicTrack();
		}
		return;
	}

	if(	pBest->mlEntityID == mPlayingTrack.mlEntityID && pBest->msFile == mPlayingTrack.msFile &&
		pBest->mfVolume == mPlayingTrack.mfVolume) return;

	if(mPlayingTrack.msFile != "" && mPlayingTrack.mlMusicPrio != pBest->mlMusicPrio)
		Stop(pBest->mfFadeInTime, mPlayingTrack.mlMusicPrio);

	const cLuxMusicDynamicTrack track = *pBest;
	Play(track.msFile, true, track.mfVolume, track.mfFadeInTime, track.mlMusicPrio, true, true);
	mPlayingTrack = track;
}

//-----------------------------------------------------------------------

void cLuxMusicHandler::PlayHighestPriority()
{
	for(int i= mlMaxPrio; i>=0; --i)
	{
		if(mvGameMusic[i].msFile != "")
		{
			//If looped, play
			if(mvGameMusic[i].mbLoop)
			{
				mpMusicHandler->Play(	mvGameMusic[i].msFile, mvGameMusic[i].mfVolume,	0.3f,true, mvGameMusic[i].mbResume);
				mlCurrentMaxPrio = (int)i;
				break;
			}
			//If not looped remove
			else
			{
				mvGameMusic[i].msFile = "";
			}
		}
	}
}

//-----------------------------------------------------------------------

