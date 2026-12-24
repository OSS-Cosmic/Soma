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

#include "ModelEditor.h"
#include "EditorEditModeEmission.h"
#include "EmissionBakeScene.h"
#include "EntityWrapperLight.h"
#include <filesystem>
#include "system/Trace.h"

#include <tinyxml2.h>

#include "../common/DirectoryHandler.h"

#include "../common/EditorActionHandler.h"

#include "../common/EditorEditModeFactory.h"
#include "../common/EditorEditModeDummy.h"
#include "../common/EditorEditModeStaticObjects.h"
#include "../common/EditorEditModeSelect.h"
#include "../common/EditorEditModeBodies.h"
#include "../common/EditorEditModeJoints.h"
#include "../common/EditorEditModeLights.h"
#include "../common/EditorEditModeBillboards.h"
#include "../common/EditorEditModeParticleSystems.h"
#include "../common/EditorEditModeSounds.h"

#include "../common/EditorWindowFactory.h"
#include "../common/EditorWindowViewport.h"
#include "../common/EditorWindowSelect.h"
#include "../common/EditorWindowEntitySearch.h"
#include "../common/EditorWindowTextureBrowser.h"
#include "../common/EditorWindowEditModeSidebar.h"
#include "../common/EditorGrid.h"
#include "../common/EditorSelection.h"
#include "../common/EditorVar.h"

#include "../common/EntityWrapper.h"

#include <algorithm>

#include "../common/EditorWindowMaterialEditor.h"

#include "ModelEditorEditModeToolbox.h"
#include "ModelEditorLowerToolbar.h"
#include "ModelEditorWindowUserSettings.h"
#include "ModelEditorWindowOutline.h"
#include "ModelEditorWindowPhysicsTest.h"
#include "ModelEditorWindowAnimations.h"
#include "ModelEditorReloadNotify.h"

#include "ModelEditorWorld.h"
#include "ModelEditorActions.h"



//--------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
///////////////////////////////////////////////////////////////////////

//--------------------------------------------------------------------

cModelEditor::cModelEditor() : iEditorBase(_W("Models"), _W("*.ent"))
{
	mlNotifyPort = 0;
}

cModelEditor::~cModelEditor()
{
	OnSaveConfig();
}

//--------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
///////////////////////////////////////////////////////////////////////

//--------------------------------------------------------------------

void cModelEditor::AppSpecificReset()
{
	msImportedMeshFilename = _W("");

	///////////////////////////////////////
	// Viewport Config
	for(int i=0;i<4;++i)
	{
		mvViewports[i]->SetPreset( (eEditorWindowViewportPreset)i ) ;
		mvViewports[i]->GetVCamera()->LockToGrid(false);
	}
	SetFocusedViewport(mvViewports[0]);
}

//--------------------------------------------------------------------

void cModelEditor::SetUpClassDefinitions(cEditorUserClassDefinitionManager* apManager)
{
	apManager->RegisterDefFilename(eUserClassDefinition_Entity, "EntityTypes.cfg", eEditorVarCategory_Type);
}

//--------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////
// PROTECTED METHODS
///////////////////////////////////////////////////////////////////////

//--------------------------------------------------------------------

