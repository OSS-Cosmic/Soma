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

#include "LuxDebugHandler.h"
#include "engine/Interface.h"
#include "engine/Settings.h"
#include "system/Trace.h"

#include "graphics/DebugDraw.h"
#include "graphics/Graphics.h"
#include "graphics/Renderer.h"

#include "LuxMap.h"
#include "LuxPlayer.h"
#include "LuxMapHandler.h"
#include "LuxInputHandler.h"
#include "LuxSaveHandler.h"
#include "LuxEntity.h"
#include "LuxConfigHandler.h"
#include "LuxSavedGame.h"
#include "LuxHelpFuncs.h"
#include "LuxAreaNodes.h"
#include "LuxConfigHandler.h"
#include "LuxGlobalDataHandler.h"
#include "LuxLoadScreenHandler.h"



//////////////////////////////////////////////////////////////////////////
// STATIC FUNCTIONS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

static void LogMessageCallback(eLogOutputType aType, const char* asMessage)
{
	if (aType == eLogOutputType_Normal) return;

	Interface<cLuxBase>::Get()->mpDebugHandler->AddErrorOrWarningMessage(cString::To16Char(asMessage));
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxDebugHandler::cLuxDebugHandler() : iLuxUpdateable("LuxDebugHandler")
{
	///////////////////////////////
	//Setup GUI stuff
	mpGui = Interface<cEngine>::Get()->GetGui();

	if(Interface<cLuxBase>::Get()->mpConfigHandler->mbLoadDebugMenu)
		mpGuiSkin = mpGui->CreateSkin("gui_default.skin");
	else
		mpGuiSkin = NULL;

	mpGuiSet = mpGui->CreateSet("DebugHandler",mpGuiSkin);

	mpInspectMeshEntity = NULL;

	mpCBPlayerStarts = NULL;

	msCurrentFilePath = _W("");

	mbWindowActive = false;
	
	mbFastForward = false;
	mpCBFastForward = NULL;

	mpCBRenderScale = NULL;
	mpCBRendererBackend = NULL;
	mLastSeenRendererBackend = eRendererBackend_Standard;
	mpCBGlobalIllumination = NULL;
	mlLastSeenGlobalIllumination = -1;
	for(int i=0;i<kTranslucentDebugNum;++i) mpCBTranslucentDebug[i] = NULL;
}

//-----------------------------------------------------------------------

cLuxDebugHandler::~cLuxDebugHandler()
{
	SetLogMessageCallback(NULL);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxDebugHandler::LoadUserConfig()
{
	////////////////////
	// DEBUG!!!

	//////////////////////
	//Load from config
	mbShowFPS = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "ShowFPS", true);
	mbShowSoundPlaying = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "ShowSoundPlaying", true);
	mbShowPlayerInfo = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "ShowPlayerInfo", true);
	mbShowEntityInfo = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "ShowEntityInfo", true);
	mbShowDebugMessages = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "ShowDebugMessages", true);
	mbShowErrorMessages = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "ShowErrorsAndWarnings", false);
	mbScriptDebugOn = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "ScriptDebugOn", false);
	mbInspectionMode = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "InspectionMode", false);
	mbDisableFlashBacks = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "DisableFlashBacks", false);
	mbDrawPhysics = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "DrawPhysics", false);

	mbReloadFromCurrentPosition = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "ReloadFromCurrentPosition", true);

	mbAllowQuickSave = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Debug", "AllowQuickSave", false);


	if(Interface<cLuxBase>::Get()->mbPTestActivated)
	{
		#ifndef SKIP_PTEST_TESTS
			mbShowFPS = false;
			mbShowSoundPlaying = false;
			mbShowPlayerInfo = false;
			mbShowEntityInfo = false;
			mbShowDebugMessages = false;
			mbShowErrorMessages = false;
			mbScriptDebugOn = false;
			mbInspectionMode = false;
			mbDisableFlashBacks = false;
		#endif
	}

	/////////////////////////////////////////
	// Set callback for message
	SetLogMessageCallback(LogMessageCallback);

	//////////////////////
	//Create the debug window
	CreateGuiWindow();
}

void cLuxDebugHandler::SaveUserConfig()
{
	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "ShowFPS", mbShowFPS);
	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "ShowSoundPlaying", mbShowSoundPlaying);
	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "ShowPlayerInfo", mbShowPlayerInfo);
	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "ShowEntityInfo", mbShowEntityInfo);
	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "ShowDebugMessages", mbShowDebugMessages);
	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "ShowErrorsAndWarnings", mbShowErrorMessages);
	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "ScriptDebugOn", mbScriptDebugOn);
	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "InspectionMode", mbInspectionMode);
	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "DisableFlashBacks", mbDisableFlashBacks);
	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "DrawPhysics", mbDrawPhysics);

	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "ReloadFromCurrentPosition", mbReloadFromCurrentPosition);

	 Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Debug", "AllowQuickSave", mbAllowQuickSave);
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::OnStart()
{
	//////////////////////
	//Init the gui
	Interface<cLuxBase>::Get()->mpMapHandler->GetViewport()->AddGuiSet(mpGuiSet);
	mpGuiSet->SetActive(false);
}

//-----------------------------------------------------------------------


