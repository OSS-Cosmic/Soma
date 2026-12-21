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

#include "EntityWrapperLight.h"
#include "EntityWrapperLightBaked.h"

#include "scene/LightParameters.h"
#include "scene/LightDirectional.h"

#include "EditorWorld.h"
#include "EditorClipPlane.h"
#include "EditorHelper.h"
#include "EditorBaseClasses.h"

#include "EditorWindowViewport.h"

#include "EditorWindowEntityEditBoxLight.h"

#include "EntityWrapperBillboard.h"

#include <tinyxml2.h>

//------------------------------------------------------------------------------

bool iEntityWrapperTypeLight::mbLightsVisible = true; 
bool iEntityWrapperTypeLight::mbLightsActive = true; 

//------------------------------------------------------------------------------

// A light standing for others came or went: who lights the scene changes.
static void UpdateBakeSources(iEditorWorld* apWorld, iEntityWrapper* apSkip)
{
	tEntityWrapperMap& mapEntities = apWorld->GetEntities();
	for(tEntityWrapperMapIt it = mapEntities.begin(); it!=mapEntities.end(); ++it)
	{
		iEntityWrapper* pEnt = it->second;
		if(pEnt!=apSkip && pEnt->GetTypeID()==eEditorEntityType_Light && static_cast<iEntityWrapperLight*>(pEnt)->IsBakeSource())
			pEnt->UpdateEntity();
	}
}

//------------------------------------------------------------------------------

iIconEntityLight::iIconEntityLight(iEntityWrapper* apParent, const tString& asIconFile) : iIconEntity(apParent, "Light" + asIconFile)
{
}

iIconEntityLight::~iIconEntityLight()
{
	cWorld* pWorld = mpParent->GetEditorWorld()->GetWorld();
	if(mpEntity)
		pWorld->DestroyLight((iLight*)mpEntity);
}

//------------------------------------------------------------------------------

void iIconEntityLight::Update()
{
	iEditorWorld* pWorld = mpParent->GetEditorWorld();
	iLight* pLight = (iLight*)mpEntity;
	iEntityWrapperLight* pParent = (iEntityWrapperLight*)mpParent;
	// A light a glass bake replaced is dark while the baked one exists, as in the game.
	pLight->SetVisible(mpParent->IsVisible() && mpParent->IsActive() && mpParent->GetType()->IsActive() &&
					   pParent->GetGlassProxy()==NULL);
	
	pParent->UpdateFlickerParams();

	tObjectVariabilityFlag lFlags =0;
	if(pParent->GetShadowsAffectDynamic())	lFlags |= eObjectVariabilityFlag_Dynamic;
	if(pParent->GetShadowsAffectStatic())	lFlags |= eObjectVariabilityFlag_Static;
	pLight->SetShadowCastersAffected(lFlags);
}

//------------------------------------------------------------------------------

void iEntityWrapperTypeLight::SetVisible(bool abX)
{
	if(mbLightsVisible==abX)
		return; 

	mbLightsVisible = abX; 
	mpWorld->SetVisibilityUpdated(); 
}

//------------------------------------------------------------------------------

bool iEntityWrapperTypeLight::IsVisible()
{
	return mbLightsVisible && cEditorHelper::GetVisibilityTypeState(eEditorVisibilityType_Lights);
}

//------------------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// RAY-TRACED OVERRIDE REGISTRATION
//////////////////////////////////////////////////////////////////////////

//------------------------------------------------------------------------------

void iEntityWrapperTypeLight::AddReduxLink(eVariableType aType, int alBaseId, int alID, const tString& asName)
{
	cLightReduxLink link;
	link.mType = aType;
	link.mlBaseId = alBaseId;
	link.mlReduxId = alID + LightReduxPropIdOffset;
	link.mlSetId = mlNextReduxSetId++;
	link.msReduxName = tString(hpl::kLightOverrideAttributePrefix) + asName;
	mvReduxLinks.push_back(link);
}

//------------------------------------------------------------------------------

// Value first, flag second -- see the comment on these helpers in the header.
void iEntityWrapperTypeLight::AddLightFloat(int alID, const tString& asName, float afDefault)
{
	AddFloat(alID, asName, afDefault);
	if(SupportsReduxOverrides()==false) return;
	AddReduxLink(eVariableType_Float, alID, alID, asName);
	const cLightReduxLink& link = mvReduxLinks.back();
	AddFloat(link.mlReduxId, link.msReduxName, afDefault);
	AddBool(link.mlSetId, link.msReduxName + "_Set", false, ePropCopyStep_PostEnt, false);
}

void iEntityWrapperTypeLight::AddLightBool(int alID, const tString& asName, bool abDefault)
{
	AddBool(alID, asName, abDefault);
	if(SupportsReduxOverrides()==false) return;
	AddReduxLink(eVariableType_Bool, alID, alID, asName);
	const cLightReduxLink& link = mvReduxLinks.back();
	AddBool(link.mlReduxId, link.msReduxName, abDefault);
	AddBool(link.mlSetId, link.msReduxName + "_Set", false, ePropCopyStep_PostEnt, false);
}

void iEntityWrapperTypeLight::AddLightString(int alID, const tString& asName, const tString& asDefault)
{
	AddString(alID, asName, asDefault);
	if(SupportsReduxOverrides()==false) return;
	AddReduxLink(eVariableType_String, alID, alID, asName);
	const cLightReduxLink& link = mvReduxLinks.back();
	AddString(link.mlReduxId, link.msReduxName, asDefault);
	AddBool(link.mlSetId, link.msReduxName + "_Set", false, ePropCopyStep_PostEnt, false);
}

void iEntityWrapperTypeLight::AddLightColor(int alID, const tString& asName, const cColor& aDefault)
{
	AddColor(alID, asName, aDefault);
	if(SupportsReduxOverrides()==false) return;
	AddReduxLink(eVariableType_Color, alID, alID, asName);
	const cLightReduxLink& link = mvReduxLinks.back();
	AddColor(link.mlReduxId, link.msReduxName, aDefault);
	AddBool(link.mlSetId, link.msReduxName + "_Set", false, ePropCopyStep_PostEnt, false);
}

// Intensity, the reach, SourceRadius and FlickerOffIntensity exist only for the
// ray-traced backend, so they get no retail half to fall back on.
void iEntityWrapperTypeLight::AddReduxOnlyFloat(int alID, const tString& asName, float afDefault)
{
	AddReduxLink(eVariableType_Float, -1, alID, asName);
	const cLightReduxLink& link = mvReduxLinks.back();
	AddFloat(link.mlReduxId, link.msReduxName, afDefault);
	AddBool(link.mlSetId, link.msReduxName + "_Set", false, ePropCopyStep_PostEnt, false);
}

//------------------------------------------------------------------------------

const cLightReduxLink* iEntityWrapperTypeLight::GetReduxLinkByReduxId(eVariableType aType, int alID)
{
	for(size_t i=0; i<mvReduxLinks.size(); ++i)
		if(mvReduxLinks[i].mlReduxId==alID && mvReduxLinks[i].mType==aType)
			return &mvReduxLinks[i];
	return NULL;
}

int iEntityWrapperTypeLight::GetReduxSetId(eVariableType aType, int alBaseId)
{
	for(size_t i=0; i<mvReduxLinks.size(); ++i)
	{
		const cLightReduxLink& link = mvReduxLinks[i];
		if(link.mType!=aType) continue;
		const int lKey = link.mlBaseId>=0 ? link.mlBaseId : link.mlReduxId - LightReduxPropIdOffset;
		if(lKey==alBaseId) return link.mlSetId;
	}
	return -1;
}