bool cModelEditor::MainMenu_ItemClick(iWidget* apWidget, const cGuiMessageData& aData)
{
	// TODO: duh this really needs to be done some other way!!
	if(mpCurrentEditMode==GetEditMode("Select"))
	{
		cEditorEditModeSelect* pEditMode = (cEditorEditModeSelect*)mpCurrentEditMode;
		bool bCanDelete = true;
		bool bCanClone = true;
		tEntityWrapperList& lstEntities = mpSelection->GetEntities();
		tEntityWrapperListIt it = lstEntities.begin();
		for(;it!=lstEntities.end();++it)
		{
			iEntityWrapper* pEnt = *it;
			bCanDelete = bCanDelete && pEnt->IsDeletable();
			bCanClone = bCanClone && pEnt->IsCloneable();
		}

		tIntList& lstEntityIDs = mpSelection->GetEntityIDs();
		if(bCanDelete && apWidget==mpMainMenuDelete)
			AddAction(pEditMode->CreateDeleteEntitiesAction(lstEntityIDs));
		else if(bCanClone && apWidget==mpMainMenuClone)
			AddAction(pEditMode->CreateCloneEntitiesAction(lstEntityIDs));
	}

	///////////////////////////////////////////////
	// Menu Item "File.New"
	if(apWidget==mpMainMenuNew)
	{
		Command_New();
	}
	///////////////////////////////////////////////
	// Menu Item "File.Save"
	else if(apWidget==mpMainMenuSave)
	{
		Command_Save();
	}
	///////////////////////////////////////////////
	// Menu Item "File.Save As"
	else if(apWidget==mpMainMenuSaveAs)
	{
		Command_SaveAs();
	}
	///////////////////////////////////////////////
	// Menu Item "File.Open"
	else if(apWidget==mpMainMenuLoad)
	{
		Command_Load();
	}
	///////////////////////////////////////////////
	// Menu Item "File.Exit"
	else if(apWidget==mpMainMenuExit)
	{
		Command_Exit();
	}
	/////////////////////////////////////////////////////////////////
	// Menu Item "File.Import Mesh"
	else if(apWidget==mpMainMenuImport)
	{
		tWStringList vFilters = tWStringList(1,_W("*.dae"));
		vFilters.push_back(_W("*.gltf"));
		vFilters.push_back(_W("*.glb"));
		//vFilters.push_back(_W("*.fbx"));
		ShowLoadFilePicker(mvLoadFilenames, msLastMeshPath,this, kGuiCallback(MeshImport_Callback), _W("Meshes"), vFilters);
	}
	/////////////////////////////////////////////////////////////////
	// Menu Item "Edit.Search Entity"
	else if(apWidget==mpMainMenuSearch)
	{
		cEditorWindowEntitySearch* pWin = cEditorWindowFactory::CreateSearchWindow(this,(cEditorEditModeSelect*)GetEditMode("Select"));
		pWin->SetActive(true);
	}
	/////////////////////////////////////////////////////////////////
	// Menu Item "Settings.User defined variables"
	else if(apWidget==mpMainMenuUserSettings)
	{
		cModelEditorWindowUserSettings* pWin = hplNew(cModelEditorWindowUserSettings,(this));
		pWin->Init();
		AddWindow(pWin);
		pWin->SetActive(true);
	}
	else if(apWidget==mpMainMenuAnimations)
	{
		mpWindowAnimations->SetActive(true);		
	}
	/////////////////////////////////////////////////////////////////
	// Menu Item "View.Outline"
	else if(apWidget==mpMainMenuOutline)
	{
		cModelEditorWindowOutline* pWin = hplNew(cModelEditorWindowOutline,(this));
		pWin->Init();
		AddWindow(pWin);
		pWin->SetActive(true);
	}
	
	return true;
}
kGuiCallbackDeclaredFuncEnd(cModelEditor, MainMenu_ItemClick);

//--------------------------------------------------------------------

bool cModelEditor::MainMenu_UndoRedo(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(apWidget==mpMainMenuUndo)
		mpActionHandler->Undo();
	else if(apWidget==mpMainMenuRedo)
		mpActionHandler->Redo();

	return true;
}
kGuiCallbackDeclaredFuncEnd(cModelEditor, MainMenu_UndoRedo);

//--------------------------------------------------------------------

bool cModelEditor::OnChangeFlags(int alFlags)
{
	bool bMustUpdateLayout = iEditorBase::OnChangeFlags(alFlags);
	if(alFlags&eModelEditorFlag_TestWindowActive)
	{
		bool bActive = GetFlags(eModelEditorFlag_TestWindowActive);

		if(bActive)
		{
			mpTestWindow = hplNew(cModelEditorWindowPhysicsTest,(this));
			mpTestWindow->Init();
			AddWindow(mpTestWindow);
			mpTestWindow->SetPosition(GetLayoutVec3f(eLayoutVec3_ViewportAreaPos));
			mpTestWindow->SetSize(GetLayoutVec2f(eLayoutVec2_ViewportAreaSize));
			mpTestWindow->SetActive(true);			
		}
		else
		{
			if(mpTestWindow)
			{
				mpTestWindow->SetActive(false);
				cEditorWindowFactory::DestroyEditorWindow(mpTestWindow);
				mpTestWindow = NULL;
			}
		}
	}

	return bMustUpdateLayout;
}

//--------------------------------------------------------------------

