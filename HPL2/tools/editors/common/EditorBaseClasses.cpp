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

#include "EditorBaseClasses.h"
#include "engine/Interface.h"
#include "engine/Settings.h"
#include "system/Trace.h"

#include "EditorWindowFactory.h"
#include "EditorWindow.h"
#include "EditorWindowViewport.h"
#include "EditorWindowLoaderStatus.h"
#include "EditorWindowTextureBrowser.h"
#include "EditorWindowMaterialEditor.h"
#include "EditorWindowSoundBrowser.h"
#include "EditorWindowLowerToolbar.h"
#include "EditorWindowEditModeSidebar.h"

#include "EditorEditMode.h"

#include "EditorThumbnailBuilder.h"
#include "EditorActionHandler.h"
#include "EditorGrid.h"
#include "EditorWorld.h"
#include "EditorSelection.h"
#include "PrefabManager.h"
#include "EditorHelper.h"

#include "EditorInput.h"

#include "EditorAction.h"
#include "EditorActionMisc.h"

#include <algorithm>

#include <tinyxml2.h>
#include "resources/XmlHelper.h"
#include "resources/HpmMapFiles.h"
#include "resources/HpmMapAdapter.h"
#include "resources/WorldLoaderHplMap.h"
#include "resources/EngineFileLoading.h"
#include "graphics/MeshCreator.h"
#include "scene/FogArea.h"
#include "scene/Undergrowth.h"
#include "EntityWrapper.h"

#include "../common/DirectoryHandler.h"

#include "../common/StdAfx.h"

using namespace hpl;

static cVector3f gvZeroVec3f = cVector3f(0,0,0);
static cVector2f gvZeroVec2f = cVector2f(0,0);

//-----------------------------------------------------------------------
//-----------------------------------------------------------------------
//-----------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////
// ENTITY LOADER CLASS
/////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------
//-----------------------------------------------------------------------
//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
/////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cEditorEntityLoader::cEditorEntityLoader(iEditorBase* apEditor) : cEntityLoader_Object("EditorEntityLoader")
{
	HPL_Info("Editor", "Created Entity Loader");
	mpEditor = apEditor;
}

//-----------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
/////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cMeshEntity* cEditorEntityLoader::LoadEntFile(int alID, const tString& asName, const tString& asFilename,
											  cWorld* apWorld, bool abLoadAnims, bool abLoadParticles, bool abLoadBillboards, bool abLoadSounds, bool abLoadLights)
{
	cResources* pRes = mpEditor->GetEngine()->GetResources();
	tWString sFullPath = pRes->GetFileSearcher()->GetFilePath(asFilename);

	// Pending in-memory entity file (MCP define_entity_file, not yet written to
	// disk)? Load it through the exact same element path as on-disk files.
	tinyxml2::XMLElement* pPendingRoot = mpEditor->GetPendingEntFileRoot(asFilename);
	if(pPendingRoot)
	{
		return LoadEntityFromElement(alID, asName, pPendingRoot, apWorld, asFilename, sFullPath,
									 abLoadAnims, abLoadParticles, abLoadBillboards, abLoadSounds, abLoadLights);
	}

	cMeshEntity* pEntity = NULL;

	tinyxml2::XMLElement* pDoc = pRes->LoadXmlDocument(asFilename);
	if(pDoc==NULL)
		return NULL;

	pEntity = LoadEntityFromElement(alID, 
									asName,
									pDoc,
									apWorld,
									asFilename,
									sFullPath,
									abLoadAnims,
									abLoadParticles,
									abLoadBillboards,
									abLoadSounds,
									abLoadLights);

	
	pRes->DestroyXmlDocument(pDoc);

	return pEntity;
}
//-----------------------------------------------------------------------

cMeshEntity* cEditorEntityLoader::LoadEntityFromElement(int alID, const tString& asName, tinyxml2::XMLElement* apElement,
														cWorld* apWorld, const tString& asFilename, const tWString& asFullPath, 
														bool abLoadAnims, bool abLoadParticles, bool abLoadBillboards, bool abLoadSounds, bool abLoadLights)
{
	mbLoadAnimations = abLoadAnims;
	mbLoadParticleSystems = abLoadParticles;
	mbLoadBillboards = abLoadBillboards;
	mbLoadSounds = abLoadSounds;
	mbLoadLights = abLoadLights;

	cMeshEntity* pEntity = (cMeshEntity*) Load(asName,
											   alID,
											   true,
											   apElement,
											   cMatrixf::Identity,
											   cVector3f(1),
											   apWorld,
											   asFilename, 
											   asFullPath, 
											   NULL);


	return pEntity;
}

//-----------------------------------------------------------------------
//-----------------------------------------------------------------------
//-----------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////
// EDITOR BASE CLASS
/////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------
//-----------------------------------------------------------------------
//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
/////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

iEditorBase::iEditorBase(const tWString& asFileCategoryName, const tWString& asFileCategoryString) : iUpdateable("EditorUpdate")
{
	mpCurrentEditMode = NULL;
	mpFocusedViewport = NULL;
	msCaption = "";

	mpMainMenu = NULL;

	mpDirHandler = new cDirectoryHandler(this);
	mpActionHandler = new cEditorActionHandler(this);
	mpSelection = new cEditorSelection(this);

	mfTimer = 0;
	mlFlags = 0;

	mbLayoutNeedsUpdate = false;
	mbDestroyingEditor = false;
	mbWorldModified = false;
	mbOwnsEngine = false;

	mbVisibilityTypes[eEditorVisibilityType_Icons] = true;
	mbVisibilityTypes[eEditorVisibilityType_Areas] = true;
	mbVisibilityTypes[eEditorVisibilityType_Blockers] = true;
	mbVisibilityTypes[eEditorVisibilityType_GlobalFog] = true;
	mbVisibilityTypes[eEditorVisibilityType_Lights] = true;
	mbVisibilityTypes[eEditorVisibilityType_StaticColliders] = true;

	msFileCategoryName = asFileCategoryName;
	msFileCategoryString = asFileCategoryString;

	mpTempWorld=NULL;

	mpEntityLoader=NULL;
	mpPrefabManager=NULL;

	mbViewportLocked = false;

	mpLowerToolbar = NULL;
}

iEditorBase::~iEditorBase()
{
	mbDestroyingEditor = true;

	delete mpClassDefManager;

	/////////////////////////////////////
	//Save current configuration
	SaveConfig();

	/////////////////////////////////////
	//Destroy all windows
	for(tEditorWindowListIt it=mlstWindows.begin(); it!=mlstWindows.end(); ++it)
		cEditorWindowFactory::DestroyEditorWindow(*it);

	STLDeleteAll(mvEditModes);

	/////////////////////////////////////
	//Destroy all helper classes
	delete mpDirHandler;
	delete mpThumbnailBuilder;
	delete mpActionHandler;
	delete mpSelection;

	delete mpEditorWorld;

	// After the world: its entity wrappers held the last prefab resource handles.
	if(mpPrefabManager)
	{
		delete mpPrefabManager;
		mpPrefabManager = NULL;
	}

	/////////////////////////////////////
	//Destroy all Widgets
	mpEngine->GetGui()->DestroySet(mpSet);

	// Only destroy the engine if this editor created it itself (Init(NULL, ...));
	// a borrowed engine is owned by whoever handed it in.
	if(mbOwnsEngine)
	{
		DestroyHPLEngine(mpEngine);
		mpEngine = nullptr;
	}
}

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
/////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

void iEditorBase::Reset()
{
	HPL_Info("Editor", "\n/////////////////////////////////////////////////////////////////");
	HPL_Info("Editor", "// Resetting scene");
	HPL_Info("Editor", "/////////////////////////////////////////////////////////////////\n\n");

	mpSelection->ClearEntities();
	SetLayoutNeedsUpdate(true);

	///////////////////////////////////////
	// Clear save filename
	msSaveFilename = _W("");

	ClearFlags();

	//////////////////////////////////////
	// Reset EditModes
	for(int i=0;i<(int)mvEditModes.size();++i)
		if(mvEditModes[i]) mvEditModes[i]->Reset();


	///////////////////////////////////////
	// Clear actions
	mpActionHandler->Reset();

	///////////////////////////////////////
	// Clear Scene data
	DestroyMapSunLight();
	DestroyHpmDetailMeshes();
	DestroyHpmTerrain();
	DestroyHpmLiquids();
	if(mpEditorWorld)
	{
		// Back to neutral tone mapping until a map brings its own.
		cWorld* pWorld = mpEditorWorld->GetWorld();
		if(pWorld) LoadMapToneMapping(NULL, NULL, pWorld);
		mpEditorWorld->Reset();
	}

	AppSpecificReset();
}

//-----------------------------------------------------------------------

void iEditorBase::Command_New()
{
	ShowMessageBox(_W("Warning"), 
				   _W("All unsaved data will be lost, continue?"), 
				   _W("Yes"), _W("No"), 
				   this, kGuiCallback(MessageBox_New_Callback));
}

//-----------------------------------------------------------------------

void iEditorBase::Command_Load()
{
	if(mpEditorWorld->IsModified())
	{
		ShowMessageBox(_W("Warning"), 
					   _W("All unsaved data will be lost, continue?"), 
					   _W("Yes"), _W("No"),
					   this, kGuiCallback(MessageBox_Load_Callback));

	}
	else
	{
		ShowLoadFilePicker(mvLoadFilenames, msLastLoadPath, this, kGuiCallback(LoadFileCallback));
	}
}

//-----------------------------------------------------------------------

void iEditorBase::Command_Save()
{
	if(msSaveFilename==_W("") || 
	   cPlatform::FileExists(msSaveFilename)==false)
	{
		Command_SaveAs();
	}
	else
		Save();
}

void iEditorBase::Command_SaveAs()
{
	ShowSaveFilePicker(this, kGuiCallback(SaveFileCallback));
}

//-----------------------------------------------------------------------

void iEditorBase::OnQuit()
{
	// Without focus the editor is paused and could not show the question
	mpEngine->GetGraphics()->GetWindow()->Raise();

	// An open dialog has to be answered first, which also keeps repeated
	// clicks from stacking up questions.
	if(mpSet->PopUpIsActive())
		return;

	Command_Exit();
}

//-----------------------------------------------------------------------

void iEditorBase::Command_Exit()
{
	/////////////////////////////////////////////////////////////////////
	// Check if scene has been modified and show a save message popup if so.
	if(mpEditorWorld && mpEditorWorld->IsModified())
	{
		ShowMessageBox(_W("Warning"),
					   _W("There are unsaved changes. Do you want to save them?"),
					   _W("Yes"), _W("No"), 
					   this, kGuiCallback(MessageBox_Exit_UnsavedChanges_Callback));
	}
	else
	{
		ShowMessageBox(_W("Exiting"),_W("Sure you want to exit?"),
				        _W("Yes"), _W("No"),
						this, kGuiCallback(QuitCallback));
	}
}

//-----------------------------------------------------------------------

