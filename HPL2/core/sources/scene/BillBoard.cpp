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

#include "scene/BillBoard.h"
#include "system/Trace.h"

#include "resources/Resources.h"
#include "resources/MaterialManager.h"
#include "resources/FileSearcher.h"

#include "graphics/VertexBuffer.h"
#include "graphics/Material.h"
#include "graphics/Graphics.h"
#include "graphics/Renderer.h"
#include "graphics/VertexBuffer.h"

#include "scene/Camera.h"
#include "scene/World.h"
#include "scene/Scene.h"
#include "math/Math.h"
#include "system/String.h"

#include "engine/Engine.h"

#include <algorithm>
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cBillboard::cBillboard(const tString asName,const cVector2f& avSize,eBillboardType aType, cResources *apResources,cGraphics *apGraphics) :
	iRenderable(asName)
	{
		mpMaterialManager = apResources->GetMaterialManager();
		
		mvSize = avSize;
		mvAxis = cVector3f(0,1,0);

		mColor = cColor(1,1,1,1);
		mfForwardOffset =0;
		mfHaloAlpha = 1.0f;
		mfBrightness = 1.0f;
	
		mType = aType;

		mlLastRenderCount = -1;

		mpVtxBuffer = new cVertexBuffer(eVertexBufferType_Hardware,eVertexBufferDrawType_Tri, eVertexBufferUsageType_Dynamic,4,6);
		
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Position,eVertexBufferElementFormat_Float,4);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Normal,eVertexBufferElementFormat_Float,3);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Color0,eVertexBufferElementFormat_Float,4);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Texture0,eVertexBufferElementFormat_Float,3);

		cVector3f vCoords[4] = {cVector3f((mvSize.x/2),-(mvSize.y/2),0),
								cVector3f(-(mvSize.x/2),-(mvSize.y/2),0),
								cVector3f(-(mvSize.x/2),(mvSize.y/2),0),
								cVector3f((mvSize.x/2),(mvSize.y/2),0)};

		// Top edge (+y) samples V=0, the image's top row, matching the engine's
		// upper-left texture origin and the particle quad UVs.
		cVector3f vTexCoords[4] = {cVector3f(1,1,0),
								cVector3f(-1,1,0),
								cVector3f(-1,-1,0),
								cVector3f(1,-1,0)};
		for(int i=0;i<4;i++)
		{
			mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Position, vCoords[i]);
			mpVtxBuffer->AddVertexColor(eVertexBufferElement_Color0, cColor(1,1,1,1));
			mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Texture0, (vTexCoords[i] + cVector2f(1,1))/2 );
			mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Normal,cVector3f(0,0,1));
		}

		// Both particle pipelines disable face culling. Reversed indices
		// would blend fixed-axis billboards twice.
		for(int i=0;i<3;i++) mpVtxBuffer->AddIndex(i);
		for(int i=2;i<5;i++) mpVtxBuffer->AddIndex(i==4?0:i);

		mpVtxBuffer->Compile(eVertexCompileFlag_CreateTangents);

		mbIsHalo = false;
		mvHaloSourceSize = 1;
		mpHaloSourceBV = NULL;
		mlHaloBVMatrixCount = -1;
		mbHaloSizeUpdated = true;

		mBoundingVolume.SetSize(cVector3f(mvSize.x, mvSize.y, mvSize.x));
	}

	//-----------------------------------------------------------------------

	cBillboard::~cBillboard()
	{
		// mpMaterial (SharedResourceHandle) releases its reference automatically.
		if(mpVtxBuffer) hplDelete(mpVtxBuffer);
		if(mpHaloSourceBV) hplDelete(mpHaloSourceBV);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cBillboard::SetSize(const cVector2f& avSize)
	{
		mvSize = avSize;
		mBoundingVolume.SetSize(cVector3f(mvSize.x, mvSize.y, mvSize.x));

		float *pPos = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Position);
		
		cVector3f vCoords[4] = {cVector3f((mvSize.x/2),-(mvSize.y/2),0),
								cVector3f(-(mvSize.x/2),-(mvSize.y/2),0),
								cVector3f(-(mvSize.x/2),(mvSize.y/2),0),
								cVector3f((mvSize.x/2),(mvSize.y/2),0)};

		for(int i=0; i<4;++i)
		{
			pPos[0] = vCoords[i].x;
			pPos[1] = vCoords[i].y;
			pPos[2] = vCoords[i].z;
			pPos+=4;
		}

		mpVtxBuffer->UpdateData(eVertexElementFlag_Position,false);

		if(mType == eBillboardType_Axis) SetAxis(mvAxis);

		SetTransformUpdated();
	}

	//-----------------------------------------------------------------------

	void cBillboard::SetAxis(const cVector3f& avAxis)
	{
		mvAxis = avAxis;
		mvAxis.Normalize();
		
		//This is a quick fix so the bounding box is correct for non up-pointing axises
		if(mType == eBillboardType_Axis && mvAxis != cVector3f(0,1,0))
		{
			float fMax = mvSize.x;
			if(fMax < mvSize.y) fMax = mvSize.y;
			
			fMax *= kSqrt2f;

			mBoundingVolume.SetSize(fMax);

			SetTransformUpdated();
		}
	}

	//-----------------------------------------------------------------------

	void cBillboard::SetColor(const cColor &aColor)
	{
		if(mColor == aColor) return;

		mColor = aColor;
		UpdateVertexColor();
	}

	//-----------------------------------------------------------------------

	void cBillboard::SetHaloAlpha(float afX)
	{
		if(mfHaloAlpha == afX)
		{
			return;
		}

		mfHaloAlpha = afX;
		UpdateVertexColor();
	}

	//-----------------------------------------------------------------------

	void cBillboard::SetBrightness(float afX)
	{
		if(mfBrightness == afX) return;

		mfBrightness = afX;
		UpdateVertexColor();
	}

	//-----------------------------------------------------------------------

	bool cBillboard::IsLightGlow()
	{
		if(mpMaterial.Get()==NULL) return false;
		const tString sName = cString::ToLowerCase(cString::GetFileName(mpMaterial->GetName()));
		for(const char *pPart : {"lampglow", "halo", "flare", "star_simple"})
			if(sName.find(pPart) != tString::npos) return true;
		return false;
	}

	//-----------------------------------------------------------------------

	bool cBillboard::UpdateGraphicsForViewport(cFrustum *apFrustum,float afFrameTime)
	{
		float fFade = 1.0f;
		if(mfRangeMaxEnd > 0 || mfRangeMinEnd > 0)
		{
			auto ramp = [](float afX, float afZero, float afOne)
			{
				if(afZero == afOne) return afX >= afOne ? 1.0f : 0.0f;
				return cMath::Clamp((afX - afZero) / (afOne - afZero), 0.0f, 1.0f);
			};
			const float fDist = (GetWorldPosition() - apFrustum->GetOrigin()).Length();
			// Negated so a zero length range is full up to its distance.
			if(mfRangeMaxEnd > 0) fFade *= ramp(-fDist, -mfRangeMaxEnd, -mfRangeMaxStart);
			if(mfRangeMinEnd > 0) fFade *= ramp(fDist, mfRangeMinStart, mfRangeMinEnd);
		}

		if(fFade != mfRangeFade)
		{
			mfRangeFade = fFade;
			UpdateVertexColor();
		}
		return fFade > 0;
	}

	//-----------------------------------------------------------------------

	// HPL3 cBillboard: rgb = colour * brightness * fade, a = alpha * fade, where
	// fade is halo alpha * range fade. Add materials then scale rgb by vertex
	// alpha in the shader.
	void cBillboard::UpdateVertexColor()
	{
		const float fFade = mfHaloAlpha * mfRangeFade;
		const float fRgbMul = mfBrightness * fFade;
		float *pColors = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Color0);

		for(int i=0; i<4;++i)
		{
			pColors[0] = mColor.r * fRgbMul;
			pColors[1] = mColor.g * fRgbMul;
			pColors[2] = mColor.b * fRgbMul;
			pColors[3] = mColor.a * fFade;
			pColors+=4;
		}

		mpVtxBuffer->UpdateData(eVertexElementFlag_Color0,false);
	}

	//-----------------------------------------------------------------------

	void cBillboard::SetForwardOffset(float afOffset)
	{
		mfForwardOffset = afOffset;
	}

	//-----------------------------------------------------------------------

	void cBillboard::SetMaterial(SharedResourceHandle<cMaterial> apMaterial)
	{
		mpMaterial = std::move(apMaterial);
	}

	//-----------------------------------------------------------------------

	cMatrixf* cBillboard::GetModelMatrix(cFrustum *apFrustum)
	{
		if(apFrustum==NULL)return &GetWorldMatrix();

		//////////////////////
		// Fixed Axis
		if(mType == eBillboardType_FixedAxis)
		{
			return &GetWorldMatrix();
		}

		//////////////////////
		// Set up for all rotating billboards
		m_mtxTempTransform = GetWorldMatrix();
		cVector3f vForward, vRight, vUp;

		cVector3f vCameraForward = apFrustum->GetOrigin() - GetWorldPosition();
		vCameraForward.Normalize();

		//////////////////////
		// Point
		if(mType == eBillboardType_Point)
		{
			// Parallel to the screen, not turned to the camera position.
			vForward = apFrustum->GetViewMatrix().GetForward();
			if(cMath::Vector3Dot(vCameraForward, vForward) < 0) vForward = vForward * -1.0f;
			vUp = apFrustum->GetViewMatrix().GetUp();
			vRight = cMath::Vector3Cross(vUp, vForward);
		}
		//////////////////////
		// Axis
		else if(mType == eBillboardType_Axis)
		{
			vUp = cMath::MatrixMul(GetWorldMatrix().GetRotation(),mvAxis);
			vUp.Normalize();
			
			if(vUp == vCameraForward)
			{
				vRight = cMath::Vector3Cross(vUp, vCameraForward);
				HPL_Warning("Scene", false, "Billboard Right vector is not correct! Contact programmer!");
			}
			else
				vRight = cMath::Vector3Cross(vUp, vCameraForward);

			vRight.Normalize();
			vForward = cMath::Vector3Cross(vRight, vUp);

			//vForward.Normalize();
			//vUp.Normalize();
		}

		if(mfForwardOffset!=0)
		{
			cVector3f vPos = m_mtxTempTransform.GetTranslation();
			vPos +=  vCameraForward * mfForwardOffset;
			m_mtxTempTransform.SetTranslation(vPos);
		}

		//Set right vector
		m_mtxTempTransform.m[0][0] = vRight.x;
		m_mtxTempTransform.m[1][0] = vRight.y;
		m_mtxTempTransform.m[2][0] = vRight.z;

		//Set up vector
		m_mtxTempTransform.m[0][1] = vUp.x;
		m_mtxTempTransform.m[1][1] = vUp.y;
		m_mtxTempTransform.m[2][1] = vUp.z;

		//Set forward vector
		m_mtxTempTransform.m[0][2] = vForward.x;
		m_mtxTempTransform.m[1][2] = vForward.y;
		m_mtxTempTransform.m[2][2] = vForward.z;

		return &m_mtxTempTransform;
	}

	//-----------------------------------------------------------------------

	int cBillboard::GetMatrixUpdateCount()
	{
		return GetTransformUpdateCount();
	}

	//-----------------------------------------------------------------------


	bool cBillboard::IsVisible()
	{
		if(mColor.r <= 0 && mColor.g <= 0 && mColor.b <= 0) return false;

		return mbIsVisible;
	}

	//-----------------------------------------------------------------------

	// Inside area over total area of a normalized clip rectangle, the inside
	// part clamped to the [-1,1] screen square.
	static float HaloClipRectCoverage(cVector3f avMin, cVector3f avMax)
	{
		const cVector3f vTotalSize = avMax - avMin;
		avMin.x = std::max(avMin.x, -1.0f);
		avMin.y = std::max(avMin.y, -1.0f);
		avMax.x = std::min(avMax.x, 1.0f);
		avMax.y = std::min(avMax.y, 1.0f);
		const cVector3f vInsideSize = avMax - avMin;
		const float fTotalArea = vTotalSize.x * vTotalSize.y;
		if(fTotalArea <= 0 || vInsideSize.x <= 0 || vInsideSize.y <= 0) return 0;
		return (vInsideSize.x * vInsideSize.y) / fTotalArea;
	}

	float cBillboard::GetHaloScreenCoverage(cFrustum *apFrustum)
	{
		if(mbIsHalo == false || mpHaloSourceBV == NULL || apFrustum == NULL) return 0;

		if(mbHaloSizeUpdated)
		{
			mpHaloSourceBV->SetSize(mvHaloSourceSize);
			mbHaloSizeUpdated = false;
		}
		if(mlHaloBVMatrixCount != GetTransformUpdateCount())
		{
			mpHaloSourceBV->SetTransform(GetWorldMatrix());
			mlHaloBVMatrixCount = GetTransformUpdateCount();
		}

		cVector3f vMin, vMax;
		if(cMath::GetNormalizedClipRectFromBV(vMin, vMax, *mpHaloSourceBV, apFrustum, 0) == false) return 0;
		return HaloClipRectCoverage(vMin, vMax);
	}

	//-----------------------------------------------------------------------

	void cBillboard::SetIsHalo(bool abX)
	{
		mbIsHalo = abX;

		if(mbIsHalo)
		{
			mfHaloAlpha = 1; //THis is to make sure that the new alpha is set to the mesh.
			SetHaloAlpha(0);

			//Create source bv
			if(mpHaloSourceBV == NULL) mpHaloSourceBV = hplNew(cBoundingVolume, ());
		}
		else
		{
			//Delete source bv
			if(mpHaloSourceBV)
			{
				hplDelete(mpHaloSourceBV);
				mpHaloSourceBV = NULL;
			}
		}
	}

	//-----------------------------------------------------------------------

	void cBillboard::SetHaloSourceSize(const cVector3f &avSize)
	{
		mvHaloSourceSize = avSize;

		mbHaloSizeUpdated = true;
	}


	//-----------------------------------------------------------------------


	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	
	//-----------------------------------------------------------------------

	

	//-----------------------------------------------------------------------

}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