void cModelEditor::UpdateEditMenu()
{
	mpMainMenuUndo->SetEnabled( !mpActionHandler->IsDoneActionsListEmpty());
	mpMainMenuRedo->SetEnabled( !mpActionHandler->IsUndoneActionsListEmpty());

	bool bHasSelectedObjects = (mpSelection->IsEmpty()==false);

	mpMainMenuDelete->SetEnabled(bHasSelectedObjects && mpSelection->IsDeletable());
	mpMainMenuClone->SetEnabled(bHasSelectedObjects && mpSelection->IsCloneable());

	/*mpMainMenuUndo->SetEnabled( !mpActionHandler->IsDoneActionsListEmpty());
	mpMainMenuRedo->SetEnabled( !mpActionHandler->IsUndoneActionsListEmpty());

	bool bHasSelectedObjects = (mpCurrentEditMode==mvEditModes[eModelEditorEditMode_Select] && 
							   mpSelection->IsEmpty()==false);

	mpMainMenuDelete->SetEnabled(bHasSelectedObjects);
	mpMainMenuClone->SetEnabled(bHasSelectedObjects);*/
}

//--------------------------------------------------------------------

void cModelEditor::OnInit()
{
	mpEngine->GetPhysics()->LoadSurfaceData("materials.cfg");

	/*
	tStringList lstTypes,lstSubTypes;
	cEntityCustomVarHelper::GetTypes(GetCustomVarDefinition(eCustomVarDefinition_Entity), lstTypes);
	msDefaultTypeName = lstTypes.front();
	cEntityCustomVarHelper::GetSubTypesByTypeName(GetCustomVarDefinition(eCustomVarDefinition_Entity), msDefaultTypeName, lstSubTypes, msDefaultSubTypeName);
	*/
	
	AddEditMode(hplNew(cEditorEditModeSelect,(this, mpEditorWorld)));
	AddEditMode(hplNew(cEditorEditModeLights,(this, mpEditorWorld)));
	AddEditMode(hplNew(cEditorEditModeBillboards,(this, mpEditorWorld)));
	AddEditMode(hplNew(cEditorEditModeParticleSystems,(this, mpEditorWorld)));
	AddEditMode(hplNew(cEditorEditModeSounds,(this, mpEditorWorld)));
	AddEditMode(hplNew(cEditorEditModeBodies,(this, mpEditorWorld)));
	AddEditMode(hplNew(cEditorEditModeJoints,(this, mpEditorWorld)));
	AddEditMode(hplNew(cEditorEditModeEmission,(this, (cModelEditorWorld*)mpEditorWorld)));

	cEditorEditModeSelect* pEditMode = (cEditorEditModeSelect*)GetEditMode("Select");
	pEditMode->AddEntityFilter(eEditorEntityType_SubMesh);
	pEditMode->AddEntityFilter(eEditorEntityType_Bone);

	cEditorGrid::SetSnapToGrid(false);
}

//--------------------------------------------------------------------

void cModelEditor::OnInitLayout()
{
	///////////////////////////////////
	// EditMode Tool box
	mpEditModeSidebar->SetPosition(cVector3f(0,mpMainMenu->GetSize().y+2,1));

    ///////////////////////////////////
	// Lower Toolbar
	mpLowerToolbar->SetPosition(cVector3f(GetLayoutVec3f(eLayoutVec3_ViewportAreaPos).x, mvScreenSize.y-50,1));
	
	SetCurrentEditMode(GetEditMode("Select"));

	mpWindowAnimations = hplNew(cModelEditorWindowAnimations,(this));
	mpWindowAnimations->Init();
	AddWindow(mpWindowAnimations);
	mpWindowAnimations->SetActive(false);

	mpTestWindow = NULL;
}

//--------------------------------------------------------------------

void cModelEditor::OnRelayout()
{
	const cVector3f vAreaPos = GetLayoutVec3f(eLayoutVec3_ViewportAreaPos);
	const cVector2f vAreaSize = GetLayoutVec2f(eLayoutVec2_ViewportAreaSize);

	mpLowerToolbar->SetPosition(cVector3f(vAreaPos.x, mvScreenSize.y-50,1));
	mpLowerToolbar->SetSize(cVector2f(vAreaSize.x,50));

	if(mpTestWindow)
		mpTestWindow->SetSize(vAreaSize);
}

//--------------------------------------------------------------------

void cModelEditor::OnSetUpDirectories()
{
	const tWString& sWorkingDir = GetWorkingDir();

	mpDirHandler->AddLookUpDir(eDir_Maps, sWorkingDir + mpMainConfig->GetStringW("Directories", "MapsDir", _W("maps")), true); 
}

//--------------------------------------------------------------------

void cModelEditor::OnUpdate(float afTimeStep)
{
}

//--------------------------------------------------------------------