//------------------------------------------------------------------------------

const cLightReduxLink* iEntityWrapperTypeLight::GetReduxLinkBySetId(int alID)
{
	for(size_t i=0; i<mvReduxLinks.size(); ++i)
		if(mvReduxLinks[i].mlSetId==alID)
			return &mvReduxLinks[i];
	return NULL;
}

//------------------------------------------------------------------------------

void iEntityWrapperTypeLight::SetActive(bool abX)
{
	if(mbLightsActive==abX)
		return; 

	mbLightsActive = abX; 
	mpWorld->SetVisibilityUpdated(); 
}

//------------------------------------------------------------------------------

iEntityWrapperDataLight::iEntityWrapperDataLight(iEntityWrapperType* apType) : iEntityWrapperData(apType)
{
}

//------------------------------------------------------------------------------


void iEntityWrapperDataLight::CopyFromEntity(iEntityWrapper* apEntity)
{
	iEntityWrapperData::CopyFromEntity(apEntity);
	iEntityWrapperLight* pLight = (iEntityWrapperLight*)apEntity;

	tEntityWrapperList lstBBs;
	std::vector<cEntityWrapperBillboard*>& lstConnectedBillboards = pLight->GetConnectedBillboards();
	lstBBs.insert(lstBBs.end(), lstConnectedBillboards.begin(), lstConnectedBillboards.end());

	cEditorHelper::GetIDsFromEntityList(lstBBs, mlstConnectedBBIds);

	mbHasEmissionBake = pLight->GetEmissionBake()!=NULL;
	if(mbHasEmissionBake)
		mEmissionBake = *pLight->GetEmissionBake();
}


//------------------------------------------------------------------------------

void iEntityWrapperDataLight::CopyToEntity(iEntityWrapper* apEntity, int alCopyFlags)
{
	iEntityWrapperData::CopyToEntity(apEntity,alCopyFlags);
	iEntityWrapperLight* pLight = (iEntityWrapperLight*)apEntity;

	if(alCopyFlags==ePropCopyStep_PreEnt)
		pLight->LoadEmissionBake(mbHasEmissionBake ? &mEmissionBake : NULL);

	if(alCopyFlags==ePropCopyStep_PostDeployAll)
	{
		tIntListIt it = mlstConnectedBBIds.begin();
		for(;it!=mlstConnectedBBIds.end();++it)
		{
			int lID = *it;
			pLight->AddConnectedBillboard((cEntityWrapperBillboard*)mpType->GetWorld()->GetEntity(lID));
		}
	}
}

//------------------------------------------------------------------------------

bool iEntityWrapperDataLight::Load(tinyxml2::XMLElement* apElement)
{
	bool bRet = iEntityWrapperData::Load(apElement);

	mbHasEmissionBake = false;
	if(const tinyxml2::XMLElement* pBake = apElement->FirstChildElement("EmissionBake"))
	{
		std::string sError;
		mbHasEmissionBake = emission::LoadLightConfig(pBake, mEmissionBake, sError);
		if(mbHasEmissionBake==false)
			HPL_Error("Editor", false, "Light '%s': emission bake settings dropped, %s",
					  GetString(eObjStr_Name).c_str(), sError.c_str());
	}

	iEntityWrapperTypeLight* pType = static_cast<iEntityWrapperTypeLight*>(mpType);

	// Presence in the file IS the flag: a Re_ attribute that is not written is
	// not authored, and the light falls back to its promoted retail value.
	const tLightReduxLinkVec& vLinks = pType->GetReduxLinks();
	for(size_t i=0; i<vLinks.size(); ++i)
		SetBool(vLinks[i].mlSetId, apElement->Attribute(vLinks[i].msReduxName.c_str())!=NULL);

	// Older maps give one FlickerOnFadeLength / FlickerOffFadeLength; the game
	// loader uses it for both ends of the range when min/max are absent.
	const struct { const char* mpLegacy; const char* mpMin; const char* mpMax; int mlMin; int mlMax; } kFades[] = {
		{"FlickerOnFadeLength", "FlickerOnFadeMinLength", "FlickerOnFadeMaxLength",
		 eLightFloat_FlickerOnFadeMinLength, eLightFloat_FlickerOnFadeMaxLength},
		{"FlickerOffFadeLength", "FlickerOffFadeMinLength", "FlickerOffFadeMaxLength",
		 eLightFloat_FlickerOffFadeMinLength, eLightFloat_FlickerOffFadeMaxLength},
	};
	for(const auto& fade : kFades)
	{
		if(apElement->Attribute(fade.mpLegacy)==NULL) continue;
		const float fLegacy = apElement->FloatAttribute(fade.mpLegacy, 0.0f);
		if(apElement->Attribute(fade.mpMin)==NULL) SetFloat(fade.mlMin, fLegacy);
		if(apElement->Attribute(fade.mpMax)==NULL) SetFloat(fade.mlMax, fLegacy);
	}

	// Same rule as cEngineFileLoading::LoadLight: with no authored reach the
	// light reaches as far as its intensity and colour carry it. The area light
	// spells that reach "Radius", every other shape spells it "Re_Radius".
	if(pType->IsRayTracedOnly())
	{
		const bool bRadiusDerived = apElement->Attribute("Radius")==NULL;
		SetBool(eLightBool_RadiusDerived, bRadiusDerived);
		if(bRadiusDerived)
		{
			const cColor color = GetColor(eLightCol_Diffuse);
			SetFloat(eLightFloat_Radius, hpl::DeriveLightReach(GetFloat(eLightFloat_Intensity), color.r, color.g, color.b));
		}
	}
	else if(pType->SupportsReduxOverrides())
	{
		SetBool(eLightBool_RadiusDerived, apElement->Attribute("Re_Radius")==NULL);

		// The retail fields (Radius, Brightness, FalloffPow) are the light;
		// the engine promotes them for both renderers. Re_ values are direct
		// overrides, kept only when authored. Earlier editor builds seeded
		// every light with its promoted values: a set that still equals that
		// promotion carries no authoring, so it is dropped here and the light
		// follows its retail fields again.
		const auto Link = [&](int alBaseId) -> const cLightReduxLink*
		{
			for(size_t i=0; i<vLinks.size(); ++i)
				if(vLinks[i].mType==eVariableType_Float &&
				   vLinks[i].mlReduxId==alBaseId + LightReduxPropIdOffset) return &vLinks[i];
			return NULL;
		};
		const auto Matches = [&](const cLightReduxLink* apLink, float afPromoted)
		{
			if(apLink==NULL || GetBool(apLink->mlSetId)==false) return true;
			const float fValue = GetFloat(apLink->mlReduxId);
			return fabsf(fValue - afPromoted) <= 1e-4f * std::max(1.0f, fabsf(afPromoted));
		};
		const cLightReduxLink* pIntensity = Link(eLightFloat_Intensity);
		const cLightReduxLink* pOffIntensity = Link(eLightFloat_FlickerOffIntensity);
		const cLightReduxLink* pSourceRadius = Link(eLightFloat_SourceRadius);
		const cLightReduxLink* pReach = Link(eLightFloat_Radius);
		const float fBrightness = std::max(GetFloat(eLightFloat_Brightness), 0.0f);
		const bool bSeeded = pIntensity && GetBool(pIntensity->mlSetId) &&
							 (pReach==NULL || GetBool(pReach->mlSetId)==false) &&
							 Matches(pIntensity, GetFloat(eLightFloat_Radius) * fBrightness) &&
							 Matches(pOffIntensity, GetFloat(eLightFloat_FlickerOffRadius) * fBrightness) &&
							 // Unseeding must not change what the game loads: with
							 // Re_Intensity present the game gives an unauthored
							 // flicker-off intensity 0, not the promoted value.
							 ((pOffIntensity && GetBool(pOffIntensity->mlSetId)) ||
							  GetFloat(eLightFloat_FlickerOffRadius) * fBrightness == 0.0f) &&
							 Matches(pSourceRadius, 0.0f);
		if(bSeeded)
		{
			SetBool(pIntensity->mlSetId, false);
			if(pOffIntensity) SetBool(pOffIntensity->mlSetId, false);
			if(pSourceRadius) SetBool(pSourceRadius->mlSetId, false);
		}
	}

	return bRet;
}

