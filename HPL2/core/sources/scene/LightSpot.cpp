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

#include "scene/LightSpot.h"
#include "graphics/Image.h"

#include "resources/XmlHelper.h"
#include "math/Math.h"
#include "math/Frustum.h"
#include "resources/TextureManager.h"
#include "resources/Resources.h"
#include "scene/Camera.h"

#include "scene/World.h"
#include "scene/Scene.h"
#include "engine/Engine.h"

#include "system/String.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "scene/LightReflect.h"

namespace hpl {
	
	static const cMatrixf g_mtxTextureUnitFix(	0.5f,0,   0,   0.5f,
												0,   0.5f,0,   0.5f,
												0,   0,   0.5f,0.5f,
												0,   0,   0,   1.0f
												);

	// Smallest planes a spot projection is built from. Maps author lights with no
	// brightness (reach 0) and with NearClipPlane 0. Either one zeroes the
	// projection's depth row, so the near plane normalizes 0/0 and the frustum's
	// bounds become NaN.
	static constexpr float kMinSpotFar = 0.01f;
	static constexpr float kMinSpotNear = 0.001f;
			
	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cLightSpot::cLightSpot(tString asName, cResources *apResources) : iLight(asName,apResources)
	{
		mbProjectionUpdated = true;
		mbViewProjUpdated = true;
		mbFrustumUpdated = true;
		
        mLightType = eLightType_Spot;

		mpFrustum = hplNew( cFrustum, () );

		mlViewProjMatrixCount =-1;
		mlViewMatrixCount =-1;
		mlFrustumMatrixCount =-1;

		mfFOV = cMath::ToRad(60.0f);
		mfAspect = 1.0f;
		mfNearClipPlane = 0.1f;
		cLightTuningState& tuning = mState.mTuning;
		tuning.mfIntensity = 100.0f;
		tuning.mfOnValue = 100.0f;
		InvalidateResolved();

		mfTanHalfFOV = tan(mfFOV*0.5f);
		mfCosHalfFOV = cos(mfFOV*0.5f);

		mbFovUpdated = true;
		
		m_mtxView = cMatrixf::Identity;
		m_mtxViewProj = cMatrixf::Identity;
		m_mtxProjection = cMatrixf::Identity;

		// Forward+ uses a clamp-to-edge static sampler at the spot-falloff binding,
		// so the per-texture wrap call from the legacy path is unnecessary.
		SetSpotFalloffMap(mpTextureManager->Create1DImage("core_falloff_linear", false).Release());

		UpdateBoundingVolume();
	}
	