void cModelEditor::OnPostUpdateLayout()
{
	tString sTitlebarFilename = "";

	tString sModified = mpEditorWorld->IsModified()?"(modified)":"";

	if(msSaveFilename ==_W(""))
	{
		sTitlebarFilename = "Unnamed Model " + sModified;
	}
	if(msSaveFilename !=_W(""))
	{
		int sLastSlashPos = cString::GetLastStringPosW(msSaveFilename,_W("/"));
		sTitlebarFilename = cString::To8Char(cString::SubW(msSaveFilename, sLastSlashPos+1)) + sModified;
	}

    mpEngine->GetGraphics()->GetWindow()->SetCaption(sTitlebarFilename + " - " + msCaption);

	mpMainMenuRecent->ClearMenuItems();

	mpMainMenuRecent->SetEnabled(mlstRecentFiles.empty()==false);

	for(tWStringListIt it=mlstRecentFiles.begin(); it!=mlstRecentFiles.end();++it)
	{
		tWString sRecent = *it;

		if(sRecent==_W(""))
			break;
		
		if(cPlatform::FileExists(sRecent))
		{
			cWidgetMenuItem* pItem = mpMainMenuRecent->AddMenuItem(sRecent);
			pItem->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(RecentFileCallback));
		}
	}

	UpdateEditMenu();
}

//--------------------------------------------------------------------

void cModelEditor::OnInitInput()
{
	/////////////////////////////////////////////////////////
	// Set up Special input keys
	cAction *pAction = mpEngine->GetInput()->CreateAction("ViewMode",-1);
	pAction->AddKey(eKey_LeftAlt);
#if defined(__linux__)
	pAction->AddKey(eKey_LeftSuper);
	pAction->AddKey(eKey_Z);
#endif
	mpEngine->GetInput()->CreateAction("SelectToolActive",-1)->AddKey(eKey_LeftShift);
	mpEngine->GetInput()->CreateAction("AddToCurrentSelection",-1)->AddKey(eKey_LeftCtrl);
}

//--------------------------------------------------------------------

void cModelEditor::OnLoadConfig()
{
	//////////////////////////////////////////////////////////////
	// Set up loading stuff that is specific to this editor, 
	// and stuff like log filename (this is done pre engine creation)
	tWString sConfigFile = GetHomeDir() + _W("ModelEditor.cfg");

	mpLocalConfig = hplNew(cConfigFile, (sConfigFile));
	mpLocalConfig->Load();

	SetSettingValue("ScreenWidth", mpLocalConfig->GetString("Screen","Width","1024"));
	SetSettingValue("ScreenHeight", mpLocalConfig->GetString("Screen","Height","768"));
	SetSettingValue("FullScreen", mpLocalConfig->GetString("Screen","Fullscreen","false"));

	 // Set Input config
	SetSettingValue("TumbleFactor", mpLocalConfig->GetString("Input", "TumbleSpeed", "0.005"));
	SetSettingValue("TrackFactor", mpLocalConfig->GetString("Input", "TrackFactor", "0.005"));
	SetSettingValue("ZoomFactor", mpLocalConfig->GetString("Input", "ZoomFactor", "0.001"));
	SetSettingValue("MouseWheelZoom", mpLocalConfig->GetString("Input", "MouseWheelZoom", "0.1"));

	SetSettingValue("RotateSnap", mpLocalConfig->GetString("Options","RotateSnap", cString::ToString(kPi2f/3)));
	SetSettingValue("ScaleSnap",  mpLocalConfig->GetString("Options","ScaleSnap", "0.5"));
	mpActionHandler->SetMaxUndoSize(mpLocalConfig->GetInt("Options","UndoStackSize", 10));

	for(int i=0;i<10;++i)
	{
		tWString sRecent = mpLocalConfig->GetStringW("Misc", "RecentFile" + cString::ToString(i+1), _W(""));

		if(sRecent==_W(""))
			break;

		if(cPlatform::FileExists(sRecent))
			mlstRecentFiles.push_back(sRecent);
	}


	msCaption = "HPL Model Editor";
	SetLogFile(GetHomeDir() + _W("ModelEditor.log"));

	msLastLoadPath = mpLocalConfig->GetStringW("Directories", "LastUsedPath", GetMainLookUpDir(eDir_Maps));
	msLastMeshPath = mpLocalConfig->GetStringW("Directories", "LastUsedMeshPath", _W(""));
}

//--------------------------------------------------------------------

