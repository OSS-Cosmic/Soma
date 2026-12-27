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

#ifndef HPLEDITOR_ENTITY_WRAPPER_LIGHT_H
#define HPLEDITOR_ENTITY_WRAPPER_LIGHT_H

#include "EmissionProfileConfig.h"
#include "EntityWrapper.h"
#include "EngineEntity.h"
#include "scene/LightParameters.h"

namespace tinyxml2 { class XMLElement; }

class cEditorWindowViewport;

class cEntityWrapperBillboard;

//---------------------------------------------------------------------

class iIconEntityLight : public iIconEntity
{
public:
	iIconEntityLight(iEntityWrapper* apParent, const tString& asIconFile);
	~iIconEntityLight();

	void Update();
};

//---------------------------------------------------------------------

#define LightPropIdStart 60

//////////////////////////////////////////////
// General Light properties
enum eLightBool
{
	eLightBool_FlickerActive = LightPropIdStart,
	eLightBool_FlickerFade,
	eLightBool_CastShadows,
	eLightBool_ShadowsAffectStatic,
	eLightBool_ShadowsAffectDynamic,
	eLightBool_BakeSource,        // replaced by a glass bake: not loaded while the entity has a baked light

	eLightBool_LastEnum,
};

enum eLightCol
{
	eLightCol_Diffuse = LightPropIdStart,
	eLightCol_FlickerOff,

	eLightCol_LastEnum,
};

enum eLightFloat
{
	eLightFloat_Intensity = LightPropIdStart, // ray-traced lights only
	eLightFloat_Radius,                       // legacy radius, or the ray-traced reach
	eLightFloat_SourceRadius,

	eLightFloat_GoboAnimFrameTime,
	eLightFloat_FlickerOnMinLength,
	eLightFloat_FlickerOnMaxLength,
	eLightFloat_FlickerOffMinLength,
	eLightFloat_FlickerOffMaxLength,
	eLightFloat_FlickerOffRadius,             // legacy lights only
	eLightFloat_FlickerOnFadeMinLength,
	eLightFloat_FlickerOnFadeMaxLength,
	eLightFloat_FlickerOffFadeMinLength,
	eLightFloat_FlickerOffFadeMaxLength,
	eLightFloat_FlickerOffIntensity,          // ray-traced lights only
	eLightFloat_Brightness,                   // legacy lights only (retail Brightness)
	eLightFloat_FalloffPow,                   // legacy lights only (retail FalloffPow)

	eLightFloat_LastEnum,
};

enum eLightStr
{
	eLightStr_Gobo = LightPropIdStart,
	eLightStr_GoboAnimMode,
	eLightStr_FalloffMap,
	eLightStr_FlickerOnSound,
	eLightStr_FlickerOffSound,
	eLightStr_FlickerOnPS,
	eLightStr_FlickerOffPS,
	eLightStr_GoboType,            // HPL3 GoboType: Specular lights are skipped by the renderer

	eLightStr_EmissionProfile,
	// Glass emission bake (scripts/fixture_profiles.md), on the proxy light.
	eLightStr_GlassEmission,       // glow map
	eLightStr_GlassLobe,           // lobe map
	eLightStr_GlassSource,         // name of the bulb the maps were baked from
	eLightStr_LastEnum,
};

enum eLightVec3f
{
	// Retail light mask box (world AABB). HpmMapAdapter derives it from the
	// connected LightMaskBox on every HPM load, so it is read but never saved.
	// A directional light has no such box: its mask is authored and saved.
	eLightVec3f_MaskCenter = LightPropIdStart,
	eLightVec3f_MaskSize,
	eLightVec3f_ShadowExcludeCenter,
	eLightVec3f_ShadowExcludeSize,
	eLightVec3f_GlassBulbCenter,
	eLightVec3f_GlassBulbSize,

	eLightVec3f_LastEnum,
};

//---------------------------------------------------------------------

class iEntityWrapperDataLight : public iEntityWrapperData
{
public:
	iEntityWrapperDataLight(iEntityWrapperType* apType);

	void CopyFromEntity(iEntityWrapper* apEntity);
	void CopyToEntity(iEntityWrapper* apEntity, int alCopyFlags);