void iEditorBase::AddRecentFile(const tWString& asFilename)
{
	tWString sFilenameLowerCase = cString::ToLowerCaseW(asFilename);

	std::erase_if(mlstRecentFiles, [&](const tWString& path) {
		return cString::ToLowerCaseW(path) == sFilenameLowerCase;
	});

	// Add to back
	mlstRecentFiles.push_back(asFilename);

	// And cut if needed
	if(mlstRecentFiles.size()>10)
		mlstRecentFiles.erase(mlstRecentFiles.begin());
}

//-----------------------------------------------------------------------

cEditorGrid* iEditorBase::GetGrid()
{
	return mpFocusedViewport->GetGrid();
}

void iEditorBase::SetPosOnGrid(const cVector3f& avPos)
{
	/*if(mpGrid)
		mvSnappedPosOnGrid = mpGrid->GetSnappedPosition(avPos);*/
}

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

static bool IsHpmFile(const tWString& asFile)
{
	return cString::ToLowerCaseW(cString::GetFileExtW(asFile)) == _W("hpm");
}

// Editor viewport/session data for a .hpm lives beside the map; the SOMA
// files have no place for it.
static tWString HpmSessionFile(const tWString& asHpmFile)
{
	return asHpmFile + _W(".redux_editor");
}

void iEditorBase::DestroyMapSunLight()
{
	if(mpMapSunLight && mpEditorWorld && mpEditorWorld->GetWorld())
		mpEditorWorld->GetWorld()->DestroyLight(mpMapSunLight);
	mpMapSunLight = NULL;
}

void iEditorBase::DestroyHpmDetailMeshes()
{
	cWorld* pWorld = mpEditorWorld ? mpEditorWorld->GetWorld() : NULL;
	if(pWorld)
		for(cMeshEntity* pEnt : mvHpmDetailMeshEntities) pWorld->DestroyMeshEntity(pEnt);
	mvHpmDetailMeshEntities.clear();
	for(cMesh* pMesh : mvHpmDetailMeshes) mpEngine->GetResources()->GetMeshManager()->Destroy(pMesh);
	mvHpmDetailMeshes.clear();
}

void iEditorBase::LoadHpmDetailMeshes()
{
	DestroyHpmDetailMeshes();

	cWorld* pWorld = mpEditorWorld ? mpEditorWorld->GetWorld() : NULL;
	if(pWorld==NULL) return;

	cHpmDocuments docs;
	if(docs.Load(msSaveFilename)==false) return;
	std::vector<cHpmDetailMeshInstance> vInstances;
	for(const auto& track : docs.GetLoadedTracks())
	{
		if(track.first != "DetailMeshes" || track.second==NULL || track.second->RootElement()==NULL) continue;
		HpmReadDetailMeshInstances(track.second->RootElement()->FirstChildElement("DetailMeshes"), vInstances);
	}
	if(vInstances.empty()) return;

	cMeshManager* pMeshManager = mpEngine->GetResources()->GetMeshManager();
	std::map<tString, cMesh*> mapMeshes;
	int lCount = 0;
	for(const cHpmDetailMeshInstance& inst : vInstances)
	{
		cMesh*& pMesh = mapMeshes[inst.msFile];
		if(pMesh==NULL)
		{
			pMesh = pMeshManager->CreateMesh(inst.msFile);
			if(pMesh==NULL) continue;
			mvHpmDetailMeshes.push_back(pMesh);
		}
		// Every mesh entity drops one reference when destroyed; the one from
		// CreateMesh stays with mvHpmDetailMeshes.
		pMesh->AddReference();
		cMeshEntity* pEnt = pWorld->CreateMeshEntity("HpmDetailMesh_" + cString::ToString(lCount++), pMesh);
		if(pEnt==NULL) continue;
		pEnt->SetRenderFlagBit(eRenderableFlag_ShadowCaster, false);
		const cQuaternion qRot(inst.mvQuat[0], inst.mvQuat[1], inst.mvQuat[2], inst.mvQuat[3]);
		const cVector3f vPos(inst.mvPos[0], inst.mvPos[1], inst.mvPos[2]);
		pEnt->SetMatrix(cWorldLoaderHplMap::DetailMeshMatrix(pMesh, vPos, qRot, inst.mfRadius));
		mvHpmDetailMeshEntities.push_back(pEnt);
	}
	HPL_Info("Editor", "Detail meshes: %d instances shown (display only)", (int)mvHpmDetailMeshEntities.size());
}

void iEditorBase::DestroyHpmTerrain()
{
	cWorld* pWorld = mpEditorWorld ? mpEditorWorld->GetWorld() : NULL;
	if(pWorld)
	{
		for(cMeshEntity* pEnt : mvHpmTerrainEntities) pWorld->DestroyMeshEntity(pEnt);
		pWorld->SetUndergrowth(nullptr);
	}
	mvHpmTerrainEntities.clear();
}

void iEditorBase::LoadHpmTerrain()
{
	DestroyHpmTerrain();

	cWorld* pWorld = mpEditorWorld ? mpEditorWorld->GetWorld() : NULL;
	if(pWorld==NULL) return;

	cHpmDocuments docs;
	if(docs.Load(msSaveFilename)==false) return;
	tinyxml2::XMLElement* pTerrain = NULL;
	for(const auto& track : docs.GetAllTracks())
	{
		if(track.first != "Terrain" || track.second==NULL || track.second->RootElement()==NULL) continue;
		pTerrain = track.second->RootElement()->FirstChildElement("Terrain");
	}
	if(pTerrain==NULL) return;

	std::vector<cHpmTerrainPatch> vPatches;
	cHpmDdsImage heightMap;
	if(cWorldLoaderHplMap::BuildHpmTerrain(mpEngine->GetResources(), mpEngine->GetGraphics(), pTerrain,
										   msSaveFilename, false, vPatches, &heightMap)==false)
		return;

	for(const cHpmTerrainPatch& patch : vPatches)
	{
		// The entity takes over the patch mesh's only reference and frees it.
		// The patch vertices are in world space: identity transform.
		cMeshEntity* pEnt = pWorld->CreateMeshEntity("HpmTerrain_" + patch.mpMesh->GetName(), patch.mpMesh);
		if(pEnt==NULL) continue;
		pEnt->SetRenderFlagBit(eRenderableFlag_ShadowCaster, true);
		mvHpmTerrainEntities.push_back(pEnt);
	}
	cWorldLoaderHplMap::CreateUndergrowth(pWorld, mpEngine->GetResources(), mpEngine->GetGraphics(), pTerrain, heightMap);
	HPL_Info("Editor", "Terrain: %d patches, %d plants shown (display only)", (int)mvHpmTerrainEntities.size(),
			 (int)pWorld->GetUndergrowth()->GetPlantNum());
}

void iEditorBase::DestroyHpmLiquids()
{
	cWorld* pWorld = mpEditorWorld ? mpEditorWorld->GetWorld() : NULL;
	if(pWorld)
	{
		for(cMeshEntity* pEnt : mvHpmLiquidEntities) pWorld->DestroyMeshEntity(pEnt);
		for(cFogArea* pFog : mvHpmLiquidFogs) pWorld->DestroyFogArea(pFog);
	}
	mvHpmLiquidEntities.clear();
	mvHpmLiquidFogs.clear();
}

void iEditorBase::LoadHpmLiquids()
{
	DestroyHpmLiquids();

	cWorld* pWorld = mpEditorWorld ? mpEditorWorld->GetWorld() : NULL;
	if(pWorld==NULL) return;

	cHpmDocuments docs;
	if(docs.Load(msSaveFilename)==false) return;
	for(const auto& track : docs.GetAllTracks())
	{
		if(track.first != "Area" || track.second==NULL || track.second->RootElement()==NULL) continue;
		for(auto* pSection = track.second->RootElement()->FirstChildElement("Section"); pSection; pSection = pSection->NextSiblingElement("Section"))
		{
			tinyxml2::XMLElement* pObjects = pSection->FirstChildElement("Objects");
			for(auto* pArea = pObjects ? pObjects->FirstChildElement("Area") : NULL; pArea; pArea = pArea->NextSiblingElement("Area"))
			{
				if(GetAttributeString(pArea, "AreaType") != "Liquid" || GetAttributeBool(pArea, "Active", true)==false) continue;

				std::map<tString, tString> mapVars;
				tinyxml2::XMLElement* pVars = pArea->FirstChildElement("UserVariables");
				for(auto* pVar = pVars ? pVars->FirstChildElement("Var") : NULL; pVar; pVar = pVar->NextSiblingElement("Var"))
					mapVars[GetAttributeString(pVar, "Name")] = GetAttributeString(pVar, "Value");

				const tString sName = "HpmLiquid_" + GetAttributeString(pArea, "Name");
				const cVector3f vSize = GetAttributeVector3f(pArea, "Scale", 1);
				cMatrixf mtxArea = cMath::MatrixRotate(GetAttributeVector3f(pArea, "Rotation", 0), eEulerRotationOrder_XYZ);
				mtxArea.SetTranslation(GetAttributeVector3f(pArea, "WorldPos", 0));

				const tString sUpper = HpmNormalizeResourcePath(mapVars["UpperMaterial"]), sLower = HpmNormalizeResourcePath(mapVars["LowerMaterial"]);
				if(sUpper != "" || sLower != "")
				{
					cMesh* pMesh = mpEngine->GetGraphics()->GetMeshCreator()->CreateGridPlane(
						sName, cVector2f(vSize.x, vSize.z), cString::ToFloat(mapVars["GridSize"].c_str(), 0),
						cString::ToFloat(mapVars["TextureTileSize"].c_str(), 1), sUpper, sLower);
					// The entity takes over the mesh's only reference and frees it.
					if(cMeshEntity* pEnt = pMesh ? pWorld->CreateMeshEntity(sName, pMesh, false) : NULL)
					{
						pEnt->SetRenderFlagBit(eRenderableFlag_ShadowCaster, false);
						if(cSubMeshEntity* pLower = pEnt->GetSubMeshEntityName("Lower"))
							pLower->SetRenderFlagBit(eRenderableFlag_VisibleInReflection, false);
						cMatrixf mtxSurface = mtxArea;
						mtxSurface.SetTranslation(mtxArea.GetTranslation() + cVector3f(0, vSize.y * 0.5f, 0));
						pEnt->SetMatrix(mtxSurface);
						mvHpmLiquidEntities.push_back(pEnt);
					}
				}

				if(cString::ToBool(mapVars["UseFog"].c_str(), false))
				{
					cFogArea* pFog = pWorld->CreateFogArea(sName + "_Fog", false);
					pFog->SetSize(vSize);
					pFog->SetColor(cString::ToColor(mapVars["FogColor"].c_str(), cColor(1,1)));
					pFog->SetStart(cString::ToFloat(mapVars["FogStart"].c_str(), 0));
					pFog->SetEnd(cString::ToFloat(mapVars["FogEnd"].c_str(), 2));
					pFog->SetFalloffExp(cString::ToFloat(mapVars["FogFalloffExp"].c_str(), 2));
					pFog->SetBrightness(cString::ToFloat(mapVars["FogBrightness"].c_str(), 1));
					pFog->SetUnderwater(cString::ToBool(mapVars["FogUnderwater"].c_str(), false));
					pFog->SetUseSkybox(cString::ToBool(mapVars["FogSkybox"].c_str(), false));
					pFog->SetRenderFlagBit(eRenderableFlag_VisibleInReflection, false);
					pFog->SetMatrix(mtxArea);
					mvHpmLiquidFogs.push_back(pFog);
				}
			}
		}
	}
	if(mvHpmLiquidEntities.empty()==false)
		HPL_Info("Editor", "Liquid areas: %d surfaces shown (display only)", (int)mvHpmLiquidEntities.size());
}