//------------------------------------------------------------------------------

bool iEntityWrapperDataLight::SaveSpecific(tinyxml2::XMLElement* apElement)
{
	bool bRet = iEntityWrapperData::SaveSpecific(apElement);

	iEntityWrapperTypeLight* pType = static_cast<iEntityWrapperTypeLight*>(mpType);

	// Strip every override the light does not actually author, so a light that
	// was never given Redux values round-trips exactly as it came in.
	const tLightReduxLinkVec& vLinks = pType->GetReduxLinks();
	for(size_t i=0; i<vLinks.size(); ++i)
	{
		if(GetBool(vLinks[i].mlSetId)==false)
			apElement->DeleteAttribute(vLinks[i].msReduxName.c_str());
	}

	// A derived reach stays out of the file so it keeps following the intensity.
	if(GetBool(eLightBool_RadiusDerived))
		apElement->DeleteAttribute(pType->IsRayTracedOnly() ? "Radius" : "Re_Radius");

	const cVector3f& vExclude = GetVec3f(eLightVec3f_ShadowExcludeSize);
	if(vExclude.x<=0 || vExclude.y<=0 || vExclude.z<=0)
	{
		apElement->DeleteAttribute("ShadowExcludeCenter");
		apElement->DeleteAttribute("ShadowExcludeSize");
	}
	const cVector3f& vBulb = GetVec3f(eLightVec3f_GlassBulbSize);
	if(vBulb.x<=0 || vBulb.y<=0 || vBulb.z<=0)
	{
		apElement->DeleteAttribute("GlassBulbCenter");
		apElement->DeleteAttribute("GlassBulbSize");
	}

	if(GetString(eLightStr_GlassEmission).empty()) apElement->DeleteAttribute("GlassEmission");
	if(GetString(eLightStr_GlassLobe).empty()) apElement->DeleteAttribute("GlassLobe");
	if(GetString(eLightStr_GlassSource).empty()) apElement->DeleteAttribute("GlassSource");
	if(GetBool(eLightBool_BakeSource)==false) apElement->DeleteAttribute("BakeSource");

	if(apElement->IntAttribute("EmissivePatch",-1)<0)
	{
		apElement->DeleteAttribute("EmissivePatch");
		apElement->DeleteAttribute("FaceStrengthMap");
	}
	if(mbHasEmissionBake)
		emission::SaveLightConfig(apElement, mEmissionBake);

	return bRet;
}

//------------------------------------------------------------------------------
//------------------------------------------------------------------------------
//------------------------------------------------------------------------------
//------------------------------------------------------------------------------

////////////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
////////////////////////////////////////////////////////////////////////////////

//------------------------------------------------------------------------------

iEntityWrapperLight::iEntityWrapperLight(iEntityWrapperData* apData) : iEntityWrapper(apData)
{
	mfIntensity = 1.0f;
	mfRadius = 1.0f;
	mfSourceRadius = 0.0f;
	mbRadiusDerived = false;
	mfFlickerOffRadius = 0.0f;
	mfFlickerOffIntensity = 0.0f;
	mfBrightness = 1.0f;
	mfFalloffPow = 1.0f;
	mcolDiffuseColor = cColor(1);
}

//------------------------------------------------------------------------------

iEntityWrapperLight::~iEntityWrapperLight()
{
	if(GetEditorWorld()->IsClearingEntities()==false)
	{
		// Updating a billboard can disconnect it from this light.
		const auto billboards = std::move(mlstConnectedBBs);
		for (auto *pBB : billboards)
		{
			if(GetEditorWorld()->HasEntity(pBB))
			{
				pBB->SetConnectedLightName("");
				pBB->UpdateEntity();
			}
		}
		mlstConnectedBBs.clear();

		if(msGlassSource.empty()==false)
			UpdateBakeSources(GetEditorWorld(), this);
	}

}

void iEntityWrapperLight::OnAddToWorld()
{
	iEntityWrapper::OnAddToWorld();
	if(msGlassSource.empty()==false && GetEditorWorld()->IsClearingEntities()==false)
		UpdateBakeSources(GetEditorWorld(), this);
}

//------------------------------------------------------------------------------

////////////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
////////////////////////////////////////////////////////////////////////////////

//------------------------------------------------------------------------------

//------------------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// RAY-TRACED OVERRIDES
//////////////////////////////////////////////////////////////////////////

//------------------------------------------------------------------------------

bool iEntityWrapperLight::HasReduxOverride(eVariableType aType, int alBaseId)
{
	switch(aType)
	{
	case eVariableType_Float:	return mmapReduxFloat.find(alBaseId)!=mmapReduxFloat.end();
	case eVariableType_Bool:	return mmapReduxBool.find(alBaseId)!=mmapReduxBool.end();
	case eVariableType_String:	return mmapReduxStr.find(alBaseId)!=mmapReduxStr.end();
	case eVariableType_Color:	return mmapReduxCol.find(alBaseId)!=mmapReduxCol.end();
	default:					return false;
	}
}

void iEntityWrapperLight::ClearReduxOverride(eVariableType aType, int alBaseId)
{
	switch(aType)
	{
	case eVariableType_Float:	mmapReduxFloat.erase(alBaseId); break;
	case eVariableType_Bool:	mmapReduxBool.erase(alBaseId); break;
	case eVariableType_String:	mmapReduxStr.erase(alBaseId); break;
	case eVariableType_Color:	mmapReduxCol.erase(alBaseId); break;
	default: break;
	}
}

bool iEntityWrapperLight::HasAnyReduxOverride()
{
	return mmapReduxFloat.empty()==false || mmapReduxBool.empty()==false ||
		   mmapReduxStr.empty()==false || mmapReduxCol.empty()==false;
}

bool iEntityWrapperLight::UsesDirectPhotometry()
{
	// SourceRadius is the emitter size, not photometry (EngineFileLoading):
	// it never puts a light in Direct mode.
	const int vKeys[] = { eLightFloat_Intensity, eLightFloat_Radius,
						  eLightFloat_FlickerOffIntensity };
	for(int lKey : vKeys)
		if(mmapReduxFloat.find(lKey)!=mmapReduxFloat.end())
			return true;
	return false;
}

//------------------------------------------------------------------------------

// What the ray-traced backend uses when nothing is authored: the retail values,
// promoted exactly as PromoteLegacyLightParameters does.
float iEntityWrapperLight::GetEffectiveIntensity()
{
	if(IsRayTracedOnly()) return mfIntensity;
	return ResolvedPhotometry().mfIntensity;
}

