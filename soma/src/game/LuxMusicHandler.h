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

#ifndef LUX_MUSIC_HANDLER_H
#define LUX_MUSIC_HANDLER_H

namespace hpl { class IReflection; }

//----------------------------------------------

#include "LuxBase.h"

//----------------------------------------------

class cLuxMusic
{
friend class cLuxMusicHandler;
public:
	cLuxMusic();

	void Reset();

	tString msFile;
	bool mbLoop;
	bool mbResume;
	float mfVolume;
	bool mbSpecialEffect;	//If started by enemy close or similar.
};

//----------------------------------------

/** Looping music asked for by an entity (HPL3): the highest track priority plays. */
class cLuxMusicDynamicTrack
{
public:
	int mlEntityID = -1;	//-1: not tied to an entity
	int mlTrackPrio = 0;
	int mlMusicPrio = -1;
	tString msFile;
	float mfVolume = 0;
	float mfFadeInTime = 0;
	float mfFadeOutTime = 0;
};

//----------------------------------------


class cLuxMusicHandler : public iLuxUpdateable
{
friend class cLuxMusicHandler_SaveData;
public:	
  static void Reflect(hpl::IReflection& context);
	cLuxMusicHandler();
	~cLuxMusicHandler();
	
	void OnStart();
	void Update(float afTimeStep);
	void Reset();

	float GetVolumeMul(){ return mfVolumeMul;}

	int GetMaxPrio(){ return mlMaxPrio;}
	int GetCurrentMaxPrio(){ return mlCurrentMaxPrio;}

	cLuxMusic* GetMusic(int alPrio){ return &mvGameMusic[alPrio]; }

	void OnMapEnter(cLuxMap *apMap);
	void OnMapLeave(cLuxMap *apMap);

	void Play(const tString &asFile, bool abLoop,float afVolume, float afFadeTime, int alPrio, bool abResume, bool abSpecialEffect);
	void Stop(float afFadeTime, int alPrio);

	/** Adds the entity's track or changes the one it has. It ends when removed or when the entity is gone. */
	void AddDynamicTrack(const cLuxMusicDynamicTrack& aTrack);
	void RemoveDynamicTrack(int alEntityID);
 
private:
	void PlayHighestPriority();
	void UpdateDynamicTracks();

	//////////////////
	// Data
	cMusicHandler *mpMusicHandler;
	int mlMaxPrio;
	float mfVolumeMul;

	//////////////////
	// Variables
	std::vector<cLuxMusic> mvGameMusic;
	
	int mlCurrentMaxPrio;

	std::vector<cLuxMusicDynamicTrack> mvDynamicTracks;
	cLuxMusicDynamicTrack mPlayingTrack;	//No file if no dynamic track plays

};

//----------------------------------------------


#endif // LUX_MUSIC_HANDLER_H