void iEditorBase::LoadMapLevelLighting(tinyxml2::XMLElement* apLevel)
{
	DestroyMapSunLight();

	cWorld* pWorld = mpEditorWorld ? mpEditorWorld->GetWorld() : NULL;
	if(pWorld==NULL || apLevel==NULL) return;

	tinyxml2::XMLElement* pMapData = apLevel->FirstChildElement("MapData");
	tinyxml2::XMLElement* pContents = pMapData ? pMapData->FirstChildElement("MapContents") : NULL;

	// Same call as cWorldLoaderHplMap::LoadWorld. A .map has no GlobalSettings
	// and keeps the defaults, as in the game.
	LoadMapToneMapping(pMapData, pContents, pWorld);
	ApplyMapSunSize(pMapData, pContents);
	if(pContents)
	{
		tinyxml2::XMLElement* pAreas = pContents->FirstChildElement("ExposureAreas");
		if(pAreas) pContents->DeleteChild(pAreas);
	}

	// HPM sun: HpmMapAdapter emits it as <DirectionalLight Name="DirLight" ID="-1">.
	// A .map's own DirectionalLight is a normal editor object and stays.
	tinyxml2::XMLElement* pEntities = pContents ? pContents->FirstChildElement("Entities") : NULL;
	for(tinyxml2::XMLElement* pLight = pEntities ? pEntities->FirstChildElement("DirectionalLight") : NULL; pLight;
		pLight = pLight->NextSiblingElement("DirectionalLight"))
	{
		if(pLight->IntAttribute("ID", 0)!=-1 || tString(pLight->Attribute("Name") ? pLight->Attribute("Name") : "")!="DirLight")
			continue;

		mpMapSunLight = cEngineFileLoading::LoadLight(pLight, "", pWorld, mpEngine->GetResources(), true);
		pEntities->DeleteChild(pLight);
		break;
	}
}

//-----------------------------------------------------------------------

void iEditorBase::Load()
{
	Reset();

	msSaveFilename = mvLoadFilenames.front();
	HPL_Info("Editor", "\n/////////////////////////////////////////////////////////////////");
	HPL_Info("Editor", "// Loading file %ls", msSaveFilename.c_str());
	HPL_Info("Editor", "/////////////////////////////////////////////////////////////////\n\n");

	const bool bHpm = IsHpmFile(msSaveFilename);
	msetHpmLoadedGuids.clear();

	tinyxml2::XMLDocument xmlDoc;
	if(bHpm)
	{
		// SOMA map: the .hpm and its .hpm_<Track> files become one HPL2 Level
		// tree. Detail meshes and terrain stay out (not editable here) and are
		// kept as they are when saving.
		cHpmConvertOptions options;
		options.mbIncludeDetailMeshes = false;
		options.mbIncludeTerrain = false;
		// The sun and exposure areas are not editor objects, but the game
		// lights and grades the map with them; LoadMapLevelLighting below
		// applies them to the viewport and strips them from the document.
		options.mbIncludeDirLight = true;
		options.mbIncludeExposureAreas = true;
		if(LoadHpmAsHplMapDocument(msSaveFilename, xmlDoc, &options)==false || xmlDoc.RootElement()==NULL)
			return;

		tinyxml2::XMLDocument sessionDoc;
		tWString sSession = HpmSessionFile(msSaveFilename);
		if(cPlatform::FileExists(sSession) && hpl::LoadXmlFile(sessionDoc, sSession) && sessionDoc.RootElement())
		{
			const tinyxml2::XMLElement* pSession = sessionDoc.RootElement()->FirstChildElement("EditorSession");
			if(pSession) xmlDoc.RootElement()->InsertFirstChild(pSession->DeepClone(&xmlDoc));
		}
	}
	else if(hpl::LoadXmlFile(xmlDoc, msSaveFilename)==false || xmlDoc.RootElement()==NULL)
	{
		return;
	}
	tinyxml2::XMLElement* pDoc = xmlDoc.RootElement();

	AddRecentFile(msSaveFilename);
	SetLayoutNeedsUpdate(true);
	msLastLoadPath = cString::GetFilePathW(msSaveFilename);
	msLastSavePath = msLastLoadPath;

	//////////////////////////////////////
	// Editor session data
	tinyxml2::XMLElement* pSession = NULL;
	LoadEditorSession(pDoc, &pSession);

	//////////////////////////////////
	// Map-level lighting the game applies (tone mapping, sun)
	LoadMapLevelLighting(pDoc);

	//////////////////////////////////
	// Load Scene data
	DestroyHpmDetailMeshes();
	DestroyHpmTerrain();
	DestroyHpmLiquids();
	mpEditorWorld->Load(pDoc);

	if(bHpm)
	{
		LoadHpmDetailMeshes();
		LoadHpmTerrain();
		LoadHpmLiquids();
	}

	if(bHpm)
	{
		tEntityWrapperMap& mapEntities = mpEditorWorld->GetEntities();
		for(tEntityWrapperMap::iterator it = mapEntities.begin(); it != mapEntities.end(); ++it)
			msetHpmLoadedGuids.insert(GUIDToHex(it->second->GetGUID()));
	}

	OnPostWorldLoad();

	HPL_Info("Editor", "\n/////////////////////////////////////////////////////////////////");
	HPL_Info("Editor", "// Loaded successfully");
	HPL_Info("Editor", "/////////////////////////////////////////////////////////////////\n\n");
}

//-----------------------------------------------------------------------

void iEditorBase::Save()
{

	SetLayoutNeedsUpdate(true);

	tinyxml2::XMLDocument xmlDoc;
	tinyxml2::XMLElement* pDoc = xmlDoc.NewElement("");
	xmlDoc.InsertEndChild(pDoc);

	AddRecentFile(msSaveFilename);
	msLastLoadPath = cString::GetFilePathW(msSaveFilename);
	msLastSavePath = msLastLoadPath;

	//////////////////////////////////////
	// Editor session data
	tinyxml2::XMLElement* pSession = NULL;
	SaveEditorSession(pDoc, &pSession);

	///////////////////////////////////
	// Save Scene data
	mpEditorWorld->Save(pDoc);

	if(IsHpmFile(msSaveFilename))
	{
		if(SaveHpm(pDoc)==false)
			return;
	}
	else
	{
		hpl::SaveXmlFile(xmlDoc, msSaveFilename);
	}
	mpEditorWorld->UpdateSavedModifications();

	// Post-save hook (e.g. ModelEditor notifies the LevelEditor of the change).
	OnPostSave();
}

//-----------------------------------------------------------------------

bool iEditorBase::SaveHpm(tinyxml2::XMLElement* apLevel)
{
	////////////////////////////////
	// Write the edits into the original SOMA files (read fresh from disk).
	cHpmDocuments docs;
	if(cPlatform::FileExists(msSaveFilename)==false)
	{
		// New map (or Save As to a new name): everything goes into fresh files.
		docs.CreateNew(msSaveFilename);
		msetHpmLoadedGuids.clear();
	}
	else if(docs.Load(msSaveFilename)==false)
	{
		HPL_Error("Editor", false, "Save cancelled: could not read SOMA map '%ls'", msSaveFilename.c_str());
		return false;
	}
	cHpmApplyStats stats;
	if(ApplyHplMapToHpm(apLevel, docs.GetMain(), docs.GetAllTracks(), msetHpmLoadedGuids, &stats)==false)
	{
		HPL_Error("Editor", false, "Save cancelled: editor data for '%ls' has no MapContents", msSaveFilename.c_str());
		return false;
	}
	int lWritten = docs.SaveChanged(stats);
	if(lWritten < 0)
		return false;

	////////////////////////////////
	// Retag objects with their keys in the files as written.
	msetHpmLoadedGuids.clear();
	tEntityWrapperMap& mapEntities = mpEditorWorld->GetEntities();
	for(tEntityWrapperMap::iterator it = mapEntities.begin(); it != mapEntities.end(); ++it)
	{
		std::map<std::string, std::string>::iterator remap = stats.mmapGuidRemap.find(GUIDToHex(it->second->GetGUID()));
		if(remap == stats.mmapGuidRemap.end()) continue;
		it->second->SetGUID(GUIDFromHex(remap->second));
		msetHpmLoadedGuids.insert(remap->second);
	}

	////////////////////////////////
	// Editor session sidecar
	tinyxml2::XMLElement* pSession = apLevel->FirstChildElement("EditorSession");
	if(pSession)
	{
		tinyxml2::XMLDocument sessionDoc;
		tinyxml2::XMLElement* pRoot = sessionDoc.NewElement("ReduxEditorSession");
		sessionDoc.InsertEndChild(pRoot);
		pRoot->InsertEndChild(pSession->DeepClone(&sessionDoc));
		hpl::SaveXmlFile(sessionDoc, HpmSessionFile(msSaveFilename));
	}

	HPL_Info("Editor", "Saved SOMA map '%ls': %d updated, %d deleted, %d added (%d not placeable), %d file(s) written",
		msSaveFilename.c_str(), stats.mlUpdated, stats.mlDeleted, stats.mlAdded, stats.mlUnroutable, lWritten);
	return true;
}

//-----------------------------------------------------------------------