// The game loader's rule (cEngineFileLoading::LoadLight): if ANY Re_ photometry
// value is authored, the light's photometry is resolved from the Re_ values
// alone, and the missing ones take the ray-traced defaults (intensity 1, no
// source radius, no flicker-off, reach derived from the intensity). Only a
// light with none authored has its retail Radius x Brightness promoted.
hpl::cRayTracedLightParameters iEntityWrapperLight::ResolvedPhotometry()
{
	std::map<int,float>::iterator itIntensity = mmapReduxFloat.find(eLightFloat_Intensity);
	std::map<int,float>::iterator itRadius = mmapReduxFloat.find(eLightFloat_Radius);
	std::map<int,float>::iterator itSource = mmapReduxFloat.find(eLightFloat_SourceRadius);
	std::map<int,float>::iterator itFlickerOff = mmapReduxFloat.find(eLightFloat_FlickerOffIntensity);
	const std::map<int,float>::iterator itEnd = mmapReduxFloat.end();

	if(UsesDirectPhotometry()==false)
	{
		hpl::cRayTracedLightParameters promoted = PromotedLegacy();
		if(itSource!=itEnd) promoted.mfSourceRadius = std::max(itSource->second, 0.0f);
		return promoted;
	}

	const cColor col = GetEffectiveDiffuseColor();
	hpl::cRayTracedLightInput input;
	input.mbHasIntensity = itIntensity!=itEnd;
	input.mfIntensity = input.mbHasIntensity ? itIntensity->second : 1.0f;
	input.mbHasRadius = itRadius!=itEnd;
	input.mfRadius = input.mbHasRadius ? itRadius->second : 0.0f;
	input.mbHasSourceRadius = itSource!=itEnd;
	input.mfSourceRadius = input.mbHasSourceRadius ? itSource->second : 0.0f;
	input.mbHasFlickerOffIntensity = itFlickerOff!=itEnd;
	input.mfFlickerOffIntensity = input.mbHasFlickerOffIntensity ? itFlickerOff->second : 0.0f;
	input.mfRed = col.r;
	input.mfGreen = col.g;
	input.mfBlue = col.b;
	return hpl::ResolveRayTracedLightParameters(input);
}

// The retail radius / Brightness promoted as the game loader does
// (EngineFileLoading: PromoteLegacyLightParameters): intensity = R * Brightness.
hpl::cRayTracedLightParameters iEntityWrapperLight::PromotedLegacy()
{
	hpl::cLegacyLightParameters legacy;
	legacy.mfRadius = mfRadius;
	legacy.mfFlickerOffRadius = mfFlickerOffRadius;
	legacy.mfBrightness = std::max(mfBrightness, 0.0f);
	const cColor col = GetEffectiveDiffuseColor();
	return hpl::PromoteLegacyLightParameters(legacy, col.r, col.g, col.b);
}

float iEntityWrapperLight::GetEffectiveReach()
{
	if(IsRayTracedOnly()) return mfRadius;
	// Authored Re_Radius verbatim, else derived from the resolved intensity.
	return ResolvedPhotometry().mfRadius;
}

float iEntityWrapperLight::GetEffectiveSourceRadius()
{
	if(IsRayTracedOnly()) return mfSourceRadius;
	return ResolvedPhotometry().mfSourceRadius;
}

float iEntityWrapperLight::GetEmitterRadius()
{
	// Mirrors EmitterSourceRadius (World.cpp) with kLightMinSourceRadius 0.01,
	// kPointLightDefaultSourceRadiusFrac 0.05, kLightMaxDefaultSourceRadius 0.25.
	// A box emitter's size is its SourceSize: report its half diagonal.
	iLight* pLight = mpEngineEntity ? static_cast<iLight*>(mpEngineEntity->GetEntity()) : NULL;
	if(pLight && pLight->GetLightType()==eLightType_Point && static_cast<cLightPoint*>(pLight)->IsBox())
		return (static_cast<cLightPoint*>(pLight)->GetSourceBox()*0.5f).Length();
	const float fAuthored = GetEffectiveSourceRadius();
	if(fAuthored > 0.0f) return std::max(fAuthored, 0.01f);
	return std::clamp(0.05f * GetEffectiveReach(), 0.01f, 0.25f);
}

float iEntityWrapperLight::GetEffectiveFlickerOffValue()
{
	if(IsRayTracedOnly()) return mfFlickerOffIntensity;
	return ResolvedPhotometry().mfFlickerOffIntensity;
}

cColor iEntityWrapperLight::GetEffectiveDiffuseColor()
{
	if(UsesRayTracedLightClass())
	{
		std::map<int,cColor>::iterator it = mmapReduxCol.find(eLightCol_Diffuse);
		if(it!=mmapReduxCol.end()) return it->second;
	}
	return mcolDiffuseColor;
}

//------------------------------------------------------------------------------

// The value an unauthored override shows: the retail half for a shared
// property, the promoted value for one the retail schema does not have.
float iEntityWrapperLight::GetInheritedReduxFloat(const cLightReduxLink& aLink)
{
	if(aLink.mlBaseId>=0)
	{
		float fValue = 0.0f;
		GetProperty(aLink.mlBaseId, fValue);
		return fValue;
	}

	switch(aLink.mlReduxId - LightReduxPropIdOffset)
	{
	case eLightFloat_Intensity:				return GetEffectiveIntensity();
	case eLightFloat_Radius:				return GetEffectiveReach();
	case eLightFloat_SourceRadius:			return GetEffectiveSourceRadius();
	case eLightFloat_FlickerOffIntensity:	return GetEffectiveFlickerOffValue();
	default:								return 0.0f;
	}
}

//------------------------------------------------------------------------------

// Every Get/SetProperty overload runs this first. An override id reads the
// authored value when there is one and the inherited value otherwise; a "_Set"
// flag id reads and writes whether the override is authored at all.
bool iEntityWrapperLight::GetReduxProperty(int alPropID, eVariableType aType, void* apOut)
{
	iEntityWrapperTypeLight* pType = static_cast<iEntityWrapperTypeLight*>(mpType);

	if(aType==eVariableType_Bool)
	{
		const cLightReduxLink* pFlag = pType->GetReduxLinkBySetId(alPropID);
		if(pFlag)
		{
			*static_cast<bool*>(apOut) = HasReduxOverride(pFlag->mType, pFlag->mlBaseId>=0
				? pFlag->mlBaseId : pFlag->mlReduxId - LightReduxPropIdOffset);
			return true;
		}
	}

	const cLightReduxLink* pLink = pType->GetReduxLinkByReduxId(aType, alPropID);
	if(pLink==NULL) return false;

	const int lKey = pLink->mlBaseId>=0 ? pLink->mlBaseId : pLink->mlReduxId - LightReduxPropIdOffset;
	switch(aType)
	{
	case eVariableType_Float:
		{
			std::map<int,float>::iterator it = mmapReduxFloat.find(lKey);
			*static_cast<float*>(apOut) = it!=mmapReduxFloat.end() ? it->second
																  : GetInheritedReduxFloat(*pLink);
			break;
		}
	case eVariableType_Bool:
		{
			std::map<int,bool>::iterator it = mmapReduxBool.find(lKey);
			if(it!=mmapReduxBool.end()) *static_cast<bool*>(apOut) = it->second;
			else GetProperty(pLink->mlBaseId, *static_cast<bool*>(apOut));
			break;
		}
	case eVariableType_String:
		{
			std::map<int,tString>::iterator it = mmapReduxStr.find(lKey);
			if(it!=mmapReduxStr.end()) *static_cast<tString*>(apOut) = it->second;
			else GetProperty(pLink->mlBaseId, *static_cast<tString*>(apOut));
			break;
		}
	case eVariableType_Color:
		{
			std::map<int,cColor>::iterator it = mmapReduxCol.find(lKey);
			if(it!=mmapReduxCol.end()) *static_cast<cColor*>(apOut) = it->second;
			else GetProperty(pLink->mlBaseId, *static_cast<cColor*>(apOut));
			break;
		}
	default:
		return false;
	}
	return true;
}

