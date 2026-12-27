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

#include "scene/Light.h"
#include "scene/LightParameters.h"

#include "system/String.h"

#include "resources/XmlHelper.h"
#include <tinyxml2.h>


#include "system/LowLevelSystem.h"
#include "system/Platform.h"

#include "math/Math.h"

#include <algorithm>
#include <cmath>

#include "graphics/Color.h"   // sRGBToLinear

#include "Constants.h"

#include "resources/Resources.h"
#include "resources/TextureManager.h"
#include "resources/FileSearcher.h"
#include "graphics/Image.h"

#include "scene/ParticleSystem.h"
#include "scene/World.h"
#include "scene/BillBoard.h"
#include "scene/SoundEntity.h"
#include "scene/MeshEntity.h"
#include "scene/Camera.h"

#include "graphics/Material.h"
#include "graphics/SubMesh.h"
#include "graphics/Renderer.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "scene/LightReflect.h"



namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// HELPERS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	iLight::iLight(tString asName, cResources *apResources) : iRenderable(asName)
	{
		///////////////////////////////
		//Managers and highlevel init
		mpWorld = NULL;
		mpTextureManager = apResources->GetTextureManager();
		mpFileSearcher = apResources->GetFileSearcher();

		///////////////////////////////
		//Render properties
		mbApplyTransformToBV = false;

		mfShadowMapBlurAmount = 6.0f;
		mbOcclusionCullShadowCasters = false;
			
		///////////////////////////////
		//Fade and flicker init
		mSpecularColor = 0;
		mlShadowCastersAffected = eObjectVariabilityFlag_All;
		mfFadeTime=0;
		mbFlickering = false;
	
		mfFlickerStateLength = 0;

		mfFadeTime =0;
		mfFadeDuration =0;

		mfBrightness = 1.0f;

		///////////////////////////////
		//Data init
		// Forward+ uses a clamp-to-edge static sampler at the falloff binding.
		SetFalloffMap(mpTextureManager->Create1DImage("core_falloff_linear", false).Release());
	}

	//-----------------------------------------------------------------------

	iLight::~iLight()
	{
		// m_falloffMap / m_goboImage (SharedResourceHandle) free themselves.
		for(cParticleSystem *pPS : mvConnectedParticles) pPS->SetConnectedLight(NULL);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------

	void iLight::OnChangeVisible()
	{ 
		for(size_t i =0; i<mvBillboards.size(); ++i)
		{
			mvBillboards[i].mpBillboard->SetVisible(mbIsVisible);
		}
		for(cParticleSystem *pPS : mvConnectedParticles) pPS->SetVisible(mbIsVisible);
	}

	bool iLight::IsVisible()
	{ 
		const cColor& diffuse = GetDiffuseColor();
		if(diffuse.r <=0 && diffuse.g <=0 && diffuse.b <=0 && diffuse.a <=0) 
			return false;
		if(mfIntensity <= 0) return false;
		if(mfBrightness <= 0) return false;

		return mbIsVisible; 
	}

	cColor iLight::GetColor() const
	{
		const cColor& diffuse = GetDiffuseColor();
		return cColor(diffuse.r * mfBrightness, diffuse.g * mfBrightness, diffuse.b * mfBrightness, diffuse.a);
	}

	//-----------------------------------------------------------------------


	void iLight::SetDiffuseColor(cColor aColor)
	{
		const cColor was = GetDiffuseColor();
		const bool bWasVisble = (was.r >0 || was.g >0 || was.b >0 || was.a >0);

		mDiffuseColor = aColor;
		OnLightChanged();

		const bool bVisible = (aColor.r >0 || aColor.g >0 || aColor.b >0 || aColor.a >0);
		
		//Check if the light changed its visibility
		if(mbIsVisible && bVisible != bWasVisble)
		{
			OnChangeVisible();
		}

		OnSetDiffuse();
	}

	//-----------------------------------------------------------------------

	void iLight::UpdateLight(float afTimeStep)
	{	
		/////////////////////////////////////////////
		// Fade
		if(mfFadeTime>0)
		{
			//Log("Fading: %f / %f\n",afTimeStep,mfFadeTime);

			SetIntensity(mfIntensity + mfIntensityAdd*afTimeStep);

			cColor faded = GetDiffuseColor();
			faded.r += mColAdd.r*afTimeStep;
			faded.g += mColAdd.g*afTimeStep;
			faded.b += mColAdd.b*afTimeStep;
			faded.a += mColAdd.a*afTimeStep;
			SetDiffuseColor(faded);

			mfFadeTime-=afTimeStep;

			//Set the dest values.
			if(mfFadeTime<=0)
				ApplyFadeDestination();
		}

		/////////////////////////////////////////////
		// Flickering
		if(mbFlickering && mfFadeTime<=0)
		{	
			//////////////////////
			//On
			if(mbFlickerOn)
			{
				if(mfFlickerTime >= mfFlickerStateLength)
				{
					mbFlickerOn = false;
					if(!mbFlickerFade)
					{
						SetDiffuseColor(mFlickerOffColor);
						SetIntensity(mfFlickerOffValue);
					}
					else
					{
						FadeTo(mFlickerOffColor, mfFlickerOffValue,
							cMath::RandRectf(mfFlickerOffFadeMinLength, mfFlickerOffFadeMaxLength));
					}
					//Sound
					if(msFlickerOffSound!=""){
						cSoundEntity *pSound = mpWorld->CreateSoundEntity("FlickerOff",
																			msFlickerOffSound,true);
						if(pSound)
						{
							pSound->SetIsSaved(false);
							pSound->SetPosition(GetWorldPosition());
						}
					}

					OnFlickerOff();

					mfFlickerTime =0;
					mfFlickerStateLength = cMath::RandRectf(mfFlickerOffMinLength,mfFlickerOffMaxLength);
				}
			}
			//////////////////////
			//Off
			else 
			{
				if(mfFlickerTime >= mfFlickerStateLength)
				{
					mbFlickerOn = true;
					if(!mbFlickerFade)
					{
						SetDiffuseColor(mFlickerOnColor);
						SetIntensity(mfFlickerOnValue);
					}
					else
					{
						FadeTo(mFlickerOnColor, mfFlickerOnValue,
							cMath::RandRectf(mfFlickerOnFadeMinLength, mfFlickerOnFadeMaxLength));
					}
					if(msFlickerOnSound!=""){
						cSoundEntity *pSound = mpWorld->CreateSoundEntity("FlickerOn", msFlickerOnSound,true);
						if(pSound)
						{
							pSound->SetIsSaved(false);
							pSound->SetPosition(GetWorldPosition());
						}
					}

					OnFlickerOn();

					mfFlickerTime =0;
					mfFlickerStateLength = cMath::RandRectf(mfFlickerOnMinLength,mfFlickerOnMaxLength);
				}
			}

			mfFlickerTime += afTimeStep;
		}

		/*Log("Time: %f Length: %f FadeTime: %f Color: (%f %f %f %f)\n",mfFlickerTime, mfFlickerStateLength,
		mfFadeTime,
		diffuse.r,diffuse.g,
		diffuse.b,diffuse.a);*/
	}

	//-----------------------------------------------------------------------

	void iLight::FadeTo(const cColor& aCol, float afIntensity, float afTime)
	{
		if(afTime<=0) afTime = 0.0001f;

		mfFadeTime = afTime;
		mfFadeDuration = afTime;

		const cColor from = GetDiffuseColor();
		mColAdd.r = (aCol.r - from.r)/afTime;
		mColAdd.g = (aCol.g - from.g)/afTime;
		mColAdd.b = (aCol.b - from.b)/afTime;
		mColAdd.a = (aCol.a - from.a)/afTime;

		mfIntensityAdd = (afIntensity - mfIntensity)/afTime;

		mfDestIntensity = afIntensity;
		mDestCol = aCol;
	}

	void iLight::ApplyFadeDestination()
	{
		mfFadeTime = 0;
		SetDiffuseColor(mDestCol);
		SetIntensity(mfDestIntensity);
	}

	void iLight::SnapFadeToDestination()
	{
		if(mfFadeTime<=0) return;
		ApplyFadeDestination();
	}

	void iLight::StopFading()
	{
		mfFadeTime =0;
	}

	bool iLight::IsFading()
	{
		return mfFadeTime != 0;
	}

	//-----------------------------------------------------------------------

	void iLight::SetFlickerActive(bool abX)
	{
		mbFlickering = abX;
	}

	void iLight::SetFlicker(const cColor& aOffCol, float afOffIntensity,
		float afOnMinLength, float afOnMaxLength,const tString &asOnSound,const tString &asOnPS,
		float afOffMinLength, float afOffMaxLength,const tString &asOffSound,const tString &asOffPS,
		bool abFade,	float afOnFadeMinLength, float afOnFadeMaxLength, 
						float afOffFadeMinLength, float afOffFadeMaxLength)
	{
		mFlickerOffColor = aOffCol;
		mfFlickerOffValue = afOffIntensity;

		mfFlickerOnMinLength = afOnMinLength;
		mfFlickerOnMaxLength = afOnMaxLength;
		msFlickerOnSound = asOnSound;
		msFlickerOnPS = asOnPS;

		mfFlickerOffMinLength = afOffMinLength;
		mfFlickerOffMaxLength = afOffMaxLength;
		msFlickerOffSound = asOffSound;
		msFlickerOffPS = asOffPS;

		mbFlickerFade = abFade;

		mfFlickerOnFadeMinLength = afOnFadeMinLength;
		mfFlickerOnFadeMaxLength = afOnFadeMaxLength;
		mfFlickerOffFadeMinLength = afOffFadeMinLength;
		mfFlickerOffFadeMaxLength = afOffFadeMaxLength;

		// However the light looks now is the ON state.
		mFlickerOnColor = mDiffuseColor;
		mfFlickerOnValue = mfIntensity;

		mbFlickerOn = true;
		mfFlickerTime =0;

		mfFadeTime =0;

		mfFlickerStateLength = cMath::RandRectf(mfFlickerOnMinLength,mfFlickerOnMaxLength);
	}

	//-----------------------------------------------------------------------
	
	void iLight::SetWorld(cWorld *apWorld)
	{
		mpWorld = apWorld;
		OnLightChanged();
	}

	//-----------------------------------------------------------------------

	float iLight::ReachAtIntensity(float afIntensity) const
	{
		if(mbReachFollowsIntensity==false) return mfReach;
		// Retail model: intensity = R * Brightness, so the reach is the radius.
		return mfRetailBrightness > 0.0f ? afIntensity / mfRetailBrightness : 0.0f;
	}

	//-----------------------------------------------------------------------

	void iLight::OnLightChanged()
	{
		mbUpdateBoundingVolume = true;

		//This is so that the render container is updated.
		SetTransformUpdated();
	}

	//-----------------------------------------------------------------------

	void iLight::SetRetailBrightness(float afX)
	{
		if(mfRetailBrightness == afX) return;
		mfRetailBrightness = afX;
		mfReach = ReachAtIntensity(mfIntensity);
		UpdateConnectedParticles();
		OnLightChanged();
	}

	void iLight::SetRetailPhotometry(float afRadius, float afBrightness)
	{
		mbReachFollowsIntensity = true;
		mfRetailBrightness = std::max(0.0f, afBrightness);
		mfIntensity = RetailLightIntensity(afRadius, afBrightness);
		mfReach = ReachAtIntensity(mfIntensity);
		UpdateConnectedParticles();
		OnLightChanged();
	}

	//-----------------------------------------------------------------------

	void iLight::SetIntensity(float afX)
	{
		// A fade that passes through zero must not go negative.
		afX = std::max(0.0f, afX);
		if(mfIntensity == afX) return;

		mfIntensity = afX;
		mfReach = ReachAtIntensity(afX);
		OnLightChanged();
	}

	//-----------------------------------------------------------------------

	void iLight::SetRadius(float afX)
	{
		if(mfReach == afX) return;

		// A radius set outright stops following the intensity.
		mfReach = afX;
		mbReachFollowsIntensity = false;
		if(mbIntensityFollowsRadius)
		{
			mfIntensity = afX * mfRetailBrightness * mfBrightness;
			mfFlickerOnValue = mfIntensity;
		}
		OnLightChanged();
	}

	//-----------------------------------------------------------------------

	namespace {
		// Longest flicker "off" a lamp prop usually waits (Prop_Lamp: 0.025 to
		// 0.3 s), with margin: shorter dips never reach the bounce light.
		constexpr float kBounceHoldTime = 0.75f;
		constexpr float kBounceDecayTime = 0.5f;

		float BouncePower(const cColor &aColor, float afIntensity)
		{
			return std::max(aColor.r, std::max(aColor.g, aColor.b)) * std::max(afIntensity, 0.0f);
		}
	}

	bool iLight::GetBounceTarget(cColor &aColor, float &afIntensity, float &afReach)
	{
		if(mbFlickering == false)
		{
			aColor = mDiffuseColor;
			afIntensity = mfIntensity;
			afReach = mfReach;
			return IsVisible();
		}

		aColor = mFlickerOnColor;
		afIntensity = mfFlickerOnValue;
		afReach = ReachAtIntensity(afIntensity);

		if(aColor.r <= 0 && aColor.g <= 0 && aColor.b <= 0 && aColor.a <= 0) return false;
		if(afIntensity <= 0 || mfBrightness <= 0) return false;
		return mbIsVisible;
	}

	void iLight::UpdateBounceHold(float afTimeStep)
	{
		cColor target;
		float fIntensity = 0.0f, fReach = 0.0f;
		if(GetBounceTarget(target, fIntensity, fReach) == false)
			fIntensity = 0.0f; // dark: decays like a dimming light

		if(mbBounceValid == false ||
		   BouncePower(target, fIntensity) >= BouncePower(mBounceColor, mfBounceIntensity))
		{
			mBounceColor = target;
			mfBounceIntensity = fIntensity;
			mfBounceReach = fReach;
			mfBounceHoldTimer = 0.0f;
			mbBounceValid = true;
			return;
		}

		mfBounceHoldTimer += afTimeStep;
		if(mfBounceHoldTimer < kBounceHoldTime) return;

		const float t = 1.0f - std::exp(-afTimeStep / kBounceDecayTime);
		mBounceColor.r += (target.r - mBounceColor.r) * t;
		mBounceColor.g += (target.g - mBounceColor.g) * t;
		mBounceColor.b += (target.b - mBounceColor.b) * t;
		mBounceColor.a += (target.a - mBounceColor.a) * t;
		mfBounceIntensity += (fIntensity - mfBounceIntensity) * t;
		// A dark target keeps the held reach while the intensity fades.
		if(fIntensity > 0.0f) mfBounceReach += (fReach - mfBounceReach) * t;
	}

	bool iLight::GetSteadyLight(cColor &aColor, float &afIntensity, float &afReach)
	{
		if(IsActive() == false) return false;
		if(mbBounceValid == false)
		{
			// Not updated yet (first frame): the target itself.
			return GetBounceTarget(aColor, afIntensity, afReach);
		}
		aColor = mBounceColor;
		afIntensity = mfBounceIntensity;
		afReach = mfBounceReach;
		return BouncePower(aColor, afIntensity) > 1.0e-4f && afReach > 0.0f;
	}

	//-----------------------------------------------------------------------

	void iLight::UpdateLogic(float afTimeStep)
	{
		UpdateLight(afTimeStep);
		UpdateBounceHold(afTimeStep);
		if(mfFadeTime>0 || mbFlickering)
		{
			mbUpdateBoundingVolume = true;
			
			//This is so that the render container is updated.
			//SetTransformUpdated();
		}
	}

	//-----------------------------------------------------------------------

	cBoundingVolume* iLight::GetBoundingVolume()
	{
		if(mbUpdateBoundingVolume)
		{
			UpdateBoundingVolume();
			mbUpdateBoundingVolume = false;
		}

		return &mBoundingVolume;
	}
	
	//-----------------------------------------------------------------------

	cMatrixf* iLight::GetModelMatrix(cFrustum* apFrustum)
	{
		return &GetWorldMatrix();
	}
	
	//-----------------------------------------------------------------------
	
	//-----------------------------------------------------------------------

	void iLight::SetFalloffMap(Image* apImage)
	{
		m_falloffMap = SharedResourceHandle<Image>(mpTextureManager, apImage); // adopt transferred ref
	}

	Image* iLight::GetFalloffImage() const
	{
		return m_falloffMap.Get();
	}

	void iLight::SetEmissionProfile(const tString &file)
	{
		mEmissionProfile = SharedResourceHandle<Image>();
		if(file.empty()) return;
		// Spot: 2D. Area: cube. Point: a cube, or a 2D capsule map, which only a
		// cylinder uses (TubeProfileUV). SourceLength may be set after the
		// profile, so the file decides here and the upload checks the shape.
		bool bCube = mLightType != eLightType_Spot;
		if(mLightType == eLightType_Point) bCube = mpTextureManager->IsCubeMapFile(file);
		if(mLightType == eLightType_Spot || (mLightType == eLightType_Point && !bCube))
			mEmissionProfile = mpTextureManager->Create2DImage(file, true);
		else if(mLightType == eLightType_Point || mLightType == eLightType_Area)
			mEmissionProfile = mpTextureManager->CreateCubeMapImage(file, true);
		if(!mEmissionProfile || mEmissionProfile.Get()->IsBindlessCube() != bCube)
		{
			HPL_Warning("Scene", false, "Invalid emission profile '%s' on light '%s'", file.c_str(), GetName().c_str());
			mEmissionProfile = SharedResourceHandle<Image>();
		}
	}

	void iLight::SetFaceStrengthMap(const tString &file)
	{
		mFaceStrengthMap = SharedResourceHandle<Image>();
		if(file.empty()) return;
		mFaceStrengthMap = mpTextureManager->Create2DImage(file, false);
		if(!mFaceStrengthMap)
			HPL_Warning("Scene", false, "Missing face strengths '%s' on '%s'", file.c_str(), GetName().c_str());
	}

	void iLight::SetGlassEmission(const tString &asGlow, const tString &asLobe)
	{
		mGlassGlow = SharedResourceHandle<Image>();
		mGlassLobe = SharedResourceHandle<Image>();
		if(asGlow.empty() || asLobe.empty()) return;
		mGlassGlow = mpTextureManager->Create2DImage(asGlow, false);
		mGlassLobe = mpTextureManager->Create2DImage(asLobe, false);
		if(!mGlassGlow || !mGlassLobe)
		{
			HPL_Warning("Scene", false, "Invalid glass emission maps '%s', '%s' on light '%s'", asGlow.c_str(), asLobe.c_str(), GetName().c_str());
			mGlassGlow = SharedResourceHandle<Image>();
			mGlassLobe = SharedResourceHandle<Image>();
		}
	}

	void iLight::SetGoboTexture(Image* apImage)
	{
		m_goboImage = SharedResourceHandle<Image>(mpTextureManager, apImage); // adopt transferred ref
	}

	Image* iLight::GetGoboImage() const
	{
		return m_goboImage.Get();
	}

	//-----------------------------------------------------------------------

	void iLight::LoadXMLProperties(const tString asFile)
	{
		tWString sPath = mpFileSearcher->GetFilePath(asFile);
		if(sPath != _W(""))
		{
			tinyxml2::XMLDocument *pDoc = hplNew( tinyxml2::XMLDocument,() );
			if(LoadXmlFile(*pDoc, sPath))
			{
				tinyxml2::XMLElement *pRootElem = pDoc->RootElement();

				tinyxml2::XMLElement *pMainElem = pRootElem->FirstChildElement("MAIN");
				if(pMainElem!=NULL)
				{
					SetCastShadows(GetAttributeBool(pMainElem, "CastsShadows", GetCastShadows()));

					cColor specular = GetDiffuseColor();
					specular.a = GetAttributeFloat(pMainElem, "Specular", specular.a);
					SetDiffuseColor(specular);

					tString sFalloffImage = GetAttributeString(pMainElem, "FalloffImage");
					Image *pImage = mpTextureManager->Create1DImage(sFalloffImage,false).Release();
					if(pImage) SetFalloffMap(pImage);


					SetEmissionProfile(GetAttributeString(pMainElem, "EmissionProfile"));
					ExtraXMLProperties(pMainElem);
				}
				else
				{
					HPL_Error("Scene", false, "Cannot find main element in %s",asFile.c_str());
				}
			}
			else
			{
				HPL_Error("Scene", false, "Couldn't load file '%s'",asFile.c_str());
			}
			hplDelete(pDoc);
		}
		else
		{
			HPL_Error("Scene", false, "Couldn't find file '%s'",asFile.c_str());
		}

	}

	//-----------------------------------------------------------------------

	void iLight::AttachBillboard(cBillboard *apBillboard, const cColor &aBaseColor, float afBaseBrightness)
	{
		cLightBillboardConnection bbConnection;

		bbConnection.mpBillboard = apBillboard;
		bbConnection.mBaseColor = aBaseColor;
		bbConnection.mfBaseBrightness = afBaseBrightness;

		const cColor& tint = GetDiffuseColor();
		apBillboard->SetColor(aBaseColor * cColor(tint.r,tint.g,tint.b,1));
		apBillboard->SetBrightness(afBaseBrightness);
		apBillboard->SetVisible(IsVisible());
		apBillboard->SetRenderSuppressed(apBillboard->IsLightGlow());

		mvBillboards.push_back(bbConnection);
	}

	//-----------------------------------------------------------------------

	void iLight::RemoveBillboard(cBillboard *apBillboard)
	{
		std::vector<cLightBillboardConnection>::iterator it = mvBillboards.begin();
		for(; it != mvBillboards.end(); ++it)
		{
			cLightBillboardConnection &bbConnection = *it;
			if(bbConnection.mpBillboard == apBillboard)
			{
				apBillboard->SetRenderSuppressed(false);
				mvBillboards.erase(it);
				break;
			}
		}
	}

	//-----------------------------------------------------------------------

	// The editor's path for a billboard whose ConnectLight resolves: it never
	// goes through AttachBillboard, so it is suppressed here too.
	void iLight::UpdateBillboard(cBillboard* apBillboard, const cColor& aBaseColor)
	{
		const cColor& tint = GetDiffuseColor();
		apBillboard->SetColor(aBaseColor * cColor(tint.r, tint.g, tint.b, 1));
		apBillboard->SetVisible(IsVisible());
		apBillboard->SetRenderSuppressed(apBillboard->IsLightGlow());
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PROTECTED METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void iLight::OnFlickerOff()
	{
		//Particle system
		if(msFlickerOffPS!=""){
			cParticleSystem *pPS = mpWorld->CreateParticleSystem(GetName() + "_PS", msFlickerOffPS, cVector3f(1,1,1));
			if(pPS) pPS->SetMatrix(GetWorldMatrix());
		}
	}

	//-----------------------------------------------------------------------

	void iLight::OnFlickerOn()
	{
		//Particle system
		if(msFlickerOnPS!=""){
			cParticleSystem *pPS = mpWorld->CreateParticleSystem(GetName() + "_PS", msFlickerOnPS, cVector3f(1,1,1));
			if(pPS) pPS->SetMatrix(GetWorldMatrix());
		}

	}

	//-----------------------------------------------------------------------

	void iLight::OnSetDiffuse()
	{
		const cColor tint = GetDiffuseColor();
		for(size_t i =0; i<mvBillboards.size(); ++i)
		{
			mvBillboards[i].mpBillboard->SetColor( mvBillboards[i].mBaseColor * cColor(tint.r,tint.g,tint.b,1));
		}
		UpdateConnectedParticles();
	}

	//-----------------------------------------------------------------------

	void iLight::SetBrightness(float afBrightness)
	{
		if (mfBrightness == afBrightness) return;
		if (mbIntensityFollowsRadius)
		{
			// Scaled, so a light a script has faded stays faded.
			const float full = mfReach * mfRetailBrightness * afBrightness;
			const float scale = mfBrightness > 0.0f ? afBrightness / mfBrightness : 0.0f;
			mfFlickerOnValue = mfBrightness > 0.0f ? mfFlickerOnValue * scale : full;
			SetIntensity(mfBrightness > 0.0f ? mfIntensity * scale : full);
		}
		mfBrightness = afBrightness;
		UpdateConnectedParticles();
	}

	void iLight::UpdateConnectedParticles()
	{
		const cColor& tint = GetDiffuseColor();
		for(cParticleSystem *pPS : mvConnectedParticles)
		{
			// The map's Brightness; mfBrightness is only a script's scale on it.
			pPS->SetConnectedLightColor(cColor(tint.r, tint.g, tint.b, 1), mfRetailBrightness * mfBrightness);
		}
	}

	void iLight::AttachParticleSystem(cParticleSystem *apParticleSystem)
	{
		if(apParticleSystem->GetConnectedLight()) apParticleSystem->GetConnectedLight()->RemoveParticleSystem(apParticleSystem);
		apParticleSystem->SetConnectedLight(this);
		mvConnectedParticles.push_back(apParticleSystem);
		apParticleSystem->SetVisible(mbIsVisible);
		UpdateConnectedParticles();
	}

	void iLight::RemoveParticleSystem(cParticleSystem *apParticleSystem)
	{
		auto it = std::find(mvConnectedParticles.begin(), mvConnectedParticles.end(), apParticleSystem);
		if(it == mvConnectedParticles.end()) return;
		apParticleSystem->SetConnectedLight(NULL);
		apParticleSystem->SetConnectedLightColor(cColor(1,1), 1.0f);
		mvConnectedParticles.erase(it);
	}

	
	//-----------------------------------------------------------------------

}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

void iLight::Reflect(IReflection& context) {
  auto binding = context.Class<iLight>("iLight");
  binding.Adapter<[](iLight* p) { return script::tID::FromAddress(p); }>("tID GetID()");
  binding.Cast<iEntity3D>("iEntity3D");
  BindLightMethods(binding);
  binding.Adapter<[](iLight* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Adapter<[](iLight* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Adapter<[](iLight* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Adapter<[](iLight* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Adapter<[](iLight* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Adapter<[](iLight* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](iLight* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](iLight* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Adapter<[](iLight* self, const cColor& a0) -> void { self->SetDiffuseColor(a0); }>("void SetDiffuseColor(const cColor&in aColor)");
  binding.Adapter<[](iLight* self) -> int { return self->GetShadowCastersAffected(); }>("int GetShadowCastersAffected()");
  binding.Adapter<[](iLight* self, int a0) -> void { self->SetShadowCastersAffected(a0); }>("void SetShadowCastersAffected(int alX)");
}

} // namespace hpl
