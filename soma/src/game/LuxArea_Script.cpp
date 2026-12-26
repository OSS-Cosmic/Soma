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

#include "LuxArea_Script.h"
#include "LuxReverbPresets.h"
#include "LuxEntityScript.h"
#include "LuxMap.h"

//////////////////////////////////////////////////////////////////////////
// LOADER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxAreaLoader_Script::cLuxAreaLoader_Script(const tString& asName) : iLuxAreaLoader(asName)
{

}

cLuxAreaLoader_Script::~cLuxAreaLoader_Script()
{

}

//-----------------------------------------------------------------------

iLuxArea *cLuxAreaLoader_Script::CreateArea(const tString& asName, int alID, cLuxMap *apMap)
{
	cLuxArea_Script *pArea = hplNew(cLuxArea_Script, (asName, alID, apMap));
	return pArea;
}

//-----------------------------------------------------------------------

void cLuxAreaLoader_Script::LoadVariables(iLuxArea *apArea, cWorld *apWorld)
{
	cLuxArea_Script *pScriptArea = static_cast<cLuxArea_Script*>(apArea);

	apArea->SetPlayerLookAtCallback(	GetVarString("PlayerLookAtCallback",""),
										GetVarBool("PlayerLookAtCallbackAutoRemove",false) );
	apArea->SetPlayerLookAtChecks(	GetVarBool("PlayerLookAtCheckCenterOfScreen", true),
									GetVarBool("PlayerLookAtCheckRayIntersection", true),
									GetVarFloat("PlayerLookAtMaxDistance", -1),
									GetVarFloat("PlayerLookAtCallbackDelay", 0) );

	apArea->SetPlayerInteractCallback(	GetVarString("PlayerInteractCallback",""),
										GetVarBool("PlayerInteractCallbackAutoRemove",false) );


	pScriptArea->mbItemInteraction = GetVarBool("ItemInteraction", false);

	float fMaxFocusDistance = GetVarFloat("MaxFocusDistance", -1);
	if(fMaxFocusDistance >=0)
		pScriptArea->mfMaxFocusDistance = fMaxFocusDistance;
}

void cLuxAreaLoader_Script::SetupArea(iLuxArea *apArea, cWorld *apWorld)
{

}

//-----------------------------------------------------------------------

void cLuxAreaLoader_Soundscape::SetupArea(iLuxArea *area, cWorld *)
{
	cLuxSoundscapeRoom room;
	room.id = area->GetID();
	room.layer.mlPriority = GetVarInt("Prio", 0);
	room.layer.mlLevel = atoi(GetVarString("Level", "2: Room").c_str()); // "0: Global" to "3: SubRoom"
	room.layer.mfParentVolumeMul = GetVarFloat("BG_ParentVolMul", 1);
	room.background = GetVarString("BG_Sound", "");
	room.volume = GetVarFloat("BG_Volume", 1);
	room.fadeIn = GetVarFloat("BG_FadeInTime", 0);
	room.transitionSpeed = GetVarFloat("BG_FadeTransitionSpeed", 1);
	room.spotIn = GetVarFloat("SoundEnt_FadeInTime", 0);
	room.spotOut = GetVarFloat("SoundEnt_FadeOutTime", 0);
	room.prefix = GetVarString("SoundPrefix", "");
	if(room.prefix == "[None]") room.prefix = "";
	room.prefixPriority = GetVarInt("SoundPrefixPrio", 0);
	if(GetVarBool("UseReverb", false))
	{
		const tString sType = cString::ToLowerCase(GetVarString("ReverbType", "Off"));
		room.reverb = 0;
		for(int i=0; i<glLuxReverbPresetNum; ++i)
			if(cString::ToLowerCase(gvLuxReverbPresets[i].msName) == sType) room.reverb = i;
		room.reverbAmount = GetVarFloat("ReverbAmount", 1);
		room.reverbFade = GetVarFloat("ReverbFadeTime", 1);
		room.reverbPriority = GetVarInt("ReverbPrio", 0);
	}
	tString separators = ", \t";
	cString::GetStringVec(GetVarString("SoundEnt_InNames", ""), room.inside, &separators);
	cString::GetStringVec(GetVarString("SoundEnt_OutNames", ""), room.outside, &separators);
	area->GetMap()->AddSoundscape(room);
}

cLuxAreaLoader_SomaScript::cLuxAreaLoader_SomaScript(const tString& asName, const tString& asScriptFile, const tString& asScriptClass)
	: cLuxAreaLoader_Script(asName), msScriptFile(asScriptFile), msScriptClass(asScriptClass)
{
}

