#include "LuxScriptEffect.h"
#include "system/Trace.h"

#include "resources/XmlHelper.h"
#include <tinyxml2.h>
#include <map>

namespace {
std::map<int, cLuxScriptEffect*> gmapEffectsById;
}

//-----------------------------------------------------------------------

cLuxScriptEffect::cLuxScriptEffect(const tString& asName, int alId) : iLuxUpdateable(asName)
{
	mBase.mlId = alId;
	mBase.mbActive = false;
	mBase.mpOwner = this;
}

cLuxScriptEffect::~cLuxScriptEffect()
{
	std::map<int, cLuxScriptEffect*>::iterator it = gmapEffectsById.find(mBase.mlId);
	if(it != gmapEffectsById.end() && it->second == this) gmapEffectsById.erase(it);
	mScriptObject.Unload();
}

bool cLuxScriptEffect::Load(const tString& asScriptFile, const tString& asScriptClass)
{
	gmapEffectsById[mBase.mlId] = this;
	if(mScriptObject.Load(GetName(), asScriptFile, asScriptClass, "cLuxEffect", &mBase)==false)
	{
		HPL_Error("Game", false, "Could not load effect '%s' (%s / %s)", GetName().c_str(), asScriptFile.c_str(), asScriptClass.c_str());
		return false;
	}
	return true;
}

//-----------------------------------------------------------------------

void cLuxScriptEffect::OnStart()							{ mScriptObject.CallVoid("void OnStart()"); }
void cLuxScriptEffect::Reset()								{ mScriptObject.CallVoid("void Reset()"); }
// Effects read their on/off options here (radial blur stays off until it has run).
void cLuxScriptEffect::LoadUserConfig()					{ mScriptObject.CallVoid("void LoadUserConfig()"); }
void cLuxScriptEffect::OnMapEnter(cLuxMap *apMap)			{ mScriptObject.CallObject("void OnMapEnter(cLuxMap@)", apMap); }
void cLuxScriptEffect::OnMapLeave(cLuxMap *apMap)			{ mScriptObject.CallObject("void OnMapLeave(cLuxMap@)", apMap); }

void cLuxScriptEffect::Update(float afTimeStep)
{
	if(mBase.mbActive) mScriptObject.CallFloat("void Update(float)", afTimeStep);
}

void cLuxScriptEffect::OnDraw(float afFrameTime)
{
	if(mBase.mbActive) mScriptObject.CallFloat("void OnDraw(float)", afFrameTime);
}

//-----------------------------------------------------------------------

const std::map<int, cLuxScriptEffect*>& cLuxScriptEffect::GetAll() { return gmapEffectsById; }

cLuxScriptEffect* cLuxScriptEffect::GetFromID(int alId)
{
	std::map<int, cLuxScriptEffect*>::iterator it = gmapEffectsById.find(alId);
	return it != gmapEffectsById.end() ? it->second : NULL;
}

void cLuxScriptEffect::CreateEffectsFromFile(const tString& asFile)
{
	cResources *pResources = Interface<cEngine>::Get()->GetResources();
	if(pResources->GetFileSearcher()->GetFilePath(cString::GetFileName(asFile)).empty())
		return; // Amnesia data: no script effects

	tinyxml2::XMLElement *pRoot = pResources->LoadXmlDocument(asFile);
	if(pRoot==NULL)
	{
		HPL_Error("Game", false, "Could not load effects file '%s'", asFile.c_str());
		return;
	}

	int lCount = 0;
	// Any child element: the Gamepad entry is written as <Gamepad .../>.
	for(tinyxml2::XMLElement *pElem = pRoot->FirstChildElement(); pElem; pElem = pElem->NextSiblingElement())
	{
		tString sName = hpl::GetAttributeString(pElem, "Name", "");
		tString sFile = hpl::GetAttributeString(pElem, "ScriptFile", "");
		tString sClass = hpl::GetAttributeString(pElem, "ScriptClass", "");
		int lId = hpl::GetAttributeInt(pElem, "ID", -1);
		if(sName.empty() || sFile.empty() || sClass.empty() || lId < 0) continue;

		cLuxScriptEffect *pEffect = hplNew(cLuxScriptEffect, ("Effect_" + sName, lId));
		Interface<cLuxBase>::Get()->AddGlobalModule(pEffect);
		if(pEffect->Load(sFile, sClass)) ++lCount;
	}

	pResources->DestroyXmlDocument(pRoot);
	HPL_Info("Game", "  Created %d script effects", lCount);
}