void cModelEditor::OnSaveConfig()
{
	mpLocalConfig->SetString("Screen","Width", GetSetting("ScreenWidth"));
	mpLocalConfig->SetString("Screen","Height", GetSetting("ScreenHeight"));
	mpLocalConfig->SetString("Screen","Fullscreen", GetSetting("Fullscreen"));

	mpLocalConfig->SetString("Input", "TumbleFactor", GetSetting("TumbleFactor"));
	mpLocalConfig->SetString("Input", "TrackFactor", GetSetting("TrackFactor"));
	mpLocalConfig->SetString("Input", "ZoomFactor", GetSetting("ZoomFactor"));
	mpLocalConfig->SetString("Input", "MouseWheelZoom", GetSetting("MouseWheelZoom"));

	mpLocalConfig->SetString("Options", "RotateSnap", GetSetting("RotateSnap"));
	mpLocalConfig->SetString("Options", "ScaleSnap", GetSetting("ScaleSnap"));

	mpLocalConfig->SetInt("Options","UndoStackSize",(int)mpActionHandler->GetMaxUndoSize());

	int i=0;
	for(tWStringListIt it=mlstRecentFiles.begin(); it!=mlstRecentFiles.end();++it)
	{
		tWString sRecent = *it;

		if(sRecent==_W(""))
			break;
		
		if(cPlatform::FileExists(sRecent))
		{
			mpLocalConfig->SetString("Misc", "RecentFile" + cString::ToString(++i), (const tString&)cString::To8Char(sRecent));
		}
	}

	mpLocalConfig->SetString("Directories", "LastUsedPath", (const tString&)cString::To8Char(msLastLoadPath));
	mpLocalConfig->SetString("Directories", "LastUsedMeshPath", (const tString&)cString::To8Char(msLastMeshPath));

	mpLocalConfig->Save();
	hplDelete(mpLocalConfig);
}

//--------------------------------------------------------------------

bool cModelEditor::MeshImport_Callback(iWidget* apWidget, const cGuiMessageData& aData)
{
	//SetEditorState(eEditorState_Initial);

	if(aData.mlVal==1)
	{
		tWString sFilenameFullPath = mvLoadFilenames.front();
		tString sFilename = cString::To8Char(sFilenameFullPath);
		
		msImportedMeshFilename = cString::To16Char(cString::Sub(sFilename, 0, cString::GetLastStringPos(sFilename, "."))) + _W(".ent");
		
		iEditorAction* pAction = hplNew( cModelEditorActionMeshLoad,( (cModelEditorWorld*)mpEditorWorld, sFilename));
		AddAction(pAction);

		msSaveFilename=msImportedMeshFilename;
		msLastMeshPath = cString::GetFilePathW(sFilenameFullPath);
		msLastSavePath = msLastMeshPath;
	}

	return true;
}
kGuiCallbackDeclaredFuncEnd(cModelEditor, MeshImport_Callback);

//--------------------------------------------------------------------

void cModelEditor::AppSpecificLoad(tinyxml2::XMLElement* apDoc)
{

}

void cModelEditor::AppSpecificSave(tinyxml2::XMLElement* apDoc)
{
	apDoc->SetValue("Entity");

	////////////////////////////////////////
	// TODO: Save user settings data here
	/*
	tinyxml2::XMLElement* pXmlUserVars = apDoc->GetDocument()->NewElement("UserDefinedVariables"); apDoc->InsertEndChild(pXmlUserVars);
	hpl::SetAttributeString(pXmlUserVars, "EntityType", msCurrentTypeName);
	hpl::SetAttributeString(pXmlUserVars, "EntitySubType", msCurrentSubTypeName);
	tCustomVarListIt it = mlstCurrentUserVars.begin();
	for(;it!=mlstCurrentUserVars.end();++it)
	{
		iCustomVar* pVar = *it;
		tinyxml2::XMLElement* pXmlVar = pXmlUserVars->GetDocument()->NewElement(""); pXmlUserVars->InsertEndChild(pXmlVar);
		pVar->SaveValueToElement(pXmlVar);
	}
	*/
}

//--------------------------------------------------------------------

