/// Copyright 2026 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// Lens flares, after the retail cLensFlare (Soma, 0x1006e4920 - 0x1006e7200).

#include "scene/LensFlare.h"

#include "graphics/Material.h"
#include "graphics/VertexBuffer.h"
#include "impl/Reflection.h"
#include "impl/ScriptBind.h"
#include "impl/ScriptMathTypes.h"
#include "math/BoundingVolume.h"
#include "math/Frustum.h"
#include "math/Math.h"
#include "resources/Resources.h"
#include "scene/SubMeshEntity.h"

#include <angelscript.h>

#include <algorithm>
#include <cmath>
#include <random>

namespace hpl {

	static const float kFovEpsilon = 0.0001f;

	// 0 at afZero and 1 at afOne, whichever is larger.
	static float Ramp(float afX, float afZero, float afOne)
	{
		if(afZero == afOne) return afX >= afOne ? 1.0f : 0.0f;
		return cMath::Clamp((afX - afZero) / (afOne - afZero), 0.0f, 1.0f);
	}

	// Retail squares the authored colour, alpha excepted.
	static cColor SquareColor(const cColor& aColor)
	{
		return cColor(aColor.r*aColor.r, aColor.g*aColor.g, aColor.b*aColor.b, aColor.a);
	}

	static cColor MulRGB(const cColor& aColor, float afX)
	{
		return cColor(aColor.r*afX, aColor.g*afX, aColor.b*afX, aColor.a);
	}

	//////////////////////////////////////////////////////////////////////////
	// PART
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cLensFlarePart::cLensFlarePart(cLensFlare *apFlare, eLensFlareType aType, cResources *apResources, cGraphics *apGraphics)
		: cBillboard(apFlare->GetName() + "_part", cVector2f(1,1), eBillboardType_Point, apResources, apGraphics)
		, mpFlare(apFlare), mFlareType(aType), m_mtxModel(cMatrixf::Identity)
	{
		SetIsHalo(true);
		SetIsSaved(false);
	}

	//-----------------------------------------------------------------------

	bool cLensFlarePart::IsVisible()
	{
		return mbIsVisible && mpFlare->mbVisible && mpFlare->IsActive() && mpFlare->mfFade > 0 &&
				mpFlare->mvTypes[mFlareType].mbActive && GetMaterial() != NULL;
	}

	//-----------------------------------------------------------------------

	void cLensFlarePart::SetSource(const cMatrixf& a_mtxLocal, const cVector3f& avSize)
	{
		SetMatrix(a_mtxLocal);
		SetHaloSourceSize(avSize);
		mBoundingVolume.SetSize(avSize);
		SetTransformUpdated();
	}

	//-----------------------------------------------------------------------

