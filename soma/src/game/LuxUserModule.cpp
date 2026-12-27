#include "LuxUserModule.h"
#include "LuxEntityComponent.h"
#include "system/Trace.h"

#include <tinyxml2.h>

#include <cstdlib>
#include <cstring>
#include <map>
#include <cmath>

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
		HPL_Error("Game", false, "Could not load user module '%s' (%s / %s)", GetName().c_str(), asScriptFile.c_str(), asScriptClass.c_str());
		return false;
	}
	return true;
}

const std::map<int, cLuxUserModule*>& cLuxUserModule::GetAll() { return gmapModulesById; }

asIScriptObject* cLuxUserModule::GetScriptInstance()
{
	return mScriptObject.GetObject();
}

//-----------------------------------------------------------------------

bool cLuxUserModule::IsGamePaused()
{
	return Interface<cLuxBase>::Get()->GetGamePaused() && GetName() != "MenuHandler";
}

void cLuxUserModule::OnStart()								{ mScriptObject.CallVoid("void OnStart()"); }
void cLuxUserModule::Reset()								{ TimerClearAll(); mScriptObject.CallVoid("void Reset()"); }
void cLuxUserModule::Update(float afTimeStep)				{ if(IsGamePaused()) return; UpdateTimers(afTimeStep); mScriptObject.CallFloat("void Update(float)", afTimeStep); }
void cLuxUserModule::PostUpdate(float afTimeStep)			{ if(IsGamePaused()) return; mScriptObject.CallFloat("void PostUpdate(float)", afTimeStep); }
// HPL3 VariableUpdate runs once per rendered frame, before the module draws.
void cLuxUserModule::OnDraw(float afFrameTime)
{
	if(IsGamePaused()==false) mScriptObject.CallFloat("void VariableUpdate(float)", afFrameTime);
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
// Releases still arrive: a key let go in the menu must not stay held.
void cLuxUserModule::OnAction(int alAction, bool abPressed)	{ if(abPressed && IsGamePaused()) return; mScriptObject.CallIntBool("void OnAction(int, bool)", alAction, abPressed); }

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
		HPL_Info("Game", "Skipping user modules (HPL_DIAGNOSTIC_SKIP_USER_MODULES)");
		return;
	}

	cResources *pResources = Interface<cEngine>::Get()->GetResources();
	if(pResources->GetFileSearcher()->GetFilePath(cString::GetFileName(asFile)).empty())
		return; // Amnesia data: no user modules

	tinyxml2::XMLElement *pRoot = pResources->LoadXmlDocument(asFile);
	if(pRoot==NULL)
	{
		HPL_Error("Game", false, "Could not load user module file '%s'", asFile.c_str());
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
			HPL_Warning("Game", false, "User module entry missing Name/ScriptFile/ScriptClass in '%s'", asFile.c_str());
			continue;
		}

		HPL_Info("Game", "  Creating user module '%s' (%s, id %d)", sName.c_str(), sClass.c_str(), lId);
		cLuxUserModule *pModule = hplNew(cLuxUserModule, (sName, lId));
		if(bGlobal) Interface<cLuxBase>::Get()->AddGlobalModule(pModule);
		else		Interface<cLuxBase>::Get()->AddModule(pModule, sContainer);

		// A failed load stays registered as an inert module so ids still resolve.
		pModule->Load(sFile, sClass);
	}

	pResources->DestroyXmlDocument(pRoot);
}

void cLuxUserModule::RecreateAllScripts(bool abKeepMenu)
{
	auto keep = [&](cLuxUserModule *apModule) { return abKeepMenu && apModule->GetName() == "MenuHandler"; };
	for(const auto& it : gmapModulesById)
	{
		cLuxUserModule *pModule = it.second;
		if(pModule->mScriptObject.IsLoaded()==false || keep(pModule)) continue;

		pModule->TimerClearAll();
		if(pModule->mScriptObject.Recreate("cLuxUserModule", pModule)==false)
			HPL_Error("Game", false, "Could not recreate user module '%s'", pModule->GetName().c_str());
	}

	// Some modules keep settings (hints, field of view) in their members.
	if(Interface<cLuxBase>::Get()->mpUserConfig)
		for(const auto& it : gmapModulesById)
			if(keep(it.second)==false) it.second->LoadUserConfig();
}