void cModelEditor::OpenStartupFile()
{
	if(msStartupFile.empty())
		return;

	////////////////////////////////////////////////////////////////////
	// The LevelEditor hands us a resource-relative path; resolve it to a full
	// path for the loader, falling back to a literal path if it isn't indexed.
	tWString sFull = GetEngine()->GetResources()->GetFileSearcher()->GetFilePath(msStartupFile);
	if(sFull.empty())
	{
		// A path typed in a shell is relative to where it was typed; the
		// process has since moved to the game directory.
		std::error_code ec;
		std::filesystem::path path(msStartupFile);
		const char* pPwd = getenv("PWD");
		if(path.is_relative() && std::filesystem::exists(path, ec)==false && pPwd &&
		   std::filesystem::exists(std::filesystem::path(pPwd) / path, ec))
			path = std::filesystem::path(pPwd) / path;
		sFull = cString::To16Char(path.generic_string());
	}

	HPL_Info("Editor", "[ModelEditor] opening startup file '%s'", msStartupFile.c_str());

	mvLoadFilenames.clear();
	// A command-line entity can be outside the game's indexed directories.
	// Index its sibling baked maps before the light wrappers are loaded.
	if (!sFull.empty() && cPlatform::FileExists(sFull))
		GetEngine()->GetResources()->AddResourceDir(cString::GetFilePathW(sFull), false);
	mvLoadFilenames.push_back(sFull);
	Load();
}

//--------------------------------------------------------------------

int cModelEditor::BakeEmission(const tString& asLight, bool abInit, bool abJson, const tString& asQuality)
{
	const emission::QualityPreset* pQuality = emission::FindPreset(asQuality);
	if(asQuality.empty()==false && pQuality==NULL)
	{
		tString sNames;
		for(const emission::QualityPreset& preset : emission::QualityPresets())
			sNames += tString(sNames.empty() ? "" : ", ") + preset.name;
		printf("error: unknown quality '%s'; it is one of %s\n", asQuality.c_str(), sNames.c_str());
		return 1;
	}
	cModelEditorWorld* pWorld = (cModelEditorWorld*)mpEditorWorld;
	if(msSaveFilename.empty() || pWorld->GetMesh()==NULL)
	{
		printf("error: could not open '%s' as an entity with a mesh\n", msStartupFile.c_str());
		return 1;
	}

	cEmissionBakeScene scene;
	scene.Refresh(pWorld);
	std::vector<tString> vLights;
	for(const cEmissionLight& light : scene.GetLights())
	{
		iEntityWrapperLight* pWrapper = scene.GetWrapper(light);
		if(asLight.empty() ? (abInit || pWrapper->GetEmissionBake()) && scene.BakedWith(light.msName).empty() : light.msName==asLight)
			vLights.push_back(light.msName);
	}
	if(vLights.empty())
	{
		if(asLight.empty())
			printf("error: no light has emission bake settings; --init adds the defaults\n");
		else
			printf("error: the entity has no light named '%s'\n", asLight.c_str());
		return 1;
	}

	auto quote = [](const std::string& s) {
		std::string sOut = "\"";
		for(char c : s)
		{
			if(c=='"' || c=='\\') sOut += '\\';
			sOut += c;
		}
		return sOut + "\"";
	};
	int lResult = 0;
	std::string sJson;
	for(const tString& sLight : vLights)
	{
		// The bake before went through an action; read the world again.
		scene.Refresh(pWorld);
		cEmissionBakeOutput out;
		std::string sError;
		const bool bOk = scene.BakeLight(this, msSaveFilename, sLight, abInit, pQuality, out, sError);
		if(bOk==false)
			lResult = 1;
		if(abJson)
		{
			sJson += sJson.empty() ? "" : ",";
			sJson += "{\"light\":" + quote(sLight);
			if(bOk)
			{
				char sMean[32];
				snprintf(sMean, sizeof(sMean), "%.6g", out.MeanTransmission());
				sJson += ",\"profile\":" + quote(out.msProfile) + ",\"changed\":" + (out.mbChanged ? "true" : "false") +
						 ",\"meanTransmission\":" + sMean;
				if(out.mbEmissive) sJson += ",\"mode\":\"Emissive\"";
				if(out.mbEmissive || !out.mvBaked.empty())
				{
					char sFlux[32];
					snprintf(sFlux, sizeof(sFlux), "%.6g", out.mfGlassFlux);
					sJson += std::string(",\"glassFlux\":") + sFlux + ",\"bakedLights\":[";
					for(size_t i=0; i<out.mvBaked.size(); ++i)
					{
						const cEmissionBakedLight& baked = out.mvBaked[i];
						if(out.mbEmissive)
						{
							sJson += (i ? ",{\"name\":" : "{\"name\":") + quote(baked.msName) +
								",\"subMesh\":" + quote(baked.msSubMesh) + ",\"firstTriangle\":" + std::to_string(baked.mlPatch) +
								",\"weightedArea\":" + std::to_string(baked.mfWeightedArea) +
								",\"faceStrengthMap\":" + quote(baked.msGlow) + "}";
							continue;
						}
						snprintf(sFlux, sizeof(sFlux), "%.6g", baked.mfGlassFlux);
						sJson += (i ? ",{\"name\":" : "{\"name\":") + quote(baked.msName) + ",\"subMesh\":" + quote(baked.msSubMesh) +
								 ",\"subMeshIndex\":" + std::to_string(baked.mlSubMesh) + ",\"profile\":" + quote(baked.msProfile) +
								 ",\"glow\":" + quote(baked.msGlow) + ",\"lobe\":" + quote(baked.msLobe) + ",\"glassFlux\":" + sFlux + "}";
					}
					sJson += "],\"bakedTogether\":[";
					for(size_t i=0; i<out.mvTogether.size(); ++i)
						sJson += (i ? "," : "") + quote(out.mvTogether[i]);
					sJson += "],\"otherLightsOn\":[";
					for(size_t i=0; i<out.mvStillOn.size(); ++i)
						sJson += (i ? "," : "") + quote(out.mvStillOn[i]);
					sJson += "]";
				}
				sJson += ",\"warnings\":[";
				for(size_t i=0; i<out.mvWarnings.size(); ++i)
					sJson += (i ? "," : "") + quote(out.mvWarnings[i]);
				sJson += "]";
			}
			else
				sJson += ",\"error\":" + quote(sError);
			sJson += "}";
		}
		else if(bOk)
		{
			if(out.mbEmissive)
				printf("%s: %zu emissive patches%s\n", sLight.c_str(), out.mvBaked.size(), out.mbChanged ? "" : " (unchanged)");
			else printf("%s: %s%s, %.1f%% of the light gets out\n", sLight.c_str(), out.mvBaked.empty() ? out.msProfile.c_str() : "glass",
				   out.mbChanged ? "" : " (unchanged)", out.MeanTransmission()*100);
			for(const cEmissionBakedLight& baked : out.mvBaked)
				if(out.mbEmissive)
					printf("%s: %s, first triangle %d, weighted area %.6g\n", baked.msName.c_str(), baked.msSubMesh.c_str(), baked.mlPatch, baked.mfWeightedArea);
				else printf("%s: light %s, sub mesh '%s' (%d): %.1f%% of the light leaves through it\n", sLight.c_str(),
					   baked.msName.c_str(), baked.msSubMesh.c_str(), baked.mlSubMesh, baked.mfGlassFlux*100);
			for(const tString& sOther : out.mvTogether)
				printf("%s: baked together with %s\n", sLight.c_str(), sOther.c_str());
			for(const tString& sOther : out.mvStillOn)
				printf("%s: other light %s stays on\n", sLight.c_str(), sOther.c_str());
			for(const std::string& sWarning : out.mvWarnings)
				printf("warning: %s: %s\n", sLight.c_str(), sWarning.c_str());
		}
		else
			printf("error: %s: %s\n", sLight.c_str(), sError.c_str());
	}

	// Only a changed profile or new settings touch the file.
	const bool bSaved = mpEditorWorld->IsModified();
	if(bSaved)
		Save();
	if(abJson)
		printf("{\"entity\":%s,\"saved\":%s,\"lights\":[%s]}\n", quote(cString::To8Char(msSaveFilename)).c_str(),
			   bSaved ? "true" : "false", sJson.c_str());
	else if(bSaved)
		printf("saved %s\n", cString::To8Char(msSaveFilename).c_str());
	fflush(stdout);
	return lResult;
}