void cLuxDebugHandler::Reset()
{
	mbFirstUpdateOnMap = false;
	mpInspectMeshEntity = NULL;
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::Update(float afTimeStep)
{
	iCharacterBody *pCharBody = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody();

	if(mbFirstUpdateOnMap)// && mlTempCount>0)
	{
		mbFirstUpdateOnMap = false;

		//DEBUG:
		//Interface<cEngine>::Get()->GetUpdater()->SetContainer("Journal");
		//Interface<cLuxBase>::Get()->mpJournal->OpenNote(Interface<cLuxBase>::Get()->mpJournal->GetNote(0));
		//Interface<cEngine>::Get()->GetUpdater()->SetContainer("Inventory");
	}
	mlTempCount++;

	// Options can switch the backend too; follow it.
	SyncRendererBackendCombo();
	SyncGlobalIlluminationCombo();

	//////////////////////////////
	if(mlTempCount > 30 && m_lstBatchMaps.empty()==false)
	{
		mlTempCount =0;

		cLuxModelCache cache;
		cache.Create();

		tString sMap = m_lstBatchMaps.front();
		m_lstBatchMaps.erase(m_lstBatchMaps.begin());

        Interface<cLuxBase>::Get()->Reset();
		Interface<cLuxBase>::Get()->StartGame(sMap, "", "");

		cache.Destroy();
	}

	
	UpdateInspectionMeshEntity(afTimeStep);
	UpdateMessages(afTimeStep);
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::OnMapEnter(cLuxMap *apMap)
{
	mbFirstUpdateOnMap = true;
	mlTempCount =0;
	mpInspectMeshEntity = NULL;

	if(mpCBPlayerStarts)
	{
		mpCBPlayerStarts->ClearItems();
		mpCBPlayerStarts->SetSelectedItem(-1);
		cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
		for(int i=0; i<pMap->GetPlayerStartNodeNum(); ++i)
		{
			cLuxNode_PlayerStart *pNode = pMap->GetPlayerStartNode(i);

			mpCBPlayerStarts->AddItem(pNode->GetName());
		}
		if(pMap->GetPlayerStartNodeNum()>0) mpCBPlayerStarts->SetSelectedItem(0);
	}
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::OnMapLeave(cLuxMap *apMap)
{
	mpInspectMeshEntity = NULL;

	if(mpCBPlayerStarts)
	{
		mpCBPlayerStarts->ClearItems();
		mpCBPlayerStarts->SetSelectedItem(-1);
	}
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::SetDebugWindowActive(bool abActive)
{
	if(Interface<cLuxBase>::Get()->mpConfigHandler->mbLoadDebugMenu==false) return;

	//////////////////
	// Active
	if(abActive)
	{
		HPL_Info("Game", "-------- Debug window open!");
		mpGui->SetFocus(mpGuiSet);
		mpGuiSet->SetActive(true);
		Interface<cLuxBase>::Get()->mpInputHandler->ChangeState(eLuxInputState_Debug);

		if(Interface<cSettings>::Get()->display.fullscreen==false) {
			Interface<cEngine>::Get()->GetInput()->GetLowLevel()->LockInput(false);
			Interface<cEngine>::Get()->GetInput()->GetLowLevel()->RelativeMouse(false);
		}
	}
	//////////////////
	// Disabled
	else
	{
		HPL_Info("Game", "-------- Debug window closed!");
		mpGui->SetFocus(NULL);
		mpGuiSet->SetActive(false);
		Interface<cLuxBase>::Get()->mpInputHandler->ChangeState(eLuxInputState_Game);

		if(Interface<cSettings>::Get()->display.fullscreen==false) {
			Interface<cEngine>::Get()->GetInput()->GetLowLevel()->LockInput(true);
			Interface<cEngine>::Get()->GetInput()->GetLowLevel()->RelativeMouse(true);
		}
	}
}

//-----------------------------------------------------------------------

static tString PixelFormatToString(ePixelFormat aFormat)
{
	switch(aFormat)
	{
	case ePixelFormat_Unknown:			return "Unknown";
	case ePixelFormat_Alpha:			return "Alpha";
	case ePixelFormat_Luminance:		return "Luminance";
	case ePixelFormat_LuminanceAlpha:	return "LuminanceALpha";
	case ePixelFormat_RGB:				return "RGB";
	case ePixelFormat_RGBA:				return "RGBA";
	case ePixelFormat_BGR:				return "BGR";
	case ePixelFormat_BGRA:				return "BGRA";
	case ePixelFormat_DXT1:				return "DXT1";
	case ePixelFormat_DXT2:				return "DXT2";
	case ePixelFormat_DXT3:				return "DXT3";
	case ePixelFormat_DXT4:				return "DXT4";
	case ePixelFormat_DXT5:				return "DXT5";
	case ePixelFormat_BC5:				return "BC5";
	case ePixelFormat_Depth16:			return "Depth16";
	case ePixelFormat_Depth24:			return "Depth24";
	case ePixelFormat_Depth32:			return "Depth32";
	case ePixelFormat_Alpha16:			return "Alpha16";
	case ePixelFormat_Luminance16:		return "Luminance16";
	case ePixelFormat_LuminanceAlpha16:	return "LuminanceAlpha16";
	case ePixelFormat_RGB16:			return "RGB16";
	case ePixelFormat_RGBA16:			return "RGBA16";
	case ePixelFormat_Alpha32:			return "Alpha32";
	case ePixelFormat_Luminance32:		return "Luminance32";
	case ePixelFormat_LuminanceAlpha32:	return "LuminanceAlpha32";
	case ePixelFormat_RGB32:			return "RGB32";
	case ePixelFormat_RGBA32:			return "RGBA32";
	}	
	return "Unknown";
}

void cLuxDebugHandler::OnDraw(float afFrameTime)
{
	float fY = 5.0f;
	
	////////////////////
	// FPS
	if(mbShowFPS)
	{
		Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),
			_W("FrameTime: %.1fms FPS: %.1f\n"),Interface<cEngine>::Get()->GetAvgFrameTimeInMS(), Interface<cEngine>::Get()->GetFPS());
		fY+=13.0f;

		// Per-pass GPU timing from RIGpuProfiler (timestamp queries, resolved each
		// frame in cGraphics::BeginActiveSet). Empty until a frame slot completes
		// (first couple of frames) or if the device lacks timestamp support.
		const std::vector<hpl::GpuPassTiming>& vGpuTimings = hpl::Interface<cGraphics>::Get()->profiler.lastResults();
		if(!vGpuTimings.empty())
		{
			const float fGpuTotal = hpl::Interface<cGraphics>::Get()->profiler.lastTotalMs();
			Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1,0,1),
				_W("GPU total: %.2f ms  idle gap: %.2f ms  blas: %.2f ms"), fGpuTotal,
				hpl::Interface<cGraphics>::Get()->profiler.lastGapMs(),
				hpl::Interface<cGraphics>::Get()->profiler.lastBlasMs());
			fY+=13.0f;

			const std::string sGpuMemory = hpl::Interface<cGraphics>::Get()->GpuMemoryDiagnostics();
			if(!sGpuMemory.empty())
			{
				Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(15,fY,10),13,cColor(0.6f,1,1,1),
					_W("%ls"), cString::To16Char(sGpuMemory).c_str());
				fY+=12.0f;
			}
			for(const hpl::GpuPassTiming& gpuPass : vGpuTimings)
			{
				const float fPct = fGpuTotal > 0.0f ? (gpuPass.ms / fGpuTotal * 100.0f) : 0.0f;
				const float fIndent = 15.0f + 8.0f * (float)gpuPass.depth;
				// Metal: span (busy, encoders[, unsampled]). span >> busy = gaps/stalls.
				if(gpuPass.encoders > 0)
					Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(fIndent,fY,10),13,cColor(1,1),
						_W("%ls: %.3f ms (%4.1f%%) busy %.3f, %u enc%ls"), cString::To16Char(gpuPass.name).c_str(), gpuPass.ms, fPct,
						gpuPass.busyMs, gpuPass.encoders, gpuPass.unsampled ? cString::To16Char(" ("+cString::ToString((int)gpuPass.unsampled)+" unsampled)").c_str() : L"");
				else
					Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(fIndent,fY,10),13,cColor(1,1),
						_W("%ls: %.3f ms (%4.1f%%)"), cString::To16Char(gpuPass.name).c_str(), gpuPass.ms, fPct);
				fY+=12.0f;
			}
		}
	}

	////////////////////
	// Messages
	if(mbShowDebugMessages || mbShowErrorMessages)
	{
		float fY= Interface<cWindow>::Get()->GetSizeF().y - 40;
		for(tLuxDebugMessageListIt it = mlstMessages.begin(); it != mlstMessages.end();++it)
		{
			cLuxDebugMessage& debugMessage = *it;
			
			Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(debugMessage.msText,Interface<cLuxBase>::Get()->mpDefaultFont.Get(),cVector3f(5,fY,10),14,cColor(1,1));
			fY -= 17;
		}
	}


	////////////////////
	// Player Info
	if(mbShowPlayerInfo)
	{
		cLuxPlayer *pPlayer = Interface<cLuxBase>::Get()->mpPlayer;
		iCharacterBody *pCharBody = pPlayer->GetCharacterBody();

		Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),
			_W("Position: %ls OnGround: %d Moved: %d Mass: %f ActiveSize: %d\n"),cString::To16Char(pCharBody->GetPosition().ToString()).c_str(), 
															pCharBody->IsOnGround(),pCharBody->GetMovedLastUpdate(),
															pCharBody->GetMass(),
															pCharBody->GetActiveSize());
		fY+=15.0f;
		Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),
			_W("MoveSpeed: %f, %f (%f)\n"), pCharBody->GetMoveSpeed(eCharDir_Forward), pCharBody->GetMoveSpeed(eCharDir_Right),
																	pCharBody->GetVelocity(Interface<cEngine>::Get()->GetStepSize()).Length());
		fY+=15.0f;

		Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),
			_W("Climbing: %d\n"), pCharBody->IsClimbing());
		fY+=15.0f;

		Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),
			_W("ForceVel: %ls\n"), cString::To16Char(pCharBody->GetForceVelocity().ToString()).c_str());
		fY+=15.0f;
		Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),
							_W("Health: %f State: %d '%ls' MoveState: %d\n"), pPlayer->GetHealth(), pPlayer->GetCurrentStateId(),
							cString::To16Char(pPlayer->GetCurrentStateName()).c_str(), pPlayer->GetCurrentMoveStateId());
		fY+=15.0f;

		////////////////////
		// HARDMODE
		Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),
			_W("Hardcore mode: %d "), Interface<cLuxBase>::Get()->mbHardMode);
		fY+=15.0f;

	}

	////////////////////
	// Entity Info
	if(mbShowEntityInfo)
	{
		cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
		for (iLuxEntity *pEntity : pMap->GetEntities())
		{
			if(pEntity->IsActive())
				fY = pEntity->DrawDebug(Interface<cLuxBase>::Get()->mpGameDebugSet,Interface<cLuxBase>::Get()->mpDefaultFont.Get(), fY);
		}
	}

	////////////////////////
	// Sound playing
	if(mbShowSoundPlaying)
	{
		tStringVec vSoundNames;
		std::vector<cSoundEntry*> vEntries;

		cSoundHandler *pSoundHandler = Interface<cEngine>::Get()->GetSound()->GetSoundHandler();
		cMusicHandler *pMusicHandler = Interface<cEngine>::Get()->GetSound()->GetMusicHandler();

		//////////////////////////////
		//Music
		cMusicEntry *pMusic = pMusicHandler->GetCurrentSong();
		if(pMusic)
		{
			fY+=5.0f;
			iSoundChannel *pChannel = pMusic->mpStream;
			Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(),cVector3f(5,fY,10),14,cColor(1,1),
				_W("Music: '%ls' vol: %.2f playing: %d prio: %d elapsed: %.2f total time: %.2f %ls"),
				cString::To16Char(pChannel->GetData()->GetName()).c_str(),
				pChannel->GetVolume(),
				pChannel->IsPlaying(),
				pChannel->GetPriority(),
				pChannel->GetElapsedTime(),
				pChannel->GetTotalTime(),
				pChannel->IsBufferUnderrun()? _W("*BUFFER UNDERRUN!!*") : _W("")
				);
			fY+=15.0f;
		}

		//////////////////////////////
		//Sounds

		//Get names and entries
		tSoundEntryList *pEntryList = pSoundHandler->GetEntryList();
		for(tSoundEntryListIt it = pEntryList->begin(); it != pEntryList->end();++it)
		{
			cSoundEntry *pEntry = *it;
			iSoundChannel *pSound = pEntry->GetChannel();
			vSoundNames.push_back(pSound->GetData() ? pSound->GetData()->GetName() : pEntry->GetName());
			vEntries.push_back(pEntry);
		}
		
		//Draw number of sounds
		Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),_W("Num of sounds: %d"),vSoundNames.size());
		fY+=15.0f;

		//Iterate sound entries and names
		int lRow=0, lCol=0;
		for(int i=0; i< (int)vSoundNames.size(); i++)
		{
			cSoundEntry *pEntry = vEntries[i];
			if(pEntry == NULL){
				lRow = 4;
				lCol =0;
				continue;
			}
			iSoundChannel* pChannel = pEntry->GetChannel();
			Interface<cLuxBase>::Get()->mpGameDebugSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(),cVector3f((float)lCol*250,fY+(float)lRow*15,10),14,cColor(1,1),
				_W("%ls%ls%ls(%.2f)(%d) (%.2f/%.2f)"),
				cString::To16Char(vSoundNames[i]).c_str(),
				pChannel->GetData() && pChannel->GetData()->IsStream()? _W("*st*") : _W(""),
				pChannel->IsBufferUnderrun()? _W("BUFFER UNDERRUN!!") : _W(""),
				pChannel->GetVolume(),
				pChannel->GetPriority(),
				pChannel->GetElapsedTime(),
				pChannel->GetTotalTime()
				);
			
			lCol++;
			if(lCol == 3)
			{
				lCol =0;
				lRow++;
			}
		}
		if(vSoundNames.empty()==false) fY+=15.0f * (lRow+1);
	}


	////////////////////////
	// InspectMode
	if(mbInspectionMode && mpInspectMeshEntity)
	{
		cGuiSet *pSet = Interface<cLuxBase>::Get()->mpGameDebugSet;

		/////////////////////////////
		// Add text for the mesh entity
		cMaterial *pMaterial = mpInspectMeshEntity->GetMaterial();
		pSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),_W("EntityName: '%ls'"), cString::To16Char(mpInspectMeshEntity->GetName()).c_str()); 
		fY += 15;
		
		pSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),_W("MaterialFile: '%ls'"), pMaterial->GetFullPath().c_str()); 
		fY += 15;

		pSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),_W("---------------------")); 
		fY += 15;

		//for(int i=0; i<eMaterialTexture_LastEnum; ++i)
		//{
		//	Image* pTex = pMaterial->GetImage((eMaterialTexture)i);
		//	if(pTex==NULL) continue;

		//	//TODO: memory statstics ....
		//	//float fMemSize = ((float)pTex->GetMemorySize()) / (1024*1024);

		//	//pSet->DrawFont(Interface<cLuxBase>::Get()->mpDefaultFont.Get(), cVector3f(5,fY,10),14,cColor(1,1),_W(" %d size: %d x %d x %d mem: %.2fmb type: %ls file: '%ls'"), 
		//	//	i, pTex->GetSize().x, pTex->GetSize().y, pTex->GetSize().z, fMemSize,
		//	//	cString::To16Char(PixelFormatToString(pTex->GetPixelFormat())).c_str(),
		//	//	pTex->GetFullPath().c_str()); 
		//	//fY += 15;
		//}
	}
}