void iEditorBase::LoadEditorSession(tinyxml2::XMLElement* apDoc, tinyxml2::XMLElement **apElement)
{
	///////////////////////////////////////////////////////////////////
	// (TODO: this needs clean up, or be moved elsewhere)
	*apElement = apDoc->FirstChildElement("EditorSession");
	tinyxml2::XMLElement* pSession = *apElement;

	if(pSession==NULL)
		return;

	/////////////////////////////////////
	// Load performance options
	tinyxml2::XMLElement* pPerfOptions = pSession->FirstChildElement("Performance");
	if(pPerfOptions)
	{
		mpEditorWorld->SetTypeActive(eEditorEntityType_Light,(GetAttributeBool(pPerfOptions, "LightsActive", true)));
		mpEditorWorld->SetTypeActive(eEditorEntityType_ParticleSystem,(GetAttributeBool(pPerfOptions, "PSActive", true)));
		SetWorldReflectionActive(GetAttributeBool(pPerfOptions, "WorldReflection", true));
		cEditorWindowViewport::SetCamPlanes(GetAttributeVector2f(pPerfOptions, "CamClipPlanes", cVector2f(0.05f, 1000)));
		mpEditorWorld->SetShowFog(GetAttributeBool(pPerfOptions, "ShowFog", true));
		mpEditorWorld->SetShowSkybox(GetAttributeBool(pPerfOptions, "ShowSkybox", true));
	}
	tinyxml2::XMLElement* pVPData = pSession->FirstChildElement("ViewportConfig");
	if(pVPData==NULL)
		return;
	int i=0;
	for(tinyxml2::XMLElement* pVP = pVPData->FirstChildElement(); pVP != NULL && i<(int)mvViewports.size(); pVP = pVP->NextSiblingElement())
	{
		mvViewports[i++]->Load(pVP);
	}
	SetFocusedViewport(mvViewports[GetAttributeInt(pVPData, "SelectedViewport",0)]);
	SetFlags(eEditorFlag_ViewportEnlarged, GetAttributeBool(pVPData, "UsingEnlargedViewport",false));
	mpEditorWorld->SetGlobalAmbientLightEnabled(GetAttributeBool(pVPData, "GAmbientLight", true));
}

//-----------------------------------------------------------------------

void iEditorBase::SaveEditorSession(tinyxml2::XMLElement* apDoc, tinyxml2::XMLElement** apElement)
{
	///////////////////////////////////////////////////////////////////
	// (TODO: this needs clean up, or be moved elsewhere)
	*apElement = apDoc->GetDocument()->NewElement("EditorSession");
	apDoc->InsertEndChild(*apElement);

	// Save performance options
	tinyxml2::XMLElement* pPerfOptions = (*apElement)->GetDocument()->NewElement("Performance");
	(*apElement)->InsertEndChild(pPerfOptions);
	SetAttributeBool(pPerfOptions, "LightsActive", mpEditorWorld->GetTypeActive(eEditorEntityType_Light));
	SetAttributeBool(pPerfOptions, "PSActive", mpEditorWorld->GetTypeActive(eEditorEntityType_ParticleSystem));
	SetAttributeBool(pPerfOptions, "WorldReflection", GetWorldReflectionActive());
	SetAttributeVector2f(pPerfOptions, "CamClipPlanes", cEditorWindowViewport::GetCamPlanes());
	SetAttributeBool(pPerfOptions, "ShowFog", mpEditorWorld->GetShowFog());
	SetAttributeBool(pPerfOptions, "ShowSkybox", mpEditorWorld->GetShowSkybox());

	// Save viewport data
	tinyxml2::XMLElement* pVPData = (*apElement)->GetDocument()->NewElement("ViewportConfig");
	(*apElement)->InsertEndChild(pVPData);
	SetAttributeBool(pVPData, "GridSnap", cEditorGrid::GetSnapToGrid());
	SetAttributeFloat(pVPData, "GridSnapSeparation", cEditorGrid::GetSnapSeparation());
	SetAttributeBool(pVPData, "UsingEnlargedViewport", mpFocusedViewport->IsEnlarged());
	SetAttributeBool(pVPData, "GAmbientLight", mpEditorWorld->GetGlobalAmbientLightEnabled());
	SetAttributeColor(pVPData, "BGColor", mpEditorWorld->GetBGDefaultColor());
	for(int i=0;i<(int)mvViewports.size();++i)
	{
		tinyxml2::XMLElement* pVP = pVPData->GetDocument()->NewElement("Viewport");
		pVPData->InsertEndChild(pVP);
		cEditorWindowViewport* pViewport = mvViewports[i];
		pViewport->Save(pVP);

		if(mpFocusedViewport==mvViewports[i])
			SetAttributeInt(pVPData, "SelectedViewport", i);
	}
}

//-----------------------------------------------------------------------

void iEditorBase::OnWorldModify()
{
	///////////////////////////////////////////////
	// Update Windows
	tEditorWindowListIt it=mlstWindows.begin();
	for(;it!=mlstWindows.end();++it)
	{
		iEditorWindow* pWin = *it;

		pWin->OnWorldModify();
	}
}

void iEditorBase::OnSelectionChange()
{
	///////////////////////////////////////////////
	// Update Windows
	tEditorWindowListIt it=mlstWindows.begin();
	for(;it!=mlstWindows.end();++it)
	{
		iEditorWindow* pWin = *it;

		pWin->OnSelectionChange();
	}
}

//-----------------------------------------------------------------------

void iEditorBase::Exit()
{
	mpEngine->Exit();
}

//-----------------------------------------------------------------------

cVector3f& iEditorBase::GetPosOnGridFromMousePos(bool abSnapped)
{
	if(abSnapped)
		return mvSnappedPosOnGrid;
	else
		return mvRealPosOnGrid;
}

//-----------------------------------------------------------------------

void iEditorBase::SetCurrentEditMode(iEditorEditMode* apEditMode)
{
	if(mpCurrentEditMode==apEditMode)
	{
		return;
	}
	
	if(mpCurrentEditMode)
		mpCurrentEditMode->SetCurrent(false);
	
	mpCurrentEditMode = apEditMode;

	if(mpCurrentEditMode)
		mpCurrentEditMode->SetCurrent(true);
}

//-----------------------------------------------------------------------

void iEditorBase::AddAction(iEditorAction* apAction)
{
	if(apAction)
	{
		if(apAction->Create()) 
			mpActionHandler->Do(apAction);
		else
			delete apAction;
	}
}


//-----------------------------------------------------------------------

void iEditorBase::AddEditMode(iEditorEditMode* apEditMode)
{
	if(apEditMode==NULL)
		return;

	tEditorEditModeVecIt it = find(mvEditModes.begin(),mvEditModes.end(),apEditMode);
	if(it==mvEditModes.end())
	{
		apEditMode->OnAdd();
		mvEditModes.push_back(apEditMode);
	}
}

//-----------------------------------------------------------------------

iEditorEditMode* iEditorBase::GetEditMode(const tString& asName)
{
	for(int i=0;i<(int)mvEditModes.size();++i)
	{
		if(mvEditModes[i]->GetName()==asName)
			return mvEditModes[i];
	}
	return NULL;
}

//-----------------------------------------------------------------------

void iEditorBase::SetFlags(int alFlags, bool abX)
{
	if(abX)	mlFlags |= alFlags;
	else	mlFlags &= (~alFlags);

	if(OnChangeFlags(alFlags))
		SetLayoutNeedsUpdate(true);
}

//-----------------------------------------------------------------------

bool iEditorBase::GetFlags(int alFlags)
{
	return ((mlFlags & alFlags)!=0);
}

//-----------------------------------------------------------------------

void iEditorBase::ClearFlags()
{
	mlFlags = 0;

	SetFlags(0xFFFFFFFF, false);
}

//-----------------------------------------------------------------------

bool iEditorBase::OnChangeFlags(int alFlags)
{
	if(alFlags==eEditorFlag_MouseMoved)
		return false;

	bool bUpdateLayout = false;

	bool bEnlarged = GetFlags(eEditorFlag_ViewportEnlarged);
	if(alFlags&eEditorFlag_ViewportEnlarged)
	{
		SetViewportEnlarged(bEnlarged);
		bUpdateLayout = true;
	}
	if(alFlags&eEditorFlag_ViewportsDisabled)
	{
		for(int i=0;i<(int)mvViewports.size();++i)
		{
			bool bActive = GetFlags(eEditorFlag_ViewportsDisabled)==false && 
				(bEnlarged==false || (bEnlarged==true && mvViewports[i]->IsEnlarged()));
			mvViewports[i]->SetActive(bActive);
		}
		bUpdateLayout = true;
	}
	if(alFlags&eEditorFlag_Editing)
	{
		SetFlags(eEditorFlag_ViewLocked, GetFlags(eEditorFlag_Editing));
	}

	return bUpdateLayout;
}


//-----------------------------------------------------------------------

void iEditorBase::Init(cEngine* apEngine, const char* asName, const char* asBuildDate)
{
	LoadConfig();

	bool bEngineWasCreated = apEngine!=NULL; //If engine was supplied as argument or not.
    	
	////////////////////////////////////////////////////
	// Engine is already created
	//  No need to create it, just set the member var
	if(apEngine)
	{
		mpEngine = apEngine;
	}
	////////////////////////////////////////////////////
	// Engine is NULL, create it
	//  Get settings from loaded config file
	else
	{
		cEngineInitVars vars;
		vars.mGraphics.mvScreenSize = cVector2l(cString::ToInt(GetSetting("ScreenWidth").c_str(), 1024),
									   cString::ToInt(GetSetting("ScreenHeight").c_str(), 768));
		vars.mGraphics.mbFullscreen = cString::ToBool(GetSetting("FullScreen").c_str(), false);
		vars.mGraphics.msWindowCaption = msCaption;
		vars.mGraphics.mbResizable = true;
		const cVector2l vMinSize = GetMinimumWindowSize();
		vars.mGraphics.mvMinWindowSize = cVector2l(cMath::Min(vMinSize.x, vars.mGraphics.mvScreenSize.x),
												   cMath::Min(vMinSize.y, vars.mGraphics.mvScreenSize.y));

		// (Legacy GL global shadow-quality hint; the static iRenderer setter was
		// removed in the RHI refactor — quality now comes from engine init vars.)

		mbOwnsEngine = true;
		mpEngine = CreateHPLEngine(eHplAPI_OpenGL, eHplSetup_All, &vars);
		mpEngine->GetInput()->GetLowLevel()->LockInput(false);
		mpEngine->GetInput()->GetLowLevel()->RelativeMouse(false);

		Interface<cSettings>::Get()->graphics.textureQuality = cString::ToInt(GetSetting("TexQuality").c_str(), 0);
		Interface<cSettings>::Get()->Publish();

#ifdef USERDIR_RESOURCES
		mpEngine->GetResources()->LoadResourceDirsFile("resources.cfg", mpDirHandler->GetUserResourceDir());
#else
		// Per-instance override: [Directories] ResourcesOverride in the editor
		// config points at an alternate resource-dirs file (e.g. a mod's), else
		// the stock resources.cfg.
		tString customResources = mpMainConfig->GetString("Directories", "ResourcesOverride", "");
		if(customResources != "") mpEngine->GetResources()->LoadResourceDirsFile(customResources);
		else mpEngine->GetResources()->LoadResourceDirsFile("resources.cfg");
#endif
	}

	HPL_Info("Editor", "-----------------------------------------------------\n%s Build ID: %s\n-----------------------------------------------------", 
		asName, asBuildDate);
	
	/////////////////////////
	//Set up engine
	
	mpEngine->SetLimitFPS(false);
	mpEngine->SetWaitIfAppOutOfFocus(true);

	mpViewport = mpEngine->GetScene()->CreateViewport(NULL,NULL);
	
	//Add all used resource dirs
	SetUpDirectories();

	mpEngine->GetUpdater()->AddUpdate("Default", this);

	/////////////////////////
	//Create and set up GUI
	mpSkin = mpEngine->GetGui()->CreateSkin("gui_default.skin");
	mpSet = mpEngine->GetGui()->CreateSet("MainSet",mpSkin);

	mpSet->SetDrawMouse(true);
	mpSet->SetMouseZ(1000);

	//If the engine was already created, we are inside another app and to not want to set focus
	if(bEngineWasCreated==false)
		mpEngine->GetGui()->SetFocus(mpSet);

	////////////////////////////////////
	mpEntityLoader = new cEditorEntityLoader(this);
	mpEngine->GetResources()->AddEntityLoader(mpEntityLoader, true);
	mpViewport->AddGuiSet(mpSet);
    
	/////////////////////////
	//Create/Set up helper classes
	SetUpTempWorld();
	mpThumbnailBuilder = new cEditorThumbnailBuilder(this);
	cEditorHelper::mpEditor = this;

	cMeshCreator *pMeshCreator = GetEngine()->GetGraphics()->GetMeshCreator();
	cMeshManager *pMeshManager = GetEngine()->GetResources()->GetMeshManager();
	tVertexElementFlag lFlags = eVertexElementFlag_Position | eVertexElementFlag_Normal | eVertexElementFlag_Texture0 | eVertexElementFlag_Color0;
	
	////////////////////////////////////
	// Compile Custom Var definitions
	mpClassDefManager = new cEditorUserClassDefinitionManager(this);
	SetUpClassDefinitions(mpClassDefManager);
	mpClassDefManager->Init();

	////////////////////////////////////
	// Prefab resource manager (needs the engine's resource system, so created
	// here rather than in the constructor). Must exist before the world: the
	// world's constructor connects its prefab-changed handler to the manager's
	// broadcast. Destroyed in ~iEditorBase AFTER the world, so entity wrappers
	// drop their prefab handles first.
	mpPrefabManager = new cPrefabManager(this);

	////////////////////////////////////
	// Create world
	mpEditorWorld = CreateSpecificWorld();

    // Add in Thumbnail dir to resource path
    GetEngine()->GetResources()->AddResourceDir(GetThumbnailDir(), false);

	OnInit();
	for(int i=0;i<(int)mvEditModes.size();++i)
		mvEditModes[i]->PostEditModesCreation();

	InitInput();
	InitLayout();

	///////////////////////////////////////////////
	// Final init stuff
	Reset();
	OnNew();
}


