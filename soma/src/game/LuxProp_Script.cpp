#include "LuxProp_Script.h"

#include "LuxEntityScript.h"
#include "LuxMap.h"

//////////////////////////////////////////////////////////////////////////
// LOADER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxPropLoader_Script::cLuxPropLoader_Script(const tString& asName, const tString& asScriptFile, const tString& asScriptClass,
											 const tString& asBaseType, bool abForceFullGameSave)
	: iLuxPropLoader(asName), msScriptFile(asScriptFile), msScriptClass(asScriptClass), msBaseType(asBaseType)
{
	mbForceFullGameSave = abForceFullGameSave;
}

//-----------------------------------------------------------------------

iLuxProp *cLuxPropLoader_Script::CreateProp(const tString& asName, int alID, cLuxMap *apMap)
{
	return hplNew(cLuxProp_Script, (asName, alID, apMap));
}

//-----------------------------------------------------------------------

void cLuxPropLoader_Script::LoadVariables(iLuxProp *apProp, tinyxml2::XMLElement *apRootElem)
{
	// Script class: the .ent's CustomScriptFile / CustomScriptClass, else the type's.
	tString sFile = GetVarString("CustomScriptFile", "");
	tString sClass = GetVarString("CustomScriptClass", "");
	if(sFile == "" || sClass == ""){ sFile = msScriptFile; sClass = msScriptClass; }
	if(sFile == "" || sClass == "") return;

	cLuxEntityScript *pScript = hplNew(cLuxEntityScript, (apProp));
	apProp->SetScriptComponent(pScript);
	if(pScript->Load(sFile, sClass, msBaseType)==false)
		apProp->SetScriptComponent(NULL);
}

//-----------------------------------------------------------------------

void cLuxPropLoader_Script::LoadInstanceVariables(iLuxProp *apProp, cResourceVarsObject *apInstanceVars)
{
}

//-----------------------------------------------------------------------

void cLuxPropLoader_Script::AfterLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars)
{
	cLuxMap *pMap = gpBase->mpCurrentMapLoading;
	if(pMap) pMap->ResetLatestEntity();

	iLuxPropLoader::AfterLoad(apRootElem, a_mtxTransform, apWorld, apInstanceVars);

	// Script setup once the prop is in the map: entity vars are this loader's (.ent
	// UserDefinedVariables), instance vars the map's per-instance values.
	iLuxEntity *pEntity = pMap ? pMap->GetLatestEntity() : NULL;
	if(pEntity && pEntity->GetScriptComponent())
	{
		cResourceVarsObject emptyVars;
		pEntity->GetScriptComponent()->SetupAfterLoad(apWorld, this, apInstanceVars ? apInstanceVars : &emptyVars, true);
	}
}

//////////////////////////////////////////////////////////////////////////
// PROP
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxProp_Script::cLuxProp_Script(const tString &asName, int alID, cLuxMap *apMap) : iLuxProp(asName, alID, apMap, eLuxPropType_Script)
{
}

cLuxProp_Script::~cLuxProp_Script()
{
}

//-----------------------------------------------------------------------

bool cLuxProp_Script::CanInteract(iPhysicsBody *apBody)
{
	bool bDefault = msInteractCallback != "";
	return mpScriptComponent ? mpScriptComponent->CanInteract(0, apBody, bDefault) : bDefault;
}

bool cLuxProp_Script::OnInteract(iPhysicsBody *apBody, const cVector3f &avPos)
{
	bool bDefault = msInteractCallback != "";
	return mpScriptComponent ? mpScriptComponent->OnInteract(0, apBody, avPos, "", bDefault) : bDefault;
}

eLuxFocusCrosshair cLuxProp_Script::GetFocusCrosshair(iPhysicsBody *apBody, const cVector3f &avPos)
{
	return CanInteract(apBody) ? eLuxFocusCrosshair_Grab : eLuxFocusCrosshair_Default;
}

//-----------------------------------------------------------------------

void cLuxProp_Script::OnSetupAfterLoad(cWorld *apWorld) {}
void cLuxProp_Script::UpdatePropSpecific(float afTimeStep) {}
void cLuxProp_Script::OnConnectionStateChange(iLuxEntity *apEntity, int alState) {} // component gets it from iLuxEntity

void cLuxProp_Script::OnResetProperties()
{
	if(mpScriptComponent) mpScriptComponent->ResetProperties();
}

void cLuxProp_Script::BeforePropDestruction() {}

void cLuxProp_Script::OnHealthChange()
{
	if(mpScriptComponent) mpScriptComponent->GetObject()->CallVoid("void OnHealthChange()");
}

void cLuxProp_Script::OnStartMove()
{
	if(mpScriptComponent) mpScriptComponent->GetObject()->CallVoid("void OnStartMove()");
}

//////////////////////////////////////////////////////////////////////////
// SAVE DATA STUFF
//////////////////////////////////////////////////////////////////////////

kBeginSerialize(cLuxProp_Script_SaveData, iLuxProp_SaveData)
kEndSerialize()

iLuxEntity_SaveData* cLuxProp_Script::CreateSaveData()
{
	return hplNew(cLuxProp_Script_SaveData, ());
}

void cLuxProp_Script::SaveToSaveData(iLuxEntity_SaveData* apSaveData)	{ super_class::SaveToSaveData(apSaveData); }
void cLuxProp_Script::LoadFromSaveData(iLuxEntity_SaveData* apSaveData)	{ super_class::LoadFromSaveData(apSaveData); }
void cLuxProp_Script::SetupSaveData(iLuxEntity_SaveData *apSaveData)		{ super_class::SetupSaveData(apSaveData); }