void cLuxUserModule::TimerAdd(const tString& asId, bool abNumeric, uint64_t alId, float afTime, const tString& asFunc, bool abCreateIfExist, bool abRepeat)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	if(it != m_mapTimers.end() && abCreateIfExist==false) return;
	cTimer& timer = m_mapTimers[asId];
	timer.mfTime = afTime;
	timer.mfLength = afTime;
	timer.msId = asId;
	timer.msFunc = asFunc;
	timer.mbRepeat = abRepeat;
	timer.mbPaused = false;
	timer.mbNumeric = abNumeric;
	timer.mlId = alId;
}

void cLuxUserModule::TimerRemove(const tString& asId)	{ m_mapTimers.erase(asId); }
bool cLuxUserModule::TimerExists(const tString& asId)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	if(it == m_mapTimers.end()) return false;
	// Plain timers are kept after they expire (for TimeHasPassed / GetValue),
	// but scripts see them as gone, as in retail.
	return it->second.mbPaused || it->second.mfTime > 0;
}

float cLuxUserModule::TimerGetTimeLeft(const tString& asId)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	return it != m_mapTimers.end() ? cMath::Max(it->second.mfTime, 0.0f) : 0.0f;
}

void cLuxUserModule::TimerSetPaused(const tString& asId, bool abX)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	if(it != m_mapTimers.end()) it->second.mbPaused = abX;
}

bool cLuxUserModule::TimerTimeHasPassed(const tString& asId, bool abNumeric, uint64_t alId, float afLength)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	if(it != m_mapTimers.end() && it->second.mfTime > 0) return false;
	TimerAdd(asId, abNumeric, alId, afLength, "", true, false);
	return true;
}

float cLuxUserModule::TimerGetValue(const tString& asId, float afMin, float afMax, hpl::eEasing aEasing, bool abAbsValue)
{
 auto it = m_mapTimers.find(asId);
 float remaining = it == m_mapTimers.end() ? 0.0f : it->second.mfTime / cMath::Max(it->second.mfLength, 0.00001f);
 float value = cMath::Easing(aEasing, 1.0f - remaining, afMin, afMax);
 return abAbsValue ? std::fabs(value) : value;
}

void cLuxUserModule::UpdateTimers(float afTimeStep)
{
	if(m_mapTimers.empty()) return;

	std::vector<cTimer> vFired;
	for(std::map<tString, cTimer>::iterator it = m_mapTimers.begin(); it != m_mapTimers.end(); )
	{
		cTimer& timer = it->second;
		if(timer.mbPaused || timer.mfTime <= 0){ ++it; continue; }
		timer.mfTime -= afTimeStep;
		if(timer.mfTime > 0){ ++it; continue; }

		if(timer.msFunc != "") vFired.push_back(timer);
		if(timer.mbRepeat)
		{
			// Keep the phase after a long frame without dispatching a burst.
			const float period = cMath::Max(timer.mfLength, 0.001f);
			timer.mfTime = period - std::fmod(-timer.mfTime, period);
			++it;
		}
		else if(timer.msFunc != "")
		{
			// Callback timers end; plain ones stay (expired) for TimeHasPassed / GetValue.
			m_mapTimers.erase(it++);
		}
		else ++it;
	}

	// Callbacks after the walk: they may add or remove timers.
	for(size_t i=0; i<vFired.size(); ++i)
	{
		const cTimer& timer = vFired[i];
		mScriptObject.CallTimer(timer.msFunc, timer.msId, timer.mbNumeric ? timer.mlId : LuxTimerId(timer.msId));
	}
}


tString cLuxUserModule::NumericTimerId(uint64_t alId)
{ return "#" + std::to_string(alId); }