void cLuxAreaLoader_SomaScript::SetupArea(iLuxArea *apArea, cWorld *apWorld)
{
	cLuxAreaLoader_Script::SetupArea(apArea, apWorld);

	tString sFile = GetVarString("CustomScriptFile", "");
	tString sClass = GetVarString("CustomScriptClass", "");
	if(sFile == "" || sClass == ""){ sFile = msScriptFile; sClass = msScriptClass; }
	if(sFile == "" || sClass == "") return;

	cLuxEntityScript *pScript = hplNew(cLuxEntityScript, (apArea));
	apArea->SetScriptComponent(pScript);
	if(pScript->Load(sFile, sClass, "cLuxArea")==false)
		apArea->SetScriptComponent(NULL);
}

void cLuxAreaLoader_SomaScript::Load(const tString &asName, int alID, bool abActive, const cVector3f &avSize, const cMatrixf &a_mtxTransform,cWorld *apWorld)
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpCurrentMapLoading;
	if(pMap) pMap->ResetLatestEntity();

	iLuxAreaLoader::Load(asName, alID, abActive, avSize, a_mtxTransform, apWorld);

	// Script setup once the area is in the map: vars are this loader's (area user variables).
	iLuxEntity *pEntity = pMap ? pMap->GetLatestEntity() : NULL;
	if(pEntity && pEntity->GetScriptComponent())
		pEntity->GetScriptComponent()->SetupAfterLoad(apWorld, this, NULL, false);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxArea_Script::cLuxArea_Script(const tString &asName, int alID, cLuxMap *apMap)  : iLuxArea(asName,alID,apMap, eLuxAreaType_Script)
{
	mfMaxFocusDistance = Interface<cLuxBase>::Get()->mpGameCfg->GetFloat("Player_Interaction","ScriptArea_MaxFocusDist", 2.0f);
}

//-----------------------------------------------------------------------

cLuxArea_Script::~cLuxArea_Script()
{
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

bool cLuxArea_Script::CanInteract(iPhysicsBody *apBody)
{
	bool bDefault = mbItemInteraction || msInteractCallback!="";
	if(mpScriptComponent) return mpScriptComponent->CanInteract(0, apBody, bDefault);
	return bDefault;
}

//-----------------------------------------------------------------------

bool cLuxArea_Script::OnInteract(iPhysicsBody *apBody, const cVector3f &avPos)
{
	bool bDefault = msInteractCallback!="";
	if(mpScriptComponent) return mpScriptComponent->OnInteract(0, apBody, avPos, "", bDefault);
	return bDefault;
}

//-----------------------------------------------------------------------

eLuxFocusCrosshair cLuxArea_Script::GetFocusCrosshair(iPhysicsBody *apBody, const cVector3f &avPos)
{
	if(msInteractCallback!="")
	{
		return mCustomFocusCrossHair==eLuxFocusCrosshair_Default ? eLuxFocusCrosshair_Grab : mCustomFocusCrossHair;
	}
	else
	{
		return eLuxFocusCrosshair_Default;
	}
}

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------


//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SAVE DATA STUFF
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

kBeginSerialize(cLuxArea_Script_SaveData, iLuxArea_SaveData)
kSerializeVar(mbItemInteraction,eSerializeType_Bool)
kEndSerialize()

//-----------------------------------------------------------------------

iLuxArea* cLuxArea_Script_SaveData::CreateArea(cLuxMap *apMap)
{
	return hplNew(cLuxArea_Script, (msName, mlID, apMap));
}

//-----------------------------------------------------------------------

iLuxEntity_SaveData* cLuxArea_Script::CreateSaveData()
{
	return hplNew(cLuxArea_Script_SaveData, ());
}

//-----------------------------------------------------------------------

void cLuxArea_Script::SaveToSaveData(iLuxEntity_SaveData* apSaveData)
{
	super_class::SaveToSaveData(apSaveData);
	cLuxArea_Script_SaveData *pData = static_cast<cLuxArea_Script_SaveData*>(apSaveData);

	kCopyToVar(pData, mbItemInteraction);
}

//-----------------------------------------------------------------------

void cLuxArea_Script::LoadFromSaveData(iLuxEntity_SaveData* apSaveData)
{
	super_class::LoadFromSaveData(apSaveData);
	cLuxArea_Script_SaveData *pData = static_cast<cLuxArea_Script_SaveData*>(apSaveData);

	kCopyFromVar(pData, mbItemInteraction);
}

//-----------------------------------------------------------------------

void cLuxArea_Script::SetupSaveData(iLuxEntity_SaveData *apSaveData)
{
	super_class::SetupSaveData(apSaveData);

}

//-----------------------------------------------------------------------

