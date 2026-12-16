#include "LuxUserModule.h"

#include <tinyxml2.h>

#include <cstdlib>
#include <cstring>
#include <map>

namespace {
	std::map<int, cLuxUserModule*> gmapModulesById;
	std::map<tString, cLuxUserModule*> gmapModulesByName;
}

//-----------------------------------------------------------------------

cLuxUserModule::cLuxUserModule(const tString& asName, int alId) : iLuxUpdateable(asName), mlId(alId)
{
}

cLuxUserModule::~cLuxUserModule()
{
	mScriptObject.Unload();

	std::map<int, cLuxUserModule*>::iterator idIt = gmapModulesById.find(mlId);
	if(idIt != gmapModulesById.end() && idIt->second == this) gmapModulesById.erase(idIt);
	std::map<tString, cLuxUserModule*>::iterator nameIt = gmapModulesByName.find(GetName());
	if(nameIt != gmapModulesByName.end() && nameIt->second == this) gmapModulesByName.erase(nameIt);
}

//-----------------------------------------------------------------------

bool cLuxUserModule::Load(const tString& asScriptFile, const tString& asScriptClass)
{
	// Register first: a module's Init() may look up itself or earlier modules.
	gmapModulesById[mlId] = this;
	gmapModulesByName[GetName()] = this;

	if(mScriptObject.Load(GetName(), asScriptFile, asScriptClass, "cLuxUserModule", this)==false)
	{
		Error("Could not load user module '%s' (%s / %s)\n", GetName().c_str(), asScriptFile.c_str(), asScriptClass.c_str());
		return false;
	}
	return true;
}

asIScriptObject* cLuxUserModule::GetScriptInstance()
{
	return mScriptObject.GetObject();
}

//-----------------------------------------------------------------------

void cLuxUserModule::OnStart()								{ mScriptObject.CallVoid("void OnStart()"); }
void cLuxUserModule::Reset()								{ mScriptObject.CallVoid("void Reset()"); }
void cLuxUserModule::Update(float afTimeStep)				{ mScriptObject.CallFloat("void Update(float)", afTimeStep); }
void cLuxUserModule::PostUpdate(float afTimeStep)			{ mScriptObject.CallFloat("void PostUpdate(float)", afTimeStep); }
// HPL3 VariableUpdate runs once per rendered frame, before the module draws.
void cLuxUserModule::OnDraw(float afFrameTime)
{
	mScriptObject.CallFloat("void VariableUpdate(float)", afFrameTime);
	mScriptObject.CallFloat("void OnDraw(float)", afFrameTime);
}
void cLuxUserModule::OnPostRender(float afFrameTime)		{ mScriptObject.CallFloat("void OnPostRender(float)", afFrameTime); }
void cLuxUserModule::OnEnterContainer(const tString& asOld)	{ mScriptObject.CallString("void OnEnterContainer(const tString&in)", asOld); }
void cLuxUserModule::OnLeaveContainer(const tString& asNew)	{ mScriptObject.CallString("void OnLeaveContainer(const tString&in)", asNew); }
void cLuxUserModule::OnGameStart()							{ mScriptObject.CallVoid("void OnGameStart()"); }
void cLuxUserModule::OnMapEnter(cLuxMap *apMap)				{ mScriptObject.CallObject("void OnMapEnter(cLuxMap@)", apMap); }
void cLuxUserModule::OnMapLeave(cLuxMap *apMap)				{ mScriptObject.CallObject("void OnMapLeave(cLuxMap@)", apMap); }
// Retail runs PreloadData right before CreateWorldEntities (hands, tools, ... are made here).
void cLuxUserModule::CreateWorldEntities(cLuxMap *apMap)
{
	mScriptObject.CallObject("void PreloadData(cLuxMap@)", apMap);
	mScriptObject.CallObject("void CreateWorldEntities(cLuxMap@)", apMap);
}
void cLuxUserModule::DestroyWorldEntities(cLuxMap *apMap)	{ mScriptObject.CallObject("void DestroyWorldEntities(cLuxMap@)", apMap); }
void cLuxUserModule::LoadUserConfig()						{ mScriptObject.CallVoid("void LoadUserConfig()"); }
void cLuxUserModule::SaveUserConfig()						{ mScriptObject.CallVoid("void SaveUserConfig()"); }
void cLuxUserModule::OnAction(int alAction, bool abPressed)	{ mScriptObject.CallIntBool("void OnAction(int, bool)", alAction, abPressed); }

//-----------------------------------------------------------------------

cLuxUserModule* cLuxUserModule::GetFromID(int alId)
{
	std::map<int, cLuxUserModule*>::iterator it = gmapModulesById.find(alId);
	return it != gmapModulesById.end() ? it->second : NULL;
}

cLuxUserModule* cLuxUserModule::GetFromName(const tString& asName)
{
	std::map<tString, cLuxUserModule*>::iterator it = gmapModulesByName.find(asName);
	return it != gmapModulesByName.end() ? it->second : NULL;
}

void cLuxUserModule::RunOnGuiAll(float afTimeStep)
{
	// Copy: a module's OnGui may change maps and with it the module set.
	std::map<int, cLuxUserModule*> mapModules = gmapModulesById;
	for(std::map<int, cLuxUserModule*>::iterator it = mapModules.begin(); it != mapModules.end(); ++it)
		it->second->mScriptObject.CallFloat("void OnGui(float)", afTimeStep);
}

//-----------------------------------------------------------------------

void cLuxUserModule::CreateModulesFromFile(const tString& asFile)
{
	if(std::getenv("HPL_DIAGNOSTIC_SKIP_USER_MODULES"))
	{
		Log("Skipping user modules (HPL_DIAGNOSTIC_SKIP_USER_MODULES)\n");
		return;
	}

	cResources *pResources = gpBase->mpEngine->GetResources();
	if(pResources->GetFileSearcher()->GetFilePath(cString::GetFileName(asFile)).empty())
		return; // Amnesia data: no user modules

	tinyxml2::XMLElement *pRoot = pResources->LoadXmlDocument(asFile);
	if(pRoot==NULL)
	{
		Error("Could not load user module file '%s'\n", asFile.c_str());
		return;
	}

	for(tinyxml2::XMLElement *pElem = pRoot->FirstChildElement("Module"); pElem; pElem = pElem->NextSiblingElement("Module"))
	{
		tString sName = hpl::GetAttributeString(pElem, "Name", "");
		tString sFile = hpl::GetAttributeString(pElem, "ScriptFile", "");
		tString sClass = hpl::GetAttributeString(pElem, "ScriptClass", "");
		int lId = hpl::GetAttributeInt(pElem, "ID", -1);
		bool bGlobal = hpl::GetAttributeBool(pElem, "IsGlobal", false);
		tString sContainer = hpl::GetAttributeString(pElem, "Container", "Default");

		if(sName.empty() || sFile.empty() || sClass.empty())
		{
			Warning("User module entry missing Name/ScriptFile/ScriptClass in '%s'\n", asFile.c_str());
			continue;
		}

		Log("  Creating user module '%s' (%s, id %d)\n", sName.c_str(), sClass.c_str(), lId);
		cLuxUserModule *pModule = hplNew(cLuxUserModule, (sName, lId));
		if(bGlobal) gpBase->AddGlobalModule(pModule);
		else		gpBase->AddModule(pModule, sContainer);

		// A failed load stays registered as an inert module so ids still resolve.
		pModule->Load(sFile, sClass);
	}

	pResources->DestroyXmlDocument(pRoot);
}