//------------------------------------------------------------------------------

bool iEntityWrapperLight::SetReduxProperty(int alPropID, eVariableType aType, const void* apValue)
{
	iEntityWrapperTypeLight* pType = static_cast<iEntityWrapperTypeLight*>(mpType);

	if(aType==eVariableType_Bool)
	{
		const cLightReduxLink* pFlag = pType->GetReduxLinkBySetId(alPropID);
		if(pFlag)
		{
			const int lKey = pFlag->mlBaseId>=0 ? pFlag->mlBaseId
												: pFlag->mlReduxId - LightReduxPropIdOffset;
			if(*static_cast<const bool*>(apValue))
			{
				// Seed a freshly enabled override with the value it inherits, so
				// turning it on changes nothing until something is edited.
				if(HasReduxOverride(pFlag->mType, lKey)==false)
				{
					switch(pFlag->mType)
					{
					case eVariableType_Float:	mmapReduxFloat[lKey] = GetInheritedReduxFloat(*pFlag); break;
					case eVariableType_Bool:	{ bool b=false; GetProperty(pFlag->mlBaseId,b); mmapReduxBool[lKey]=b; break; }
					case eVariableType_String:	{ tString v; GetProperty(pFlag->mlBaseId,v); mmapReduxStr[lKey]=v; break; }
					case eVariableType_Color:	{ cColor c; GetProperty(pFlag->mlBaseId,c); mmapReduxCol[lKey]=c; break; }
					default: break;
					}
				}
			}
			else
			{
				ClearReduxOverride(pFlag->mType, lKey);
			}
			ApplyLightValues();
			return true;
		}
	}

	const cLightReduxLink* pLink = pType->GetReduxLinkByReduxId(aType, alPropID);
	if(pLink==NULL) return false;

	const int lKey = pLink->mlBaseId>=0 ? pLink->mlBaseId : pLink->mlReduxId - LightReduxPropIdOffset;
	switch(aType)
	{
	case eVariableType_Float:
		mmapReduxFloat[lKey] = *static_cast<const float*>(apValue);
		// Authoring a reach stops it following the intensity, as in the loader.
		if(pLink->mlBaseId<0 && (pLink->mlReduxId - LightReduxPropIdOffset)==eLightFloat_Radius)
			mbRadiusDerived = false;
		break;
	case eVariableType_Bool:	mmapReduxBool[lKey] = *static_cast<const bool*>(apValue); break;
	case eVariableType_String:	mmapReduxStr[lKey] = *static_cast<const tString*>(apValue); break;
	case eVariableType_Color:	mmapReduxCol[lKey] = *static_cast<const cColor*>(apValue); break;
	default:					return false;
	}
	ApplyLightValues();
	return true;
}

//------------------------------------------------------------------------------

bool iEntityWrapperLight::GetProperty(int alPropID, cColor& aX)
{
	if(GetReduxProperty(alPropID, eVariableType_Color, &aX)) return true;

	if(iEntityWrapper::GetProperty(alPropID, aX))
		return true;

	switch(alPropID)
	{
	case eLightCol_Diffuse:
		aX = GetDiffuseColor();
		break;
	case eLightCol_FlickerOff:
		aX = GetFlickerOffColor();
		break;
	default:
		return false;
	}

	return true;
}

bool iEntityWrapperLight::GetProperty(int alPropID, float& afX)
{
	if(GetReduxProperty(alPropID, eVariableType_Float, &afX)) return true;

	if(iEntityWrapper::GetProperty(alPropID, afX))
		return true;

	switch(alPropID)
	{
	case eLightFloat_Intensity:
		afX = GetIntensity();
		break;
	case eLightFloat_Radius:
		afX = GetRadius();
		break;
	case eLightFloat_SourceRadius:
		afX = GetSourceRadius();
		break;
	case eLightFloat_GoboAnimFrameTime:
		afX = GetGoboAnimFrameTime();
		break;
	case eLightFloat_FlickerOnMinLength:
		afX = GetFlickerOnMinLength();
		break;
	case eLightFloat_FlickerOnMaxLength:
		afX = GetFlickerOnMaxLength();
		break;
	case eLightFloat_FlickerOffMinLength:
		afX = GetFlickerOffMinLength();
		break;
	case eLightFloat_FlickerOffMaxLength:
		afX = GetFlickerOffMaxLength();
		break;
	case eLightFloat_FlickerOffRadius:
		afX = GetFlickerOffRadius();
		break;
	case eLightFloat_Brightness:
		afX = GetBrightness();
		break;
	case eLightFloat_FalloffPow:
		afX = GetFalloffPow();
		break;
	case eLightFloat_FlickerOffIntensity:
		afX = GetFlickerOffIntensity();
		break;
	case eLightFloat_FlickerOnFadeMinLength:
		afX = GetFlickerOnFadeMinLength();
		break;
	case eLightFloat_FlickerOnFadeMaxLength:
		afX = GetFlickerOnFadeMaxLength();
		break;
	case eLightFloat_FlickerOffFadeMinLength:
		afX = GetFlickerOffFadeMinLength();
		break;
	case eLightFloat_FlickerOffFadeMaxLength:
		afX = GetFlickerOffFadeMaxLength();
		break;
	default:
		return false;
	}


	return true;
}

bool iEntityWrapperLight::GetProperty(int alPropID, int& alX)
{
	return iEntityWrapper::GetProperty(alPropID, alX);
}

bool iEntityWrapperLight::GetProperty(int alPropID, tString& asX)
{
	if(GetReduxProperty(alPropID, eVariableType_String, &asX)) return true;

	switch(alPropID)
	{
	case eLightStr_EmissionProfile:
		asX = msEmissionProfile;
		break;
	case eLightStr_GlassEmission:
		asX = msGlassEmission;
		break;
	case eLightStr_GlassLobe:
		asX = msGlassLobe;
		break;
	case eLightStr_GlassSource:
		asX = msGlassSource;
		break;
	case eLightStr_Gobo:
		asX = GetGoboFilename();
		break;
	case eLightStr_GoboAnimMode:
		asX = GetGoboAnimMode();
		break;
	case eLightStr_FalloffMap:
		asX = GetFalloffMap();
		break;
	case eLightStr_FlickerOnSound:
		asX = GetFlickerOnSound();
		break;
	case eLightStr_FlickerOffSound:
		asX = GetFlickerOffSound();
		break;
	case eLightStr_FlickerOnPS:
		asX = GetFlickerOnPS();
		break;
	case eLightStr_FlickerOffPS:
		asX = GetFlickerOffPS();
		break;
	case eLightStr_GoboType:
		asX = GetGoboType();
		break;
	default:
		return iEntityWrapper::GetProperty(alPropID, asX);
	}

	return true;
}

bool iEntityWrapperLight::GetProperty(int alPropID, cVector3f& avX)
{
	switch(alPropID)
	{
	case eLightVec3f_MaskCenter:
		avX = GetMaskCenter();
		break;
	case eLightVec3f_MaskSize:
		avX = GetMaskSize();
		break;
	case eLightVec3f_ShadowExcludeCenter:
		avX = mvShadowExcludeCenter;
		break;
	case eLightVec3f_ShadowExcludeSize:
		avX = mvShadowExcludeSize;
		break;
	case eLightVec3f_GlassBulbCenter:
		avX = mvGlassBulbCenter;
		break;
	case eLightVec3f_GlassBulbSize:
		avX = mvGlassBulbSize;
		break;
	default:
		return iEntityWrapper::GetProperty(alPropID, avX);
	}

	return true;
}

