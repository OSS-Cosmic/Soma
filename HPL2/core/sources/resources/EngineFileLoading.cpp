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

#include "resources/EngineFileLoading.h"
#include "system/Trace.h"

#include "engine/Interface.h"
#include "sound/SoundEvent.h"
#include "resources/FileSearcher.h"
#include "graphics/Image.h"

#include <tinyxml2.h>
#include <cmath>
#include "resources/XmlHelper.h"
#include "resources/Resources.h"
#include "resources/TextureManager.h"
#include "resources/MaterialManager.h"

#include "math/Math.h"

#include "system/String.h"

#include "scene/World.h"
#include "scene/LightPoint.h"
#include "scene/LightSpot.h"
#include "scene/LightArea.h"
#include "scene/LightDirectional.h"
#include "scene/LightBox.h"
#include "scene/LightParameters.h"
#include "scene/MeshEntity.h"
#include "scene/SoundEntity.h"
#include "scene/ParticleEmitter.h"
#include "scene/ParticleSystem.h"
#include "scene/BillBoard.h"
#include "scene/LensFlare.h"
#include "resources/HpmMapAdapter.h"
#include "scene/Beam.h"
#include "scene/GuiSetEntity.h"
#include "scene/RopeEntity.h"
#include "scene/FogArea.h"

#include "graphics/Graphics.h"
#include "graphics/VertexBuffer.h"
#include "graphics/Mesh.h"
#include "graphics/SubMesh.h"

#include "Constants.h" // kDirectionalLightReach


namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// DEFINES
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------

	#define kBeginWorldEntityLoad()		\
		tString sName = GetAttributeString(apElement, "Name");
	
	#define kEndWorldEntityLoad(pEntity)		\
		SetupWorldEntity(pEntity, apElement);	\
		return pEntity;

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CREATE ENTITIES
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// LIGHT ELEMENT ATTRIBUTES
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cLightElementAttributes::cLightElementAttributes(tinyxml2::XMLElement* apElement, bool abUseOverrides)
		: mpElement(apElement), mbUseOverrides(abUseOverrides)
	{
	}

	tString cLightElementAttributes::Resolve(const tString& asName) const
	{
		if(mbUseOverrides)
		{
			const tString sOverride = tString(kLightOverrideAttributePrefix) + asName;
			if(mpElement && mpElement->Attribute(sOverride.c_str())) return sOverride;
		}
		return asName;
	}

	bool cLightElementAttributes::Has(const tString& asName) const
	{
		return mpElement && mpElement->Attribute(Resolve(asName).c_str()) != NULL;
	}

	tString cLightElementAttributes::GetStr(const tString& asName, const tString& asDefault) const
	{
		return GetAttributeString(mpElement, Resolve(asName), asDefault);
	}

	float cLightElementAttributes::GetFloat(const tString& asName, float afDefault) const
	{
		return GetAttributeFloat(mpElement, Resolve(asName), afDefault);
	}

	int cLightElementAttributes::GetInt(const tString& asName, int alDefault) const
	{
		return GetAttributeInt(mpElement, Resolve(asName), alDefault);
	}

	bool cLightElementAttributes::GetBool(const tString& asName, bool abDefault) const
	{
		return GetAttributeBool(mpElement, Resolve(asName), abDefault);
	}

	cColor cLightElementAttributes::GetColor(const tString& asName, const cColor& aDefault) const
	{
		return GetAttributeColor(mpElement, Resolve(asName), aDefault);
	}

	cVector3f cLightElementAttributes::GetVec3(const tString& asName, const cVector3f& avDefault) const
	{
		return GetAttributeVector3f(mpElement, Resolve(asName), avDefault);
	}

	bool cLightElementAttributes::HasOverride(const tString& asName) const
	{
		if(mbUseOverrides==false || mpElement==NULL) return false;
		return mpElement->Attribute((tString(kLightOverrideAttributePrefix) + asName).c_str()) != NULL;
	}

	float cLightElementAttributes::GetOverrideFloat(const tString& asName, float afDefault) const
	{
		if(mpElement==NULL) return afDefault;
		return GetAttributeFloat(mpElement, tString(kLightOverrideAttributePrefix) + asName, afDefault);
	}

	//-----------------------------------------------------------------------

	// Every attribute LoadLight reads, so a Re_ spelling of anything else can be
	// reported instead of silently doing nothing.
	static bool IsOverridableLightAttribute(const tString& asName)
	{
		// The per-backend tuning, and nothing else. A light is ONE object with
		// two tunings, so an attribute outside this set has one value shared by
		// both backends and a Re_ spelling of it would do nothing -- which is
		// what the caller warns about.
		static const char *kNames[] = {
			// photometry (Re_ only on shapes that have a legacy class)
			"Intensity", "Radius", "SourceRadius", "FlickerOffIntensity", "FlickerOffRadius",
			"CastShadows", "DiffuseColor",
		};
		for(const char *pName : kNames)
			if(asName == pName) return true;
		return false;
	}

	void cLightElementAttributes::WarnAboutUnusableOverrides(const tString& asLightName) const
	{
		if(mpElement==NULL) return;

		const size_t lPrefixLen = strlen(kLightOverrideAttributePrefix);
		for(const tinyxml2::XMLAttribute *pAttr = mpElement->FirstAttribute(); pAttr;
			pAttr = pAttr->Next())
		{
			const tString sName = pAttr->Name();
			if(sName.size() <= lPrefixLen) continue;
			if(sName.compare(0, lPrefixLen, kLightOverrideAttributePrefix) != 0) continue;

			const tString sSuffix = sName.substr(lPrefixLen);
			if(IsOverridableLightAttribute(sSuffix)) continue;

			HPL_Warning("Resources", false, "Light '%s' has attribute '%s', which the loader never reads."
					" Only photometry, CastShadows and DiffuseColor differ per"
					" renderer; everything else is shared by both.",
					asLightName.c_str(), sName.c_str());
		}
	}

	//-----------------------------------------------------------------------

	cFogNoise cEngineFileLoading::LoadFogNoise(tinyxml2::XMLElement* apElement)
	{
		cFogNoise noise;
		noise.mfSize = GetAttributeFloat(apElement, "NoiseSize", 1);
		noise.mfStrength = noise.mfSize > 0 ? GetAttributeFloat(apElement, "NoiseStrength", 0) : 0;
		noise.mvTurbulence = GetAttributeVector3f(apElement, "NoiseTurbulence", 0);
		return noise;
	}

	cFogArea* cEngineFileLoading::LoadFogArea(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld, bool abStatic)
	{
		kBeginWorldEntityLoad();

		cFogArea *pFog = apWorld->CreateFogArea(asNamePrefix+sName, abStatic);

		if(pFog)
		{
			pFog->SetUnderwater(GetAttributeBool(apElement, "Underwater", false));
			pFog->SetUseSkybox(GetAttributeBool(apElement, "Skybox", false));
			pFog->SetBrightness(GetAttributeFloat(apElement, "Brightness", 1.0f));
			pFog->SetColor(GetAttributeColor(apElement, "Color",cColor(1,1)));
			pFog->SetStart(GetAttributeFloat(apElement, "Start", 0));
			pFog->SetEnd(GetAttributeFloat(apElement, "End", 0));
			pFog->SetFalloffExp(GetAttributeFloat(apElement, "FalloffExp", 0));
			pFog->SetNoise(LoadFogNoise(apElement));
			pFog->SetShowBacksideWhenInside(GetAttributeBool(apElement, "ShownBacksideWhenInside", true));
			pFog->SetShowBacksideWhenOutside(GetAttributeBool(apElement, "ShownBacksideWhenOutside", true));
		}

		kEndWorldEntityLoad(pFog);
	}

	//-----------------------------------------------------------------------

	cLightExcludeBox* cEngineFileLoading::LoadLightExclude(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld)
	{
		tString sName = GetAttributeString(apElement, "Name");
		cVector3f vPos = GetAttributeVector3f(apElement, "WorldPos", 0);
		cVector3f vSize = GetAttributeVector3f(apElement, "Scale", 1);

		cLightExcludeBox* pBox = apWorld->CreateLightExcludeBox(asNamePrefix+sName);
		cMatrixf mtxTransform = cMath::MatrixTranslate(vPos);
		pBox->SetBox(mtxTransform, vSize);
		pBox->SetLights(GetAttributeString(apElement, "Lights", ""));
		pBox->SetExcludeShadow(GetAttributeBool(apElement, "ExcludeShadow", false));
		pBox->SetExcludeBounce(GetAttributeBool(apElement, "ExcludeBounce", true));
		pBox->SetActive(GetAttributeBool(apElement, "Active", true));
		return pBox;
	}

	//-----------------------------------------------------------------------

	cParticleSystem* cEngineFileLoading::LoadParticleSystem(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld,
															tEFL_LightBillboardConnectionList *apLightConnections)
	{
		kBeginWorldEntityLoad();

		tString sFile = GetAttributeString(apElement, "File");

		cParticleSystem *pPS = apWorld->CreateParticleSystem(asNamePrefix+sName,sFile,1);

		if(pPS)
		{
			// Kept apart from the colour, as in retail: the colour is squared
			// when drawn (ParticleLinearColor) and Brightness must not be.
			pPS->SetColor(GetAttributeColor(apElement, "Color",cColor(1,1)));
			pPS->SetBrightness(cMath::Max(GetAttributeFloat(apElement, "Brightness", 1.0f), 0.0f));
			pPS->SetFadeAtDistance(GetAttributeBool(apElement, "FadeAtDistance", false));
			pPS->SetMinFadeDistanceStart(GetAttributeFloat(apElement, "MinFadeDistanceStart"));
			pPS->SetMinFadeDistanceEnd(GetAttributeFloat(apElement, "MinFadeDistanceEnd"));
			pPS->SetMaxFadeDistanceStart(GetAttributeFloat(apElement, "MaxFadeDistanceStart"));
			pPS->SetMaxFadeDistanceEnd(GetAttributeFloat(apElement, "MaxFadeDistanceEnd"));

			const tString sConnectLight = GetAttributeString(apElement, "ConnectLight");
			if(apLightConnections && sConnectLight!="")
			{
				cEFL_LightBillboardConnection connection;
				connection.mpParticleSystem = pPS;
				connection.msLightName = asNamePrefix+sConnectLight;
				apLightConnections->push_back(connection);
			}
		}
		
		kEndWorldEntityLoad(pPS);
	}
	
	//-----------------------------------------------------------------------

	cSoundEntity* cEngineFileLoading::LoadSound(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld)
	{
		kBeginWorldEntityLoad();

		tString sSoundFile = GetAttributeString(apElement, "SoundEntityFile");
		bool bUseDefault = GetAttributeBool(apElement, "UseDefault");

		// SOMA (HPL3) sounds name FMOD events ("bank/group/event") rather than
		// .snt files. They play through the sound event system when one is
		// installed, otherwise they are skipped quietly.
		if(cString::GetFileExt(sSoundFile)=="" &&
			apWorld->GetResources()->GetFileSearcher()->GetFilePath(sSoundFile + ".snt")==_W(""))
		{
			iSoundEventSystem *pEventSystem = Interface<iSoundEventSystem>::Get();
			if(pEventSystem==NULL || pEventSystem->EventExists(sSoundFile)==false) return NULL;
			// HPL3: UseCustomProperties="false" means the event's own settings.
			if(apElement->Attribute("UseCustomProperties")) bUseDefault = GetAttributeBool(apElement, "UseCustomProperties")==false;
		}

		cSoundEntity *pSound = apWorld->CreateSoundEntity(asNamePrefix+sName,sSoundFile,false);
		if(pSound==NULL) return NULL;

		// Inactive sounds stay silent until a script activates them.
		pSound->SetActive(GetAttributeBool(apElement, "Active", true));

		if(bUseDefault==false)
		{
			pSound->SetMinDistance(GetAttributeFloat(apElement, "MinDistance"));
			pSound->SetMaxDistance(GetAttributeFloat(apElement, "MaxDistance"));
			pSound->SetVolume(GetAttributeFloat(apElement, "Volume"));
		}


		kEndWorldEntityLoad(pSound);
	}

	
	//-----------------------------------------------------------------------

	static eBillboardType ToBillboardType(const tString& asType)
	{
		if(asType == "Axis") return eBillboardType_Axis;
		if(asType == "Point") return eBillboardType_Point;
		if(asType == "FixedAxis") return eBillboardType_FixedAxis;

		return eBillboardType_Point;
	}

	cBillboard* cEngineFileLoading::LoadBillboard(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld, cResources *apResources, bool abStatic,
													tEFL_LightBillboardConnectionList *apLightBillboardList)
	{
		kBeginWorldEntityLoad();

		cVector2f vSize = GetAttributeVector2f(apElement, "BillboardSize");
		tString sMat = GetAttributeString(apElement, "MaterialFile");
		eBillboardType bbType = ToBillboardType(GetAttributeString(apElement, "BillboardType"));

		cBillboard *pBillboard = apWorld->CreateBillboard(asNamePrefix+sName,vSize,bbType,sMat, abStatic);
		if(pBillboard==NULL) return NULL;
		pBillboard->SetForwardOffset(GetAttributeFloat(apElement, "BillboardOffset"));
		pBillboard->SetColor(GetAttributeColor(apElement, "BillboardColor",cColor(1,1)));
		pBillboard->SetBrightness(GetAttributeFloat(apElement, "Brightness", 1.0f));
		pBillboard->SetRangeMin(GetAttributeFloat(apElement, "RangeMinStart", -1.0f), GetAttributeFloat(apElement, "RangeMinEnd", -1.0f));
		pBillboard->SetRangeMax(GetAttributeFloat(apElement, "RangeMaxStart", -1.0f), GetAttributeFloat(apElement, "RangeMaxEnd", -1.0f));

		pBillboard->SetIsHalo(GetAttributeBool(apElement, "IsHalo",false));
		pBillboard->SetHaloSourceSize(GetAttributeVector3f(apElement, "HaloSourceSize",1));

		tString sConnectLight = GetAttributeString(apElement, "ConnectLight");
		if(apLightBillboardList && sConnectLight!="")
		{
			cEFL_LightBillboardConnection lightBBConnection;
			lightBBConnection.msBillboardID = GetAttributeInt(apElement, "ID");
			lightBBConnection.msLightName = asNamePrefix+sConnectLight;
			apLightBillboardList->push_back(lightBBConnection);
		}

		kEndWorldEntityLoad(pBillboard);
	}

	//-----------------------------------------------------------------------
	
	cLensFlare* cEngineFileLoading::LoadLensFlare(tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld, cResources *apResources)
	{
		kBeginWorldEntityLoad();

		cLensFlare *pFlare = apWorld->CreateLensFlare(asNamePrefix+sName);

		const std::pair<eLensFlareType, const char*> vTypes[] = {
			{eLensFlareType_AnamorphicFlare, "Anamorphic"}, {eLensFlareType_Halo, "Flare"}, {eLensFlareType_MultiIris, "MultiIris"}};
		for(const auto& [type, pName] : vTypes)
		{
			const tString sType = pName;
			const bool bActive = GetAttributeBool(apElement, "Active"+sType, false);
			const tString sMaterial = GetAttributeString(apElement, "Material"+sType);
			pFlare->SetFlareActive(type, bActive);
			pFlare->SetFlareSize(type, GetAttributeVector2f(apElement, "Size"+sType, pFlare->GetFlareSize(type)));
			pFlare->SetFlareColor(type, GetAttributeColor(apElement, "Color"+sType, cColor(1,1)));
			if(bActive && sMaterial != "")
				pFlare->SetMaterial(type, apResources->GetMaterialManager()->CreateMaterial(HpmNormalizeResourcePath(sMaterial)));
		}

		pFlare->SetMultiIrisSeed(GetAttributeInt(apElement, "MultiIrisSeed", 1));
		pFlare->SetMultiIrisCount(cMath::Clamp(GetAttributeInt(apElement, "MultiIrisCount", 16), 0, 256));
		const cVector2f vGrid = GetAttributeVector2f(apElement, "MultiIrisTextureAtlasGrid", 1);
		pFlare->SetMultiIrisTextureAtlasGrid(cVector2l((int)vGrid.x, (int)vGrid.y));
		pFlare->SetSizeChangeBasedOnDistance(GetAttributeFloat(apElement, "SizeChangeBasedOnDistance", 0.5f));
		pFlare->SetUseParentMeshForOcclusion(GetAttributeBool(apElement, "UseParentMeshForOcclusion", true));
		pFlare->SetShrinkWhenOccluded(GetAttributeBool(apElement, "ShrinkWhenOccluded", true));
		pFlare->SetMultiplyGlareWithMultiIris(GetAttributeBool(apElement, "MulMultiIrisWithGlare", false));
		pFlare->SetInnerFieldOfView(GetAttributeFloat(apElement, "InnerFOV", k2Pif));
		pFlare->SetOuterFieldOfView(GetAttributeFloat(apElement, "OuterFOV", k2Pif));
		pFlare->SetGlareBrightness(GetAttributeFloat(apElement, "GlareBrightness", 0.5f));
		pFlare->SetGlareFieldOfView(GetAttributeFloat(apElement, "GlareFOV", 0));
		pFlare->SetGlareStareAt(GetAttributeFloat(apElement, "GlareStareAt", 0.2f));
		const cVector2f vGlareRange = GetAttributeVector2f(apElement, "GlareRange", -1);
		pFlare->SetGlareRange(vGlareRange.x, vGlareRange.y);
		const cVector2f vRangeMax = GetAttributeVector2f(apElement, "RangeMax", -1);
		pFlare->SetRangeMax(vRangeMax.x, vRangeMax.y);
		const cVector2f vRangeMin = GetAttributeVector2f(apElement, "RangeMin", -1);
		pFlare->SetRangeMin(vRangeMin.x, vRangeMin.y);
		pFlare->SetFlareSourceSize(GetAttributeVector3f(apElement, "SourceSize", 0.5f));
		pFlare->SetBrightness(GetAttributeFloat(apElement, "Brightness", 1.0f));

		kEndWorldEntityLoad(pFlare);
	}

	//-----------------------------------------------------------------------

	static eTextureAnimMode ToTextureAnimMode(const tString& asType)
	{
		if(cString::ToLowerCase(asType) == "none") return eTextureAnimMode_None;
		else if(cString::ToLowerCase(asType) == "loop") return eTextureAnimMode_Loop;
		else if(cString::ToLowerCase(asType) == "oscillate") return eTextureAnimMode_Oscillate;

		return eTextureAnimMode_None;
	}
	
	iLight* cEngineFileLoading::LoadLight(	tinyxml2::XMLElement* apElement, const tString& asNamePrefix, cWorld *apWorld, cResources *apResources, bool abStatic)
	{
		kBeginWorldEntityLoad();

		iLight *pLight = NULL;

		const cLightElementInfo info = GetLightElementInfo(apElement->Value());
		if(info.mbValid==false)
		{
			// Re_PointLight and friends were the pre-merge twin elements; one
			// light is one element now, with Re_-prefixed ray-traced overrides.
			HPL_Error("Resources", false, "Unknown light type '%s'%s", apElement->Value(),
				strncmp(apElement->Value(), kLightOverrideAttributePrefix,
						strlen(kLightOverrideAttributePrefix))==0
					? " (pre-merge twin element -- use one light element with Re_ tuning attributes)" : "");
			return NULL;
		}

		// The lights a glass emission bake replaced stand aside for the baked
		// ones (scripts/fixture_profiles.md): for any BakedLight of the entity, or
		// for the box emitter older bakes made of this bulb. Without one they
		// load as any light.
		if(GetAttributeBool(apElement, "BakeSource", false) && apElement->Parent())
		{
			for(tinyxml2::XMLElement* pOther = apElement->Parent()->FirstChildElement(); pOther; pOther = pOther->NextSiblingElement())
				if(pOther!=apElement && ((GetLightElementInfo(pOther->Value()).mShape==eLightElementShape_Baked && pOther->IntAttribute("EmissivePatch",-1)<0) ||
										 (sName!="" && GetAttributeString(pOther, "GlassSource")==sName)))
					return NULL;
		}

		// One lighting model: a box light has no place in it and is never shaded
		// (no GPU slot, renderers skip eLightType_Box). It is still created so map
		// scripts that look it up by name (GetLight / Light_FadeTo) get a light
		// rather than a null handle that aborts the calling script.

		// Two readers over the same element: the retail attributes are the
		// fallback the Re_-prefixed (version 2) ones override.
		const cLightElementAttributes legacyAttr(apElement, false);
		const cLightElementAttributes reduxAttr(apElement, true);
		// Shape and behaviour attributes (FOV, gobo, falloff, shadow resolution,
		// flicker timings) are shared by both backends, so they are read from
		// the plain name only; a Re_ spelling of one is a typo and is reported.
		const cLightElementAttributes& attr = legacyAttr;
		reduxAttr.WarnAboutUnusableOverrides(sName);

		bool bStatic = abStatic;

		//////////////////////////
		// Area Light
		if(info.mShape == eLightElementShape_Area)
		{
			cLightArea *pLightArea = apWorld->CreateLightArea(asNamePrefix+sName, bStatic);
			pLight = pLightArea;

			pLightArea->SetDisk(attr.GetBool("Disk", false));
			pLightArea->SetWidth(attr.GetFloat("SourceWidth", 1.0f));
			pLightArea->SetHeight(attr.GetFloat("SourceHeight", 1.0f));
			pLightArea->SetBarnDoorAngle(attr.GetFloat("BarnDoorAngle", cMath::ToRad(45.0f)));
			pLightArea->SetBarnDoorLength(attr.GetFloat("BarnDoorLength", 0.0f));
			pLightArea->SetBeamSpread(attr.GetFloat("BeamSpread", 0.0f));

			//Optional source texture (stored in the base gobo slot — a 2D image). Tints emission.
			tString sSourceTex = attr.GetStr("SourceTexture");
			if(sSourceTex != "")
			{
				Image *pTex = apResources->GetTextureManager()->Create2DImage(sSourceTex,true).Release();
				if(pTex) pLightArea->SetGoboTexture(pTex);
			}
		}
		//////////////////////////
		// Directional Light
		else if(info.mShape == eLightElementShape_Directional)
		{
			cLightDirectional *pLightDirectional = apWorld->CreateLightDirectional(asNamePrefix+sName, bStatic);
			pLight = pLightDirectional;

			pLightDirectional->SetAngularRadius(attr.GetFloat("AngularRadius", pLightDirectional->GetAngularRadius()));
			pLightDirectional->SetGoboSize(attr.GetFloat("GoboSize", pLightDirectional->GetGoboSize()));

			//Tiled 2D gobo, optionally animated
			tString sGobo = attr.GetStr("Gobo");
			if(sGobo != "")
			{
				eTextureAnimMode animMode = ToTextureAnimMode(attr.GetStr("GoboAnimMode",""));
				Image *pTex = NULL;
				if(animMode == eTextureAnimMode_None)
					pTex = apResources->GetTextureManager()->Create2DImage(sGobo,true).Release();
				else
					pTex = apResources->GetTextureManager()->CreateAnimImage(sGobo, true, eTextureType_2D,
							eTextureUsage_Normal,0,false,animMode,attr.GetFloat("GoboAnimFrameTime", 1)).Release();
				if(pTex) pLightDirectional->SetGoboTexture(pTex);
			}
		}
		//////////////////////////
		// Box Light
		else if(info.mShape == eLightElementShape_Box)
		{
			cLightBoxLegacy *pLightBox = apWorld->CreateLightBoxLegacy(asNamePrefix+sName, bStatic);
			pLight = pLightBox;

			pLightBox->SetSize(attr.GetVec3("Size", cVector3f(1,1,1)));
			pLightBox->SetBlendFunc((eLightBoxBlendFunc)attr.GetInt("BlendFunc", (int)eLightBoxBlendFunc_Add));
		}
		//////////////////////////
		// Spotlightt
		else if(info.mShape == eLightElementShape_Spot)
		{
			cLightSpot *pLightSpot = apWorld->CreateLightSpot(asNamePrefix+sName,"", bStatic);
			pLight = pLightSpot;

			//Frustum related
			pLightSpot->SetFOV(attr.GetFloat("FOV", 1.0f));
			pLightSpot->SetAspect(attr.GetFloat("Aspect", 1.0f));
			pLightSpot->SetNearClipPlane(attr.GetFloat("NearClipPlane", 0.1f));
			pLightSpot->SetSpotFalloffPow(std::max(attr.GetFloat("SpotFalloffPow", 0.0f), 0.0f));

			//Spot fall off
			tString sSpotFalloffMap = attr.GetStr("SpotFalloffMap");
			if(sSpotFalloffMap != "")
			{
				Image *pFalloff = apResources->GetTextureManager()->Create1DImage(sSpotFalloffMap,true).Release();
				if(pFalloff) pLightSpot->SetSpotFalloffMap(pFalloff);
			}
		}
		//////////////////////////
		// Cylinder (tube) light: a point light whose emitter is a segment along
		// its local X axis. Everything below treats it as a point light.
		else if(info.mShape == eLightElementShape_Cylinder)
		{
			cLightPoint *pLightPoint = apWorld->CreateLightPoint(asNamePrefix+sName,"", bStatic);
			pLight = pLightPoint;

			pLightPoint->SetSourceLength(attr.GetFloat("SourceLength", 1.2f));
			pLightPoint->SetCapEnds(attr.GetBool("CapEnds", false));
		}
		//////////////////////////
		// Box emitter light: a point light whose source is an oriented box in
		// its local axes. Everything else treats it as a point light.
		else if(info.mShape == eLightElementShape_BoxEmitter || info.mShape == eLightElementShape_Baked)
		{
			cLightPoint *pLightPoint = apWorld->CreateLightPoint(asNamePrefix+sName,"", bStatic);
			pLight = pLightPoint;

			pLightPoint->SetSourceBox(attr.GetVec3("SourceSize", cVector3f(0.5f, 0.5f, 0.05f)));
			if(info.mShape == eLightElementShape_Baked)
			{
				pLightPoint->SetBakedSubMesh(attr.GetStr("SubMesh"), attr.GetInt("SubMeshIndex", -1));
				pLightPoint->SetEmissivePatch(attr.GetInt("EmissivePatch", -1));
				pLightPoint->SetFaceStrengthMap(attr.GetStr("FaceStrengthMap"));
			}
		}
		//////////////////////////
		// Point Light
		else
		{
			pLight = apWorld->CreateLightPoint(asNamePrefix+sName,"", bStatic);
		}

		//////////////////////////
		// General properties
		eLightType lightType = pLight->GetLightType();
		const bool bSpotLight = lightType == eLightType_Spot;
		pLight->SetEmissionProfile(attr.GetStr("EmissionProfile"));
		pLight->SetGlassEmission(attr.GetStr("GlassEmission"), attr.GetStr("GlassLobe"));
		pLight->SetShadowExcludeBox(attr.GetVec3("ShadowExcludeCenter", cVector3f(0)), attr.GetVec3("ShadowExcludeSize", cVector3f(0)));
		pLight->SetGlassBulbBox(attr.GetVec3("GlassBulbCenter", cVector3f(0)), attr.GetVec3("GlassBulbSize", cVector3f(0)));

		//Spot and point
		if(lightType == eLightType_Point || bSpotLight)
		{
			//Falloff
			tString sFalloffMap = attr.GetStr("FalloffMap");
			if(sFalloffMap != "")
			{
				Image *pFalloff = apResources->GetTextureManager()->Create1DImage(sFalloffMap,true).Release();
				if(pFalloff) pLight->SetFalloffMap(pFalloff);
			}

			//Gobo type (HPL3): Specular lights shade no diffuse.
			{
				pLight->SetGoboType(ParseLightGoboType(attr.GetStr("GoboType","Diffuse").c_str()));
			}

			//Gobo
			tString sGobo = attr.GetStr("Gobo","");
			if(sGobo  != "")
			{
				eTextureAnimMode animMode = ToTextureAnimMode(attr.GetStr("GoboAnimMode",""));
				float fAnimFrameTime = attr.GetFloat("GoboAnimFrameTime", 1);
				pLight->SetGoboAnimStartTime(attr.GetFloat("GoboAnimStartTime", 0));

				Image *pGoboTex=NULL;
				if(bSpotLight)
				{
					if(animMode == eTextureAnimMode_None)
						pGoboTex = apResources->GetTextureManager()->Create2DImage(sGobo,true).Release();
					else
						pGoboTex = apResources->GetTextureManager()->CreateAnimImage(sGobo, true, eTextureType_2D,
								eTextureUsage_Normal,0,false,animMode,fAnimFrameTime).Release();
				}
				else
				{
					if(animMode == eTextureAnimMode_None)
						pGoboTex = apResources->GetTextureManager()->CreateCubeMapImage(sGobo,true).Release();
					else
						pGoboTex = apResources->GetTextureManager()->CreateAnimImage(sGobo,true, eTextureType_CubeMap,
								eTextureUsage_Normal,0,false,animMode,fAnimFrameTime).Release();
				}

				if(pGoboTex)
				{
					pLight->SetGoboTexture(pGoboTex);
				}
			}
		}

		//All types
		////////////////////////////////////////////////////////////////////
		// The light's one tuning. Re_ photometry wins; a light with none has
		// its retail Radius promoted into intensity and reach, exactly as the
		// ray-traced backend always promoted it.
		const bool bPhotometryIsUnprefixed = info.mbRayTracedOnly;
		const auto HasPhotometry = [&](const char *apName) {
			return bPhotometryIsUnprefixed ? reduxAttr.Has(apName) : reduxAttr.HasOverride(apName);
		};
		const auto GetPhotometry = [&](const char *apName, float afDefault) {
			return bPhotometryIsUnprefixed ? reduxAttr.GetFloat(apName, afDefault)
										   : reduxAttr.GetOverrideFloat(apName, afDefault);
		};

		// Retail photometry: only an input to the promotion below.
		cLegacyLightParameters legacy;
		{
			cLegacyLightInput input;
			input.mbHasRadius = legacyAttr.Has("Radius");
			input.mfRadius = legacyAttr.GetFloat("Radius", 1.0f);
			input.mbHasFlickerOffRadius = legacyAttr.Has("FlickerOffRadius");
			input.mfFlickerOffRadius = legacyAttr.GetFloat("FlickerOffRadius", 0.0f);
			input.mfBrightness = legacyAttr.GetFloat("Brightness", 1.0f);
			legacy = ResolveLegacyLightParameters(input);
		}

		cLightTuningState rayTraced;
		// Re_DiffuseColor is read before the photometry: a Re_Intensity with no
		// Re_Radius derives its reach from this colour.
		rayTraced.mDiffuseColor = reduxAttr.GetColor("DiffuseColor", cColor(1));
		rayTraced.mDefaultDiffuseColor = rayTraced.mDiffuseColor;
		// Cast shadows has no Re_ override; the retail attribute decides.
		rayTraced.mbCastShadows = legacyAttr.GetBool("CastShadows", false);
		if(info.mShape == eLightElementShape_Directional)
		{
			// No reach to derive: the intensity is the radiance everywhere, and
			// reach only has to be non-zero for the light to count as lit.
			rayTraced.mfIntensity = GetPhotometry("Intensity", 1.0f);
			rayTraced.mfOnValue = rayTraced.mfIntensity;
			rayTraced.mfOffValue = GetPhotometry("FlickerOffIntensity", 0.0f);
			rayTraced.mfReach = kDirectionalLightReach;
			rayTraced.mfSourceRadius = 0.0f;
			rayTraced.mbReachFollowsIntensity = false;
		}
		else
		{
			// SourceRadius is the emitter's SIZE (physical sphere/capsule), not
			// photometry: authoring it never switches a retail light to direct
			// Re_ photometry, and it applies in both cases below.
			const bool bAuthored =
				HasPhotometry("Intensity") || HasPhotometry("Radius") ||
				HasPhotometry("FlickerOffIntensity");

			cRayTracedLightParameters params;
			if(bAuthored)
			{
				cRayTracedLightInput input;
				input.mbHasIntensity = HasPhotometry("Intensity");
				input.mfIntensity = GetPhotometry("Intensity", 1.0f);
				input.mbHasRadius = HasPhotometry("Radius");
				input.mfRadius = GetPhotometry("Radius", 0.0f);
				input.mbHasSourceRadius = HasPhotometry("SourceRadius");
				input.mfSourceRadius = GetPhotometry("SourceRadius", 0.0f);
				input.mbHasFlickerOffIntensity = HasPhotometry("FlickerOffIntensity");
				input.mfFlickerOffIntensity = GetPhotometry("FlickerOffIntensity", 0.0f);
				input.mfRed = rayTraced.mDiffuseColor.r;
				input.mfGreen = rayTraced.mDiffuseColor.g;
				input.mfBlue = rayTraced.mDiffuseColor.b;
				params = ResolveRayTracedLightParameters(input);
				rayTraced.mbReachFollowsIntensity = input.mbHasRadius==false;
			}
			else
			{
				// No authored Re_ photometry: derive it from the retail radius.
				params = PromoteLegacyLightParameters(legacy, rayTraced.mDiffuseColor.r,
														rayTraced.mDiffuseColor.g,
														rayTraced.mDiffuseColor.b);
				// Scripts fade retail lights by radius; the promoted reach follows.
				rayTraced.mbReachFollowsIntensity = true;
			}
			// The intensity is the animated value.
			rayTraced.mfIntensity = params.mfIntensity;
			rayTraced.mfOnValue = params.mfIntensity;
			rayTraced.mfOffValue = params.mfFlickerOffIntensity;
			rayTraced.mfReach = params.mfRadius;
			rayTraced.mfSourceRadius = HasPhotometry("SourceRadius")
				? std::max(GetPhotometry("SourceRadius", 0.0f), 0.0f) : params.mfSourceRadius;
		}

		pLight->SetTuning(rayTraced);

		// Retail SOMA light model (World.cpp ApplyRetailLight): falloff exponent,
		// and the Brightness that turns the promoted intensity back into R.
		pLight->SetFalloffPow(legacyAttr.GetFloat("FalloffPow", 1.0f));
		pLight->SetRetailBrightness(legacy.mfBrightness);
		// Light mask box, resolved from the HPM LightMask track by HpmMapAdapter.
		if(legacyAttr.Has("LightMaskSize"))
			pLight->SetMask(legacyAttr.GetVec3("LightMaskCenter"), legacyAttr.GetVec3("LightMaskSize"));

		const float fFlickerOffValue = rayTraced.mfOffValue;

		bool bShadowsAffectDynamic = attr.GetBool("ShadowsAffectDynamic", true);
		bool bShadowsAffectStatic = attr.GetBool("ShadowsAffectStatic", true);
		tObjectVariabilityFlag lFlags =0;
		if(bShadowsAffectDynamic)	lFlags |= eObjectVariabilityFlag_Dynamic;
		if(bShadowsAffectStatic)	lFlags |= eObjectVariabilityFlag_Static;
		pLight->SetShadowCastersAffected(lFlags);


		//////////////////////
		// Backwards compitabilty:
		float fDefaultFadeOn = attr.GetFloat("FlickerOnFadeLength",0);
		float fDefaultFadeOff = attr.GetFloat("FlickerOffFadeLength",0);

		pLight->SetFlickerActive(attr.GetBool("FlickerActive", false));
		pLight->SetFlicker(
			attr.GetColor("FlickerOffColor"),
			fFlickerOffValue,

			attr.GetFloat("FlickerOnMinLength"),
			attr.GetFloat("FlickerOnMaxLength"),
			attr.GetStr("FlickerOnSound"),
			attr.GetStr("FlickerOnPS"),

			attr.GetFloat("FlickerOffMaxLength"),
			attr.GetFloat("FlickerOffMinLength"),
			attr.GetStr("FlickerOffSound"),
			attr.GetStr("FlickerOffPS"),

			attr.GetBool("FlickerFade"),
			attr.GetFloat("FlickerOnFadeMinLength", fDefaultFadeOn),
			attr.GetFloat("FlickerOnFadeMaxLength", fDefaultFadeOn),

			attr.GetFloat("FlickerOffFadeMinLength", fDefaultFadeOff),
			attr.GetFloat("FlickerOffFadeMaxLength", fDefaultFadeOff)
			);
 

		SetupWorldEntity(pLight, apElement);

		// A directional light may give its Direction outright (converted SOMA
		// maps do) instead of a Rotation. cLightDirectional shines along -Z of
		// its world matrix, so -Direction becomes the Z column.
		if(info.mShape == eLightElementShape_Directional && attr.Has("Direction"))
		{
			cLightDirectional *pDirLight = static_cast<cLightDirectional*>(pLight);
			pDirLight->SetDirection(attr.GetVec3("Direction", cVector3f(0,-1,0)));
			pDirLight->SetAmbientColorSky(attr.GetColor("SkyCol", cColor(0,0)));
			pDirLight->SetAmbientColorGround(attr.GetColor("GroundCol", cColor(0,0)));
		}
		return pLight;
	}
	

	//-----------------------------------------------------------------------

	int glDecalNumOfElements[4] = {4,3,3,4};
	eVertexBufferElement glDecalElementType[4] = {	eVertexBufferElement_Position, 
													eVertexBufferElement_Normal,
													eVertexBufferElement_Texture0,
													eVertexBufferElement_Texture1Tangent};
	cMesh* cEngineFileLoading::LoadDecalMeshHelper(tinyxml2::XMLElement* apElement, cGraphics* apGraphics, cResources* apResources, const tString& asName, const tString& asMaterial, const cColor& aColor)
	{
		////////////////////////////////
		//Load Vertex data
		if(apElement==NULL)return NULL;

		int lNumOfVtx = GetAttributeInt(apElement, "NumVerts", 0);
		int lNumOfIdx = GetAttributeInt(apElement, "NumInds", 0);

		if(lNumOfIdx <=0 || lNumOfVtx<=0)
		{
			HPL_Warning("Resources", false, "Decal %s is missing geometry, skipping!", asName.c_str());
			return NULL;
		}

		tinyxml2::XMLElement *pDataArrayElem[4];
		pDataArrayElem[0] = apElement->FirstChildElement("Positions");
		pDataArrayElem[1] = apElement->FirstChildElement("Normals");
		pDataArrayElem[2] = apElement->FirstChildElement("TexCoords");
		pDataArrayElem[3] = apElement->FirstChildElement("Tangents");
		tinyxml2::XMLElement *pIndicesElem = apElement->FirstChildElement("Indices");

		tFloatVec vDataArrays[4];
		tIntVec vIdxArray;
		tString sSepp=" ";
		for(int i=0; i<4; ++i)
		{
			vDataArrays->reserve(lNumOfVtx * glDecalNumOfElements[i]);
			cString::GetFloatVec(GetAttributeString(pDataArrayElem[i], "Array"), vDataArrays[i],&sSepp);
		}
		vIdxArray.reserve(lNumOfIdx);
		cString::GetIntVec(GetAttributeString(pIndicesElem, "Array"), vIdxArray,&sSepp);
	
		//////////////////////////////////
		// Create vertex buffer
		cVertexBuffer *pVtxBuffer = new cVertexBuffer(eVertexBufferType_Software, eVertexBufferDrawType_Tri, 
																					eVertexBufferUsageType_Static,lNumOfVtx, lNumOfIdx);

		//Create arrays	
		for(int i=0; i<4; ++i)
			pVtxBuffer->CreateElementArray(glDecalElementType[i],eVertexBufferElementFormat_Float, glDecalNumOfElements[i]);
		pVtxBuffer->CreateElementArray(eVertexBufferElement_Color0,eVertexBufferElementFormat_Float,4);
		
		//Copy the data!
		// TODO: This needs to be made faster so that data is loaded directly into mesh!
		for(int vtx=0; vtx<lNumOfVtx; ++vtx)
		{
			for(int i=0; i<4; ++i)
			{
				float *pData = &vDataArrays[i][vtx*glDecalNumOfElements[i]];

				if(glDecalNumOfElements[i]==2)
					pVtxBuffer->AddVertexVec3f(glDecalElementType[i], cVector3f(pData[0],pData[1],0) );
				else if(glDecalNumOfElements[i]==3)
					pVtxBuffer->AddVertexVec3f(glDecalElementType[i], cVector3f(pData[0],pData[1],pData[2]) );
				else if(glDecalNumOfElements[i]==4)
					pVtxBuffer->AddVertexVec4f(glDecalElementType[i], cVector3f(pData[0],pData[1],pData[2]),pData[3]);
			}

			pVtxBuffer->AddVertexColor(eVertexBufferElement_Color0, aColor);
		}

		for(int i=0; i<lNumOfIdx; ++i)
			pVtxBuffer->AddIndex(vIdxArray[i]);

		//Compile
		pVtxBuffer->Compile(0);
		
		/////////////////////////
		// Create the mesh
		cMesh *pMesh = hplNew( cMesh, (asName, _W(""), apResources->GetMaterialManager(), apResources->GetAnimationManager()) );
		pMesh->AddReference(); // hand-built mesh: take the one owning reference the entity drops

		cSubMesh *pSubMesh = pMesh->CreateSubMesh("Main");
		
		pSubMesh->SetMaterial(apResources->GetMaterialManager()->CreateMaterial(asMaterial));
		pSubMesh->SetVertexBuffer(pVtxBuffer);
		pSubMesh->SetMaterialName(asMaterial);


		return pMesh;
	}

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cEngineFileLoading::SetupWorldEntity(iEntity3D *apEntity, tinyxml2::XMLElement* apElement)
	{
		if(apEntity==NULL) return;

		int lID = GetAttributeInt(apElement, "ID");
		cVector3f vPosition = GetAttributeVector3f(apElement, "WorldPos",0);
		cVector3f vScale = GetAttributeVector3f(apElement, "Scale",1);
		cVector3f vRotation = GetAttributeVector3f(apElement, "Rotation",0);

		cMatrixf mtxTransform = cMath::MatrixMul(cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ),cMath::MatrixScale(vScale));
		mtxTransform.SetTranslation(vPosition);

		apEntity->SetMatrix(mtxTransform);
		apEntity->SetUniqueID(lID);
	}

    //-----------------------------------------------------------------------
}