//--------------------------------------------------------------------

void cModelEditor::OnPostSave()
{
	// Bakes the saved lights no longer name are of no use to anyone.
	cEmissionBakeScene::RemoveStaleBakes((cModelEditorWorld*)mpEditorWorld, msSaveFilename);

	if(mlNotifyPort<=0 || msStartupFile.empty())
		return;

	// Tell the LevelEditor that launched us to reload this .ent live. We notify
	// with the resource-relative path it originally handed us (what its
	// reload_entity_file tool matches placed instances against).
	HPL_Info("Editor", "[ModelEditor] notifying LevelEditor (127.0.0.1:%d) to reload '%s'",
		mlNotifyPort, msStartupFile.c_str());

	ModelEditorNotifyReload("127.0.0.1", mlNotifyPort, msNotifyToken, msStartupFile);
}

//--------------------------------------------------------------------

iEditorWorld* cModelEditor::CreateSpecificWorld()
{
	return hplNew(cModelEditorWorld,(this));
}

//--------------------------------------------------------------------

cWidgetMainMenu* cModelEditor::CreateMainMenu()
{
	cWidgetMainMenu* pMenu = mpSet->CreateWidgetMainMenu();
	/////////////////////////////////
	// Setup main menu
	cWidgetMenuItem* pItem = NULL;
	cWidgetMenuItem* pSubItem = NULL;
    
	// File menu
	pItem = pMenu->AddMenuItem(_W("File"));
	mpMainMenuNew = pItem->AddMenuItem(_W("New"));
	mpMainMenuNew->AddCallback(eGuiMessage_ButtonPressed,this,kGuiCallback(MainMenu_ItemClick));
	
	pItem->AddSeparator();
	
	mpMainMenuLoad = pItem->AddMenuItem(_W("Open"));
	mpMainMenuLoad->AddCallback(eGuiMessage_ButtonPressed,this,kGuiCallback(MainMenu_ItemClick));
	
	pItem->AddSeparator();
	
	mpMainMenuSave = pItem->AddMenuItem(_W("Save"));
	mpMainMenuSave->AddCallback(eGuiMessage_ButtonPressed,this,kGuiCallback(MainMenu_ItemClick));
	mpMainMenuSave->AddShortcut(eKeyModifier_Ctrl,eKey_S);
	
	mpMainMenuSaveAs = pItem->AddMenuItem(_W("Save as"));
	mpMainMenuSaveAs->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(MainMenu_ItemClick));
	
	pItem->AddSeparator();

	mpMainMenuImport = pItem->AddMenuItem(_W("Import Mesh"));
	mpMainMenuImport->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(MainMenu_ItemClick));
	
	pItem->AddSeparator();
	
	mpMainMenuRecent = pItem->AddMenuItem(_W("Open Recent"));

	pItem->AddSeparator();

	mpMainMenuExit = pItem->AddMenuItem(_W("Quit"));
	mpMainMenuExit->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(MainMenu_ItemClick));
