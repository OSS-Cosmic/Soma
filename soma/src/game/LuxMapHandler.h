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

#ifndef LUX_MAP_HANDLER_H
#define LUX_MAP_HANDLER_H

//----------------------------------------------

#include "LuxBase.h"
#include <memory>

//----------------------------------------------

class cLuxMap;
class cLuxSavedGameMapCollection;
class cLuxModelCache;
class cLuxPostEffect_MenuBackdrop;
class cLuxSoundReactions;

namespace hpl { struct WorldDrawCtx; }

//----------------------------------------------

// Which look the live menu backdrop applies to the (paused) gameplay viewport.
enum eLuxMenuBackdrop
{
	eLuxMenuBackdrop_Blur,        // escape / in-game menu
	eLuxMenuBackdrop_Desaturate,  // inventory / journal
};

typedef std::vector<cLuxMap*> tLuxMapList;
typedef tLuxMapList::iterator tLuxMapListIt;

//----------------------------------------------

class cLuxMapHandler_ChangeMap
{
public:
	cLuxMapHandler_ChangeMap() : mbActive(false){}

	bool mbActive;
	tString msMapFile;
	tString msStartPos;
	tString msTransferArea;
	tString msSound;
};

//----------------------------------------------

class cLuxMapHandler : public iLuxUpdateable
{
public:	
	cLuxMapHandler();
	~cLuxMapHandler();
	
	void OnStart();
	void Update(float afTimeStep);
	void PostUpdate(float afTimeStep);
	void Reset();
    void OnQuit();

	void LoadUserConfig();
	/** Retail cLuxMapHandler::OnAction: forwards to the current map's script class. */
	void OnAction(int alAction, bool abPressed) override;
	void SaveUserConfig();

	void CreateDataCache();
	void DestroyDataCache();


	void SetUpdateActive(bool abX);
	/** The world runs in the game container, unless the game or its updates are paused. */
	void UpdateWorldActive();
	
	void RenderSolid(DebugDraw* apDebugDraw);

	void OnEnterContainer(const tString& asOldContainer);
	void OnLeaveContainer(const tString& asNewContainer);

	/** With asTransferArea, an area both maps have, the player and the props in it keep their place
	 *  relative to the area, and asStartPos is only used if a map lacks the area. */
	void ChangeMap(const tString& asMapName, const tString& asStartPos, const tString& asStartSound, const tString& asEndSound, const tString& asTransferArea="");
	/** Whether the map being left or entered right now is changed through a transfer area. */
	bool MapChangeIsTransfer() const { return mbMapChangeIsTransfer; }
	/** The map scripts asked to preload, or "". Nothing is loaded ahead, but scripts only use a
	 *  transfer area for a map that is being preloaded. */
	const tString& GetPreloadMapName() const { return msPreloadMap; }
	void SetPreloadMapName(const tString& asMapName) { msPreloadMap = asMapName; }
	bool IsChangingMap() const { return mMapChangeData.mbActive; }

	bool MapIsLoaded(){ return mpCurrentMap != NULL;}

	cLuxMap* LoadMap(const tString& asName, bool abLoadEntities);
	void DestroyMap(cLuxMap* apMap, bool abRunScript);

	void SetCurrentMap(cLuxMap* apMap, bool abRunScript, bool abFirstTime, const tString& asPlayerPos);
	cLuxMap* GetCurrentMap(){ return mpCurrentMap;}

	cViewport* GetViewport(){ return mpViewport;}

	const tString& GetMapFolder(){ return msMapFolder;}
	void SetMapFolder(const tString& asFolder){ msMapFolder = asFolder;}

	void PauseSoundsAndMusic();
	void ResumeSoundsAndMusic();

	iPostEffect *GetPostEffect_ImageTrail(){ return mpPostEffect_ImageTrail;}
	iPostEffect *GetPostEffect_ToneMap(){ return mpPostEffect_ToneMap;}
	iPostEffect *GetPostEffect_Sepia(){ return mpPostEffect_Sepia;}
	iPostEffect *GetPostEffect_RadialBlur(){ return mpPostEffect_RadialBlur;}

	// Live menu backdrop control (replaces the old cLuxScreenCapture snapshot):
	// a menu enabling the backdrop makes the paused gameplay viewport render
	// blurred/desaturated behind its UI. Strength drives the fade-in crossfade.
	void EnableBackdrop(eLuxMenuBackdrop aType);
	void DisableBackdrop();
	void SetBackdropStrength(float afX);

	void ClearSaveMapCollection();
	cLuxSavedGameMapCollection *GetSavedMapCollection(){ return mpSavedGame;}
	void SetSavedMapCollection(cLuxSavedGameMapCollection *apMaps);

	tString FileToMapName(const tString& asFile);

	void SetShowCommentary(bool abX);
	bool GetShowCommentary(){ return mbShowCommentary;}

	void AppLostInputFocus();
	void AppGotInputFocus();

	//////////////////////////////////
	// Used to lock the SavedMapCollection
    iMutex *mpSavedGameMutex; 
private:
	void LoadMainConfig();
	void SaveMainConfig();

	void CheckMapChange(float afTimeStep);

	// RI path: debug overlays are enqueued into the global DebugDraw batcher
	// right before the renderer Draw — the renderer never runs
	// iRendererCallback messages. Handler auto-disconnects on destruction.
	void OnPreWorldDraw();
	EventHandler<const WorldDrawCtx&> mPreWorldDrawHandler;

	tString msMapFolder;

	cLuxModelCache *mpDataCache;

	cLuxMap* mpCurrentMap;

	tLuxMapList mlstMaps;

	cViewport *mpViewport;

	bool mbPausedSoundsAndMusic;

	bool mbUpdateActive;
	bool mbInGameContainer = true;

	bool mbShowCommentary;

	iPostEffect *mpPostEffect_ToneMap;
	iPostEffect *mpPostEffect_ImageTrail;
	iPostEffect *mpPostEffect_Sepia;
	iPostEffect *mpPostEffect_RadialBlur;
	std::unique_ptr<cLuxSoundReactions> mpSoundReactions;
	cLuxPostEffect_MenuBackdrop *mpPostEffect_MenuBackdrop; // game-owned; live menu backdrop

	/** The player's body and view, moved to where they belong in the new map. */
	struct cPlayerTransfer
	{
		cVector3f mvPosition, mvVelocity;
		float mfBodyYaw, mfBodyPitch, mfCameraYaw, mfCameraPitch;
		float mfForwardSpeed, mfRightSpeed;
		int mlSize;
	};
	bool TransferData(cLuxMap *apFrom, cLuxMap *apTo);
	void PlaceTransferredPlayer();

	cLuxMapHandler_ChangeMap mMapChangeData;
	bool mbMapChangeIsTransfer = false;
	tString msPreloadMap;
	cPlayerTransfer mPlayerTransfer;

	cLuxSavedGameMapCollection *mpSavedGame;
};

//----------------------------------------------


#endif // LUX_MAP_HANDLER_H