	cLightSpot::~cLightSpot()
	{
		// m_spotFalloffMap (SharedResourceHandle) frees itself.
		hplDelete(mpFrustum);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------

	

	void cLightSpot::SetRadius(float afX)
	{
		mbProjectionUpdated = true;
		iLight::SetRadius(afX);
	}

	

	

	void cLightSpot::SetFOV(float afAngle)
	{ 
		mfFOV = afAngle;
		mbProjectionUpdated = true;

		mfTanHalfFOV = tan(mfFOV*0.5f);
		mfCosHalfFOV = cos(mfFOV*0.5f);
	}
	
	//-----------------------------------------------------------------------
	
	const cMatrixf& cLightSpot::GetViewMatrix()
	{
		if(mlViewMatrixCount != GetTransformUpdateCount())
		{
			mlViewMatrixCount = GetTransformUpdateCount();
			m_mtxView = cMath::MatrixInverse(GetWorldMatrix());
		}

		return m_mtxView;
	}

	//-----------------------------------------------------------------------


	const cMatrixf& cLightSpot::GetProjectionMatrix()
	{
		if(mbProjectionUpdated)
		{
			// VK clip convention (z in [0,1]), same form as the camera path —
			// cFrustum::UpdatePlanes extracts the near plane as row2 alone.
			const float fFar = cMath::Max(GetReach(), kMinSpotFar);
			float fNear = cMath::Max(mfNearClipPlane, kMinSpotNear);
			if(fNear >= fFar) fNear = fFar * 0.5f;
			m_mtxProjection = cMath::MatrixPerspectiveProjection(
				fNear, fFar, mfFOV, mfAspect, false);

			mbProjectionUpdated = false;
			mbViewProjUpdated = true;
			mbFrustumUpdated = true;
		}

		return m_mtxProjection;
	}

	//-----------------------------------------------------------------------
	
	const cMatrixf& cLightSpot::GetViewProjMatrix()
	{
		if(mlViewProjMatrixCount != GetTransformUpdateCount() || mbViewProjUpdated || mbProjectionUpdated)
		{
			m_mtxViewProj = cMath::MatrixMul(GetProjectionMatrix(),GetViewMatrix());
			m_mtxViewProj = cMath::MatrixMul(g_mtxTextureUnitFix, m_mtxViewProj);
			
			mlViewProjMatrixCount = GetTransformUpdateCount();
			mbViewProjUpdated = false;
		}

		return m_mtxViewProj;
	}

	//-----------------------------------------------------------------------

	cFrustum* cLightSpot::GetFrustum()
	{
		if(mlFrustumMatrixCount != GetTransformUpdateCount() || mbFrustumUpdated || mbProjectionUpdated)
		{
			const float fFar = cMath::Max(GetReach(), kMinSpotFar);
			float fNear = cMath::Max(mfNearClipPlane, kMinSpotNear);
			if(fNear >= fFar) fNear = fFar * 0.5f;
			mpFrustum->SetupPerspectiveProj(GetProjectionMatrix(),
											GetViewMatrix(),
											fFar, fNear,
											mfFOV,mfAspect,GetWorldPosition(),false);
			mbFrustumUpdated = false;
			mlFrustumMatrixCount = GetTransformUpdateCount();
		}

		return mpFrustum;
	}

	//-----------------------------------------------------------------------

	void cLightSpot::SetSpotFalloffMap(Image* apImage)
	{
		m_spotFalloffMap = SharedResourceHandle<Image>(mpTextureManager, apImage); // adopt transferred ref
	}

	Image* cLightSpot::GetSpotFalloffImage() const
	{
		return m_spotFalloffMap.Get();
	}

	//-----------------------------------------------------------------------


	bool cLightSpot::CollidesWithBV(cBoundingVolume *apBV)
	{
		if(cMath::CheckBVIntersection(*GetBoundingVolume(), *apBV)==false) return false;

		return GetFrustum()->CollideBoundingVolume(apBV)!= eCollision_Outside;
	}
	
	//-----------------------------------------------------------------------

	bool cLightSpot::CollidesWithFrustum(cFrustum *apFrustum)
	{
		return apFrustum->CollideFrustum(GetFrustum())!=eCollision_Outside;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	
	static eTextureAnimMode GetAnimMode(const tString& asType)
	{
		if(cString::ToLowerCase(asType) == "none") return eTextureAnimMode_None;
		else if(cString::ToLowerCase(asType) == "loop") return eTextureAnimMode_Loop;
		else if(cString::ToLowerCase(asType) == "oscillate") return eTextureAnimMode_Oscillate;

		return eTextureAnimMode_None;
	}

	void cLightSpot::ExtraXMLProperties(tinyxml2::XMLElement *apMainElem)
	{
		tString sTexture = GetAttributeString(apMainElem, "ProjectionImage");

		eTextureAnimMode animMode = GetAnimMode(GetAttributeString(apMainElem, "ProjectionAnimMode", "None"));
		float fFrameTime = GetAttributeFloat(apMainElem, "ProjectionFrameTime", 1.0f);
		SharedResourceHandle<Image> pImage;

		if(animMode != eTextureAnimMode_None)
		{
			pImage = mpTextureManager->CreateAnimImage(sTexture,true,eTextureType_2D,
				eTextureUsage_Normal,0,false,animMode,fFrameTime);
		}
		else
		{
			pImage = mpTextureManager->Create2DImage(sTexture,true);
		}

		if(pImage)
		{
			SetGoboTexture(pImage.Release());
		}

		mfAspect = GetAttributeFloat(apMainElem, "Aspect", mfAspect);

		mfNearClipPlane = GetAttributeFloat(apMainElem, "NearClipPlane", mfNearClipPlane);
	}

	//-----------------------------------------------------------------------

	void cLightSpot::UpdateBoundingVolume()
	{
		mBoundingVolume = GetFrustum()->GetBoundingVolume();
	}

	//-----------------------------------------------------------------------
	
}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

void cLightSpot::Reflect(IReflection& context) {
  auto binding = context.Class<cLightSpot>("cLightSpot");
  binding.Adapter<[](cLightSpot* p) { return script::tID::FromAddress(p); }>("tID GetID()");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Cast<iLight>("iLight");
  BindLightMethods(binding);
  binding.Adapter<[](cLightSpot* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Adapter<[](cLightSpot* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Adapter<[](cLightSpot* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Adapter<[](cLightSpot* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Adapter<[](cLightSpot* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Adapter<[](cLightSpot* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cLightSpot* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cLightSpot* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Adapter<[](cLightSpot* self, const cColor& a0) -> void { self->SetDiffuseColor(a0); }>("void SetDiffuseColor(const cColor&in aColor)");
  binding.Adapter<[](cLightSpot* self) -> int { return self->GetShadowCastersAffected(); }>("int GetShadowCastersAffected()");
  binding.Adapter<[](cLightSpot* self, int a0) -> void { self->SetShadowCastersAffected(a0); }>("void SetShadowCastersAffected(int alX)");
  binding.Adapter<[](cLightSpot* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetViewMatrix())); return m; }>("const cMatrixf& GetViewMatrix()");
  binding.Adapter<[](cLightSpot* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetProjectionMatrix())); return m; }>("const cMatrixf& GetProjectionMatrix()");
  binding.Adapter<[](cLightSpot* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetViewProjMatrix())); return m; }>("const cMatrixf& GetViewProjMatrix()");
  binding.Method<&cLightSpot::SetFOV>("void SetFOV(float afAngle)");
  binding.Method<&cLightSpot::GetFOV>("float GetFOV() const");
  binding.Method<&cLightSpot::GetTanHalfFOV>("float GetTanHalfFOV() const");
  binding.Method<&cLightSpot::GetCosHalfFOV>("float GetCosHalfFOV() const");
  binding.Method<&cLightSpot::SetAspect>("void SetAspect(float afAngle)");
  binding.Method<&cLightSpot::GetAspect>("float GetAspect()");
  binding.Method<&cLightSpot::SetNearClipPlane>("void SetNearClipPlane(float afX)");
  binding.Method<&cLightSpot::GetNearClipPlane>("float GetNearClipPlane()");
  binding.Method<&cLightSpot::GetFrustum>("cFrustum@ GetFrustum()");
  binding.Method<&cLightSpot::SetSpotFalloffPow>("void SetSpotFalloffPow(float afX)");
  binding.Method<&cLightSpot::GetSpotFalloffPow>("float GetSpotFalloffPow()");
}

} // namespace hpl