bool iEntityWrapperLight::SetProperty(int alPropID, const cVector3f& avX)
{
	switch(alPropID)
	{
	case eLightVec3f_MaskCenter:
		SetMaskCenter(avX);
		break;
	case eLightVec3f_MaskSize:
		SetMaskSize(avX);
		break;
	case eLightVec3f_ShadowExcludeCenter:
	case eLightVec3f_ShadowExcludeSize:
		(alPropID==eLightVec3f_ShadowExcludeCenter ? mvShadowExcludeCenter : mvShadowExcludeSize) = avX;
		static_cast<iLight*>(mpEngineEntity->GetEntity())->SetShadowExcludeBox(mvShadowExcludeCenter, mvShadowExcludeSize);
		break;
	case eLightVec3f_GlassBulbCenter:
	case eLightVec3f_GlassBulbSize:
		(alPropID==eLightVec3f_GlassBulbCenter ? mvGlassBulbCenter : mvGlassBulbSize) = avX;
		static_cast<iLight*>(mpEngineEntity->GetEntity())->SetGlassBulbBox(mvGlassBulbCenter, mvGlassBulbSize);
		break;
	default:
		return iEntityWrapper::SetProperty(alPropID, avX);
	}

	return true;
}

bool iEntityWrapperLight::GetProperty(int alPropID, bool& abX)
{
	if(GetReduxProperty(alPropID, eVariableType_Bool, &abX)) return true;

	switch(alPropID)
	{
	case eLightBool_FlickerActive:
		abX = GetFlickerActive();
		break;
	case eLightBool_FlickerFade:
		abX = GetFlickerFade();
		break;
	case eLightBool_CastShadows:
		abX = GetCastShadows();
		break;
	case eLightBool_ShadowsAffectStatic:
		abX = GetShadowsAffectStatic();
		break;
	case eLightBool_ShadowsAffectDynamic:
		abX = GetShadowsAffectDynamic();
		break;
	case eLightBool_RadiusDerived:
		abX = IsRadiusDerived();
		break;
	case eLightBool_BakeSource:
		abX = mbBakeSource;
		break;
	default:
		return iEntityWrapper::GetProperty(alPropID, abX);
	}

	return true;
}

bool iEntityWrapperLight::SetProperty(int alPropID, const cColor& aX)
{
	if(SetReduxProperty(alPropID, eVariableType_Color, &aX)) return true;

	switch(alPropID)
	{
	case eLightCol_Diffuse:
		SetDiffuseColor(aX);
		break;
	case eLightCol_FlickerOff:
		SetFlickerOffColor(aX);
		break;
	default:
		return iEntityWrapper::SetProperty(alPropID, aX);
	}

	return true;
}

bool iEntityWrapperLight::SetProperty(int alPropID, const float& afX)
{
	if(SetReduxProperty(alPropID, eVariableType_Float, &afX)) return true;

	switch(alPropID)
	{
	case eLightFloat_Intensity:
		SetIntensity(afX);
		break;
	case eLightFloat_Radius:
		SetRadius(afX);
		break;
	case eLightFloat_SourceRadius:
		SetSourceRadius(afX);
		break;
	case eLightFloat_GoboAnimFrameTime:
		SetGoboAnimFrameTime(afX);
		break;
	case eLightFloat_FlickerOnMinLength:
		SetFlickerOnMinLength(afX);
		break;
	case eLightFloat_FlickerOnMaxLength:
		SetFlickerOnMaxLength(afX);
		break;
	case eLightFloat_FlickerOffMinLength:
		SetFlickerOffMinLength(afX);
		break;
	case eLightFloat_FlickerOffMaxLength:
		SetFlickerOffMaxLength(afX);
		break;
	case eLightFloat_FlickerOffRadius:
		SetFlickerOffRadius(afX);
		break;
	case eLightFloat_Brightness:
		SetBrightness(afX);
		break;
	case eLightFloat_FalloffPow:
		SetFalloffPow(afX);
		break;
	case eLightFloat_FlickerOffIntensity:
		SetFlickerOffIntensity(afX);
		break;
	case eLightFloat_FlickerOnFadeMinLength:
		SetFlickerOnFadeMinLength(afX);
		break;
	case eLightFloat_FlickerOnFadeMaxLength:
		SetFlickerOnFadeMaxLength(afX);
		break;
	case eLightFloat_FlickerOffFadeMinLength:
		SetFlickerOffFadeMinLength(afX);
		break;
	case eLightFloat_FlickerOffFadeMaxLength:
		SetFlickerOffFadeMaxLength(afX);
		break;
	default:
		return iEntityWrapper::SetProperty(alPropID, afX);
	}

	return true;
}

bool iEntityWrapperLight::SetProperty(int alPropID, const int& aX)
{
	return iEntityWrapper::SetProperty(alPropID, aX);
}

bool iEntityWrapperLight::SetProperty(int alPropID, const tString& asX)
{
	if(SetReduxProperty(alPropID, eVariableType_String, &asX)) return true;

	switch(alPropID)
	{
	case eLightStr_EmissionProfile:
		msEmissionProfile = asX;
		static_cast<iLight*>(mpEngineEntity->GetEntity())->SetEmissionProfile(asX);
		break;
	case eLightStr_GlassEmission:
	case eLightStr_GlassLobe:
		(alPropID==eLightStr_GlassEmission ? msGlassEmission : msGlassLobe) = asX;
		static_cast<iLight*>(mpEngineEntity->GetEntity())->SetGlassEmission(msGlassEmission, msGlassLobe);
		break;
	case eLightStr_GlassSource:
	{
		msGlassSource = asX;
		UpdateBakeSources(GetEditorWorld(), this);
		break;
	}
	case eLightStr_Gobo:
		this->SetGobo(asX);
		break;
	case eLightStr_GoboAnimMode:
		SetGoboAnimMode(asX);
		break;
	case eLightStr_FalloffMap:
		SetFalloffMap(asX);
		break;
	case eLightStr_FlickerOnSound:
		SetFlickerOnSound(asX);
		break;
	case eLightStr_FlickerOffSound:
		SetFlickerOffSound(asX);
		break;
	case eLightStr_FlickerOnPS:
		SetFlickerOnPS(asX);
		break;
	case eLightStr_FlickerOffPS:
		SetFlickerOffPS(asX);
		break;
	case eLightStr_GoboType:
		SetGoboType(asX);
		break;
	default:
		return iEntityWrapper::SetProperty(alPropID, asX);
	}


	return true;
}

bool iEntityWrapperLight::SetProperty(int alPropID, const bool& abX)
{
	if(SetReduxProperty(alPropID, eVariableType_Bool, &abX)) return true;

	switch(alPropID)
	{
	case eLightBool_FlickerActive:
		SetFlickerActive(abX);
		break;
	case eLightBool_FlickerFade:
		SetFlickerFade(abX);
		break;
	case eLightBool_CastShadows:
		SetCastShadows(abX);
		break;
	case eLightBool_ShadowsAffectStatic:
		SetShadowsAffectStatic(abX);
		break;
	case eLightBool_ShadowsAffectDynamic:
		SetShadowsAffectDynamic(abX);
		break;
	case eLightBool_RadiusDerived:
		SetRadiusDerived(abX);
		break;
	case eLightBool_BakeSource:
		mbBakeSource = abX;
		mpEngineEntity->Update();
		break;
	default:
		return iEntityWrapper::SetProperty(alPropID, abX);
	}

	return true;
}