	bool Load(tinyxml2::XMLElement* apElement);
	bool SaveSpecific(tinyxml2::XMLElement* apElement);

	const tIntList& GetConnectedBBIDS();
protected:
	tIntList mlstConnectedBBIds;

	// The <EmissionBake> child element, see iEntityWrapperLight::GetEmissionBake.
	bool mbHasEmissionBake = false;
	emission::LightConfig mEmissionBake;

};

//---------------------------------------------------------------------

////////////////////////////////////////////////////////////////////////
// One light shape, one editor type. Lights author the retail attributes and the
// engine calculates intensity and reach from them; area and directional lights,
// which retail never had, author both directly (hpl::GetLightElementInfo).
class iEntityWrapperTypeLight : public iEntityWrapperType
{
	friend class iIconEntityLight;
public:
	iEntityWrapperTypeLight(const tString& asElementString, int alSubType) : iEntityWrapperType(eEditorEntityType_Light, _W("Light"), asElementString),
																								mlSubType(alSubType), mbRayTracedOnly(hpl::GetLightElementInfo(asElementString.c_str()).mbRayTracedOnly)
	{
		// No ray-traced twin: the ray-traced backend shadows every light anyway.
		AddBool(eLightBool_CastShadows, "CastShadows", false);
		AddBool(eLightBool_ShadowsAffectStatic, "ShadowsAffectStatic", true);
		AddBool(eLightBool_ShadowsAffectDynamic, "ShadowsAffectDynamic", true);

		if(mbRayTracedOnly)
		{
			// Plain names, because there is no legacy meaning to collide with.
			AddFloat(eLightFloat_Intensity, "Intensity", 1.0f);
			AddFloat(eLightFloat_Radius, "Radius", 1.0f);
			AddFloat(eLightFloat_SourceRadius, "SourceRadius", 0.0f);
		}
		else
		{
			AddFloat(eLightFloat_Radius, "Radius", 1.0f);
			// Left out of the file while 0 (the engine's default size).
			AddFloat(eLightFloat_SourceRadius, hpl::kLightSourceRadiusAttribute, 0.0f);
		}
		AddString(eLightStr_FalloffMap, "FalloffMap");
		AddString(eLightStr_Gobo, "Gobo");
		AddString(eLightStr_EmissionProfile, "EmissionProfile");
		// Left out of the file while empty, as the fixture box below.
		AddString(eLightStr_GlassEmission, "GlassEmission");
		AddString(eLightStr_GlassLobe, "GlassLobe");
		AddString(eLightStr_GlassSource, "GlassSource");
		AddBool(eLightBool_BakeSource, "BakeSource", false);
		AddString(eLightStr_GoboAnimMode, "GoboAnimMode", "None");
		AddFloat(eLightFloat_GoboAnimFrameTime, "GoboAnimFrameTime");
		AddColor(eLightCol_Diffuse, "DiffuseColor", cColor(1));

		AddBool(eLightBool_FlickerActive, "FlickerActive", false);
		AddFloat(eLightFloat_FlickerOnMinLength, "FlickerOnMinLength");
		AddFloat(eLightFloat_FlickerOnMaxLength, "FlickerOnMaxLength");
		AddString(eLightStr_FlickerOnPS, "FlickerOnPS");
		AddString(eLightStr_FlickerOnSound, "FlickerOnSound");

		AddFloat(eLightFloat_FlickerOffMinLength, "FlickerOffMinLength");
		AddFloat(eLightFloat_FlickerOffMaxLength, "FlickerOffMaxLength");
		AddString(eLightStr_FlickerOffPS, "FlickerOffPS");
		AddString(eLightStr_FlickerOffSound, "FlickerOffSound");
		AddColor(eLightCol_FlickerOff, "FlickerOffColor", cColor(0));
		if(mbRayTracedOnly)
		{
			AddFloat(eLightFloat_FlickerOffIntensity, "FlickerOffIntensity");
		}
		else
		{
			AddFloat(eLightFloat_FlickerOffRadius, "FlickerOffRadius");
			// Retail photometry the game applies (EngineFileLoading): intensity =
			// Radius * Brightness, attenuation exponent FalloffPow.
			AddFloat(eLightFloat_Brightness, "Brightness", 1.0f);
			AddFloat(eLightFloat_FalloffPow, "FalloffPow", 1.0f);
		}

		AddBool(eLightBool_FlickerFade, "FlickerFade", false);

		// Exactly as cEngineFileLoading::LoadLight reads them.
		AddString(eLightStr_GoboType, "GoboType", "Diffuse");
		AddVec3f(eLightVec3f_MaskCenter, "LightMaskCenter", 0, ePropCopyStep_PostEnt, alSubType==eEditorEntityLightType_Directional);
		AddVec3f(eLightVec3f_MaskSize, "LightMaskSize", 0, ePropCopyStep_PostEnt, alSubType==eEditorEntityLightType_Directional);
		// The fixture box an emission bake sets; left out of the file while empty.
		AddVec3f(eLightVec3f_ShadowExcludeCenter, "ShadowExcludeCenter", 0);
		AddVec3f(eLightVec3f_ShadowExcludeSize, "ShadowExcludeSize", 0);
		// Where the bulb of a glass emission bake sits, in this light's space.
		AddVec3f(eLightVec3f_GlassBulbCenter, "GlassBulbCenter", 0);
		AddVec3f(eLightVec3f_GlassBulbSize, "GlassBulbSize", 0);
		AddFloat(eLightFloat_FlickerOnFadeMinLength, "FlickerOnFadeMinLength");
		AddFloat(eLightFloat_FlickerOnFadeMaxLength, "FlickerOnFadeMaxLength");
		AddFloat(eLightFloat_FlickerOffFadeMinLength, "FlickerOffFadeMinLength");
		AddFloat(eLightFloat_FlickerOffFadeMaxLength, "FlickerOffFadeMaxLength");
	}