	bool cLensFlarePart::UpdateGraphicsForViewport(cFrustum *apFrustum, float afFrameTime)
	{
		////////////////////////
		// Visibility (retail cRenderSettings::PrepareLensFlareOcclusionForRendering)
		const float fStep = cMath::Min(afFrameTime * 15.0f, 1.0f);
		const float fDiff = GetHaloAlpha() - mfVisibility;
		if(fDiff * mfVisibilitySpeed < 0) mfVisibilitySpeed = 0;
		mfVisibilitySpeed += fDiff * fStep;
		mfVisibility = cMath::Clamp(mfVisibility + mfVisibilitySpeed * fStep, 0.0f, 1.0f);
		if(mfVisibility <= 0.001f) return false;

		if(mFlareType == eLensFlareType_MultiIris)
		{
			if(mpFlare->mlIrisCount <= 0) return false;
			UpdateIris(apFrustum, mfVisibility);
			return true;
		}

		cLensFlare::cView view;
		if(mpFlare->GetView(apFrustum, view)==false) return false;

		////////////////////////
		// Colour
		cColor color = MulRGB(SquareColor(mpFlare->CalcColor(mFlareType, view, 1.0f)), mpFlare->mfBrightness);
		float fAmount = 0.5f + 0.5f * mfVisibility;
		if(mFlareType == eLensFlareType_AnamorphicFlare) fAmount *= mfVisibility;
		color = color * fAmount;
		if(color.a <= 0 || color.r + color.g + color.b <= 0) return false;
		SetQuadColor(0, color);

		////////////////////////
		// Size and rotation
		const cVector2f vSize = mpFlare->mvTypes[mFlareType].mvSize;
		const float fMul = (mpFlare->mbShrinkWhenOccluded ? mfVisibility : 1.0f) * mpFlare->GetEdgeFade(view, 4.0f, vSize);
		cVector2f vScale = vSize * fMul;
		cMatrixf mtxRotate = cMatrixf::Identity;
		if(mFlareType == eLensFlareType_Halo)
		{
			// Turns as it moves sideways over the screen.
			mtxRotate = cMath::MatrixRotateZ(-(std::atan2(0.4f, view.mvScreenPos.x) * 0.5f - kPi4f));
		}
		else
		{
			// Stretches along its long side towards the screen edges.
			if(vSize.x > vSize.y)		vScale.x *= 1.0f + 2.0f * view.mvScreenPos.x * view.mvScreenPos.x;
			else if(vSize.y > vSize.x)	vScale.y *= 1.0f + 2.0f * view.mvScreenPos.y * view.mvScreenPos.y;
		}
		const float fScale = view.mfScale * (0.5f + 0.5f * view.mfFovAmount) * 2.0f;

		////////////////////////
		// Parallel to the screen, at the light source
		const cVector3f vForward = apFrustum->GetViewMatrix().GetForward();
		const cVector3f vUp = apFrustum->GetViewMatrix().GetUp();
		const cVector3f vRight = cMath::Vector3Cross(vUp, vForward);
		const cVector3f vPos = mpFlare->GetWorldPosition();
		const cMatrixf mtxFace(	vRight.x, vUp.x, vForward.x, vPos.x,
								vRight.y, vUp.y, vForward.y, vPos.y,
								vRight.z, vUp.z, vForward.z, vPos.z,
								0, 0, 0, 1);
		m_mtxModel = cMath::MatrixMul(mtxFace, cMath::MatrixMul(mtxRotate,
						cMath::MatrixScale(cVector3f(vScale.x * fScale, vScale.y * fScale, 1))));
		return true;
	}

	//-----------------------------------------------------------------------

	cMatrixf* cLensFlarePart::GetModelMatrix(cFrustum *apFrustum)
	{
		if(apFrustum == NULL) return &GetWorldMatrix();
		return &m_mtxModel;
	}

	//-----------------------------------------------------------------------