void cBillboard::Reflect(IReflection& context) {
  auto binding = context.Class<cBillboard>("cBillboard");
  binding.Adapter<[](cBillboard* p) { return script::tID::FromAddress(p); }>("tID GetID()");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cBillboard::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cBillboard::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cBillboard* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cBillboard::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cBillboard::HasParent>("bool HasParent()");
  binding.Method<&cBillboard::IsActive>("bool IsActive() const");
  binding.Method<&cBillboard::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cBillboard::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cBillboard* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cBillboard::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cBillboard* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cBillboard::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cBillboard* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cBillboard::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cBillboard* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cBillboard::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cBillboard::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cBillboard::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cBillboard::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cBillboard::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cBillboard::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cBillboard::GetMaterial>("cMaterial@ GetMaterial()");
  binding.Method<&cBillboard::CollidesWithBV>("bool CollidesWithBV(cBoundingVolume@ apBV)");
  binding.Method<&cBillboard::CollidesWithFrustum>("bool CollidesWithFrustum(cFrustum @apFrustum)");
  binding.Adapter<[](cBillboard* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cBillboard* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cBillboard* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Method<&cBillboard::IsStatic>("bool IsStatic()");
  binding.Method<&cBillboard::IsVisible>("bool IsVisible()");
  binding.Method<&cBillboard::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cBillboard::GetVisibleVar>("bool GetVisibleVar()");
  binding.Method<&cBillboard::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.Method<&cBillboard::GetCoverageAmount>("float GetCoverageAmount() const");
  binding.Method<&cBillboard::GetMatrixUpdateCount>("int GetMatrixUpdateCount()");
  binding.Method<&cBillboard::GetRenderFrameCount>("int GetRenderFrameCount() const");
  binding.Method<&cBillboard::SetRenderFrameCount>("void SetRenderFrameCount(int alCount)");
  binding.Method<&cBillboard::SetAxis>("void SetAxis(const cVector3f&in avAxis)");
  binding.Method<&cBillboard::SetForwardOffset>("void SetForwardOffset(float afOffset)");
  binding.Method<&cBillboard::GetForwardOffset>("float GetForwardOffset()");
  binding.Method<&cBillboard::SetColor>("void SetColor(const cColor &in aColor)");
  binding.Method<&cBillboard::GetColor>("const cColor& GetColor()");
  binding.Method<&cBillboard::SetHaloAlpha>("void SetHaloAlpha(float afX)");
  binding.Method<&cBillboard::GetHaloAlpha>("float GetHaloAlpha()");
  binding.Method<&cBillboard::SetBrightness>("void SetBrightness(float afX)");
  binding.Method<&cBillboard::SetRangeMax>("void SetRangeMax(float afRangeMaxStart, float afRangeMaxEnd)");
  binding.Method<&cBillboard::SetRangeMin>("void SetRangeMin(float afRangeMinStart, float afRangeMinEnd)");
  binding.Method<&cBillboard::GetRangeMaxStart>("float GetRangeMaxStart()");
  binding.Method<&cBillboard::GetRangeMaxEnd>("float GetRangeMaxEnd()");
  binding.Method<&cBillboard::GetRangeMinStart>("float GetRangeMinStart()");
  binding.Method<&cBillboard::GetRangeMinEnd>("float GetRangeMinEnd()");
  binding.Method<&cBillboard::GetBrightness>("float GetBrightness()");
}

} // namespace hpl