//-----------------------------------------------------------------

void iEditorBase::AddWindow(iEditorWindow* apWindow)
{
	if(apWindow)
	{
		//apWindow->Init();
		mlstWindows.push_back(apWindow);
	}
}

//-----------------------------------------------------------------------

void iEditorBase::RemoveWindow(iEditorWindow* apWindow)
{
	if(apWindow && mbDestroyingEditor==false)
		std::erase(mlstWindows, apWindow);
}

//-----------------------------------------------------------------------

void iEditorBase::DestroyPopUpWindow(iEditorWindow* apWindow)
{
	if(apWindow)
		mlstWindowsToDestroy.push_back(apWindow);
}

//-----------------------------------------------------------------------

void iEditorBase::CreateViewports()
{
	/////////////////////////////////////////////
	// Create 4 viewports
	for(int i=0; i<4; ++i)
	{
		cEditorWindowViewport* pViewport = new cEditorWindowViewport(this);
		pViewport->Init();
		AddWindow(pViewport);

		mvViewports.push_back(pViewport);
	}

	LayoutViewports();

	for(int i=0; i<4; ++i)
		mvViewports[i]->SetViewportActive(true);

	SetFocusedViewport(mvViewports[0]);
}

//-----------------------------------------------------------------------

void iEditorBase::LayoutViewports()
{
	if(mvViewports.size()<4) return;

	// Set up viewport positions (on screen)
	const cVector2f& vLargeVPSize = GetLayoutVec2f(eLayoutVec2_ViewportAreaSize);
	cVector2f vSmallVPSize = vLargeVPSize*0.5f;

	const cVector3f& vViewportAreaPosition = GetLayoutVec3f(eLayoutVec3_ViewportAreaPos);
	tVector3fVec vViewportPos;
	vViewportPos.push_back(vViewportAreaPosition);
	vViewportPos.push_back(vViewportAreaPosition + cVector2f(vSmallVPSize.x,0));
	vViewportPos.push_back(vViewportAreaPosition + cVector2f(0,vSmallVPSize.y));
	vViewportPos.push_back(vViewportAreaPosition + vSmallVPSize);

	// Set up viewport positions (on framebuffer)
	cVector2l vFBPos[4];
	vFBPos[0] = cVector2l(0);
	vFBPos[1] = cVector2l((int)vSmallVPSize.x,0);
	vFBPos[2] = cVector2l(0,(int)vSmallVPSize.y);
	vFBPos[3] = cVector2l((int)vSmallVPSize.x, (int)vSmallVPSize.y);

	for(int i=0; i<4; ++i)
	{
		cEditorWindowViewport* pViewport = mvViewports[i];
		const bool bEnlarged = GetFlags(eEditorFlag_ViewportEnlarged) && pViewport->IsEnlarged();

		pViewport->SetNormalPosition(vViewportPos[i]);
		pViewport->SetEnlargedPosition(vViewportPos[0]);
		pViewport->SetNormalSize(vSmallVPSize-4);
		pViewport->SetEnlargedSize(vLargeVPSize);
		pViewport->SetEngineViewportNormalPosition(vFBPos[i]);
		pViewport->SetEngineViewportNormalSize(cVector2l((int)vSmallVPSize.x, (int)vSmallVPSize.y));

		pViewport->SetEnlarged(bEnlarged);
	}
}

//-----------------------------------------------------------------------

void iEditorBase::SetFocusedViewport(cEditorWindowViewport* apViewport)
{
	if(mpFocusedViewport==apViewport || mbViewportLocked) return;

	if(mpFocusedViewport) mpFocusedViewport->SetFocused(false);

	mpFocusedViewport = apViewport;

	if(mpFocusedViewport)
		mpFocusedViewport->SetFocused(true);

	if(mpLowerToolbar)
		mpLowerToolbar->Update(0);
	//SetLayoutNeedsUpdate(true);

	OnSetFocusedViewport();
}

//-----------------------------------------------------------------------

void iEditorBase::SetViewportLocked(bool abX)
{
	mbViewportLocked = abX;
}

//-----------------------------------------------------------------------

void iEditorBase::SetViewportEnlarged(bool abX)
{
	bool bCanBeActive = (GetFlags(eEditorFlag_ViewportsDisabled)==false);
	for(int i=0;i<(int)mvViewports.size();++i)
	{
		cEditorWindowViewport* pViewport = mvViewports[i];

		bool bIsSelected = (pViewport==mpFocusedViewport);

		pViewport->SetActive( abX ? bCanBeActive&&bIsSelected : bCanBeActive&&true);
		pViewport->SetEnlarged( abX? bIsSelected:false);
		pViewport->UpdateViewport();

		if(bIsSelected)
			pViewport->LogDebug();
	}
}

//-----------------------------------------------------------------------

void iEditorBase::SetWorldReflectionActive(bool abX)
{
	tEditorViewportVec& vViewports = GetViewports();
	for(int i=0;i<(int)vViewports.size();++i)
	{
		cEditorWindowViewport* pViewport = vViewports[i];
		pViewport->GetEngineViewport()->GetRenderSettings()->mbRenderWorldReflection = abX;
	}
}

bool iEditorBase::GetWorldReflectionActive()
{
	return GetFocusedViewport()->GetEngineViewport()->GetRenderSettings()->mbRenderWorldReflection;
}

//-----------------------------------------------------------------------

void iEditorBase::SetViewportCameraPlanes(const cVector2f& avX)
{
	cEditorWindowViewport::SetCamPlanes(avX);
	tEditorViewportVec& vViewports = GetViewports();
	for(int i=0;i<(int)vViewports.size();++i)
	{
		cEditorWindowViewport* pViewport = vViewports[i];
		pViewport->UpdateCameraPlanes();
	}
}

const cVector2f& iEditorBase::GetViewportCameraPlanes()
{
	return cEditorWindowViewport::GetCamPlanes();
}

//-----------------------------------------------------------------------

void iEditorBase::SetViewportDisplayGamma(float afX)
{
	cEditorWindowViewport::SetDisplayGamma(afX);
	tEditorViewportVec& vViewports = GetViewports();
	for(int i=0;i<(int)vViewports.size();++i)
	{
		cEditorWindowViewport* pViewport = vViewports[i];
		pViewport->RefreshToneMapParams();
	}
}

float iEditorBase::GetViewportDisplayGamma()
{
	return cEditorWindowViewport::GetDisplayGamma();
}

//-----------------------------------------------------------------------

void iEditorBase::SetViewportBGColor(const cColor& aX)
{
	tEditorViewportVec& vViewports = GetViewports();
	for(int i=0;i<(int)vViewports.size();++i)
	{
		cEditorWindowViewport* pViewport = vViewports[i];
		pViewport->SetClearColor(aX);
	}
}

//-----------------------------------------------------------------------

iEditorAction* iEditorBase::CreateFocusOnSelectionAction()
{
	if(mpSelection->IsEmpty())
		return NULL;

	const cVector3f& vHeights = mpSelection->GetCenterTranslation();
	bool bAtLeastOneHeightChanged = false;

	cEditorActionCompoundAction* pAction = new cEditorActionCompoundAction("Focus");
	for(int i=0;i<(int)mvViewports.size();++i)
	{
		cEditorWindowViewport* pViewport = mvViewports[i];
		cEditorGrid* pGrid = pViewport->GetGrid();

		if(bAtLeastOneHeightChanged || vHeights!=pGrid->GetHeights())
		{
			bAtLeastOneHeightChanged = true;
			pAction->AddAction(new cEditorActionPlaneChangeHeight(pViewport->GetGrid(), vHeights));
		}
		pViewport->FocusOnSelection(mpSelection);
	}

	if(pAction->IsEmpty())
		return NULL;

	return pAction;
}

//-----------------------------------------------------------------------

void iEditorBase::ViewportMouseDown(cEditorWindowViewport* apViewport, int alButtons)
{
	if(mpFocusedViewport!=apViewport || mpCurrentEditMode==NULL)
		return;

	mpCurrentEditMode->OnViewportMouseDown(alButtons);
}

void iEditorBase::ViewportMouseUp(cEditorWindowViewport* apViewport, int alButtons)
{
	if(mpFocusedViewport!=apViewport || mpCurrentEditMode==NULL)
		return;

	mpCurrentEditMode->OnViewportMouseUp(alButtons);
}

//-----------------------------------------------------------------------