//-----------------------------------------------------------------------

void cLuxDebugHandler::RenderSolid(DebugDraw* apDebugDraw)
{
	if(mbInspectionMode && mpInspectMeshEntity)
	{
		DebugDraw::DebugDrawOptions options;
		cMatrixf* pModelMtx = mpInspectMeshEntity->GetModelMatrix(NULL);
		if(pModelMtx) options.m_transform = *pModelMtx;

		apDebugDraw->DebugWireFrameFromVertexBuffer(mpInspectMeshEntity->GetVertexBuffer(), cColor(1,1,1,1), options);
	}

	if(mbDrawPhysics)
	{
		Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()->GetPhysicsWorld()->RenderDebugGeometry(apDebugDraw, cColor(0.5f));
	}
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::AddErrorOrWarningMessage(const tWString& asText)
{
	if(mbShowErrorMessages==false) return;

	/////////////////////////////
	// Check if message exists
	for(tLuxDebugMessageListIt it = mlstMessages.begin(); it != mlstMessages.end();++it)
	{
		cLuxDebugMessage& debugMessage = *it;
		if(debugMessage.msText == asText) return;
	}
	
	/////////////////////////////
	// Add message
	cLuxDebugMessage debugMessage;
	debugMessage.mfCount = 4;
	debugMessage.msText = asText;
	mlstMessages.insert(mlstMessages.begin(), debugMessage);

	if(mlstMessages.size()>100) mlstMessages.pop_back();
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::AddMessage(const tWString& asText, bool abCheckForDuplicates)
{
	if(mbShowDebugMessages==false) return;

	/////////////////////////////
	// Check if message exists
	if(abCheckForDuplicates)
	{
		for(tLuxDebugMessageListIt it = mlstMessages.begin(); it != mlstMessages.end();++it)
		{
			cLuxDebugMessage& debugMessage = *it;
			if(debugMessage.msText == asText) return;
		}
	}
	
	/////////////////////////////
	// Add message
	cLuxDebugMessage debugMessage;
	debugMessage.mfCount = 4;
	debugMessage.msText = asText;
	mlstMessages.insert(mlstMessages.begin(), debugMessage);

	if(mlstMessages.size()>100) mlstMessages.pop_back();
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::SetFastForward(bool abX)
{
	if(mbFastForward == abX) return;

	mbFastForward = abX;

	if(mpCBFastForward) mpCBFastForward->SetChecked(mbFastForward, false);

	Interface<cEngine>::Get()->SetSpeedMul(mbFastForward ? 4.0f : 1.0f);

	Interface<cEngine>::Get()->GetSound()->GetSoundHandler()->SetGlobalSpeed(mbFastForward ? 4.0f : 1.0f,eSoundEntryType_All, eLuxGlobalVolumeType_DebugMenu);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

static float gfMinT=0;

//-----------------------------------------------------------------------

void cLuxDebugHandler::CheckLineObjectIntersection(iRenderable *apObject, const cVector3f& avStart, const cVector3f& avEnd, cBoundingVolume *apBV)
{
	cBoundingVolume *pObjectBV = apObject->GetBoundingVolume();
	
	if(cMath::CheckBVIntersection(*pObjectBV, *apBV)==false) return;

	float fT=0;
	
	if(cMath::CheckPointInBVIntersection(avStart, *pObjectBV)==false)
	{
		if(cMath::CheckAABBLineIntersection(pObjectBV->GetMin(), pObjectBV->GetMax(), avStart, avEnd, NULL, &fT)==false) return;
		if(fT > gfMinT) return;
	}

	cMatrixf mtxInvModel = cMath::MatrixInverse(apObject->GetWorldMatrix());
	bool bIntersect = cMath::CheckLineTriVertexBufferIntersection(	avStart, avEnd,mtxInvModel, apObject->GetVertexBuffer(),NULL, &fT, NULL,true);
	if(bIntersect==false || fT > gfMinT) return;
	
	gfMinT = fT;
	mpInspectMeshEntity = static_cast<cSubMeshEntity*>(apObject);
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::IterateRenderables(cRenderableSet *apSet, const cVector3f& avStart, const cVector3f& avEnd, cBoundingVolume *apBV)
{
	for(iRenderable *pObject : apSet->GetObjects())
	{
		if(pObject->GetRenderType() != eRenderableType_SubMesh) continue;

		CheckLineObjectIntersection(pObject, avStart, avEnd, apBV);
	}
}

//-----------------------------------------------------------------------



void cLuxDebugHandler::UpdateInspectionMeshEntity(float afTimeStep)
{
	if(mbInspectionMode==false) return;

	/////////////////////////////
	// Set up line
	cCamera *pCam = Interface<cLuxBase>::Get()->mpPlayer->GetCamera();
	cVector3f vStart = pCam->GetPosition();
	cVector3f vEnd = vStart + pCam->GetForward()*15;
	
    cBoundingVolume lineBV;
	lineBV.SetLocalMinMax(cMath::Vector3Min(vStart, vEnd), cMath::Vector3Max(vStart, vEnd));
    
	/////////////////////////////
	// Set up variables
	gfMinT = 9999.0f;
	mpInspectMeshEntity = NULL;
	
	/////////////////////////////
	// Get renderable sets
    cWorld *pWorld = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()->GetWorld();
	cRenderableSet *pSets[2] ={
		pWorld->GetRenderableSet(eWorldContainerType_Dynamic),
		pWorld->GetRenderableSet(eWorldContainerType_Static),
	};

	/////////////////////////////
	// Scan the sets
	for(int i=0; i<2; ++i)
	{
		pSets[i]->UpdateBeforeRendering();
		IterateRenderables(pSets[i], vStart, vEnd, &lineBV);
	}
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::UpdateMessages(float afTimeStep)
{
	for(tLuxDebugMessageListIt it = mlstMessages.begin(); it != mlstMessages.end();)
	{
		cLuxDebugMessage& debugMessage = *it;
		debugMessage.mfCount-=afTimeStep;
		if(debugMessage.mfCount <= 0)
		{
			it = mlstMessages.erase(it);
		}
		else
		{
			++it;
		}
	}
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::CreateScriptOutputWindow()
{
	if(Interface<cLuxBase>::Get()->mpConfigHandler->mbLoadDebugMenu==false) return;

	//////////////////////////
	//Set up variables
	cWidgetCheckBox *pCheckBox=NULL;
	cWidgetButton *pButton = NULL;
	cWidgetComboBox *pComboBox = NULL;
	cWidgetLabel *pLabel = NULL;
	cWidgetGroup *pGroup = NULL;
	cWidgetSlider *pSlider = NULL;

	cVector3f vGroupPos =0;
	cVector2f vGroupSize =0;

	///////////////////////////
	//Window
	cVector2f vSize = cVector2f(700, 550);
	cVector3f vPos = cVector3f(mpGuiSet->GetVirtualSize().x/2 - vSize.x/2, 50, 10);
	mpScriptOutputWindow = mpGuiSet->CreateWidgetWindow(0,vPos,vSize,_W("Script output") );

	///////////////////////////
	// Frame
	mpScriptOutputFrame = mpGuiSet->CreateWidgetFrame(cVector3f(10, 30, 1), vSize-cVector2f(20, 80), true, mpScriptOutputWindow, true, true);

	///////////////////////////
	// Button
	vGroupSize = cVector2f(110, 30);
	vGroupPos = cVector3f(vSize.x/2 - vGroupSize.x/2, vSize.y - vGroupSize.y - 10,1);
	pButton = mpGuiSet->CreateWidgetButton(vGroupPos, vGroupSize,_W("Close Window"), mpScriptOutputWindow); 
	pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressCloseScriptOutput));

	mpScriptOutputWindow->SetVisible(false);
	mpScriptOutputWindow->SetEnabled(false);
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::CreateScriptOutputWindowText(const tWString& asOutput)
{
	if(Interface<cLuxBase>::Get()->mpConfigHandler->mbLoadDebugMenu==false) return;

	//////////////////////////
	// Destroy all widgets
	if(mlstScriptOutputWidgets.size()>0)
	{
		tWidgetListIt it = mlstScriptOutputWidgets.begin(); 
		for(; it != mlstScriptOutputWidgets.end(); ++it)
		{
			iWidget *pWidget = *it;
            
			mpGuiSet->DestroyWidget(pWidget);
		}
	}
	mlstScriptOutputWidgets.clear();


	//////////////////////////
	// Create text widgets
	cWidgetLabel *pLabel = NULL;
	iFontData *pFont =mpGuiSet->GetSkin()->GetFont(eGuiSkinFont_Default)->mpFont.Get();
	
	cVector3f vGroupPos = cVector3f(5, 10, 1);
	cVector2f vGroupSize = cVector2f(200, 16);
	cVector2f vFontSize = 14;

	tWStringVec vRows;
    tWString sSepp = _W("\n");
	cString::GetStringVecW(asOutput, vRows,&sSepp);

    for(size_t i=0; i<vRows.size(); ++i)
	{
		float fWidth = pFont->GetLength(vFontSize, vRows[i].c_str());

		pLabel = mpGuiSet->CreateWidgetLabel(vGroupPos, cVector2f(fWidth ,vGroupSize.y),vRows[i], mpScriptOutputFrame);
		pLabel->SetDefaultFontSize(vFontSize);
		mlstScriptOutputWidgets.push_back(pLabel);

		vGroupPos.y += vFontSize.y +2.0f;
	}
}

//-----------------------------------------------------------------------


void cLuxDebugHandler::CreateGuiWindow()
{
	if(Interface<cLuxBase>::Get()->mpConfigHandler->mbLoadDebugMenu==false) return;

	//////////////////////////
	//Set up variables
	cWidgetCheckBox *pCheckBox=NULL;
	cWidgetButton *pButton = NULL;
	cWidgetComboBox *pComboBox = NULL;
	cWidgetLabel *pLabel = NULL;
	cWidgetGroup *pGroup = NULL;
	cWidgetSlider *pSlider = NULL;

	cVector3f vGroupPos =0;
	cVector2f vGroupSize =0;

	///////////////////////////
	//Window
	cVector2f vSize = cVector2f(250, 901);
	vGroupSize.x = vSize.x - 20;
	cVector3f vPos = cVector3f(mpGuiSet->GetVirtualSize().x - vSize.x - 10, 10, 0);
	mpDebugWindow = mpGuiSet->CreateWidgetWindow(0,vPos,vSize,_W("Debug Toolbar") );

	vSize = cVector2f(vSize.x-30, 18);
	vPos = cVector3f(10, 30, 0.1f);


	//////////////////////////
	//Debug texts
	{
		//Group
		vGroupPos = cVector3f(5,10,0.1f);
		pGroup = mpGuiSet->CreateWidgetGroup(vPos,100,_W("Debug texts"),mpDebugWindow);

		//Show FPS
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos,vSize,_W("Show FPS"),pGroup);
		pCheckBox->SetChecked(mbShowFPS);
		pCheckBox->SetUserValue(0);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Show player info
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos,vSize,_W("Show player info"),pGroup);
		pCheckBox->SetChecked(mbShowPlayerInfo);
		pCheckBox->SetUserValue(1);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Show entity info
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos,vSize,_W("Show entity info"),pGroup);
		pCheckBox->SetChecked(mbShowEntityInfo);
		pCheckBox->SetUserValue(2);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Show sounds playing
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos,vSize,_W("Show sounds playing"),pGroup);
		pCheckBox->SetChecked(mbShowSoundPlaying);
		pCheckBox->SetUserValue(3);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Show debug messages
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos,vSize,_W("Show debug messages"),pGroup);
		pCheckBox->SetChecked(mbShowDebugMessages);
		pCheckBox->SetUserValue(4);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Show error messages
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos,vSize,_W("Show errors and warnings"),pGroup);
		pCheckBox->SetChecked(mbShowErrorMessages);
		pCheckBox->SetUserValue(12);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Inspection mode
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos,vSize,_W("Inspection mode"),pGroup);
		pCheckBox->SetChecked(mbInspectionMode);
		pCheckBox->SetUserValue(5);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Occlusion culling
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos,vSize,_W("Occlusion Culling"),pGroup);
		pCheckBox->SetChecked(Interface<cLuxBase>::Get()->mpMapHandler->GetViewport()->GetRenderSettings()->mbUseOcclusionCulling);
		pCheckBox->SetUserValue(6);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Physics debug drawing
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos, vSize, _W("Draw physics debug"), pGroup);
		pCheckBox->SetChecked(mbDrawPhysics);
		pCheckBox->SetUserValue(11);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Resource logging
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos, vSize, _W("Resource Logging"), pGroup);
		pCheckBox->SetChecked(iResourceBase::GetLogCreateAndDelete(), false);
		pCheckBox->SetUserValue(7);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Print Container debug info
		pButton = mpGuiSet->CreateWidgetButton(vGroupPos,vSize,_W("Print Container Debug Info"),pGroup);
		pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressPrinfContDebugInfo));
		vGroupPos.y += 22;

		//Group end
		vGroupSize.y = vGroupPos.y + 15;
		pGroup->SetSize(vGroupSize);
		vPos.y += vGroupSize.y + 15;
	}

	//////////////////////////
	//Map
	{
		//Group
		vGroupPos = cVector3f(5,10,0.1f);
		pGroup = mpGuiSet->CreateWidgetGroup(vPos,100,_W("Map"),mpDebugWindow);

		pButton = mpGuiSet->CreateWidgetButton(vGroupPos,vSize,_W("Load Map"),pGroup);
		pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressLoadWorld));
		vGroupPos.y += 22;

		pButton = mpGuiSet->CreateWidgetButton(vGroupPos,vSize,_W("Recompile Script and Lang"),pGroup);
		pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressRecompileScript));
		vGroupPos.y += 22;

		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos, vSize, _W("Reload from current pos"), pGroup);
		pCheckBox->SetChecked(mbReloadFromCurrentPosition, false);
		pCheckBox->SetUserValue(8);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos, vSize, _W("Fast Physics Load"), pGroup);
		pCheckBox->SetChecked(Interface<cLuxBase>::Get()->mpConfigHandler->mbFastPhysicsLoad, false);
		pCheckBox->SetUserValue(9);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		pButton = mpGuiSet->CreateWidgetButton(vGroupPos,vSize,_W("Reload Map"),pGroup);
		pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressLevelReload));
		vGroupPos.y += 22;

		pButton = mpGuiSet->CreateWidgetButton(vGroupPos,vSize,_W("Quick Map Reload (F2)"),pGroup);
		pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressQuickLevelReload));
		vGroupPos.y += 22;

		pButton = mpGuiSet->CreateWidgetButton(vGroupPos,vSize,_W("Test Change Map Save"),pGroup);
		pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressTestChangeMapSave));
		vGroupPos.y += 22;

		pButton = mpGuiSet->CreateWidgetButton(vGroupPos,vSize,_W("Teleport to start pos"),pGroup);
		pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressTelportPlayer));
		vGroupPos.y += 22;

		mpCBPlayerStarts = mpGuiSet->CreateWidgetComboBox(vGroupPos,vSize,_W("None"),pGroup);
		mpCBPlayerStarts->SetSelectedItem(-1);
		vGroupPos.y += 22;
		
		pButton = mpGuiSet->CreateWidgetButton(vGroupPos,vSize,_W("Map Batch"),pGroup);
		pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressBatchLoad));
		vGroupPos.y += 22;
		

		
		//Group end
		vGroupSize.y = vGroupPos.y + 15;
		pGroup->SetSize(vGroupSize);
		vPos.y += vGroupSize.y + 15;
	}

	//////////////////////////
	//Game
	{
		//Group
		vGroupPos = cVector3f(5,10,0.1f);
		pGroup = mpGuiSet->CreateWidgetGroup(vPos,100,_W("Game"),mpDebugWindow);

		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos, vSize, _W("Disable Flashbacks"), pGroup);
		pCheckBox->SetChecked(mbDisableFlashBacks, false);
		pCheckBox->SetUserValue(10);
		pCheckBox->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;
		
		mpCBFastForward = mpGuiSet->CreateWidgetCheckBox(vGroupPos, vSize, _W("Fast Forward (F3)"), pGroup);
		mpCBFastForward->SetChecked(mbFastForward, false);
		mpCBFastForward->AddCallback(eGuiMessage_CheckChange,this, kGuiCallback(ChangeDebugText));
		mpCBFastForward->SetUserValue(17);
		vGroupPos.y += 22;

		//Enable fly camera
		pCheckBox = mpGuiSet->CreateWidgetCheckBox(vGroupPos, vSize, _W("Fly camera"), pGroup);
		pCheckBox->SetChecked(false);
		pCheckBox->SetUserValue(13);
		pCheckBox->AddCallback(eGuiMessage_CheckChange, this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;

		//Set fly camera speed
		pSlider = mpGuiSet->CreateWidgetSlider(eWidgetSliderOrientation_Horizontal, vGroupPos, vSize, 100, pGroup, ("Fly camera speed"));
		pSlider->SetValue(10, false);
		pSlider->SetUserValue(14);
		pSlider->AddCallback(eGuiMessage_SliderMove, this, kGuiCallback(ChangeDebugText));
		vGroupPos.y += 22;


		//Group end
		vGroupSize.y = vGroupPos.y + 15;
		pGroup->SetSize(vGroupSize);
		vPos.y += vGroupSize.y + 15;
	}

	//////////////////////////
	// Renderer
	{
		vGroupPos = cVector3f(5, 10, 0.1f);
		pGroup = mpGuiSet->CreateWidgetGroup(vPos, 100, _W("Renderer"), mpDebugWindow);

		cGraphics *pGraphics = Interface<cEngine>::Get()->GetGraphics();

		// User values carry the backend so selection never depends on item order.
		mpCBRendererBackend = mpGuiSet->CreateWidgetComboBox(vGroupPos, vSize, _W(""), pGroup);
		mpCBRendererBackend->AddItem("Standard")->SetUserValue((int)eRendererBackend_Standard);
		mpCBRendererBackend->AddItem("Ray Traced")->SetUserValue((int)eRendererBackend_RayTraced);

		mLastSeenRendererBackend = pGraphics->GetRendererBackend();
		mpCBRendererBackend->SetSelectedItem(mLastSeenRendererBackend == eRendererBackend_RayTraced ? 1 : 0, false, false);

		// The engine already started Standard on a GPU without ray tracing.
		mpCBRendererBackend->SetEnabled(pGraphics->IsRayTracedSupported());
		mpCBRendererBackend->AddCallback(eGuiMessage_SelectionChange, this, kGuiCallback(ChangeRendererBackend));
		vGroupPos.y += 22;

		// Global illumination; item index is cGraphicsQuality::globalIllumination (0 off .. 3 high).
		mpCBGlobalIllumination = mpGuiSet->CreateWidgetComboBox(vGroupPos, vSize, _W(""), pGroup);
		mpCBGlobalIllumination->AddItem("Global illumination: Off");
		mpCBGlobalIllumination->AddItem("Global illumination: Low");
		mpCBGlobalIllumination->AddItem("Global illumination: Medium");
		mpCBGlobalIllumination->AddItem("Global illumination: High");

		mlLastSeenGlobalIllumination = Interface<cSettings>::Get()->graphics.quality.globalIllumination;
		mpCBGlobalIllumination->SetSelectedItem(mlLastSeenGlobalIllumination, false, false);
		mpCBGlobalIllumination->AddCallback(eGuiMessage_SelectionChange, this, kGuiCallback(ChangeGlobalIllumination));
		vGroupPos.y += 22;

		// Translucent term toggles (find which term over-brightens glass).
		{
			// Bits 3-4 are cost probes: drop the per-light loop of lit glass, and
			// copy the whole scene for every refractive draw (the old behaviour).
			const wchar_t *vLabels[kTranslucentDebugNum] = { L"Glass: no env reflection", L"Glass: no rim", L"Glass: no fresnel",
				L"Glass: no direct lights", L"Glass: full refraction copies" };
			for(int i=0;i<kTranslucentDebugNum;++i)
			{
				mpCBTranslucentDebug[i] = mpGuiSet->CreateWidgetCheckBox(vGroupPos, vSize, vLabels[i], pGroup);
				mpCBTranslucentDebug[i]->SetChecked((pGraphics->translucentDebugMask & (1u<<i))!=0, false);
				mpCBTranslucentDebug[i]->SetUserValue(i);
				mpCBTranslucentDebug[i]->AddCallback(eGuiMessage_CheckChange, this, kGuiCallback(ChangeTranslucentDebug));
				vGroupPos.y += 22;
			}
		}

		// Group end
		vGroupSize.y = vGroupPos.y + 15;
		pGroup->SetSize(vGroupSize);
		vPos.y += vGroupSize.y + 15;
	}

	//////////////////////////
	// Render Scale (dev)
	{
		// Development-only control for the render/display resolution split: it only changes
		// the render extent so the spatial-fallback and display-depth-reconstruction paths
		// can be exercised; it wires no upscaler provider and enables no camera jitter.
		vGroupPos = cVector3f(5, 10, 0.1f);
		pGroup = mpGuiSet->CreateWidgetGroup(vPos, 100, _W("Render Scale (dev)"), mpDebugWindow);

		// Deliberately not persisted; each launch starts at native.
		mpCBRenderScale = mpGuiSet->CreateWidgetComboBox(vGroupPos, vSize, _W("Native (100%)"), pGroup);
		mpCBRenderScale->AddItem("Native (100%)");
		mpCBRenderScale->AddItem("90%");
		mpCBRenderScale->AddItem("75%");
		mpCBRenderScale->AddItem("66%");
		mpCBRenderScale->AddItem("50%");
		mpCBRenderScale->AddItem("33%");
		mpCBRenderScale->SetSelectedItem(0);
		mpCBRenderScale->AddCallback(eGuiMessage_SelectionChange, this, kGuiCallback(ChangeRenderScale));
		vGroupPos.y += 22;

		// Group end
		vGroupSize.y = vGroupPos.y + 15;
		pGroup->SetSize(vGroupSize);
		vPos.y += vGroupSize.y + 15;
	}

	//////////////////////////
	// Script output window
	CreateScriptOutputWindow();
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::ShowScriptOutputWindow(const tWString& asName, const tString& asText)
{
	CreateScriptOutputWindowText(cString::To16Char(asText));

	mpScriptOutputWindow->SetText(_W("Script output for ")+asName);
	mpScriptOutputWindow->SetEnabled(true);
	mpScriptOutputWindow->SetVisible(true);
}