//------------------------------------------------------------------------------

iEntityWrapperLight* iEntityWrapperLight::GetGlassProxy()
{
	if(mbBakeSource==false)
		return NULL;
	tEntityWrapperMap& mapEntities = GetEditorWorld()->GetEntities();
	for(tEntityWrapperMapIt it = mapEntities.begin(); it!=mapEntities.end(); ++it)
	{
		iEntityWrapper* pEnt = it->second;
		if(pEnt==this || pEnt->GetTypeID()!=eEditorEntityType_Light)
			continue;
		iEntityWrapperLight* pLight = static_cast<iEntityWrapperLight*>(pEnt);
		if(pLight->GetGlassSource()==GetName() ||
		   (pLight->GetLightType()==eEditorEntityLightType_Baked &&
		    static_cast<cEntityWrapperLightBaked*>(pLight)->GetEmissivePatch()<0))
			return pLight;
	}
	return NULL;
}

void iEntityWrapperLight::LoadEmissionBake(const emission::LightConfig* apConfig)
{
	mbHasEmissionBake = apConfig!=NULL;
	mEmissionBake = apConfig ? *apConfig : emission::LightConfig();
}

void iEntityWrapperLight::SetEmissionBake(const emission::LightConfig* apConfig)
{
	LoadEmissionBake(apConfig);
	GetEditorWorld()->IncModifications();
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetCastShadows(bool abX)
{
	mbCastShadows = abX;

	((iLight*)mpEngineEntity->GetEntity())->SetCastShadows(abX);
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetShadowsAffectStatic(bool abX)
{
	mbShadowsAffectStatic = abX;
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetShadowsAffectDynamic(bool abX)
{
	mbShadowsAffectDynamic = abX;
}

//------------------------------------------------------------------------------

bool iEntityWrapperLight::UsesRayTracedLightClass()
{
	// One lighting model: every light but the (inert) box light uses the
	// version 2 values, whichever renderer previews them.
	return static_cast<iEntityWrapperTypeLight*>(mpType)->IsStandardOnly()==false;
}

//------------------------------------------------------------------------------

cColor iEntityWrapperLight::GetIconTint()
{
	// Cool once the light carries ray-traced overrides, warm while both backends
	// read the same authored values.
	cColor col = HasAnyReduxOverride() ? cColor(0.45f, 0.7f, 1.0f, 1.0f)
									   : cColor(1.0f, 0.75f, 0.4f, 1.0f);
	return col;
}

//------------------------------------------------------------------------------

// The engine light has one tuning: the authored Re_ photometry, or the retail
// radius promoted exactly as the loader promotes it. Every renderer tier
// previews the same values.
void iEntityWrapperLight::ApplyLightValues()
{
	iLight* pLight = (iLight*)mpEngineEntity->GetEntity();

	if(IsRayTracedOnly())
	{
		// The area light has no retail half: its plain values ARE the
		// ray-traced ones.
		if(mbRadiusDerived)
			mfRadius = hpl::DeriveLightReach(mfIntensity, mcolDiffuseColor.r, mcolDiffuseColor.g, mcolDiffuseColor.b);

		hpl::cLightTuningState rayTraced;
		rayTraced.mfIntensity = mfIntensity;
		rayTraced.mfOnValue = mfIntensity;
		rayTraced.mfReach = mfRadius;
		rayTraced.mfSourceRadius = mfSourceRadius;
		rayTraced.mbReachFollowsIntensity = mbRadiusDerived;
		// A directional light reaches everywhere; its radius means nothing.
		if(GetLightType()==eEditorEntityLightType_Directional)
		{
			rayTraced.mfReach = hpl::cLightDirectional::GetReach();
			rayTraced.mfSourceRadius = 0.0f;
			rayTraced.mbReachFollowsIntensity = false;
		}
		rayTraced.mfOffValue = mfFlickerOffIntensity;
		rayTraced.mDiffuseColor = mcolDiffuseColor;
		rayTraced.mDefaultDiffuseColor = mcolDiffuseColor;
		rayTraced.mbCastShadows = mbCastShadows;
		pLight->SetTuning(rayTraced);
		return;
	}


	hpl::cLightTuningState rayTraced;
	rayTraced.mfIntensity = GetEffectiveIntensity();
	rayTraced.mfOnValue = rayTraced.mfIntensity;
	rayTraced.mfReach = GetEffectiveReach();
	rayTraced.mfSourceRadius = GetEffectiveSourceRadius();
	rayTraced.mbReachFollowsIntensity =
		HasReduxOverride(eVariableType_Float, eLightFloat_Radius)==false;
	rayTraced.mfOffValue = GetEffectiveFlickerOffValue();
	rayTraced.mDiffuseColor = GetEffectiveDiffuseColor();
	rayTraced.mDefaultDiffuseColor = rayTraced.mDiffuseColor;
	rayTraced.mbCastShadows = mbCastShadows;
	pLight->SetTuning(rayTraced);
	// Retail model, set exactly as the game loader does (EngineFileLoading):
	// a reach that follows the intensity is intensity / Brightness (= Radius
	// for a promoted light), and FalloffPow shapes the attenuation.
	pLight->SetRetailBrightness(std::max(mfBrightness, 0.0f));
	pLight->SetFalloffPow(mfFalloffPow);
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetIntensity(float afIntensity)
{
	mfIntensity = afIntensity;

	ApplyLightValues();
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetRadius(float afRadius)
{
	mfRadius = afRadius;
	mbRadiusDerived = false;

	ApplyLightValues();
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetRadiusDerived(bool abX)
{
	mbRadiusDerived = abX && (IsRayTracedOnly() || SupportsReduxOverrides());

	ApplyLightValues();
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetSourceRadius(float afSourceRadius)
{
	mfSourceRadius = afSourceRadius;

	ApplyLightValues();
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetDiffuseColor(const cColor& aDiffuseColor)
{
	mcolDiffuseColor =  aDiffuseColor;

	((iLight*)mpEngineEntity->GetEntity())->SetDiffuseColor(mcolDiffuseColor);
	// A promoted legacy light's reach follows its colour.
	ApplyLightValues();
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetFlickerActive(bool abX)
{
	mbFlickerActive = abX;

	mbFlickerUpdated = true;
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetFlickerOnMinLength(float afX)
{
	mfFlickerOnMinLength = afX;
	if(mfFlickerOnMaxLength<afX)
		SetFlickerOnMaxLength(afX);

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOnMaxLength(float afX)
{
	mfFlickerOnMaxLength = afX;
	if(mfFlickerOnMinLength>afX)
		SetFlickerOnMinLength(afX);

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOffMinLength(float afX)
{
	mfFlickerOffMinLength = afX;
	if(mfFlickerOffMaxLength<afX)
		SetFlickerOffMaxLength(afX);

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOffMaxLength(float afX)
{
	mfFlickerOffMaxLength = afX;
	if(mfFlickerOffMinLength>afX)
		SetFlickerOffMinLength(afX);

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOffRadius(float afX)
{
	mfFlickerOffRadius = afX;

	mbFlickerUpdated = true;
	ApplyLightValues();
}

void iEntityWrapperLight::SetBrightness(float afX)
{
	mfBrightness = afX;

	mbFlickerUpdated = true;
	ApplyLightValues();
}

void iEntityWrapperLight::SetFalloffPow(float afX)
{
	mfFalloffPow = afX;

	ApplyLightValues();
}


void iEntityWrapperLight::SetFlickerOffIntensity(float afX)
{
	mfFlickerOffIntensity = afX;

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerFade(bool abX)
{
	mbFlickerFade = abX;

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOnFadeMinLength(float afX)
{
	mfFlickerOnFadeMinLength = afX;
	if(mfFlickerOnFadeMaxLength<afX)
		SetFlickerOnFadeMaxLength(afX);

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOnFadeMaxLength(float afX)
{
	mfFlickerOnFadeMaxLength = afX;
	if(mfFlickerOnFadeMinLength>afX)
		SetFlickerOnFadeMinLength(afX);

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOffFadeMinLength(float afX)
{
	mfFlickerOffFadeMinLength = afX;
	if(mfFlickerOffFadeMaxLength<afX)
		SetFlickerOffFadeMaxLength(afX);

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOffFadeMaxLength(float afX)
{
	mfFlickerOffFadeMaxLength = afX;
	if(mfFlickerOffFadeMinLength>afX)
		SetFlickerOffFadeMinLength(afX);

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOffColor(const cColor& aCol)
{
	mcolFlickerOffColor = aCol;

	mbFlickerUpdated = true;
}


void iEntityWrapperLight::SetFlickerOnSound(const tString& asStr)
{
	msFlickerOnSound = asStr;

	mbFlickerUpdated=true;
}

void iEntityWrapperLight::SetFlickerOnPS(const tString& asStr)
{
	msFlickerOnPS = asStr;

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOffSound(const tString& asStr)
{
	msFlickerOffSound = asStr;

	mbFlickerUpdated = true;
}

void iEntityWrapperLight::SetFlickerOffPS(const tString& asStr)
{
	msFlickerOffPS = asStr;

	mbFlickerUpdated = true;
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::UpdateFlickerParams()
{
	if(mbFlickerUpdated==false)
		return;

	mbFlickerUpdated = false;
	/////////////////////////////////////////////
	// Reset the animated value and color to the authored ones; SetFlicker
	// captures them as the on state.
	SetDiffuseColor(mcolDiffuseColor);

	iLight* pLight = (iLight*)mpEngineEntity->GetEntity();

    pLight->SetFlickerActive(mbFlickerActive);
	pLight->SetFlicker(mcolFlickerOffColor, GetFlickerOffValue(),
							mfFlickerOnMinLength, mfFlickerOnMaxLength, msFlickerOnSound, msFlickerOnPS,
							mfFlickerOffMinLength, mfFlickerOffMaxLength, msFlickerOffSound, msFlickerOffPS,
							mbFlickerFade, mfFlickerOnFadeMinLength, mfFlickerOnFadeMaxLength, mfFlickerOffFadeMinLength, mfFlickerOffFadeMaxLength);
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::AddConnectedBillboard(cEntityWrapperBillboard* apBB)
{
	if(apBB==NULL || apBB->GetEngineEntity()==NULL)return;

	auto it = std::find(mlstConnectedBBs.begin(), mlstConnectedBBs.end(), apBB);
	if(it!=mlstConnectedBBs.end()) return;

	// The connection is editor/serialization state only — the engine ignores it
	// (light-billboard color sync was a fake-bloom hack; real bloom replaced it).
	mlstConnectedBBs.push_back(apBB);
	apBB->SetConnectedLight(this);
}

void iEntityWrapperLight::RemoveConnectedBillboard(cEntityWrapperBillboard* apBB)
{
	if(apBB==NULL)return;

	std::erase(mlstConnectedBBs, apBB);
}

//------------------------------------------------------------------------------

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetFalloffMap(const tString& asFalloffMap)
{
	// The engine no longer consumes falloff maps (analytic falloff); load only
	// to validate the file and keep the attribute round-tripping in the .map.
	Image* pTex = NULL;

	cEditorHelper::LoadTextureResource(eEditorTextureResourceType_1D, asFalloffMap, &pTex);
	if(pTex)
	{
		msFalloffMap = cString::To8Char(GetEditorWorld()->GetEditor()->GetPathRelToWD(asFalloffMap));
		GetEditorWorld()->GetEditor()->GetEngine()->GetResources()->GetTextureManager()->Destroy(pTex);
	}
	else
		msFalloffMap = "";
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetGobo(const tString& asGoboFilename)
{
	Image* pTex = NULL;

	cEditorHelper::LoadTextureResource(eEditorTextureResourceType_2D, asGoboFilename, &pTex, msGoboAnimMode, mfGoboAnimFrameTime);
	if(pTex)
		msGoboFilename = asGoboFilename;
	else
		msGoboFilename = "";

	((iLight*)mpEngineEntity->GetEntity())->SetGoboTexture(pTex);	
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetGoboType(const tString& asX)
{
	msGoboType = asX.empty() ? tString("Diffuse") : asX;

	// Same parse as the game loader: a Specular light is skipped by the renderer.
	((iLight*)mpEngineEntity->GetEntity())->SetGoboType(hpl::ParseLightGoboType(msGoboType.c_str()));
}

//------------------------------------------------------------------------------

static void ApplyLightMask(iLight* apLight, const cVector3f& avCenter, const cVector3f& avSize)
{
	// The loader sets a mask only when LightMaskSize is present; a zero size
	// is what "absent" reads as here.
	if(avSize.x > 0.0f)
		apLight->SetMask(avCenter, avSize);
	else
		apLight->ClearMask();
}

void iEntityWrapperLight::SetMaskCenter(const cVector3f& avX)
{
	mvMaskCenter = avX;
	ApplyLightMask((iLight*)mpEngineEntity->GetEntity(), mvMaskCenter, mvMaskSize);
}

void iEntityWrapperLight::SetMaskSize(const cVector3f& avX)
{
	mvMaskSize = avX;
	ApplyLightMask((iLight*)mpEngineEntity->GetEntity(), mvMaskCenter, mvMaskSize);
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetGoboAnimMode(const tString& asX)
{
	msGoboAnimMode = asX;

	SetGobo(msGoboFilename);
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::SetGoboAnimFrameTime(float afX)
{
	mfGoboAnimFrameTime = afX;

	SetGobo(msGoboFilename);
}

//------------------------------------------------------------------------------

bool iEntityWrapperLight::EntitySpecificCheckCulled(cEditorClipPlane* apPlane)
{
	cBoundingVolume* pBV = mpEngineEntity->GetRenderBV();

	return apPlane->PointIsOnCullingSide(pBV->GetMin()) && apPlane->PointIsOnCullingSide(pBV->GetMax());
}

//------------------------------------------------------------------------------

void iEntityWrapperLight::Draw(cEditorWindowViewport* apViewport, DebugDraw* apFunctions, iEditorEditMode* apEditMode, bool abIsSelected, const cColor& aHighlightCol, const cColor& aDisabledCol)
{
	iEntityWrapper::Draw(apViewport, apFunctions, apEditMode, abIsSelected, aHighlightCol);

	if(IsActive() && abIsSelected)
	{
		DrawLightTypeSpecific(apViewport, apFunctions, apEditMode, abIsSelected);
	}
}

//------------------------------------------------------------------------------

cEditorWindowEntityEditBox* iEntityWrapperLight::CreateEditBox(cEditorEditModeSelect* apEditMode)
{
	cEditorWindowEntityEditBox* pEditBox = hplNew(cEditorWindowEntityEditBoxLight,(apEditMode,this));

	return pEditBox;
}

//------------------------------------------------------------------------------

////////////////////////////////////////////////////////////////////////////////
// PROTECTED METHODS
////////////////////////////////////////////////////////////////////////////////

//------------------------------------------------------------------------------

void iEntityWrapperLight::OnSetActive(bool abX)
{
	mpEngineEntity->Update();
}