	// The particle passes read the CPU side of the buffer, so nothing is uploaded.
	void cLensFlarePart::SetQuadColor(int alQuad, const cColor& aColor)
	{
		float *pColor = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Color0) + alQuad * 16;
		for(int i=0; i<4; ++i, pColor += 4)
		{
			pColor[0] = aColor.r;
			pColor[1] = aColor.g;
			pColor[2] = aColor.b;
			pColor[3] = aColor.a;
		}
	}

	//-----------------------------------------------------------------------

	void cLensFlarePart::CreateIrisBuffer(int alCount)
	{
		if(mlIrisCount == alCount) return;
		mlIrisCount = alCount;

		hplDelete(mpVtxBuffer);
		mpVtxBuffer = new cVertexBuffer(eVertexBufferType_Hardware,eVertexBufferDrawType_Tri, eVertexBufferUsageType_Dynamic,alCount*4,alCount*6);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Position,eVertexBufferElementFormat_Float,4);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Normal,eVertexBufferElementFormat_Float,3);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Color0,eVertexBufferElementFormat_Float,4);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Texture0,eVertexBufferElementFormat_Float,3);
		for(int i=0; i<alCount; ++i)
		{
			for(int j=0; j<4; ++j)
			{
				mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Position, cVector3f(j==0||j==3 ? 0.0f : 1.0f, j<2 ? 0.0f : 1.0f, 0));
				mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Normal, cVector3f(0,0,1));
				mpVtxBuffer->AddVertexColor(eVertexBufferElement_Color0, cColor(0,0));
				mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Texture0, cVector3f(j==0||j==3 ? 0.0f : 1.0f, j<2 ? 0.0f : 1.0f, 0));
			}
			for(int lIdx : {0,1,2, 2,3,0}) mpVtxBuffer->AddIndex(i*4 + lIdx);
		}
		mpVtxBuffer->Compile(eVertexCompileFlag_CreateTangents);
	}

	//-----------------------------------------------------------------------

	// Retail cLensFlare::PrepareMultiIrisVertexBuffer: spots spread at random, but
	// the same way every frame, along the line from the source through the middle
	// of the screen.
	void cLensFlarePart::UpdateIris(cFrustum *apFrustum, float afVisibility)
	{
		CreateIrisBuffer(mpFlare->mlIrisCount);

		cLensFlare::cView view;
		const bool bInView = mpFlare->GetView(apFrustum, view);

		cColor color(0,0);
		if(bInView)
		{
			color = MulRGB(SquareColor(mpFlare->CalcColor(eLensFlareType_MultiIris, view, 1.0f)), mpFlare->mfBrightness) * afVisibility;
			if(mpFlare->mbMulIrisWithGlare) color = color * (mpFlare->CalcGlare(view, apFrustum) * 2.0f);
		}

		std::minstd_rand0 generator((unsigned int)cMath::Max(mpFlare->mlIrisSeed, 1));
		auto random = [&generator](float afMin, float afMax)
		{
			return afMin + (afMax - afMin) * ((float)generator() / 2147483647.0f);
		};

		////////////////////////
		// Screen positions are 0-1 with y down
		const cVector2f vFlare(view.mvScreenPos.x * 0.5f + 0.5f, 0.5f - view.mvScreenPos.y * 0.5f);
		cVector2f vCenter;
		vCenter.x = random(0.495f, 0.505f);
		vCenter.y = random(0.495f, 0.505f);
		random(0,0);
		const cVector2f vLine = vCenter - vFlare;
		const float fLength = std::sqrt(vLine.x*vLine.x + vLine.y*vLine.y);

		const cVector2f vSize = mpFlare->mvTypes[eLensFlareType_MultiIris].mvSize;
		const cVector2f vBaseSize = cVector2f(vSize.x, vSize.y * apFrustum->GetAspect()) *
									((0.25f + 0.25f * afVisibility) / (3.0f * fLength + 1.0f));
		const cVector2l vGrid(cMath::Max(mpFlare->mvIrisGrid.x, 1), cMath::Max(mpFlare->mvIrisGrid.y, 1));

		////////////////////////
		// The quads lie in a plane at the distance of the source
		const float fDepth = bInView ? -view.mvViewPos.z : 1.0f;
		const cMatrixf &mtxProj = apFrustum->GetProjectionMatrix();
		const cMatrixf &mtxView = apFrustum->GetViewMatrix();
		const cVector3f vRight = mtxView.GetRight() * (fDepth / mtxProj.m[0][0]);
		const cVector3f vUp = mtxView.GetUp() * (fDepth / mtxProj.m[1][1]);
		const cVector3f vMiddle = apFrustum->GetOrigin() - mtxView.GetForward() * fDepth;

		float *pPos = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Position);
		float *pTex = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Texture0);
		for(int i=0; i<mlIrisCount; ++i)
		{
			const float fT = random(-0.5f, 2.25f);
			const cVector2f vPos = vFlare + vLine * fT;
			float fSizeMul = random(0.33f, 1.0f);
			fSizeMul *= random(0.33f, 1.0f);
			const cVector2f vHalf = vBaseSize * (fSizeMul * (std::abs(fT * 0.25f) + 0.5f));

			float fBright = std::sin(random(0, k2Pif) + fT * fLength * kPif);
			fBright *= random(0.5f, 1.0f);
			SetQuadColor(i, color * (fBright * fBright));

			// Retail draws from one step too many, which leaves some spots blank.
			const int lTileX = (int)(generator() % (unsigned int)(vGrid.x + 1));
			const int lTileY = (int)(generator() % (unsigned int)(vGrid.y + 1));

			for(int j=0; j<4; ++j)
			{
				const float fX = j==0 || j==3 ? 0.0f : 1.0f;
				const float fY = j<2 ? 0.0f : 1.0f;
				const cVector2f vScreen(vPos.x + (fX*2 - 1) * vHalf.x, vPos.y + (fY*2 - 1) * vHalf.y);
				const cVector3f vWorld = vMiddle + vRight * (vScreen.x*2 - 1) + vUp * (1 - vScreen.y*2);
				*pPos++ = vWorld.x; *pPos++ = vWorld.y; *pPos++ = vWorld.z; *pPos++ = 1;
				*pTex++ = (lTileX + fX) / vGrid.x; *pTex++ = (lTileY + fY) / vGrid.y; *pTex++ = 0;
			}
		}
	}

	//////////////////////////////////////////////////////////////////////////
	// LENS FLARE
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cLensFlare::cLensFlare(const tString& asName, cResources *apResources, cGraphics *apGraphics) : iEntity3D(asName)
	{
		mvTypes[eLensFlareType_AnamorphicFlare].mvSize = cVector2f(0.25f, 0.0625f);
		for(int i=0; i<eLensFlareType_LastEnum; ++i)
		{
			mvParts[i] = hplNew(cLensFlarePart, (this, (eLensFlareType)i, apResources, apGraphics));
			AddChild(mvParts[i]);
		}
		UpdateSource();
	}

	cLensFlare::~cLensFlare()
	{
		for(cLensFlarePart *pPart : mvParts)
		{
			RemoveChild(pPart);
			hplDelete(pPart);
		}
	}

	//-----------------------------------------------------------------------

	void cLensFlare::UpdateLogic(float afTimeStep)
	{
		mfFade = cMath::Clamp(mfFade + mfFadeSpeed * afTimeStep, 0.0f, 1.0f);
		if(mbSourceUpdated) UpdateSource();
	}

	//-----------------------------------------------------------------------

	// What the visibility is measured on: a box, or the lamp the flare sits on.
	void cLensFlare::UpdateSource()
	{
		mbSourceUpdated = false;
		cMatrixf mtxLocal = cMatrixf::Identity;
		cVector3f vSize = mvSourceSize;

		cSubMeshEntity *pMesh = mbUseParentMesh ? dynamic_cast<cSubMeshEntity*>(GetEntityParent()) : NULL;
		if(pMesh)
		{
			// Slightly larger, or the lamp itself would hide the box.
			cBoundingVolume *pBV = pMesh->GetBoundingVolume();
			vSize = pBV->GetSize() * 1.02f;
			mtxLocal = cMath::MatrixMul(cMath::MatrixInverse(GetWorldMatrix()), cMath::MatrixTranslate(pBV->GetWorldCenter()));
		}
		for(cLensFlarePart *pPart : mvParts) pPart->SetSource(mtxLocal, vSize);
	}

	//-----------------------------------------------------------------------

	void cLensFlare::SetMaterial(eLensFlareType aType, SharedResourceHandle<cMaterial> apMaterial)
	{
		if(IsType(aType)) mvParts[aType]->SetMaterial(std::move(apMaterial));
	}

	eLensFlareType cLensFlare::GetFirstActiveType()
	{
		for(eLensFlareType type : {eLensFlareType_Halo, eLensFlareType_AnamorphicFlare, eLensFlareType_MultiIris})
			if(mvTypes[type].mbActive && mvParts[type]->GetMaterial()) return type;
		return eLensFlareType_Halo;
	}

	//-----------------------------------------------------------------------

	void cLensFlare::SetInnerFieldOfView(float afAngle)
	{
		mfInnerCos = std::cos(afAngle * 0.5f);
		mfOuterCos = cMath::Min(mfOuterCos, mfInnerCos);
	}
	float cLensFlare::GetInnerFieldOfView(){ return std::acos(mfInnerCos) * 2.0f;}

	void cLensFlare::SetOuterFieldOfView(float afAngle){ mfOuterCos = cMath::Min(std::cos(afAngle * 0.5f), mfInnerCos);}
	float cLensFlare::GetOuterFieldOfView(){ return std::acos(mfOuterCos) * 2.0f;}

	void cLensFlare::SetGlareFieldOfView(float afAngle){ mfGlareCos = std::cos(afAngle * 0.5f);}
	float cLensFlare::GetGlareFieldOfView(){ return std::acos(mfGlareCos) * 2.0f;}

	void cLensFlare::SetSizeChangeBasedOnDistance(float afX){ mfSizeChange = cMath::Clamp(afX, 0.0f, 1.0f);}

	//-----------------------------------------------------------------------

	bool cLensFlare::GetView(cFrustum *apFrustum, cView& aView)
	{
		const cVector3f vPos = GetWorldPosition();
		aView.mvViewPos = cMath::MatrixMul(apFrustum->GetViewMatrix(), vPos);
		aView.mvScreenPos = cVector3f(0);
		if(aView.mvViewPos.z >= -0.001f) return false;
		aView.mvScreenPos = cMath::MatrixMulDivideW(apFrustum->GetProjectionMatrix(), aView.mvViewPos);

		aView.mvToCamera = apFrustum->GetOrigin() - vPos;
		aView.mfDistance = aView.mvToCamera.Length();
		aView.mvToCamera.Normalize();

		// Placed in a map the direction is along the other side of the matrix than
		// on an entity: both as in retail.
		const cMatrixf &mtx = GetWorldMatrix();
		const cVector3f vAxis = HasParent() || GetEntityParent() ?	cVector3f(mtx.m[0][2], mtx.m[1][2], mtx.m[2][2]) :
																	cVector3f(mtx.m[2][0], mtx.m[2][1], mtx.m[2][2]);
		aView.mfFacing = -cMath::Vector3Dot(aView.mvToCamera, vAxis);
		aView.mfFovAmount = (cMath::Clamp(aView.mfFacing, mfOuterCos - kFovEpsilon, mfInnerCos) - mfOuterCos + kFovEpsilon) /
							(mfInnerCos - mfOuterCos + kFovEpsilon);

		aView.mfScale = cMath::Max((1.0f - mfSizeChange) * (-aView.mvViewPos.z - 1.0f) + 1.5f, 0.0f) * 1.5f;
		return true;
	}

	//-----------------------------------------------------------------------

	float cLensFlare::GetEdgeFade(const cView& aView, float afSizeDiv, const cVector2f& avSize)
	{
		const float fSize = aView.mfScale * std::sqrt(avSize.x*avSize.x + avSize.y*avSize.y) / (-aView.mvViewPos.z * afSizeDiv);
		if(fSize <= 0) return 1;
		const float fEdge = cMath::Min(1.0f - std::abs(aView.mvScreenPos.x), 1.0f - std::abs(aView.mvScreenPos.y)) - 0.5f * fSize;
		return fEdge < 0 ? cMath::Max((fEdge + fSize) / fSize, 0.0f) : 1.0f;
	}

	//-----------------------------------------------------------------------

	cColor cLensFlare::CalcColor(eLensFlareType aType, const cView& aView, float afVisibility)
	{
		if(mvTypes[aType].mbActive==false || mvParts[aType]->GetMaterial()==NULL) return cColor(0,0);

		float fAmount = aView.mfFovAmount * GetEdgeFade(aView, 8.0f, mvTypes[GetFirstActiveType()].mvSize);
		if(mvRangeMax.y > 0) fAmount *= Ramp(-aView.mfDistance, -mvRangeMax.y, -mvRangeMax.x);
		if(mvRangeMin.y > 0) fAmount *= Ramp(aView.mfDistance, mvRangeMin.x, mvRangeMin.y);
		fAmount = cMath::Max(fAmount, 0.0f);
		if(aType == eLensFlareType_AnamorphicFlare) fAmount *= fAmount;

		return mvTypes[aType].mColor * mEffectColor *
				(fAmount * mfFade * (mbShrinkWhenOccluded ? 0.5f + 0.5f * afVisibility : afVisibility));
	}

	//-----------------------------------------------------------------------

	// Retail cLensFlare::GetGlare: how much the light shines straight at the player,
	// and the player looks straight at it.
	cColor cLensFlare::CalcGlare(const cView& aView, cFrustum *apFrustum)
	{
		float fGlare = (cMath::Max(aView.mfFacing, mfGlareCos) - mfGlareCos) / (1.0f - mfGlareCos + kFovEpsilon);
		const float fLook = cMath::Vector3Dot(aView.mvToCamera, apFrustum->GetViewMatrix().GetForward());
		fGlare += (cMath::Max(fLook, 0.9125f) - 0.9125f) / 0.0876f * mfGlareStareAt;
		fGlare *= 0.67f - 0.33f * aView.mfFacing;
		if(mvGlareRange.y > 0) fGlare *= Ramp(-aView.mfDistance, -mvGlareRange.y, -mvGlareRange.x);

		return MulRGB(SquareColor(CalcColor(GetFirstActiveType(), aView, 1.0f)), fGlare * mfGlareBrightness);
	}

	//////////////////////////////////////////////////////////////////////////
	// SCRIPT
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cLensFlare::Reflect(IReflection& context)
	{
		using script::ScriptMatrix;
		auto b = context.Class<cLensFlare>("cLensFlare");
		b.Cast<iEntity3D>("iEntity3D");
		b.Adapter<[](cLensFlare*) { return 13; }>("eEntityType GetEntityType()");
		b.Adapter<[](cLensFlare* p) { return script::tID::FromAddress(p); }>("tID GetID()");
		b.Method<&cLensFlare::GetUniqueID>("int GetUniqueID()");
		b.Method<&cLensFlare::UpdateLogic>("void UpdateLogic(float afTimeStep)");
		b.Adapter<[](cLensFlare* p) -> const std::string& { return p->GetName(); }>("const tString& GetName() const");
		b.Method<&cLensFlare::SetName>("void SetName(const tString&in asName)");
		b.Method<&cLensFlare::HasParent>("bool HasParent()");
		b.Method<&cLensFlare::IsActive>("bool IsActive() const");
		b.Method<&cLensFlare::SetActive>("void SetActive(bool abActive)");
		b.Method<&cLensFlare::GetLocalPosition>("cVector3f GetLocalPosition()");
		b.Adapter<[](cLensFlare* p) -> ScriptMatrix& { thread_local ScriptMatrix m; m = ScriptMatrix(static_cast<const cMatrixf&>(p->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
		b.Method<&cLensFlare::GetWorldPosition>("cVector3f GetWorldPosition()");
		b.Adapter<[](cLensFlare* p) -> ScriptMatrix& { thread_local ScriptMatrix m; m = ScriptMatrix(static_cast<const cMatrixf&>(p->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
		b.Method<&cLensFlare::SetPosition>("void SetPosition(const cVector3f&in avPos)");
		b.Adapter<[](cLensFlare* p, const ScriptMatrix& m) -> void { p->SetMatrix(m); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
		b.Method<&cLensFlare::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
		b.Adapter<[](cLensFlare* p, const ScriptMatrix& m) -> void { p->SetWorldMatrix(m); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
		b.Method<&cLensFlare::GetEntityParent>("iEntity3D@ GetEntityParent()");
		b.Method<&cLensFlare::SetVisible>("void SetVisible(bool abVisible)");
		b.Method<&cLensFlare::IsVisible>("bool IsVisible()");
		b.Method<&cLensFlare::IsVisible>("bool GetVisibleVar()");
		b.Method<&cLensFlare::FadeIn>("void FadeIn(float afTime)");
		b.Method<&cLensFlare::FadeOut>("void FadeOut(float afTime)");
		b.Method<&cLensFlare::SetFlareSourceSize>("void SetFlareSourceSize(cVector3f avSize)");
		b.Method<&cLensFlare::GetFlareSourceSize>("cVector3f GetFlareSourceSize()");
		b.Method<&cLensFlare::SetOuterFieldOfView>("void SetOuterFieldOfView(float afAngle)");
		b.Method<&cLensFlare::GetOuterFieldOfView>("float GetOuterFieldOfView()");
		b.Method<&cLensFlare::SetInnerFieldOfView>("void SetInnerFieldOfView(float afAngle)");
		b.Method<&cLensFlare::GetInnerFieldOfView>("float GetInnerFieldOfView()");
		b.Method<&cLensFlare::SetMultiIrisTextureAtlasGrid>("void SetMultiIrisTextureAtlasGrid(cVector2l avMultiIrisGrid)");
		b.Method<&cLensFlare::GetMultiIrisTextureAtlasGrid>("cVector2l GetMultiIrisTextureAtlasGrid()");
		b.Method<&cLensFlare::SetMultiIrisSeed>("void SetMultiIrisSeed(int alSeed)");
		b.Method<&cLensFlare::GetMultiIrisSeed>("int GetMultiIrisSeed()");
		b.Method<&cLensFlare::SetMultiIrisCount>("void SetMultiIrisCount(int alCount)");
		b.Method<&cLensFlare::GetMultiIrisCount>("int GetMultiIrisCount()");
		b.Method<&cLensFlare::SetRangeMax>("void SetRangeMax(float afRangeMaxStart, float afRangeMaxEnd)");
		b.Adapter<[](cLensFlare* p) -> void { p->SetRangeMax(-1, -1); }>("void DisableRangeMax()");
		b.Adapter<[](cLensFlare* p) { return p->GetRangeMax().x; }>("float GetRangeMaxStart()");
		b.Adapter<[](cLensFlare* p) { return p->GetRangeMax().y; }>("float GetRangeMaxEnd()");
		b.Method<&cLensFlare::SetRangeMin>("void SetRangeMin(float afRangeMinStart, float afRangeMinEnd)");
		b.Adapter<[](cLensFlare* p) -> void { p->SetRangeMin(-1, -1); }>("void DisableRangeMin()");
		b.Adapter<[](cLensFlare* p) { return p->GetRangeMin().x; }>("float GetRangeMinStart()");
		b.Adapter<[](cLensFlare* p) { return p->GetRangeMin().y; }>("float GetRangeMinEnd()");
		b.Method<&cLensFlare::SetGlareBrightness>("void SetGlareBrightness(float afBrightness)");
		b.Method<&cLensFlare::GetGlareBrightness>("float GetGlareBrightness()");
		b.Method<&cLensFlare::SetGlareFieldOfView>("void SetGlareFieldOfView(float afAngle)");
		b.Method<&cLensFlare::GetGlareFieldOfView>("float GetGlareFieldOfView()");
		b.Method<&cLensFlare::SetGlareStareAt>("void SetGlareStareAt(float afGlare)");
		b.Method<&cLensFlare::SetGlareRange>("void SetGlareRange(float afRangeMaxStart, float afRangeMaxEnd)");
		b.Adapter<[](cLensFlare* p) { return p->GetGlareRange().x; }>("float GetGlareRangeMaxStart()");
		b.Adapter<[](cLensFlare* p) { return p->GetGlareRange().y; }>("float GetGlareRangeMaxEnd()");
		b.Method<&cLensFlare::SetSizeChangeBasedOnDistance>("void SetSizeChangeBasedOnDistance(float afPercent)");
		b.Method<&cLensFlare::GetSizeChangeBasedOnDistance>("float GetSizeChangeBasedOnDistance()");
		b.Method<&cLensFlare::SetFlareSize>("void SetFlareSize(eLensFlareType aType, cVector2f avSize)");
		b.Method<&cLensFlare::GetFlareSize>("cVector2f GetFlareSize(eLensFlareType aType)");
		b.Method<&cLensFlare::SetFlareColor>("void SetFlareColor(eLensFlareType aType, cColor aValue)");
		b.Method<&cLensFlare::GetFlareColor>("cColor GetFlareColor(eLensFlareType aType)");
		b.Method<&cLensFlare::SetFlareActive>("void SetFlareActive(eLensFlareType aType, bool abValue)");
		b.Method<&cLensFlare::IsFlareActive>("bool IsFlareActive(eLensFlareType aType)");
		b.Method<&cLensFlare::SetUseParentMeshForOcclusion>("void SetUseParentMeshForOcclusion(bool abValue)");
		b.Method<&cLensFlare::GetUseParentMeshForOcclusion>("bool GetUseParentMeshForOcclusion()");
		b.Method<&cLensFlare::SetShrinkWhenOccluded>("void SetShrinkWhenOccluded(bool abValue)");
		b.Method<&cLensFlare::GetShrinkWhenOccluded>("bool GetShrinkWhenOccluded()");
		b.Method<&cLensFlare::SetMultiplyGlareWithMultiIris>("void SetMultiplyGlareWithMultiIris(bool abValue)");
		b.Method<&cLensFlare::GetMultiplyGlareWithMultiIris>("bool GetMultiplyGlareWithMultiIris()");
		b.Method<&cLensFlare::SetBrightness>("void SetBrightness(float afX)");
		b.Method<&cLensFlare::GetBrightness>("float GetBrightness()");
		b.Method<&cLensFlare::GetFirstActiveType>("eLensFlareType GetFirstActiveType()");
		b.Method<&cLensFlare::SetAsPointLight>("void SetAsPointLight()");
	}

	//-----------------------------------------------------------------------

	void cLensFlareIterator::Reflect(IReflection& context)
	{
		auto b = context.Class<cLensFlareIterator>("cLensFlareIterator", asOBJ_REF);
		b.Behaviour(asBEHAVE_ADDREF, "void f()", &script::GenObj<+[](cLensFlareIterator* it) { it->AddRef(); }>);
		b.Behaviour(asBEHAVE_RELEASE, "void f()", &script::GenObj<+[](cLensFlareIterator* it) { it->Release(); }>);
		b.Method<&cLensFlareIterator::HasNext>("bool HasNext()");
		b.Method<&cLensFlareIterator::Next>("cLensFlare@ Next()");
		b.Method<&cLensFlareIterator::PeekNext>("cLensFlare@ PeekNext()");
	}

	//-----------------------------------------------------------------------
}