void iEditorBase::SetVisibilityTypeState(eEditorVisibilityType aType, bool abEnabled)
{
	mbVisibilityTypes[aType] = abEnabled;

	// Flag the world dirty so per-entity visibility (blockers, billboards) is
	// re-evaluated; icon/area/fog consumers read the flag directly each draw.
	mpEditorWorld->SetVisibilityUpdated();
	mpEditorWorld->UpdateVisibility();
}

//-----------------------------------------------------------------------

void iEditorBase::SetUpDirectories()
{
	///////////////////////////////////////////////////
	// Editor resources
#ifdef __APPLE__
	mpEngine->GetResources()->AddResourceDir(mpDirHandler->GetEditorDir() + _W("editor/"),true,"*.*",klFileSearchEditorPriority);
#else
	mpEngine->GetResources()->AddResourceDir( _W("editor/"),true,"*.*",klFileSearchEditorPriority);
#endif

	///////////////////////////////////////////////////
	// Redist (global lookup dirs)
	const tWString& sWorkingDir = GetWorkingDir();

	mpDirHandler->AddLookUpDir(eDir_Lights, sWorkingDir + mpMainConfig->GetStringW("Directories", "LightsDir", _W("lights")), true);
	mpDirHandler->AddLookUpDir(eDir_Billboards, sWorkingDir + mpMainConfig->GetStringW("Directories", "BillboardsDir", _W("billboards")), true);
	mpDirHandler->AddLookUpDir(eDir_Particles, sWorkingDir + mpMainConfig->GetStringW("Directories", "ParticlesDir", _W("particles")), true);
	mpDirHandler->AddLookUpDir(eDir_Sounds, sWorkingDir + mpMainConfig->GetStringW("Directories", "SoundsDir", _W("sounds")), true);

	// Let derived app add its own
	OnSetUpDirectories();

	///////////////////////////////////////////////////
	// Update lookup resources
	mpDirHandler->RefreshLookupDirs();
}

//-----------------------------------------------------------------------

const tWString& iEditorBase::GetWorkingDir()
{
	return mpDirHandler->GetWorkingDir();
}

//-----------------------------------------------------------------------

const tWString& iEditorBase::GetHomeDir()
{
	return mpDirHandler->GetHomeDir();
}

//-----------------------------------------------------------------------

const tWString& iEditorBase::GetTempDir()
{
	return mpDirHandler->GetTempDir();
}

//-----------------------------------------------------------------------

const tWString& iEditorBase::GetThumbnailDir()
{
	return mpDirHandler->GetThumbnailDir();
}


//-----------------------------------------------------------------------

const tWString& iEditorBase::GetMainLookUpDir(int alCategory)
{
    return mpDirHandler->GetMainLookUpDir(alCategory);	
}

//-----------------------------------------------------------------------

tWStringVec iEditorBase::GetLookUpDirs(int alCategory)
{
	return mpDirHandler->GetLookUpDirs(alCategory);
}

//-----------------------------------------------------------------------

tWString iEditorBase::GetPathRelToWD(const tString& asPath)
{
	return GetPathRelToWD(cString::To16Char(asPath));
}

//-----------------------------------------------------------------------

tWString iEditorBase::GetPathRelToWD(const tWString& asPath)
{
	return mpDirHandler->GetPathRelToWD(asPath);
}

//-----------------------------------------------------------------------

void iEditorBase::SetLayoutVec3f(int alIdx, const cVector3f& avX)
{
	mmapLayoutVecs3f[alIdx] = avX;
}

void iEditorBase::SetLayoutVec3l(int alIdx, const cVector3l& avX)
{
	mmapLayoutVecs3f[alIdx] = cVector3f((float)avX.x, (float)avX.y, (float)avX.z);
}

void iEditorBase::SetLayoutVec2f(int alIdx, const cVector2f& avX)
{
	mmapLayoutVecs2f[alIdx] = avX;
}

void iEditorBase::SetLayoutVec2l(int alIdx, const cVector2l& avX)
{
	mmapLayoutVecs2f[alIdx] = cVector2f((float)avX.x, (float)avX.y);
}

const cVector3f& iEditorBase::GetLayoutVec3f(int alIdx)
{
	std::map<int,cVector3f>::iterator it = mmapLayoutVecs3f.find(alIdx);
	if(it!=mmapLayoutVecs3f.end())
		return it->second;
	else
		return gvZeroVec3f;
}

cVector3l iEditorBase::GetLayoutVec3l(int alIdx)
{
	const cVector3f& vTemp = GetLayoutVec3f(alIdx);
	return cVector3l((int)vTemp.x, (int)vTemp.y, (int)vTemp.y);
}

const cVector2f& iEditorBase::GetLayoutVec2f(int alIdx)
{
	std::map<int,cVector2f>::iterator it = mmapLayoutVecs2f.find(alIdx);
	if(it!=mmapLayoutVecs2f.end())
		return it->second;
	else
		return gvZeroVec2f;
}

cVector2l iEditorBase::GetLayoutVec2l(int alIdx)
{
	const cVector2f& vTemp = GetLayoutVec2f(alIdx);
	return cVector2l((int)vTemp.x, (int)vTemp.y);
}

//-----------------------------------------------------------------------

void iEditorBase::UpdateLayout()
{
	if(mbLayoutNeedsUpdate==false)
		return;
	mbLayoutNeedsUpdate = false;

	///////////////////////////////////////////////
	// Update Windows
	tEditorWindowListIt it=mlstWindows.begin();
	for(;it!=mlstWindows.end();++it)
	{
		iEditorWindow* pWin = *it;

		pWin->Update(0);
	}

	///////////////////////////////////////////////
	// Update Main Menu
	UpdateMenu();

	OnPostUpdateLayout();
}

//-----------------------------------------------------------------------

void iEditorBase::Update(float afTimeStep)
{

	/////////////////////////////////////////////////////////////////////////////////////////
	// Update Input
	cInput* pInput = mpEngine->GetInput();
	cGui* pGui = mpEngine->GetGui();

	iKeyboard* pKB = pInput->GetKeyboard();
	int lKeyModifier = pKB->GetModifier();

	
	///////////////////////////////
	// Update Mouse
	cVector2l vMouseAbsPos = pInput->GetMouse()->GetAbsPosition();
	cVector2l vMouseRelPos = pInput->GetMouse()->GetRelPosition();

	SetFlags(eEditorFlag_MouseMoved,  (vMouseRelPos!=0));

	pGui->SendMousePos(vMouseAbsPos, vMouseRelPos);

	// Left button
	if(pInput->BecameTriggerd("LeftClick"))
		pGui->SendMouseClickDown(eGuiMouseButton_Left, lKeyModifier);
	if(pInput->WasTriggerd("LeftClick"))
		pGui->SendMouseClickUp(eGuiMouseButton_Left, lKeyModifier);
	if(pInput->DoubleTriggerd("LeftClick", 0.2f))
		pGui->SendMouseDoubleClick(eGuiMouseButton_Left, lKeyModifier);

	// Middle button
	if(pInput->BecameTriggerd("MiddleClick"))
		pGui->SendMouseClickDown(eGuiMouseButton_Middle, lKeyModifier);
	if(pInput->WasTriggerd("MiddleClick"))
		pGui->SendMouseClickUp(eGuiMouseButton_Middle, lKeyModifier);
	if(pInput->DoubleTriggerd("MiddleClick", 0.2f))
		pGui->SendMouseDoubleClick(eGuiMouseButton_Middle, lKeyModifier);

	// Right button
	if(pInput->BecameTriggerd("RightClick"))
		pGui->SendMouseClickDown(eGuiMouseButton_Right, lKeyModifier);
	if(pInput->WasTriggerd("RightClick"))
		pGui->SendMouseClickUp(eGuiMouseButton_Right, lKeyModifier);
	if(pInput->DoubleTriggerd("RightClick", 0.2f))
		pGui->SendMouseDoubleClick(eGuiMouseButton_Right, lKeyModifier);
	
	// Wheel
	if(pInput->BecameTriggerd("WheelUp"))
		pGui->SendMouseClickDown(eGuiMouseButton_WheelUp);
	if(pInput->WasTriggerd("WheelUp"))
		pGui->SendMouseClickUp(eGuiMouseButton_WheelUp);
	if(pInput->BecameTriggerd("WheelDown"))
		pGui->SendMouseClickDown(eGuiMouseButton_WheelDown);
	if(pInput->WasTriggerd("WheelDown"))
		pGui->SendMouseClickUp(eGuiMouseButton_WheelDown);

	///////////////////////////////
	// GUI Key presses && releases
	bool bKeyProcessed = false;
	while(pKB->KeyIsPressed())
		bKeyProcessed = pGui->SendKeyPress(pKB->GetKey());
	while(pKB->KeyIsReleased())
		bKeyProcessed = pGui->SendKeyRelease(pKB->GetReleasedKey());

	////////////////////////////////////////////////////////////////////
	// Update Mouse position in the 3D scene
	if(mpFocusedViewport)
	{
		mvRealPosOnGrid = mpFocusedViewport->GetMouseWorldPosition();
		mvSnappedPosOnGrid = GetGrid()->GetSnappedPosOnGrid(mvRealPosOnGrid);
	}

	////////////////////////////////////////////////////////////////////
	// Keep track of the time
	mfTimer += afTimeStep;

	////////////////////////////////////////////////////////////////////
	// Update current edit mode
	if(mpCurrentEditMode) 
		mpCurrentEditMode->OnEditorUpdate(afTimeStep);

	////////////////////////////////////////////////////////////////////
	// Run world update routines, if any
	if(mpEditorWorld)
		mpEditorWorld->OnEditorUpdate(afTimeStep);

	////////////////////////////////////////////////////////////////////
	// Destroy pop ups in list
	if(mlstWindowsToDestroy.empty()==false)
	{
		tEditorWindowListIt it = mlstWindowsToDestroy.begin();
		for(;it!=mlstWindowsToDestroy.end();++it)
		{
			RemoveWindow(*it);
			cEditorWindowFactory::DestroyEditorWindow(*it);
		}
		mlstWindowsToDestroy.clear();
	}
    
	if(mbWorldModified)
	{
		mbWorldModified=false;
		OnWorldModify();
	}
	////////////////////////////////////////////////////////////////////
	// Update layout if needed
	if(mbRelayoutNeeded)
	{
		mbRelayoutNeeded = false;
		RelayoutWindow();
	}
	UpdateLayout();

	if(mbSelectionChanged)
	{
		mbSelectionChanged=false;
		OnSelectionChange();
	}

	////////////////////////////////////////////////////////////////////
	// Call app specific update routines
	OnUpdate(afTimeStep);
}

//----------------------------------------------------------------------------

void iEditorBase::OnDraw(float afFrameTime)
{
	// Pump the async thumbnail job queue: OnDraw runs inside the frame's
	// command-recording window, so the builder can Evaluate its headless
	// viewport here (see EditorThumbnailBuilder.h).
	if(mpThumbnailBuilder)
		mpThumbnailBuilder->Pump(afFrameTime);

	// App hook, same post-render window (drives the LevelEditor MCP camera capture).
	OnPostRender(afFrameTime);
}

