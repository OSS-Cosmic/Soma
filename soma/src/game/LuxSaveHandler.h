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

#ifndef LUX_SAVE_HANDLER_H
#define LUX_SAVE_HANDLER_H

namespace hpl { class IReflection; }

//----------------------------------------------

#include "LuxBase.h"

//----------------------------------------------

class cLuxSaveGame_SaveData;

//----------------------------------------------

class cLuxSaveHandlerThreadClass : public iThreadClass
{
public:
	cLuxSaveHandlerThreadClass();
	~cLuxSaveHandlerThreadClass();

	bool IsRunning();

	void SetUpThread();
	void Save(cLuxSaveGame_SaveData* apSaveData, const tWString& asFile);

	void ProcessPendingSaves();

	void UpdateThread();

protected:
	iMutex* mpSaveMutex;
	iThread* mpThread;
	std::vector<cLuxSaveGame_SaveData*> mvSaveData;
	tWStringVec mvSaveFileNames;
};

//----------------------------------------------

class cLuxSaveHandler : public iLuxUpdateable
{
public:	
  static void Reflect(hpl::IReflection& context);
	cLuxSaveHandler();
	~cLuxSaveHandler();

	void OnStart();
	void Update(float afTimeStep);
	void Reset();

	void SaveGameToFile(const tWString& asFile, bool abSaveSnapshot=false);
	bool LoadGameFromFile(const tWString& asFile);
	/** Goes back to the main menu after a load from the menu failed (game containers were already reset). */
	void ReturnToMainMenuAfterFailedLoad();

	bool AutoSave(bool abSaveCheckpoint=false);

	//////////////////////
	// Script API. File names are relative to the profile's save folder. Saving and loading waits for
	// Update, when no script is running.

	/** The newest state goes to an AutoSave file and for a checkpoint also to CheckPoint.sav. */
	bool ScriptAutoSave(bool abSaveCheckpoint, bool abDelayed);
	void DelayedSaveGameToFile(const tWString& asFile, bool abSaveAsCheckpoint);
	/** When the game runs again the callback is called like cScript_RunGlobalFunc(object, "", function).
	 *  abWaitAfterHeader waits for ContinueLoading before the map is loaded, abWaitAfterLoad keeps the
	 *  game paused until StartLoadedGame. */
	void DelayedLoadGameFromFile(const tWString& asFile, const tString& asCallbackObject, const tString& asCallbackFunc,
								 bool abWaitAfterHeader, bool abWaitAfterLoad);
	bool IsDoneLoadingHeader();
	/** A delayed load was requested and has not replaced the current game yet. */
	bool IsLoadPending() const { return mLoadPhase == eLoadPhase_Header || mLoadPhase == eLoadPhase_Map; }
	void ContinueLoading(bool abDisableWaits);
	bool IsDoneLoadingSavedGame();
	void StartLoadedGame();
	/** Entry in the "LoadGame" language category. Each error is given once. */
	bool HasLoadError(tString& asError);
	void DeleteSaveFile(const tWString& asFile);
	/** Newest first. */
	void GetSaveFiles(tWStringVec& avNames, tStringVec& avDates, tWStringVec& avFiles);
	bool AutoLoad(bool abResetProgressLogger);

	bool SaveFileExists();

	//////////////////////
	// HARDMODE

	bool HardModeSave();

	//////////////////////

	cLuxSaveGame_SaveData *CreateSaveGameData();
	bool LoadSaveGameData(cLuxSaveGame_SaveData *apSave);

	tWString GetProperSaveName(const tWString& asFile);

	cLuxSaveHandlerThreadClass* GetThreadClass() { return &mSaveHandlerThreadClass; }
private:
	enum eLoadPhase { eLoadPhase_None, eLoadPhase_Header, eLoadPhase_Map, eLoadPhase_Loaded };

	/** For saves with script state: loads the map as when it is entered and puts the save on top. */
	bool LoadScriptedGame(cLuxSaveGame_SaveData *apSave, class cLuxScriptState &aState);
	void UpdateDelayedLoad();
	/** False with a message if this is no moment to save. */
	bool CanSave();

	tWString GetSaveName(const tWString &asPrefix);
	void DeleteOldestSaveFiles(const tWString &asFolder, int alMax);
	tWString GetNewestSaveFile(const tWString &asFolder);

	bool mbInitialized;
	bool mbStartThread;

	cDate mLatestSaveDate;
	int mlMaxAutoSaves;
	int mlSaveNameCount;

	cLuxSaveHandlerThreadClass mSaveHandlerThreadClass;

	bool mbAutoSavePending = false;
	bool mbAutoSaveCheckpoint = false;
	tWStringVec mvPendingSaves;

	eLoadPhase mLoadPhase = eLoadPhase_None;
	cLuxSaveGame_SaveData *mpLoadData = NULL;
	tWString msLoadFile;
	tString msLoadCallbackObject;
	tString msLoadCallbackFunc;
	bool mbWaitAfterHeader = false;
	bool mbWaitAfterLoad = false;
	tString msLoadError;
};


//----------------------------------------------


#endif // #ifndef LUX_SAVE_HANDLER_H
