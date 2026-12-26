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

#include "LuxSaveHandler.h"
#include "system/Trace.h"
#include "LuxMainMenu.h"

#include "LuxMapHandler.h"
#include "LuxMap.h"
#include "LuxAreaNodes.h"
#include "LuxEntity.h"
#include "LuxProp.h"
#include "LuxPlayer.h"
#include "LuxMusicHandler.h"
#include "LuxMessageHandler.h"
#include "LuxSavedGameTypes.h"
#include "LuxEffectHandler.h"
#include "LuxGlobalDataHandler.h"
#include "LuxHelpFuncs.h"
#include "LuxProgressLogHandler.h"
#include "LuxLoadScreenHandler.h"
#include "LuxSavedGame.h"
#include "LuxScriptObject.h"
#include "LuxScriptState.h"

#include <algorithm>

static const tWString gsCheckPointFile = _W("CheckPoint.sav");

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxSaveHandlerThreadClass::cLuxSaveHandlerThreadClass()
{
	mpThread = NULL;
	mpSaveMutex = cPlatform::CreateMutEx();
}

cLuxSaveHandlerThreadClass::~cLuxSaveHandlerThreadClass()
{
	if(IsRunning())
	{
		mpThread->Stop();
		hplDelete(mpThread);
	}
	hplDelete(mpSaveMutex);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

bool cLuxSaveHandlerThreadClass::IsRunning()
{
	return mpThread!=NULL;
}

//-----------------------------------------------------------------------

void cLuxSaveHandlerThreadClass::SetUpThread()
{
	mpThread = cPlatform::CreateThread(this);
	mpThread->SetPriority(eThreadPrio_Low);
	mpThread->SetUpdateRate(1.0f);
	mpThread->Start();
}

//-----------------------------------------------------------------------

void cLuxSaveHandlerThreadClass::Save(cLuxSaveGame_SaveData* apSaveData, const tWString& asFile)
{
	if(apSaveData==NULL)
		return;

	mpSaveMutex->Lock();

	mvSaveData.push_back(apSaveData);
	mvSaveFileNames.push_back(asFile);

	mpSaveMutex->Unlock();
}

//-----------------------------------------------------------------------

void cLuxSaveHandlerThreadClass::ProcessPendingSaves()
{
	std::vector<cLuxSaveGame_SaveData*> vSaveDataCopy;
	std::vector<tWString> vSaveFileNamesCopy;

	mpSaveMutex->Lock();
	if(mvSaveData.empty()==false)
	{
		vSaveDataCopy = mvSaveData;
		vSaveFileNamesCopy = mvSaveFileNames;

		mvSaveData.clear();
		mvSaveFileNames.clear();
	}
	mpSaveMutex->Unlock();

	// Force a wait until all saves are processed
	iMutex* pMutex = Interface<cLuxBase>::Get()->mpMapHandler->mpSavedGameMutex;
	pMutex->Lock();
	{
		for(int i=0;i<(int)vSaveDataCopy.size();++i)
		{
			cLuxSaveGame_SaveData* pData = vSaveDataCopy[i];
			const tWString& sFile = vSaveFileNamesCopy[i];

			//Need to set saved maps before saving!
			pData->mpSavedMaps = Interface<cLuxBase>::Get()->mpMapHandler->GetSavedMapCollection();

			cSerializeClass::SaveToFile(pData,sFile,"SaveGame");

			hplDelete(pData);
		}
	}
	pMutex->Unlock();
}

//-----------------------------------------------------------------------

void cLuxSaveHandlerThreadClass::UpdateThread()
{
	ProcessPendingSaves();
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxSaveHandler::cLuxSaveHandler() : iLuxUpdateable("LuxSaveHandler")
{
	mbInitialized = false;
	mbStartThread = false;

	mlMaxAutoSaves =  Interface<cLuxBase>::Get()->mpGameCfg->GetInt("Saving","MaxAutoSaves",20);
	mlSaveNameCount =0;
}

//-----------------------------------------------------------------------

cLuxSaveHandler::~cLuxSaveHandler()
{
	if(mpLoadData) hplDelete(mpLoadData);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxSaveHandler::OnStart()
{

}

//-----------------------------------------------------------------------

void cLuxSaveHandler::Update(float afTimeStep)
{
	if(mbAutoSavePending)
	{
		mbAutoSavePending = false;
		AutoSave(mbAutoSaveCheckpoint);
		mbAutoSaveCheckpoint = false;
	}
	tWStringVec vSaves;
	vSaves.swap(mvPendingSaves);
	for(const tWString& sFile : vSaves)
		if(CanSave()) SaveGameToFile(Interface<cLuxBase>::Get()->msProfileSavePath + sFile);

	UpdateDelayedLoad();
}

//-----------------------------------------------------------------------

bool cLuxSaveHandler::CanSave()
{
	cLuxBase *pBase = Interface<cLuxBase>::Get();
	cLuxMap *pMap = pBase->mpMapHandler->GetCurrentMap();
	// The init file names the menu map without its folder ("main_menu.hpm"),
	// the loaded map carries it ("maps/main_menu.hpm"): compare file names.
	const bool bOnMainMenu = pMap && pBase->HasMapMainMenu() &&
		cString::ToLowerCase(cString::GetFileName(pMap->GetFileName())) ==
		cString::ToLowerCase(cString::GetFileName(pBase->GetMainMenuFile()));
	if(pBase->msProfileSavePath == _W("") || pMap == NULL || mLoadPhase == eLoadPhase_Map || mLoadPhase == eLoadPhase_Loaded ||
	   bOnMainMenu)
	{
		HPL_Warning("Game", false, "The game can not be saved now");
		return false;
	}
	return true;
}

//-----------------------------------------------------------------------

bool cLuxSaveHandler::ScriptAutoSave(bool abSaveCheckpoint, bool abDelayed)
{
	if(abDelayed==false) return AutoSave(abSaveCheckpoint);
	mbAutoSavePending = true;
	mbAutoSaveCheckpoint = mbAutoSaveCheckpoint || abSaveCheckpoint;
	return true;
}

void cLuxSaveHandler::DelayedSaveGameToFile(const tWString& asFile, bool abSaveAsCheckpoint)
{
	mvPendingSaves.push_back(asFile);
	if(abSaveAsCheckpoint && asFile != gsCheckPointFile) mvPendingSaves.push_back(gsCheckPointFile);
}

//-----------------------------------------------------------------------

void cLuxSaveHandler::DelayedLoadGameFromFile(const tWString& asFile, const tString& asCallbackObject, const tString& asCallbackFunc,
											  bool abWaitAfterHeader, bool abWaitAfterLoad)
{
	if(mpLoadData) hplDelete(mpLoadData);
	mpLoadData = NULL;
	mLoadPhase = eLoadPhase_Header;
	msLoadFile = asFile;
	msLoadCallbackObject = asCallbackObject;
	msLoadCallbackFunc = asCallbackFunc;
	mbWaitAfterHeader = abWaitAfterHeader;
	mbWaitAfterLoad = abWaitAfterLoad;
}

bool cLuxSaveHandler::IsDoneLoadingHeader() { return mLoadPhase != eLoadPhase_Header; }
bool cLuxSaveHandler::IsDoneLoadingSavedGame() { return mLoadPhase == eLoadPhase_None || mLoadPhase == eLoadPhase_Loaded; }

void cLuxSaveHandler::ContinueLoading(bool abDisableWaits)
{
	if(mLoadPhase == eLoadPhase_None) return;
	mbWaitAfterHeader = false;
	if(abDisableWaits) mbWaitAfterLoad = false;
}

void cLuxSaveHandler::UpdateDelayedLoad()
{
	switch(mLoadPhase)
	{
	case eLoadPhase_Header:
	{
		const tWString sPath = Interface<cLuxBase>::Get()->msProfileSavePath + msLoadFile;
		HPL_Info("Game", "-------- BEGIN LOAD FROM %s ---------", cString::To8Char(sPath).c_str());
		mpLoadData = hplNew(cLuxSaveGame_SaveData, ());
		const bool bExists = cPlatform::FileExists(sPath);
		if(bExists==false || cSerializeClass::LoadFromFile(mpLoadData, sPath)==false)
		{
			HPL_Error("Game", false, "Could not load save game from '%s'! Save file is missing or corrupt", cString::To8Char(sPath).c_str());
			msLoadError = bExists ? "Corrupt" : "NoFile";
			hplDelete(mpLoadData);
			mpLoadData = NULL;
			mLoadPhase = eLoadPhase_None;
			Interface<cLuxBase>::Get()->SetGamePaused(false);
			return;
		}
		cLuxScriptState(mpLoadData->mlstStates).LoadGlobalStrings();
		mLoadPhase = eLoadPhase_Map;
		return; // scripts see that the header is done before the map takes its time
	}
	case eLoadPhase_Map:
	{
		if(mbWaitAfterHeader) return;
		const bool bLoaded = LoadSaveGameData(mpLoadData);
		hplDelete(mpLoadData);
		mpLoadData = NULL;
		HPL_Info("Game", "-------- END LOAD ---------");
		if(bLoaded==false)
		{
			mLoadPhase = eLoadPhase_None;
			Interface<cLuxBase>::Get()->SetGamePaused(false);
			return;
		}
		mLoadPhase = eLoadPhase_Loaded;
		// Release the pause of the menu the load was started from, then hold the
		// loaded game until StartLoadedGame. The script fades the music itself.
		Interface<cLuxBase>::Get()->SetGamePaused(false);
		if(mbWaitAfterLoad) Interface<cLuxBase>::Get()->SetGamePaused(true, false);
		if(mbWaitAfterLoad==false) StartLoadedGame();
		return;
	}
	default:
		return;
	}
}

void cLuxSaveHandler::StartLoadedGame()
{
	if(mLoadPhase != eLoadPhase_Loaded) return;
	mLoadPhase = eLoadPhase_None;
	Interface<cLuxBase>::Get()->SetGamePaused(false);
	if(msLoadCallbackFunc != "" && cLuxScriptObject::RunGlobalFunc(msLoadCallbackObject, "", msLoadCallbackFunc)==false)
		HPL_Warning("Game", false, "Could not call '%s' of '%s' after loading", msLoadCallbackFunc.c_str(), msLoadCallbackObject.c_str());
}

bool cLuxSaveHandler::HasLoadError(tString& asError)
{
	if(msLoadError == "") return false;
	asError = msLoadError;
	msLoadError = "";
	return true;
}

//-----------------------------------------------------------------------

void cLuxSaveHandler::DeleteSaveFile(const tWString& asFile)
{
	// A name only: scripts have no business outside the save folder.
	if(asFile == _W("") || asFile.find_first_of(_W("/\\")) != tWString::npos || cString::GetFileExtW(asFile) != _W("sav"))
	{
		HPL_Error("Game", false, "'%s' is not the name of a save file", cString::To8Char(asFile).c_str());
		return;
	}
	cPlatform::RemoveFile(Interface<cLuxBase>::Get()->msProfileSavePath + asFile);
}

void cLuxSaveHandler::GetSaveFiles(tWStringVec& avNames, tStringVec& avDates, tWStringVec& avFiles)
{
	const tWString sFolder = Interface<cLuxBase>::Get()->msProfileSavePath;
	if(sFolder == _W("")) return;
	tWStringList lstFiles;
	cPlatform::FindFilesInDir(lstFiles, sFolder, _W("*.sav"));

	std::vector<std::pair<cDate, tWString>> vFiles;
	for(const tWString& sFile : lstFiles) vFiles.push_back({cPlatform::FileModifiedDate(sFolder + sFile), sFile});
	std::stable_sort(vFiles.begin(), vFiles.end(), [](const std::pair<cDate, tWString>& a, const std::pair<cDate, tWString>& b) { return a.first > b.first; });

	for(auto& file : vFiles)
	{
		avFiles.push_back(file.second);
		// The menu looks for this name to leave the checkpoint out of the list.
		avNames.push_back(file.second == gsCheckPointFile ? tWString(_W("CheckPoint")) : GetProperSaveName(file.second));
		char sDate[64];
		snprintf(sDate, sizeof(sDate), "%04d-%02d-%02d %02d:%02d", file.first.year, file.first.month+1, file.first.month_day, file.first.hours, file.first.minutes);
		avDates.push_back(sDate);
	}
}

//-----------------------------------------------------------------------

void cLuxSaveHandler::Reset()
{
	if(mbInitialized==false)
	{
		mbInitialized = true;
		if(mbStartThread) mSaveHandlerThreadClass.SetUpThread();
	}
}

//-----------------------------------------------------------------------

void cLuxSaveHandler::SaveGameToFile(const tWString& asFile, bool abSaveSnapshot)
{
	HPL_Info("Game", "-------- BEGIN SAVE TO: %s ---------", cString::To8Char(asFile).c_str());
	const unsigned long lStartTime = cPlatform::GetApplicationTime();

	cLuxSaveGame_SaveData* pData = CreateSaveGameData();

	if(mSaveHandlerThreadClass.IsRunning())
		mSaveHandlerThreadClass.Save(pData, asFile);
	else
	{
		pData->mpSavedMaps = Interface<cLuxBase>::Get()->mpMapHandler->GetSavedMapCollection();
		cSerializeClass::SaveToFile(pData,asFile,"SaveGame");
		hplDelete(pData);
	}

	HPL_Info("Game", "-------- END SAVE (%lu ms) ---------", cPlatform::GetApplicationTime() - lStartTime);

}

//-----------------------------------------------------------------------

bool cLuxSaveHandler::LoadGameFromFile(const tWString& asFile)
{
	HPL_Info("Game", "-------- BEGIN LOAD FROM %s ---------", cString::To8Char(asFile).c_str());

	cLuxSaveGame_SaveData * pSaveGame = hplNew(cLuxSaveGame_SaveData, ());

	//cSerializeClass::SetLog(true);
	bool bSaveIsLoaded = cSerializeClass::LoadFromFile(pSaveGame,asFile);
	//cSerializeClass::SetLog(false);

	if(bSaveIsLoaded==false)
	{
		hplDelete(pSaveGame);
		HPL_Error("Game", false, "Could not load save game from '%s'! Save file is missing or corrupt", cString::To8Char(asFile).c_str());
		HPL_Info("Game", "-------- END LOAD ---------");
		return false;
	}
	
	const bool bLoaded = LoadSaveGameData(pSaveGame);

	hplDelete(pSaveGame);

	HPL_Info("Game", "-------- END LOAD ---------");
	return bLoaded;
}

//-----------------------------------------------------------------------

void cLuxSaveHandler::ReturnToMainMenuAfterFailedLoad()
{
	Interface<cLuxBase>::Get()->RequestReturnToMainMenu();
}

//-----------------------------------------------------------------------

bool cLuxSaveHandler::AutoSave(bool abSaveCheckpoint)
{
	//////////////////////
	// HARDMODE
	if (Interface<cLuxBase>::Get()->mbHardMode)
		return true;

	if(CanSave()==false) return false;

	const tWString sFolder = Interface<cLuxBase>::Get()->msProfileSavePath;
	DeleteOldestSaveFiles(sFolder, mlMaxAutoSaves);
	
	const tWString sFile = sFolder+GetSaveName(_W("AutoSave"));
	SaveGameToFile(sFile);

	if(abSaveCheckpoint)
	{
		if(mSaveHandlerThreadClass.IsRunning()) mSaveHandlerThreadClass.ProcessPendingSaves();
		if(cPlatform::CloneFile(sFile, sFolder+gsCheckPointFile, false)==false)
			HPL_Error("Game", false, "Could not write the checkpoint '%s'", cString::To8Char(sFolder+gsCheckPointFile).c_str());
	}

	return true;
}


//-----------------------------------------------------------------------

bool cLuxSaveHandler::AutoLoad(bool abResetProgressLogger)
{
	// Wait until any pending save is done.
	if(mSaveHandlerThreadClass.IsRunning())
		mSaveHandlerThreadClass.ProcessPendingSaves();
	
	//Get newest file (if any!)
	tWString sFile = GetNewestSaveFile(Interface<cLuxBase>::Get()->msProfileSavePath);
	if(sFile == _W(""))
	{
		HPL_Error("Game", false, "Could not find a save file in '%s'!", cString::To8Char(Interface<cLuxBase>::Get()->msProfileSavePath).c_str());
		return false;
	}
	
	////////////////////////////////
	// HARDMODE
	if (Interface<cLuxBase>::Get()->mbHardMode)
	{
		if (sFile.find(_W("HardMode")) == tWString::npos)
		{
			HPL_Error("Game", false, "Could not find a hard mode save file in '%s'!", cString::To8Char(Interface<cLuxBase>::Get()->msProfileSavePath).c_str());
			return false;
		}
	}


	//Reset the progress logger.
	if(abResetProgressLogger)
	{
		Interface<cLuxBase>::Get()->mpProgressLogHandler->CreateAndResetLogFile();
	}


	return LoadGameFromFile(Interface<cLuxBase>::Get()->msProfileSavePath+sFile);
}

//-----------------------------------------------------------------------

bool cLuxSaveHandler::SaveFileExists()
{
	if(Interface<cLuxBase>::Get()->msProfileSavePath==_W("")) return false;

	return GetNewestSaveFile(Interface<cLuxBase>::Get()->msProfileSavePath)!=_W("");
}

//-----------------------------------------------------------------------

//////////////////////
// HARDMODE
bool cLuxSaveHandler::HardModeSave()
{
	SaveGameToFile(Interface<cLuxBase>::Get()->msProfileSavePath + GetSaveName(_W("HardMode")));
	return true;
}

//-----------------------------------------------------------------------

cLuxSaveGame_SaveData *cLuxSaveHandler::CreateSaveGameData()
{
	cLuxSaveGame_SaveData *pSave = hplNew(cLuxSaveGame_SaveData, ());

	/////////////////////
	// HARDMODE

	pSave->mbHardmode = Interface<cLuxBase>::Get()->mbHardMode;

	////////////////////

	pSave->msMapFolder = Interface<cLuxBase>::Get()->mpMapHandler->GetMapFolder();
	pSave->msPreloadMap = Interface<cLuxBase>::Get()->mpMapHandler->GetPreloadMapName();

    pSave->mPlayer.FromPlayer(Interface<cLuxBase>::Get()->mpPlayer);
	pSave->mMap.FromMap(Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap());
	pSave->mMusicHandler.FromMusicHandler(Interface<cLuxBase>::Get()->mpMusicHandler);
	pSave->mEffectHandler.FromEffectHandler(Interface<cLuxBase>::Get()->mpEffectHandler);
	pSave->mGlobalDataHandler.FromGlobalDataHandler(Interface<cLuxBase>::Get()->mpGlobalDataHandler);
	pSave->mLoadScreenHandler.FromLoadScreenHandler(Interface<cLuxBase>::Get()->mpLoadScreenHandler);
	cLuxScriptState::Save(Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap(), true, pSave->mlstStates);

	return pSave;
}

//-----------------------------------------------------------------------

bool cLuxSaveHandler::LoadScriptedGame(cLuxSaveGame_SaveData *apSave, cLuxScriptState &aState)
{
	cLuxBase *pBase = Interface<cLuxBase>::Get();

	const tString sMapFile = apSave->msMapFolder + apSave->mMap.msFileName;
	if(Interface<cEngine>::Get()->GetResources()->GetFileSearcher()->GetFilePath(sMapFile) == _W(""))
	{
		HPL_Error("Game", false, "The map '%s' of the save does not exist", sMapFile.c_str());
		msLoadError = "NoMap";
		return false;
	}

	pBase->mpLoadScreenHandler->DrawMenuScreen();

	// Usually the same map: keep what it shares, and let the GPU finish the frames that use the rest.
	cLuxModelCache cache;
	cache.Create();
	cGraphics *pGraphics = Interface<cEngine>::Get()->GetGraphics();
	pGraphics->device.queues[RI_QUEUE_GRAPHICS].waitIdle(&pGraphics->device);

	// Same as starting a new game: nothing of the running one may stay.
	Interface<cEngine>::Get()->GetUpdater()->BroadcastMessageToAll(eUpdateableMessage_Reset);
	pBase->mbShowMapMainMenu = false;
	pBase->mbHardMode = apSave->mbHardmode;
	pBase->mpMapHandler->SetMapFolder(apSave->msMapFolder);
	pBase->mpGlobalDataHandler->LoadScript();

	cLuxMap *pMap = pBase->mpMapHandler->LoadMap(apSave->mMap.msFileName, true);
	// The save moves the player to the right place later.
	cLuxNode_PlayerStart *pStart = pMap->GetFirstPlayerStart();
	pBase->mpMapHandler->SetCurrentMap(pMap, false, false, pStart ? pStart->GetName() : "");
	pBase->mpMapHandler->SetPreloadMapName(apSave->msPreloadMap);

	aState.DestroyMissingEntities(pMap);
	apSave->mMap.ToMap(pMap, &aState);
	apSave->mPlayer.ToPlayer(pMap, pBase->mpPlayer);
	apSave->mMusicHandler.ToMusicHandler(pMap, pBase->mpMusicHandler);
	apSave->mEffectHandler.ToEffectHandler(pMap, pBase->mpEffectHandler);
	apSave->mGlobalDataHandler.ToGlobalDataHandler(pMap, pBase->mpGlobalDataHandler);
	apSave->mLoadScreenHandler.ToLoadScreenHandler(pMap, pBase->mpLoadScreenHandler);
	aState.LoadAll(pMap, true);

	pBase->mpMapHandler->SetSavedMapCollection(apSave->mpSavedMaps);
	apSave->mpSavedMaps = NULL;
	pBase->mpHelpFuncs->CleanupData();
	cache.Destroy();
	return true;
}

//-----------------------------------------------------------------------

bool cLuxSaveHandler::LoadSaveGameData(cLuxSaveGame_SaveData *apSave)
{
	HPL_Info("Game", "LOADING SAVE GAME!");

	cLuxScriptState scriptState(apSave->mlstStates);
	scriptState.LoadExplorationMode();
	if(scriptState.IsEmpty()==false) return LoadScriptedGame(apSave, scriptState);

	cLuxMap *pOldMap = NULL;
	cLuxMap *pCurrentMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();

	//////////////////////////////////////
	// Draw loading screen
	Interface<cLuxBase>::Get()->mpLoadScreenHandler->DrawMenuScreen();

	//////////////////////////////////////
	// Destroy cache data
	Interface<cLuxBase>::Get()->mpMapHandler->DestroyDataCache();

	///////////////////
	// Reset stuff (A better way to do this? Some weak reset that can be broadcasted?)
	if(pCurrentMap)
	{
		Interface<cLuxBase>::Get()->RunModuleMessage(eLuxUpdateableMessage_DestroyWorldEntities, pCurrentMap);

		Interface<cLuxBase>::Get()->mpPlayer->Reset();
		Interface<cLuxBase>::Get()->mpMusicHandler->Reset();
		Interface<cLuxBase>::Get()->mpMessageHandler->Reset();
		Interface<cLuxBase>::Get()->mpEffectHandler->Reset();
		Interface<cLuxBase>::Get()->mpGlobalDataHandler->Reset();
		Interface<cLuxBase>::Get()->mpLoadScreenHandler->Reset();
		Interface<cLuxBase>::Get()->mpMapHandler->GetSavedMapCollection()->Reset();

		Interface<cEngine>::Get()->GetSound()->GetSoundHandler()->StopAll(eSoundEntryType_World | eSoundEntryType_Gui);
		Interface<cEngine>::Get()->GetSound()->GetMusicHandler()->Stop(100.0f);
	}


	///////////////////
	// Save cache
	cLuxModelCache cache;
	cache.Create();

	///////////////////
	// Setup variables
	tString msOldMapFolder = Interface<cLuxBase>::Get()->mpMapHandler->GetMapFolder();
    Interface<cLuxBase>::Get()->mpMapHandler->SetMapFolder(apSave->msMapFolder);

	///////////////////
	// Load script files

	Interface<cLuxBase>::Get()->mpGlobalDataHandler->LoadScript();
	
	///////////////////
	// Load new map
	if(	pCurrentMap==NULL || 
		msOldMapFolder != Interface<cLuxBase>::Get()->mpMapHandler->GetMapFolder() || 
		pCurrentMap->GetFileName() != apSave->mMap.msFileName)
	{
		cLuxMap *pNewMap = Interface<cLuxBase>::Get()->mpMapHandler->LoadMap(apSave->mMap.msFileName, false);
		if(pNewMap==NULL) HPL_Fatal("Game", "Could not load quicksave map '%s'", apSave->mMap.msFileName.c_str());
	
		// Destroy old and set new
		if(pCurrentMap) Interface<cLuxBase>::Get()->mpMapHandler->DestroyMap(pCurrentMap, false);
		Interface<cLuxBase>::Get()->mpMapHandler->SetCurrentMap(pNewMap, false, false,"");

		pCurrentMap = pNewMap;

		pCurrentMap->GetWorld()->DestroyAllSoundEntities();
		pCurrentMap->GetWorld()->DestroyAllParticleSystems();
	}
	/////////////////////
	//Clear current
	else
	{
		pCurrentMap->GetWorld()->DestroyAllSoundEntities();
		pCurrentMap->GetWorld()->DestroyAllParticleSystems();

		pCurrentMap->DestroyAllEntities();
		
		//Destroy all to be destroyed particle systems
		for (cParticleSystem *pPS : pCurrentMap->GetWorld()->GetParticleSystems())
		{
            if(pPS->IsDying() && pPS->IsActive()) pPS->KillInstantly();		
		}

		//TODO: Destroy all special in player (???)
		
		// Create map data
		Interface<cLuxBase>::Get()->RunModuleMessage(eLuxUpdateableMessage_CreateWorldEntities, pCurrentMap);
	}
	
	///////////////////
	// Load save data
	apSave->mMap.ToMap(pCurrentMap);
	apSave->mPlayer.ToPlayer(pCurrentMap, Interface<cLuxBase>::Get()->mpPlayer);
	apSave->mMusicHandler.ToMusicHandler(pCurrentMap, Interface<cLuxBase>::Get()->mpMusicHandler);
	apSave->mEffectHandler.ToEffectHandler(pCurrentMap, Interface<cLuxBase>::Get()->mpEffectHandler);
	apSave->mGlobalDataHandler.ToGlobalDataHandler(pCurrentMap, Interface<cLuxBase>::Get()->mpGlobalDataHandler);
	apSave->mLoadScreenHandler.ToLoadScreenHandler(pCurrentMap, Interface<cLuxBase>::Get()->mpLoadScreenHandler);
							 
	///////////////////
	// Load saved maps
	Interface<cLuxBase>::Get()->mpMapHandler->SetSavedMapCollection(apSave->mpSavedMaps);
	
	///////////////////
	//Hardmode
	Interface<cLuxBase>::Get()->mbHardMode = apSave->mbHardmode;

	//////////////////////////////////
	//Clean up
	Interface<cLuxBase>::Get()->mpHelpFuncs->CleanupData();
	
	///////////////////
	// Destroy cache
	cache.Destroy();

	return true;
}

//-----------------------------------------------------------------------

tWString cLuxSaveHandler::GetProperSaveName(const tWString &asFile)
{
	tWString sProperName;

	tWStringVec vSaveNameStrings;
	tWString sSeparator = _W("_");
	cString::GetStringVecW(asFile, vSaveNameStrings, &sSeparator);

	// prefix, map name, six date and time parts, count. The map name may hold separators itself.
	const size_t lNum = vSaveNameStrings.size();
	if(lNum < 9) return _W("INVALID SAVE FILE SYNTAX");
	tWString sMapName = vSaveNameStrings[1];
	for(size_t i=2; i+7<lNum; ++i) sMapName += _W("_") + vSaveNameStrings[i];
	vSaveNameStrings.erase(vSaveNameStrings.begin()+1, vSaveNameStrings.begin()+(lNum-8));

	// Store prefix
	sProperName = vSaveNameStrings[0];
	sProperName += _W(" ");

	// Store map name. SOMA has no translations for them.
	const tWString sTranslated = kTranslate("Levels", cString::To8Char(sMapName));
	sProperName += _W("- ") + (sTranslated != _W("") ? sTranslated : sMapName) + _W(" -") ;
	sProperName += _W(" ");

	// Store date
	sProperName += vSaveNameStrings[3] + _W("/") + vSaveNameStrings[2] + _W("-") + vSaveNameStrings[1];
	sProperName += _W(" ");

	// Store time, adding a padding '0' if only one char
	for(int i=4; i<=6; ++i)
		if(vSaveNameStrings[i].size()==1) vSaveNameStrings[i] = _W("0")+vSaveNameStrings[i];
	sProperName += vSaveNameStrings[4] + _W(":") + vSaveNameStrings[5] + _W(":")+ vSaveNameStrings[6];

	return sProperName;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

tWString cLuxSaveHandler::GetSaveName(const tWString &asPrefix)
{
	cLuxMap *pCurrentMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();

	tString sMapName = pCurrentMap->GetDisplayNameEntry();
	if(sMapName == "") sMapName = "NULL";

	cDate currentDate = cPlatform::GetDate();
	tWString sFileName =	asPrefix+ _W("_") +
							cString::To16Char(sMapName) + _W("_") +
							cString::ToStringW(currentDate.year)+_W("_") +
							cString::ToStringW(currentDate.month+1)+_W("_") +
							cString::ToStringW(currentDate.month_day)+_W("_") +
							cString::ToStringW(currentDate.hours)+_W("_") +
							cString::ToStringW(currentDate.minutes)+_W("_") +
							cString::ToStringW(currentDate.seconds)+_W("_") +
							cString::ToStringW(mlSaveNameCount)+
							_W(".sav");
	mlSaveNameCount++;
	if(mlSaveNameCount >= 100 || currentDate!=mLatestSaveDate) mlSaveNameCount =0;

	mLatestSaveDate = currentDate;

	return sFileName;
}

void cLuxSaveHandler::DeleteOldestSaveFiles(const tWString &asFolder, int alMax)
{
	//////////////////////////
	// Get save files
	tWStringList lstFiles;
	cPlatform::FindFilesInDir(lstFiles, asFolder, _W("*.sav"));
	lstFiles.erase(std::remove(lstFiles.begin(), lstFiles.end(), gsCheckPointFile), lstFiles.end());

	//////////////////////////
	// If more than max, delete the oldest. Continue until delete failed or size is below max.
	size_t lLastSize = 0;
	while( (int)lstFiles.size() >= alMax && lLastSize != lstFiles.size())
	{
		cDate oldestDate;
		tWStringListIt oldestIt = lstFiles.end();
		tWString sOldestPath;

		bool bFirst = true;

		//////////////////////////////////////////
		//Iterate the files and look for oldest
		for(tWStringListIt it = lstFiles.begin(); it != lstFiles.end(); ++it)
		{
			tWString sFile = *it;
			tWString sPath = asFolder + sFile;
			cDate fileDate = cPlatform::FileCreationDate(sPath);

			//Log(" '%s' date: %s\n", cString::To8Char(sFile).c_str(), fileDate.ToString().c_str());

			if(bFirst || fileDate < oldestDate)
			{
				bFirst = false;
				oldestDate = fileDate;
				sOldestPath = sPath;
				oldestIt = it;
			}
		}

		//////////////////////////////////////////
		//Delete the oldest file and remove from list.
		//Log("Oldest: '%s'\n", cString::To8Char(sOldestPath).c_str());
		lLastSize = lstFiles.size();
		if(oldestIt != lstFiles.end())
		{
			cPlatform::RemoveFile(sOldestPath);
			lstFiles.erase(oldestIt);
		}
	}

}

tWString cLuxSaveHandler::GetNewestSaveFile(const tWString &asFolder)
{
	//////////////////////////
	// Get save files
	tWStringList lstFiles;
	cPlatform::FindFilesInDir(lstFiles, asFolder, _W("*.sav"));
	lstFiles.erase(std::remove(lstFiles.begin(), lstFiles.end(), gsCheckPointFile), lstFiles.end()); // a copy of an autosave

	if(lstFiles.empty()) return _W("");

	cDate newestDate;
	tWString sNewestFile;
	bool bFirst = true;

	//////////////////////////////////////////
	//Iterate the files and look for newest
	for(tWStringListIt it = lstFiles.begin(); it != lstFiles.end(); ++it)
	{
		tWString sFile = *it;
		tWString sPath = asFolder + sFile;
		cDate fileDate = cPlatform::FileModifiedDate(sPath);

		if(bFirst || fileDate > newestDate)
		{
			bFirst = false;
			newestDate = fileDate;
			sNewestFile = sFile;
		}
	}

	return sNewestFile;
}