//----------------------------------------------------------------------------

void iEditorBase::ShowLoadingWindow(const tWString& asCaption, const tWString& asStatus)
{
	if(mpLoaderStatusWindow)
	{
		mpLoaderStatusWindow->SetCaption(asCaption);
		mpLoaderStatusWindow->SetStatusString(asStatus);

		mpLoaderStatusWindow->Draw();
	}
}

//----------------------------------------------------------------------------

cEditorWindowTextureBrowser* iEditorBase::ShowTextureBrowser(eEditorTextureResourceType aType, 
															 const tWString& asStartDir,
															 tWString& asDestFilename,
															 void* apCallbackObject, tGuiCallbackFunc apCallback,
															 const tWStringList& alstFilters)
{
	cEditorWindowTextureBrowser* pWindow = new cEditorWindowTextureBrowser(this, aType, asStartDir, asDestFilename, apCallbackObject, apCallback,alstFilters);
	pWindow->Init();
	pWindow->SetActive(true);

	AddWindow(pWindow);

	return pWindow;
}

//----------------------------------------------------------------------------

cEditorWindowMaterialEditor* iEditorBase::ShowMaterialEditor(cEditorInputFile* apInput, const tWString& asFile)
{
	tWString sMatFile = asFile;
	if(apInput)
		sMatFile=apInput->GetValue();

	mpMaterialEditor = new cEditorWindowMaterialEditor(this, sMatFile, apInput);
	mpMaterialEditor->Init();
	mpMaterialEditor->SetActive(true);

	AddWindow(mpMaterialEditor);

	return mpMaterialEditor;
}

//----------------------------------------------------------------------------

cEditorWindowSoundBrowser* iEditorBase::ShowSoundBrowser(const tWString& asStartDir, tWString& asDestFilename, void* apCallbackObject, tGuiCallbackFunc apCallback)
{
	cEditorWindowSoundBrowser* pBrowser = new cEditorWindowSoundBrowser(this, asStartDir, asDestFilename, apCallbackObject, apCallback);

	pBrowser->Init();
	pBrowser->SetActive(true);
	AddWindow(pBrowser);

	return pBrowser;
}

//----------------------------------------------------------------------------

iEditorWindowLowerToolbar* iEditorBase::CreateLowerToolbar()
{
	iEditorWindowLowerToolbar* pToolbar = CreateSpecificLowerToolbar();
	if(pToolbar)
	{
		((iEditorWindow*)pToolbar)->Init();
		AddWindow(pToolbar);
	}

	return pToolbar;
}

iEditorWindowLowerToolbar* iEditorBase::CreateSpecificLowerToolbar()
{
	return new iEditorWindowLowerToolbar(this);
}

//----------------------------------------------------------------------------

iEditorWindowEditModeSidebar* iEditorBase::CreateEditModeSidebar()
{
	iEditorWindowEditModeSidebar* pSidebar = CreateSpecificEditModeSidebar();
	if(pSidebar)
	{
		((iEditorWindow*)pSidebar)->Init();
		AddWindow(pSidebar);
	}

	return pSidebar;
}

iEditorWindowEditModeSidebar* iEditorBase::CreateSpecificEditModeSidebar()
{
	return new iEditorWindowEditModeSidebar(this);
}

//----------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////
// PROTECTED METHODS
/////////////////////////////////////////////////////////////////////////

//----------------------------------------------------------------------------

void iEditorBase::InitInput()
{
	//////////////////
	// Enable input
	cInput* pInput = mpEngine->GetInput();

	pInput->CreateAction("LeftClick")->AddMouseButton(eMouseButton_Left);
	pInput->CreateAction("MiddleClick")->AddMouseButton(eMouseButton_Middle);
	pInput->CreateAction("RightClick")->AddMouseButton(eMouseButton_Right);
	pInput->CreateAction("WheelUp")->AddMouseButton(eMouseButton_WheelUp);
	pInput->CreateAction("WheelDown")->AddMouseButton(eMouseButton_WheelDown);

	cAction* pAction = pInput->CreateAction("LeftAlt");
	pAction->AddKey(eKey_LeftAlt);
#if defined(__linux__)
	pAction->AddKey(eKey_LeftSuper);
	pAction->AddKey(eKey_Z);
#endif
	pInput->CreateAction("LeftShift")->AddKey(eKey_LeftShift);
	pInput->CreateAction("LeftControl")->AddKey(eKey_LeftCtrl);

	pInput->CreateAction("Duplicate")->AddKey(eKey_D);

	OnInitInput();
}

//----------------------------------------------------------------------------

void iEditorBase::InitLayout()
{
	mvScreenSize = mpSet->GetVirtualSize();

	/////////////////////////////////
	// Setup background
	mpBGFrame = mpSet->CreateWidgetFrame(cVector3f(0,0,-1),mvScreenSize,false);
	mpBGFrame->SetBackGroundColor(cColor(0.5f,0.5f,0.5f,1));
	mpBGFrame->SetDrawBackground(true);
	mpBGFrame->AddCallback(eGuiMessage_KeyPress, this, kGuiCallback(EscapeKeyHandlerCallback));

	mpMainMenu = CreateMainMenu();
	mpEditModeSidebar = CreateEditModeSidebar();

	SetUpWindowAreas();

	mpLowerToolbar = CreateLowerToolbar();

	const cVector2f& vViewportAreaSize = GetLayoutVec2f(eLayoutVec2_ViewportAreaSize);

	InitRenderTarget(vViewportAreaSize);	
	CreateViewports();
	if(mvViewports.empty()==false)
		SetFocusedViewport(mvViewports[0]);

	////////////////////////////////////////////////////////
	// Set up EditMode Windows
	SetUpEditModeWindowAnchor();
	const cVector3f vEditWindowPos = GetLayoutVec3f(eLayoutVec3_EditModeWindowPos);

	for(int i=0;i<(int)mvEditModes.size();++i)
	{
		iEditorWindow* pWin = mvEditModes[i]->CreateWindow();
		if(pWin)
			pWin->SetPosition(vEditWindowPos);
	}

	mpLoaderStatusWindow = cEditorWindowFactory::CreateLoaderStatusWindow(this);
	mpLoaderStatusWindow->SetEnabled(false);
	mpLoaderStatusWindow->SetVisible(false);

	OnInitLayout();

	mScreenSizeChangedHandler = Event<const cVector2l&>::Handler(
		[this](const cVector2l&){ mbRelayoutNeeded = true; });
	mScreenSizeChangedHandler.Connect(mpEngine->GetGraphics()->GetWindow()->OnScreenSizeChanged());
}

//----------------------------------------------------------------------------

void iEditorBase::SetUpEditModeWindowAnchor()
{
	// Published so a windowless Select mode (the LevelEditor's scoped ent-file
	// session) can position its property box in the right pane too.
	SetLayoutVec3f(eLayoutVec3_EditModeWindowPos, GetLayoutVec3f(eLayoutVec3_ViewportAreaPos) +
					cVector3f(GetLayoutVec2f(eLayoutVec2_ViewportAreaSize).x,-2,0));
}

//----------------------------------------------------------------------------

// Moves dialogs that ended up outside the screen back in, title bar first.
static void KeepDialogsOnScreen(iWidget* apWidget, const cVector2f& avScreenSize)
{
	if(apWidget->GetType()==eWidgetType_Window)
	{
		const cVector3f vPos = apWidget->GetGlobalPosition();
		const cVector2f vSize = apWidget->GetSize();
		cVector3f vNewPos = vPos;
		vNewPos.x = cMath::Max(0.0f, cMath::Min(vPos.x, avScreenSize.x - vSize.x));
		vNewPos.y = cMath::Max(0.0f, cMath::Min(vPos.y, avScreenSize.y - vSize.y));
		if(vNewPos!=vPos)
			apWidget->SetGlobalPosition(vNewPos);
		return;
	}

	tWidgetList& lstChildren = apWidget->GetChildren();
	for(tWidgetListIt it=lstChildren.begin(); it!=lstChildren.end(); ++it)
		KeepDialogsOnScreen(*it, avScreenSize);
}

//----------------------------------------------------------------------------

void iEditorBase::RelayoutWindow()
{
	const cVector2f vNewSize = mpSet->GetVirtualSize();
	if(vNewSize.x<=0 || vNewSize.y<=0) return;
	mvScreenSize = vNewSize;

	mpBGFrame->SetSize(mvScreenSize);
	if(mpMainMenu)
		mpMainMenu->SetSize(cVector2f(mvScreenSize.x, mpMainMenu->GetSize().y));

	/////////////////////////////////
	// Layout areas and viewports
	const cVector3f vOldAnchor = GetLayoutVec3f(eLayoutVec3_EditModeWindowPos);
	SetUpWindowAreas();
	SetUpEditModeWindowAnchor();
	const cVector3f vNewAnchor = GetLayoutVec3f(eLayoutVec3_EditModeWindowPos);

	LayoutViewports();

	for(tEditorWindowListIt it=mlstWindows.begin(); it!=mlstWindows.end(); ++it)
	{
		iEditorWindow* pWin = *it;

		// Right pane windows: edit modes and property boxes all start at the anchor's x
		cVector3f vPos = pWin->GetPosition();
		if(vPos.x==vOldAnchor.x && vOldAnchor.x!=vNewAnchor.x)
		{
			vPos.x = vNewAnchor.x;
			pWin->SetPosition(vPos);
		}
	}

	OnRelayout();

	/////////////////////////////////
	// Every window that hosts a viewport, including those that kept their size
	for(tEditorWindowListIt it=mlstWindows.begin(); it!=mlstWindows.end(); ++it)
	{
		if(iEditorViewport* pViewport = dynamic_cast<iEditorViewport*>(*it))
			pViewport->RefreshCameraAspect();
	}

	KeepDialogsOnScreen(mpBGFrame->GetParent(), mvScreenSize);

	/////////////////////////////////
	// Start with this size next time
	if(mbOwnsEngine && mpEngine->GetGraphics()->GetWindow()->IsFullscreen()==false)
	{
		SetSettingValue("ScreenWidth", cString::ToString((int)mvScreenSize.x));
		SetSettingValue("ScreenHeight", cString::ToString((int)mvScreenSize.y));
	}

	SetLayoutNeedsUpdate(true);
}

//----------------------------------------------------------------------------

void iEditorBase::InitRenderTarget(const cVector2f& avSize)
{
	// Legacy GL render-target/framebuffer path is dead on the RI backend
	// (CreateFrameBuffer returns NULL). Editor viewports render via the
	// editor-owned pane surface set as the engine viewport's TargetView
	// (iEditorViewport::UpdateViewport). Nothing to do here.
}

//----------------------------------------------------------------------------

float iEditorBase::GetRightPaneWidth()
{
	// The windows in the pane have fixed widths (210 at most), so a larger
	// screen gives its extra space to the viewports.
	return cMath::Min(0.23f*mvScreenSize.x - 33.0f, 212.0f);
}