	int GetLightType() { return mlSubType; }
	// Authors Intensity and Radius directly (area and directional lights).
	bool IsRayTracedOnly() { return mbRayTracedOnly; }
	// Offered when placing lights: not what the engine never shades, nor what only a bake makes.
	bool IsCreatable() { return mlSubType!=eEditorEntityLightType_Box && mlSubType!=eEditorEntityLightType_Baked; }

	// Also honours the light visibility toggle.
	bool IsVisible();
	void SetVisible(bool abX);

	bool IsActive() { return mbLightsActive; }
	void SetActive(bool abX);


protected:
	int mlSubType;
	bool mbRayTracedOnly;

	static bool mbLightsVisible;
	static bool mbLightsActive;
};

//---------------------------------------------------------------------

class iEntityWrapperLight : public iEntityWrapper
{
public:
	iEntityWrapperLight(iEntityWrapperData* apData);
	virtual ~iEntityWrapperLight();

	bool GetProperty(int, int&);
	bool GetProperty(int, float&);
	bool GetProperty(int, bool&);
	bool GetProperty(int, tString&);
	bool GetProperty(int, cColor&);
	bool GetProperty(int, cVector3f&);

	bool SetProperty(int, const int&);
	bool SetProperty(int, const float&);
	bool SetProperty(int, const bool&);
	bool SetProperty(int, const tString&);
	bool SetProperty(int, const cColor&);
	bool SetProperty(int, const cVector3f&);

	int GetLightType() { return ((iEntityWrapperTypeLight*)mpType)->GetLightType(); }
	bool IsRayTracedOnly() { return ((iEntityWrapperTypeLight*)mpType)->IsRayTracedOnly(); }
	// What the game uses: Radius * Brightness and Radius (hpl::
	// RetailLightIntensity), or the values an area light authors directly.
	float GetEffectiveIntensity();
	float GetEffectiveReach();
	// The emitter sphere/capsule radius the renderer uploads: the authored
	// source radius, else the engine default (World.cpp EmitterSourceRadius).
	float GetEmitterRadius();

	cColor GetIconTint();

	bool EntitySpecificCheckCulled(cEditorClipPlane* apPlane);

	bool GetCastShadows() { return mbCastShadows; }
	void SetCastShadows(bool abX);

	bool GetShadowsAffectStatic() { return mbShadowsAffectStatic; }
	void SetShadowsAffectStatic(bool abX);