#if defined(_WIN32)
	mpMainMenuExit->AddShortcut(eKeyModifier_Alt, eKey_F4);
#elif defined(__linux__)
	mpMainMenuExit->AddShortcut(eKeyModifier_Ctrl, eKey_Q);
#elif defined(__APPLE__)
	mpMainMenuExit->AddShortcut(eKeyModifier_Ctrl, eKey_Q);
#endif
    
	// Edit menu
	pItem = pMenu->AddMenuItem(_W("Edit"));
	mpMainMenuUndo =  pItem->AddMenuItem(_W("Undo"));
	mpMainMenuUndo->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(MainMenu_UndoRedo));
	mpMainMenuUndo->AddShortcut(eKeyModifier_Ctrl,eKey_Z);
	mpMainMenuRedo = pItem->AddMenuItem(_W("Redo"));
	mpMainMenuRedo->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(MainMenu_UndoRedo));
	mpMainMenuRedo->AddShortcut(eKeyModifier_Ctrl,eKey_Y);
	pItem->AddSeparator();
	mpMainMenuDelete = pItem->AddMenuItem(_W("Delete"));
	mpMainMenuDelete->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(MainMenu_ItemClick));
	mpMainMenuDelete->AddShortcut(eKeyModifier_None,eKey_BackSpace);
	mpMainMenuDelete->AddShortcut(eKeyModifier_None,eKey_Delete);
	mpMainMenuClone = pItem->AddMenuItem(_W("Clone"));
	mpMainMenuClone->AddCallback(eGuiMessage_ButtonPressed,this,kGuiCallback(MainMenu_ItemClick));
	mpMainMenuClone->AddShortcut(eKeyModifier_Ctrl,eKey_D);

	pItem = pMenu->AddMenuItem(_W("View"));
	mpMainMenuOutline = pItem->AddMenuItem(_W("Outline"));
	mpMainMenuOutline->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(MainMenu_ItemClick));
	
	// Settings menu
	pItem = pMenu->AddMenuItem(_W("Settings"));
	mpMainMenuUserSettings = pItem->AddMenuItem(_W("User defined variables"));
	mpMainMenuUserSettings->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(MainMenu_ItemClick));
	mpMainMenuAnimations = pItem->AddMenuItem(_W("Animations"));
	mpMainMenuAnimations->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(MainMenu_ItemClick));

	return pMenu;
}

//--------------------------------------------------------------------

iEditorWindowLowerToolbar* cModelEditor::CreateSpecificLowerToolbar()
{
	return hplNew(cModelEditorLowerToolbar,(this));
}

//--------------------------------------------------------------------
