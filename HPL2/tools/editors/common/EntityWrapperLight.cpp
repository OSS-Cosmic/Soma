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
#include "resources/EngineFileLoading.h"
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

	cLightElementAttributes(apElement).WarnAboutUnusedOverrides(GetString(eObjStr_Name));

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

	return bRet;
}

//------------------------------------------------------------------------------

bool iEntityWrapperDataLight::SaveSpecific(tinyxml2::XMLElement* apElement)
{
	bool bRet = iEntityWrapperData::SaveSpecific(apElement);

	iEntityWrapperTypeLight* pType = static_cast<iEntityWrapperTypeLight*>(mpType);

	if(pType->IsRayTracedOnly()==false && GetFloat(eLightFloat_SourceRadius)<=0.0f)
		apElement->DeleteAttribute(hpl::kLightSourceRadiusAttribute);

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

float iEntityWrapperLight::GetEffectiveIntensity()
{
	return IsRayTracedOnly() ? mfIntensity : hpl::RetailLightIntensity(mfRadius, mfBrightness);
}

float iEntityWrapperLight::GetEffectiveReach()
{
	return mfRadius;
}

float iEntityWrapperLight::GetEmitterRadius()
{
	// Mirrors EmitterSourceRadius (World.cpp) with kLightMinSourceRadius 0.01,
	// kPointLightDefaultSourceRadiusFrac 0.05, kLightMaxDefaultSourceRadius 0.25.
	// A box emitter's size is its SourceSize: report its half diagonal.
	iLight* pLight = mpEngineEntity ? static_cast<iLight*>(mpEngineEntity->GetEntity()) : NULL;
	if(pLight && pLight->GetLightType()==eLightType_Point && static_cast<cLightPoint*>(pLight)->IsBox())
		return (static_cast<cLightPoint*>(pLight)->GetSourceBox()*0.5f).Length();
	if(mfSourceRadius > 0.0f) return std::max(mfSourceRadius, 0.01f);
	return std::clamp(0.05f * GetEffectiveReach(), 0.01f, 0.25f);
}

float iEntityWrapperLight::GetFlickerOffValue()
{
	return IsRayTracedOnly() ? mfFlickerOffIntensity : hpl::RetailLightIntensity(mfFlickerOffRadius, mfBrightness);
}

//------------------------------------------------------------------------------

bool iEntityWrapperLight::GetProperty(int alPropID, cColor& aX)
{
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

cColor iEntityWrapperLight::GetIconTint()
{
	return cColor(1.0f, 0.75f, 0.4f, 1.0f);
}

//------------------------------------------------------------------------------

// Sets the engine light's values as the game loader does (EngineFileLoading).
void iEntityWrapperLight::ApplyLightValues()
{
	iLight* pLight = (iLight*)mpEngineEntity->GetEntity();

	pLight->SetDiffuseColor(mcolDiffuseColor);
	pLight->SetDefaultDiffuseColor(mcolDiffuseColor);
	pLight->SetCastShadows(mbCastShadows);
	pLight->SetSourceRadius(std::max(mfSourceRadius, 0.0f));
	pLight->SetFalloffPow(mfFalloffPow);
	if(IsRayTracedOnly())
	{
		// A directional light reaches everywhere; its radius means nothing.
		pLight->SetRadius(GetLightType()==eEditorEntityLightType_Directional ? hpl::cLightDirectional::GetReach() : mfRadius);
		pLight->SetIntensity(mfIntensity);
	}
	else
		pLight->SetRetailPhotometry(mfRadius, mfBrightness);
	// The flicker returns to the values it captured, so it has to capture these.
	mbFlickerUpdated = true;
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

	ApplyLightValues();
	if(mlstConnectedBBs.empty()==false)
		GetEditorWorld()->SetBillboardLinksUpdated();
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

	/////////////////////////////////////////////
	// Reset the intensity and color to the authored ones; SetFlicker
	// captures them as the on state.
	ApplyLightValues();
	mbFlickerUpdated = false;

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