	bool GetShadowsAffectDynamic() { return mbShadowsAffectDynamic; }
	void SetShadowsAffectDynamic(bool abX);

	const tString& GetEmissionProfile() const { return msEmissionProfile; }
	const tString& GetGlassSource() const { return msGlassSource; }
	bool IsBakeSource() const { return mbBakeSource; }
	// A light that stands for this one after a glass bake, or NULL: any baked
	// light of the entity, or a box emitter proxy older bakes made of this bulb.
	iEntityWrapperLight* GetGlassProxy();
	// Lights with BakeSource go dark and come back with the baked lights.
	void OnAddToWorld();
	// Settings the emission profile is baked from, saved with the light as an
	// <EmissionBake> element. NULL when the light has none; pass NULL to drop them.
	const emission::LightConfig* GetEmissionBake() const { return mbHasEmissionBake ? &mEmissionBake : NULL; }
	void SetEmissionBake(const emission::LightConfig* apConfig);
	// The same without counting as an edit, for loading.
	void LoadEmissionBake(const emission::LightConfig* apConfig);
	virtual void SetGobo(const tString& asGoboFilename);
	const tString& GetGoboFilename() { return msGoboFilename; }

	const tString& GetGoboAnimMode() { return msGoboAnimMode; }

	void SetGoboType(const tString& asX);
	const tString& GetGoboType() { return msGoboType; }

	// Light mask box; a size with x <= 0 means no mask.
	void SetMaskCenter(const cVector3f& avX);
	void SetMaskSize(const cVector3f& avX);
	const cVector3f& GetMaskCenter() { return mvMaskCenter; }
	const cVector3f& GetMaskSize() { return mvMaskSize; }
	void SetGoboAnimMode(const tString& asX);

	float GetGoboAnimFrameTime() { return mfGoboAnimFrameTime; }
	void SetGoboAnimFrameTime(float afX);

	virtual void SetIntensity(float afIntensity);
	float GetIntensity() { return mfIntensity; }

	virtual void SetRadius(float afRadius);
	float GetRadius() { return mfRadius; }

	virtual void SetSourceRadius(float afSourceRadius);
	float GetSourceRadius() { return mfSourceRadius; }

	void SetFalloffMap(const tString& asFalloffMap);
	const tString& GetFalloffMap() { return msFalloffMap; }

	void SetDiffuseColor(const cColor& aDiffuseColor);
	cColor GetDiffuseColor() { return mcolDiffuseColor; }


	//////////////////////////////////////////////////////
	// Flicker stuff
	bool GetFlickerActive() { return mbFlickerActive; }

	float GetFlickerOnMinLength() { return mfFlickerOnMinLength; }
	float GetFlickerOnMaxLength() { return mfFlickerOnMaxLength; }
	const tString& GetFlickerOnSound() { return msFlickerOnSound; }
	const tString& GetFlickerOnPS() { return msFlickerOnPS; }

	float GetFlickerOffMinLength() { return mfFlickerOffMinLength; }
	float GetFlickerOffMaxLength() { return mfFlickerOffMaxLength; }
	float GetFlickerOffRadius() { return mfFlickerOffRadius; }
	float GetBrightness() { return mfBrightness; }
	float GetFalloffPow() { return mfFalloffPow; }
	float GetFlickerOffIntensity() { return mfFlickerOffIntensity; }
	// The intensity the light switches to when flickering off.
	float GetFlickerOffValue();
	cColor GetFlickerOffColor() { return mcolFlickerOffColor; }
	const tString& GetFlickerOffSound() { return msFlickerOffSound; }
	const tString& GetFlickerOffPS() { return msFlickerOffPS; }

	bool GetFlickerFade() { return mbFlickerFade; }

	float GetFlickerOnFadeMinLength() { return mfFlickerOnFadeMinLength; }
	float GetFlickerOnFadeMaxLength() { return mfFlickerOnFadeMaxLength; }
	float GetFlickerOffFadeMinLength() { return mfFlickerOffFadeMinLength; }
	float GetFlickerOffFadeMaxLength() { return mfFlickerOffFadeMaxLength; }


	void SetFlickerActive(bool abX);

	void SetFlickerOnMinLength(float afX);
	void SetFlickerOnMaxLength(float afX);
	void SetFlickerOnSound(const tString& asStr);
	void SetFlickerOnPS(const tString& asStr);