//-----------------------------------------------------------------------


bool cLuxDebugHandler::RecompileScript()
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	
	tString sOutput;
	if(pMap->RecompileScript(&sOutput)==false)
	{
		ShowScriptOutputWindow(_W("Map"), sOutput);
		return false;
	}
	if(Interface<cLuxBase>::Get()->mpGlobalDataHandler->RecompileScript(&sOutput)==false)
	{
		ShowScriptOutputWindow(_W("Global"), sOutput);
		return false;
	}
	
	return true;
}

void cLuxDebugHandler::ReloadTranslations()
{
	Interface<cEngine>::Get()->GetResources()->ClearTranslations();
	Interface<cLuxBase>::Get()->LoadLanguage(Interface<cLuxBase>::Get()->mpMainConfig->GetString("Game", "StartLanguage", Interface<cLuxBase>::Get()->msDefaultGameLanguage), true);
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::ReloadMap()
{
	///////////////////
	// Reload all resources
	Interface<cEngine>::Get()->GetResources()->LoadResourceDirsFile(Interface<cLuxBase>::Get()->msResourceConfigPath
#ifdef USERDIR_RESOURCES
														   ,Interface<cLuxBase>::Get()->msUserResourceDir
#endif
														   );

	///////////////////
	// Reload all lang files
	ReloadTranslations();

	///////////////////
	//Script
	if(RecompileScript()==false)
	{
		return;
	}

	///////////////////
	// Stop music
	Interface<cEngine>::Get()->GetSound()->GetMusicHandler()->Stop(10);

	///////////////////
	//Get char variables
	iCharacterBody *pCharBody = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody();
	cVector3f vPlayerPos = pCharBody->GetPosition();
	cCamera *pCam = Interface<cLuxBase>::Get()->mpPlayer->GetCamera();
	cVector3f vCameraAngles = cVector3f(pCam->GetPitch(),pCam->GetYaw(), 0);

	///////////////////
	//Reload map
	tString sMapFile = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()->GetFileName();
	Interface<cLuxBase>::Get()->Reset();
	
	Interface<cEngine>::Get()->GetResources()->GetSoundManager()->DestroyUnused(0);
	Interface<cEngine>::Get()->GetResources()->GetParticleManager()->DestroyUnused(0);
	Interface<cEngine>::Get()->GetResources()->GetSoundEntityManager()->DestroyUnused(0);

	Interface<cLuxBase>::Get()->StartGame(sMapFile, "", "");

	///////////////////
	//Set char variables
	if(mbReloadFromCurrentPosition)
	{
		pCharBody = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody();
		pCam = Interface<cLuxBase>::Get()->mpPlayer->GetCamera();

		pCam->SetPitch(vCameraAngles.x);
		pCam->SetYaw(vCameraAngles.y);
		pCam->SetRoll(vCameraAngles.z);
		pCharBody->SetPosition(vPlayerPos);
		pCharBody->SetYaw(pCam->GetYaw());
	}
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::QuickReloadMap()
{
	///////////////////
	// Save cache of all entity meshes
	cLuxModelCache cache;
	cache.Create();
	
	
	///////////////////
	// Reload
	ReloadMap();	

	///////////////////
	// Destroy mesh and animation cache
	cache.Destroy();	
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::TestChangeMapSave()
{
	Interface<cLuxBase>::Get()->mpLoadScreenHandler->DrawMenuScreen();

	///////////////////
	//Get char variables
	iCharacterBody *pCharBody = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody();
	cVector3f vPlayerPos = pCharBody->GetPosition();
	cCamera *pCam = Interface<cLuxBase>::Get()->mpPlayer->GetCamera();
	cVector3f vCameraAngles = cVector3f(pCam->GetPitch(),pCam->GetYaw(), 0);

	///////////////////
	// Save cache of all entity meshes
	cLuxModelCache cache;
	cache.Create();

	cLuxSavedGameMapCollection *pSavedMaps = Interface<cLuxBase>::Get()->mpMapHandler->GetSavedMapCollection();
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	tString sMapFile = pMap->GetFileName();

	pSavedMaps->SaveMap(pMap);

	//No need to call destroy or leave, as this in done in destroy!
	Interface<cLuxBase>::Get()->mpMapHandler->DestroyMap(pMap, false);

	//Save, reset, and the load the saved maps so the saved data format is tested too!
	tWString sFile = _W("_debug_test_change_map.save");
	cSerializeClass::SaveToFile(pSavedMaps,sFile,"SavedMaps");
	pSavedMaps->Reset();
	cSerializeClass::LoadFromFile(pSavedMaps, sFile);

	pMap = Interface<cLuxBase>::Get()->mpMapHandler->LoadMap(sMapFile,true);
	
	Interface<cLuxBase>::Get()->mpMapHandler->SetCurrentMap(pMap, false, false, "");
	
	pSavedMaps->LoadMap(pMap);

	pMap->RunScript("OnEnter()");

	///////////////////
	// Destroy mesh and animation cache
	cache.Destroy();

	///////////////////
	//Set char variables
	if(mbReloadFromCurrentPosition)
	{
		pCharBody = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody();
		pCam = Interface<cLuxBase>::Get()->mpPlayer->GetCamera();

		pCam->SetPitch(vCameraAngles.x);
		pCam->SetYaw(vCameraAngles.y);
		pCam->SetRoll(vCameraAngles.z);
		pCharBody->SetPosition(vPlayerPos);
		pCharBody->SetYaw(pCam->GetYaw());
	}
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::LoadBatchLoadFile(const tWString& asFilePath)
{
	tString sFileData;
	unsigned int lFileSize = cPlatform::GetFileSize(asFilePath);
	sFileData.resize(lFileSize);
	cPlatform::CopyFileToBuffer(asFilePath,&sFileData[0],lFileSize);

	tStringVec vStrings;
	cString::GetStringVec(sFileData, vStrings);

	m_lstBatchMaps.clear();
	for(size_t i=0; i<vStrings.size(); ++i) m_lstBatchMaps.push_back(vStrings[i]);
}

//-----------------------------------------------------------------------

void cLuxDebugHandler::DrawDynamicContainerDebugInfo()
{
	cRenderableSet* pDynSet = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()->GetWorld()->GetRenderableSet(eWorldContainerType_Dynamic);
	pDynSet->UpdateBeforeRendering();

	////////////////////////////////////////
	// Dynamic set output
	HPL_Info("Game", "---------- BEGIN DYNAMIC SET OUTPUT (%d objects) ---------------", pDynSet->Size());

	for(iRenderable *pObject : pDynSet->GetObjects())
	{
		cBoundingVolume *pBV = pObject->GetBoundingVolume();
		HPL_Info("Game", " %s (%s) AABB: (%s)-(%s)", pObject->GetName().c_str(), pObject->GetEntityType().c_str(),
											pBV->GetMin().ToString().c_str(), pBV->GetMax().ToString().c_str());
	}

	HPL_Info("Game", "---------- END DYNAMIC SET OUTPUT ---------------");
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// GUI CALLBACKS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

bool cLuxDebugHandler::ChangeDebugText(iWidget* apWidget, const cGuiMessageData& aData)
{
	int lNum = apWidget->GetUserValue();
	bool bActive = aData.mlVal == 1;

    if(lNum == 0)		mbShowFPS = bActive;
	else if(lNum == 1)	 mbShowPlayerInfo = bActive;
	else if(lNum == 2)	 mbShowEntityInfo = bActive;
	else if(lNum == 3)	 mbShowSoundPlaying = bActive;
	else if(lNum == 4)	 mbShowDebugMessages = bActive;
	else if(lNum == 5)	 mbInspectionMode = bActive;
	else if(lNum == 6)	 Interface<cLuxBase>::Get()->mpMapHandler->GetViewport()->GetRenderSettings()->mbUseOcclusionCulling = bActive;
	else if(lNum == 7)	 iResourceBase::SetLogCreateAndDelete(bActive);
	else if(lNum == 8)	 mbReloadFromCurrentPosition = bActive;
	else if(lNum == 9)	 Interface<cLuxBase>::Get()->mpConfigHandler->mbFastPhysicsLoad = bActive;
	else if(lNum == 10)	 mbDisableFlashBacks = bActive;
	else if(lNum == 11)  mbDrawPhysics = bActive;
	else if(lNum == 12)  mbShowErrorMessages = bActive;

	else if(lNum == 13)  Interface<cLuxBase>::Get()->mpPlayer->SetFreeCamActive(bActive);
	else if(lNum == 14)  Interface<cLuxBase>::Get()->mpPlayer->SetFreeCamSpeed( cMath::Max((float)aData.mlVal/ 100.0f, 0.001f) );

	else if(lNum == 17)  SetFastForward(bActive);

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, ChangeDebugText);

//-----------------------------------------------------------------------

bool cLuxDebugHandler::PressPrinfContDebugInfo(iWidget* apWidget, const cGuiMessageData& aData)
{
	DrawDynamicContainerDebugInfo();
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, PressPrinfContDebugInfo);

//-----------------------------------------------------------------------

bool cLuxDebugHandler::PressLevelReload(iWidget* apWidget, const cGuiMessageData& aData)
{
	ReloadMap();
	
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, PressLevelReload);

//-----------------------------------------------------------------------

bool cLuxDebugHandler::PressQuickLevelReload(iWidget* apWidget, const cGuiMessageData& aData)
{
	QuickReloadMap();
	
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, PressQuickLevelReload);

//-----------------------------------------------------------------------

bool cLuxDebugHandler::PressTestChangeMapSave(iWidget* apWidget,const cGuiMessageData& aData)
{
	TestChangeMapSave();

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, PressTestChangeMapSave); 

//-----------------------------------------------------------------------

bool cLuxDebugHandler::PressLoadWorld(iWidget* apWidget,const cGuiMessageData& aData)
{
	mvPickedFiles.clear();
	
	cGuiPopUpFilePicker* pPicker = mpGuiSet->CreatePopUpLoadFilePicker(mvPickedFiles,false,msCurrentFilePath,false, this, kGuiCallback(LoadWorldFromFilePicker));
	pPicker->AddCategory(_W("Scenes"),_W("*.hpm"));
	pPicker->AddFilter(0, _W("*.dae"));

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, PressLoadWorld); 

bool cLuxDebugHandler::LoadWorldFromFilePicker(iWidget* apWidget,const cGuiMessageData& aData)
{
	if(mvPickedFiles.empty()) return true;

	tWString& sFilePath = mvPickedFiles[0];

	msCurrentFilePath = cString::GetFilePathW(sFilePath);
	
	tString sMapFile = cString::To8Char(cString::GetFileNameW(sFilePath));
	Interface<cLuxBase>::Get()->Reset();
	Interface<cLuxBase>::Get()->StartGame(sMapFile, "", "");
	
	return true;		
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, LoadWorldFromFilePicker); 

//-----------------------------------------------------------------------

bool cLuxDebugHandler::PressTelportPlayer(iWidget* apWidget,const cGuiMessageData& aData)
{
	if(mpCBPlayerStarts->GetSelectedItem()<0) return true;

    cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	
	const cWidgetItem *pItem = mpCBPlayerStarts->GetItem(mpCBPlayerStarts->GetSelectedItem());
	pMap->PlacePlayerAtStartPos(cString::To8Char(pItem->GetText()));
	
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, PressTelportPlayer); 

//-----------------------------------------------------------------------

bool cLuxDebugHandler::PressRecompileScript(iWidget* apWidget,const cGuiMessageData& aData)
{
	if(RecompileScript())
	{
		ReloadTranslations();
	}
	
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, PressRecompileScript); 

//-----------------------------------------------------------------------


//-----------------------------------------------------------------------


//-----------------------------------------------------------------------

bool cLuxDebugHandler::PressCloseScriptOutput(iWidget* apWidget,const cGuiMessageData& aData)
{
    mpScriptOutputWindow->SetVisible(false);
	mpScriptOutputWindow->SetEnabled(false);

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, PressCloseScriptOutput); 

//-----------------------------------------------------------------------

bool cLuxDebugHandler::PressBatchLoad(iWidget* apWidget,const cGuiMessageData& aData)
{
	mvPickedFiles.clear();

	cGuiPopUpFilePicker* pPicker = mpGuiSet->CreatePopUpLoadFilePicker(mvPickedFiles,false,msCurrentFilePath,false, this, kGuiCallback(PressLoadBatchLoadFile));
	pPicker->AddCategory(_W("MapBatch"),_W("*.mapbatch"));

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, PressBatchLoad);

bool cLuxDebugHandler::PressLoadBatchLoadFile(iWidget* apWidget,const cGuiMessageData& aData)
{
	if(mvPickedFiles.empty()) return true;
	
	LoadBatchLoadFile(mvPickedFiles[0]);
	
	return true;		
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, PressLoadBatchLoadFile); 

//-----------------------------------------------------------------------

// Development-only control for the render/display resolution split: it only changes
// the render extent so the spatial-fallback and display-depth-reconstruction paths
// can be exercised; it wires no upscaler provider and enables no camera jitter.
bool cLuxDebugHandler::ChangeRenderScale(iWidget* apWidget, const cGuiMessageData& aData)
{
	static const float vRenderScales[] = {1.0f, 0.90f, 0.75f, 0.66f, 0.50f, 0.33f};
	if(aData.mlVal < 0 || aData.mlVal >= (int)(sizeof(vRenderScales) / sizeof(vRenderScales[0]))) return true;

	Interface<cSettings>::Get()->graphics.renderScale = vRenderScales[aData.mlVal];
	Interface<cSettings>::Get()->Publish();

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, ChangeRenderScale);

//-----------------------------------------------------------------------

bool cLuxDebugHandler::ChangeRendererBackend(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mlVal < 0 || aData.mlVal >= mpCBRendererBackend->GetItemNum()) return true;

	cWidgetItem* pItem = mpCBRendererBackend->GetItem(aData.mlVal);
	eRendererBackend backend = pItem->GetUserValue() == (int)eRendererBackend_RayTraced ?
									eRendererBackend_RayTraced : eRendererBackend_Standard;

	// Saved on exit, same as the Options menu.
	Interface<cSettings>::Get()->graphics.backend = backend;
	// The switch itself waits for the next frame boundary. If it is refused the
	// setting goes back, so the combo has to be read again.
	if(Interface<cSettings>::Get()->Publish().rejected & eSetting_RendererBackend)
		mLastSeenRendererBackend = eRendererBackend_LastEnum;

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, ChangeRendererBackend);

//-----------------------------------------------------------------------

void cLuxDebugHandler::SyncRendererBackendCombo()
{
	if(mpCBRendererBackend == NULL) return;

	eRendererBackend current = Interface<cEngine>::Get()->GetGraphics()->GetRendererBackend();
	if(current == mLastSeenRendererBackend) return;

	mLastSeenRendererBackend = current;
	mpCBRendererBackend->SetSelectedItem(current == eRendererBackend_RayTraced ? 1 : 0, false, false);
}

//-----------------------------------------------------------------------

bool cLuxDebugHandler::ChangeGlobalIllumination(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mlVal < 0 || aData.mlVal > 3) return true;

	// The renderer reads it on the next frame; the user config is saved on exit.
	Interface<cSettings>::Get()->graphics.quality.globalIllumination = aData.mlVal;
	Interface<cSettings>::Get()->Publish();
	if(cConfigFile *pConfig = Interface<cLuxBase>::Get()->mpUserConfig) pConfig->SetInt("Graphics", "GlobalIllumination", aData.mlVal);
	mlLastSeenGlobalIllumination = aData.mlVal;

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, ChangeGlobalIllumination);

//-----------------------------------------------------------------------

bool cLuxDebugHandler::ChangeTranslucentDebug(iWidget* apWidget, const cGuiMessageData& aData)
{
	const uint32_t lBit = 1u << apWidget->GetUserValue();
	uint32_t &lMask = Interface<cEngine>::Get()->GetGraphics()->translucentDebugMask;
	lMask = aData.mlVal != 0 ? (lMask | lBit) : (lMask & ~lBit);
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxDebugHandler, ChangeTranslucentDebug);

//-----------------------------------------------------------------------

void cLuxDebugHandler::SyncGlobalIlluminationCombo()
{
	if(mpCBGlobalIllumination == NULL) return;

	int current = Interface<cSettings>::Get()->graphics.quality.globalIllumination;
	if(current == mlLastSeenGlobalIllumination) return;

	mlLastSeenGlobalIllumination = current;
	mpCBGlobalIllumination->SetSelectedItem(current, false, false);
}