//----------------------------------------------------------------------------

void iEditorBase::SetUpWindowAreas()
{
	cVector2f vMenuSize = mpMainMenu->GetSize();
	SetLayoutVec2f(eLayoutVec2_ViewportAreaSize, cVector2f(mvScreenSize.x - 33 - GetRightPaneWidth(), mvScreenSize.y-50 - vMenuSize.y-4));
	SetLayoutVec3f(eLayoutVec3_ViewportAreaPos, cVector3f(33, vMenuSize.y+2, 1));
}

//----------------------------------------------------------------------------

void iEditorBase::SetUpViewports()
{
	/////////////////////////////////////
	// TODO: create 4 viewports here
	// Create 4 viewports
	for(int i=0; i<4; ++i)
	{
		cEditorWindowViewport* pViewport = new cEditorWindowViewport(this, true);
		pViewport->Init();
		AddWindow(pViewport);

		mvViewports.push_back(pViewport);
	}
}

//----------------------------------------------------------------------------

void iEditorBase::LoadConfig()
{
	mpMainConfig = new cConfigFile( _W("MainEditorSettings.cfg") );
	mpMainConfig->Load();

	mpDirHandler->OnLoadGlobalConfig(mpMainConfig);

	OnLoadConfig();
}

//----------------------------------------------------------------------------

void iEditorBase::SaveConfig()
{
	//OnSaveConfig();

	/*
	mpMainConfig->SetString("Directories","EditorHomeDir",cString::To8Char(mvFolders[eDir_Home]));
	mpMainConfig->SetString("Directories","EditorTempDir",cString::To8Char(mvFolders[eDir_Temp]));
	mpMainConfig->SetString("Directories","ThumbnailsDir",cString::To8Char(mvFolders[eDir_Thumbnails]));
	
	mpMainConfig->SetString("Directories","MapsDir", cString::To8Char(mvFolders[eDir_Maps]));
	mpMainConfig->SetString("Directories","StaticObjectsDir",cString::To8Char(mvFolders[eDir_StaticObjects]));
	mpMainConfig->SetString("Directories","EntitiesDir",cString::To8Char(mvFolders[eDir_Entities]));
	mpMainConfig->SetString("Directories","LightsDir", cString::To8Char(mvFolders[eDir_Lights]));
	mpMainConfig->SetString("Directories","BillboardsDir", cString::To8Char(mvFolders[eDir_Billboards]));
	mpMainConfig->SetString("Directories","ParticlesDir", cString::To8Char(mvFolders[eDir_Particles]));
	mpMainConfig->SetString("Directories","SoundsDir", cString::To8Char(mvFolders[eDir_Sounds]));
	*/

	mpMainConfig->Save();

	delete mpMainConfig;
}

//----------------------------------------------------------------------------

void iEditorBase::AppGotInputFocus()
{
	tEditorWindowListIt it = mlstWindows.begin();
	for(;it!=mlstWindows.end();++it)
	{
		iEditorWindow* pWin = *it;
		if(pWin==mpMaterialEditor && mpMaterialEditor->GetMaterial()->ReloadTextures())
		{
			mpMaterialEditor->Update(0);
			break;
		}
	}
}

//----------------------------------------------------------------------------

//----------------------------------------------------------------------------

bool iEditorBase::EscapeKeyHandlerCallback(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mKeyPress.mKey==eKey_Escape && aData.mKeyPress.mlModifier==0)
		Command_Exit();

	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, EscapeKeyHandlerCallback);

//----------------------------------------------------------------------------

void iEditorBase::AppGotMouseFocus()
{
	mpSet->SetDrawMouse(true);
}

//----------------------------------------------------------------------------

void iEditorBase::AppLostMouseFocus()
{
	mpSet->SetDrawMouse(false);
}

//----------------------------------------------------------------------------

bool iEditorBase::MessageBox_New_Callback(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mlVal==0)
	{
		Reset();
		OnNew();
	}

	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, MessageBox_New_Callback);

//----------------------------------------------------------------------------

bool iEditorBase::MessageBox_Load_Callback(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mlVal==0)
		ShowLoadFilePicker(mvLoadFilenames, msLastLoadPath, this, kGuiCallback(LoadFileCallback));

	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, MessageBox_Load_Callback);

//----------------------------------------------------------------------------

bool iEditorBase::MessageBox_RecentFile_Callback(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mlVal==0)
		Load();
	
	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, MessageBox_RecentFile_Callback);

//----------------------------------------------------------------------------

//----------------------------------------------------------------------------

//----------------------------------------------------------------------------

//----------------------------------------------------------------------------

bool iEditorBase::MessageBox_Exit_UnsavedChanges_Callback(iWidget* apWidget, const cGuiMessageData& aData)
{
	//////////////////////////
	// If "Yes" was pressed
	if(aData.mlVal==0)
	{
		if(msSaveFilename==_W(""))
		{
			ShowSaveFilePicker(this, kGuiCallback(SaveFileAndQuitCallback));
		}
		else
		{
			Save();
			QuitCallback(NULL, cGuiMessageData(0));
		}
	}
	else
	{
		ShowMessageBox(_W("Exiting"),_W("Sure you want to exit?"),
					   _W("Yes"), _W("No"),
					   this, kGuiCallback(QuitCallback));
	}
	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, MessageBox_Exit_UnsavedChanges_Callback);


//----------------------------------------------------------------------------

bool iEditorBase::RecentFileCallback(iWidget* apWidget, const cGuiMessageData& aData)
{
	mvLoadFilenames.clear();
	mvLoadFilenames.push_back(apWidget->GetText());

	if(mpEditorWorld->IsModified())
		ShowMessageBox(_W("Warning"),_W("All unsaved data will be lost, continue?"),
					    _W("Yes"), _W("No"),
						this, kGuiCallback(MessageBox_RecentFile_Callback));
	else
		Load();

	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, RecentFileCallback);

//----------------------------------------------------------------------------

bool iEditorBase::LoadFileCallback(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mlVal==1)
		Load();

	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, LoadFileCallback);

//----------------------------------------------------------------------------

bool iEditorBase::SaveFileCallback(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mlVal==1 && msSaveFilename!=_W(""))
		Save();

	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, SaveFileCallback);

//----------------------------------------------------------------------------

bool iEditorBase::SaveFileAndQuitCallback(iWidget* apWidget, const cGuiMessageData& aData)
{
	//////////////////////////////////////
	// If picker "Save" was pressed
	if(aData.mlVal==1)
	{
		Save();
		QuitCallback(NULL, cGuiMessageData(0));
	}
	else
	{
		ShowMessageBox(_W("Exiting"),_W("Sure you want to exit?"),
					   _W("Yes"), _W("No"),
					   this, kGuiCallback(QuitCallback));
	}
	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, SaveFileAndQuitCallback);

//----------------------------------------------------------------------------

bool iEditorBase::QuitCallback(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mlVal==0)
	{
		Reset();
		Exit();
	}

	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, QuitCallback);

//----------------------------------------------------------------------------

void iEditorBase::ShowMessageBox(const tWString& asCaption,
								  const tWString& asText,
								  const tWString& asButton1,
								  const tWString& asButton2,
								  void* apCallbackObject,
								  tGuiCallbackFunc apCallback)
{
	SetFlags(eEditorFlag_PopUpActive, true);

	cGuiPopUpMessageBox* pBox = mpSet->CreatePopUpMessageBox( asCaption, asText, asButton1, asButton2, apCallbackObject, apCallback );
	pBox->AddOnDestroyCallback(this, kGuiCallback(PopUpCloseCallback));
}

//----------------------------------------------------------------------------

void iEditorBase::ShowLoadFilePicker(tWStringVec& avLoadFilenames, const tWString& asStartPath, 
									 void* apCallbackObject, tGuiCallbackFunc apCallback, 
									 const tWString& asCategoryName, const tWStringList& alstCategoryStrings)
{
	SetFlags(eEditorFlag_PopUpActive, true);

	cGuiPopUpFilePicker* pPicker = mpSet->CreatePopUpLoadFilePicker(avLoadFilenames, 
																	false, 
																	asStartPath, 
																	false, apCallbackObject, apCallback);

	if(asCategoryName==_W("") || alstCategoryStrings.empty())
        pPicker->AddCategory(msFileCategoryName, msFileCategoryString);
	else
	{
		int lCat = pPicker->AddCategory(asCategoryName, _W(""));
		tWStringList::const_iterator it = alstCategoryStrings.begin();
		for(;it!=alstCategoryStrings.end();++it)
		{
			pPicker->AddFilter(lCat, *it);
		}

	}

	pPicker->AddOnDestroyCallback(this, kGuiCallback(PopUpCloseCallback));
}

//----------------------------------------------------------------------------

void iEditorBase::ShowSaveFilePicker(void* apCallbackObject, tGuiCallbackFunc apCallback)
{
	SetFlags(eEditorFlag_PopUpActive, true);

	cGuiPopUpFilePicker* pPicker = mpSet->CreatePopUpSaveFilePicker(msSaveFilename, msFileCategoryName, msFileCategoryString, msLastSavePath, false, apCallbackObject, apCallback);
	pPicker->AddOnDestroyCallback(this, kGuiCallback(PopUpCloseCallback));
}

//----------------------------------------------------------------------------

bool iEditorBase::PopUpCloseCallback(iWidget* apWidget, const cGuiMessageData& aData)
{
	SetFlags(eEditorFlag_PopUpActive, false);

	return true;
}
kGuiCallbackDeclaredFuncEnd(iEditorBase, PopUpCloseCallback);

//----------------------------------------------------------------------------

void iEditorBase::SetUpTempWorld()
{
	if(mpTempWorld==NULL)
		mpTempWorld = mpEngine->GetScene()->CreateWorld("TempWorld");
}

//----------------------------------------------------------------------------

void iEditorBase::AddTempMeshEntity(cMeshEntity* apMeshEntity)
{
	if(apMeshEntity)
		mlstTempMeshEntities.push_back(apMeshEntity);
}

//----------------------------------------------------------------------------

void iEditorBase::RemoveTempMeshEntity(cMeshEntity* apMeshEntity)
{
	tMeshEntityListIt it = find(mlstTempMeshEntities.begin(), mlstTempMeshEntities.end(), apMeshEntity);
	if(it!=mlstTempMeshEntities.end())
	{
		mlstTempMeshEntities.erase(it);
		mpTempWorld->DestroyMeshEntity(apMeshEntity);
	}
}

//----------------------------------------------------------------------------

void iEditorBase::ClearTempEntities()
{
	tMeshEntityListIt itEntities = mlstTempMeshEntities.begin();
	for(;itEntities!=mlstTempMeshEntities.end();++itEntities)
	{
		mpTempWorld->DestroyMeshEntity(*itEntities);
	}
	mlstTempMeshEntities.clear();
}

//----------------------------------------------------------------------------


//----------------------------------------------------------------------------