	void SetFlickerOffMinLength(float afX);
	void SetFlickerOffMaxLength(float afX);
	void SetFlickerOffSound(const tString& asStr);
	void SetFlickerOffPS(const tString& asStr);
	void SetFlickerOffRadius(float afX);
	void SetBrightness(float afX);
	void SetFalloffPow(float afX);
	void SetFlickerOffIntensity(float afX);
	void SetFlickerOffColor(const cColor& aCol);

	void SetFlickerFade(bool abX);

	void SetFlickerOnFadeMinLength(float afX);
	void SetFlickerOnFadeMaxLength(float afX);
	void SetFlickerOffFadeMinLength(float afX);
	void SetFlickerOffFadeMaxLength(float afX);

	void UpdateFlickerParams();

	//////////////////////////////////////////////////
	// Billboard connection
	void AddConnectedBillboard(cEntityWrapperBillboard* apBB);
	void RemoveConnectedBillboard(cEntityWrapperBillboard* apBB);
	std::vector<cEntityWrapperBillboard*>& GetConnectedBillboards() { return mlstConnectedBBs; }


	void Draw(cEditorWindowViewport* apViewport, DebugDraw* apFunctions, iEditorEditMode* apEditMode, bool abIsSelected, const cColor& aHighlightCol, const cColor& aDisabledCol);

	void SaveToElement(tinyxml2::XMLElement* apElement);

	cEditorWindowEntityEditBox* CreateEditBox(cEditorEditModeSelect* apEditMode);

protected:
	void OnSetVisible(bool abX) {}
	void OnSetCulled(bool abX) {}
	void OnSetActive(bool abX);

	// Pushes intensity, radius and source radius to the engine light the way
	// the game loads this kind of light.
	void ApplyLightValues();

	///////////////////////////
	// To be implemented
	virtual void DrawLightTypeSpecific(cEditorWindowViewport* apViewport, DebugDraw* apFunctions, iEditorEditMode* apEditMode, bool abIsSelectedc)=0;


	//////////////////////
	// Data

	bool mbCastShadows;
	bool mbHasEmissionBake = false;
	emission::LightConfig mEmissionBake;
	bool mbShadowsAffectStatic;
	bool mbShadowsAffectDynamic;

	tString msGoboFilename;
	tString msEmissionProfile;
	tString msGlassEmission, msGlassLobe, msGlassSource;
	bool mbBakeSource = false;
	tString msGoboAnimMode;
	tString msGoboType = "Diffuse";
	cVector3f mvMaskCenter = cVector3f(0);
	cVector3f mvMaskSize = cVector3f(0);
	cVector3f mvShadowExcludeCenter = cVector3f(0);
	cVector3f mvShadowExcludeSize = cVector3f(0);
	cVector3f mvGlassBulbCenter = cVector3f(0);
	cVector3f mvGlassBulbSize = cVector3f(0);
	float mfGoboAnimFrameTime;

	float mfIntensity;
	float mfRadius;
	float mfSourceRadius;

	cColor mcolDiffuseColor;

	tString msFalloffMap;

	//////////////////////
	// Flicker stuff
	bool mbFlickerUpdated;
	bool mbFlickerActive;

	float mfFlickerOnMinLength;
	float mfFlickerOnMaxLength;
	tString msFlickerOnSound;
	tString msFlickerOnPS;

	float mfFlickerOffMinLength;
	float mfFlickerOffMaxLength;
	tString msFlickerOffSound;
	tString msFlickerOffPS;
	float mfFlickerOffRadius;
	float mfFlickerOffIntensity;
	float mfBrightness;
	float mfFalloffPow;
	cColor mcolFlickerOffColor;

	bool mbFlickerFade;

	float mfFlickerOnFadeMinLength;
	float mfFlickerOnFadeMaxLength;
	float mfFlickerOffFadeMinLength;
	float mfFlickerOffFadeMaxLength;

	std::vector<cEntityWrapperBillboard*> mlstConnectedBBs;
};

//---------------------------------------------------------------------

#endif // HPLEDITOR_ENTITY_WRAPPER_STATIC_OBJECT_H
