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

#include "scene/RopeEntity.h"

#include "math/Math.h"

#include "graphics/Graphics.h"
#include "graphics/Material.h"
#include "graphics/VertexBuffer.h"

#include "resources/Resources.h"
#include "resources/MaterialManager.h"

#include "scene/Camera.h"
#include "scene/World.h"
#include "scene/Scene.h"

#include "physics/PhysicsRope.h"

#include <cmath>

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cRopeEntity::cRopeEntity(const tString& asName, cResources *apResources, iPhysicsRope *apRope, int alMaxSegments) : iRenderable(asName)
	{
		mpMaterialManager = apResources->GetMaterialManager();
		
		mColor = cColor(1,1,1,1);

		mpRope = apRope;
		mlMaxSegments = alMaxSegments;

		mfRadius = mpRope->GetParticleRadius();
		mfLengthTileAmount = 1;
		mfLengthTileSize = 1;

		mbApplyTransformToBV = false;

		mlLastUpdateCount = -1;
	}

	cRopeEntity::cRopeEntity(const tString& asName, cResources *apResources,cGraphics *apGraphics,
								iPhysicsRope *apRope, int alMaxSegments) :	cRopeEntity(asName, apResources, apRope, alMaxSegments)
	{
		mpVtxBuffer = new cVertexBuffer(	eVertexBufferType_Hardware, eVertexBufferDrawType_Tri, eVertexBufferUsageType_Dynamic,
																4 * mlMaxSegments, 6 * mlMaxSegments);
		
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Position,eVertexBufferElementFormat_Float,4);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Normal,eVertexBufferElementFormat_Float,3);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Color0,eVertexBufferElementFormat_Float,4);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Texture0,eVertexBufferElementFormat_Float,3);

		for(int i=0; i<mlMaxSegments; ++i)
		{
			cVector3f vTexCoords[4] = {cVector3f(1,1,0),	//Bottom left
										cVector3f(-1,1,0),	//Bottom right
										cVector3f(-1,-1,0),	//Top left
										cVector3f(1,-1,0)};	//Top right

			for(int j=0;j<4;j++)
			{
				mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Position,	0);
				mpVtxBuffer->AddVertexColor(eVertexBufferElement_Color0,	mColor);
				mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Texture0, 0);
				mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Normal,	cVector3f(0,0,1));
			}

			for(int j=0;j<3;j++) mpVtxBuffer->AddIndex(j + i*4);
			for(int j=2;j<5;j++) mpVtxBuffer->AddIndex( (j==4?0:j)  + i*4);
		}

		mpVtxBuffer->Compile(eVertexCompileFlag_CreateTangents);
	}

	//-----------------------------------------------------------------------

	cRopeEntity::~cRopeEntity()
	{
		// mpMaterial (SharedResourceHandle) releases its reference automatically.
		if(mpVtxBuffer) hplDelete(mpVtxBuffer);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cRopeEntity::SetMultiplyAlphaWithColor(bool abX)
	{
		if(mbMultiplyAlphaWithColor == abX) return;

		mbMultiplyAlphaWithColor = abX;
	}

	//-----------------------------------------------------------------------

	void cRopeEntity::SetColor(const cColor &aColor)
	{
		if(mColor == aColor) return;

		mColor = aColor;

		float *pColors = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Color0);

		cColor finalColor = mColor;
		if(mbMultiplyAlphaWithColor)
		{
			finalColor.r = finalColor.r * mColor.a;
			finalColor.g = finalColor.g * mColor.a;
			finalColor.b = finalColor.b * mColor.a;
		}

		for(int i=0; i<mpVtxBuffer->GetVertexNum(); ++i)
		{
			pColors[0] = finalColor.r;
			pColors[1] = finalColor.g;
			pColors[2] = finalColor.b;
			pColors[3] = finalColor.a;
			pColors+=4;
		}
		
		mpVtxBuffer->UpdateData(eVertexElementFlag_Color0,false);
	}

	//-----------------------------------------------------------------------

	void cRopeEntity::SetMaterial(SharedResourceHandle<cMaterial> apMaterial)
	{
		mpMaterial = std::move(apMaterial);
	}

	//-----------------------------------------------------------------------

	cBoundingVolume* cRopeEntity::GetBoundingVolume()
	{
		if(mlLastUpdateCount != mpRope->GetUpdateCount())
		{
			cVector3f vMin(1000000.0f);
			cVector3f vMax(-1000000.0f);

			for (cVerletParticle *pPart : mpRope->GetParticles())
			{
				cMath::ExpandAABB(vMin,vMax, pPart->GetPosition(), pPart->GetPosition());
				// The rope is drawn from the smooth positions, so they must be inside the bounds too
				cMath::ExpandAABB(vMin,vMax, pPart->GetSmoothPosition(), pPart->GetSmoothPosition());
			}
			
			mBoundingVolume.SetLocalMinMax(vMin-cVector3f(mfRadius + 2.0f),vMax+cVector3f(mfRadius + 2.0f));

			mlLastUpdateCount = mpRope->GetUpdateCount();
		}

		return &mBoundingVolume;
	}

	//-----------------------------------------------------------------------

	void cRopeEntity::UpdateGraphicsForFrame(float afFrameTime)
	{
		
	}

	//-----------------------------------------------------------------------

	static inline void SetVec3(float *apPos, const cVector3f &aPos)
	{
		apPos[0] = aPos.x;
		apPos[1] = aPos.y;
		apPos[2] = aPos.z;
	}

	static inline void SetVec4(float *apPos, const cVector3f &aPos)
	{
		apPos[0] = aPos.x;
		apPos[1] = aPos.y;
		apPos[2] = aPos.z;
		apPos[3] = 1;
	}

	//-----------------------------------------------------------------------

	static cVector2f gvPosAdd[4] = {
		//cVector2f (1,1), cVector2f (1,0), cVector2f (-1,0), cVector2f (-1,1)
		cVector2f (1,0), cVector2f (-1,0), cVector2f (-1,1), cVector2f (1,1)
	};

	bool cRopeEntity::UpdateGraphicsForViewport(cFrustum *apFrustum,float afFrameTime)
	{
		float *pPosArray = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Position);
		float *pUvArray = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Texture0);
		float *pNrmArray = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Normal);
		float *pTanArray = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Texture1Tangent);

		float fSegmentLength = mpRope->GetSegmentLength();

		cVector3f vTexCoords[4] = {	
				cVector3f(1,1,0),	//Bottom left
				cVector3f(0,1,0),	//Bottom right
				cVector3f(0,0,0),	//Top left
				cVector3f(1,0,0)	//Top right
		};

		vTexCoords[0].y *= mfLengthTileAmount;
		vTexCoords[1].y *= mfLengthTileAmount;

		int lCount=0;
		cVector3f vPrevPos;
		for (cVerletParticle *pPart : mpRope->GetParticles())
		{
			if(lCount >= mlMaxSegments) break;
			++lCount;


			if(lCount == 1){
				vPrevPos = pPart->GetSmoothPosition();
				continue; 
			}

			/////////////////////////
			//Calculate properties
			cVector3f vPos = pPart->GetSmoothPosition();
			cVector3f vDelta = vPos - vPrevPos;
			float fLength = vDelta.Length();
			// Coincident particles: pick an arbitrary up axis instead of dividing by zero
			cVector3f vUp = fLength > kEpsilonf ? vDelta / fLength : cVector3f(0, 1, 0);
			// Fall back to other axes when the segment is parallel to the view direction,
			// otherwise a zero vector is normalized into NaN geometry.
			cVector3f vTempCross = cMath::Vector3Cross(vUp, apFrustum->GetForward());
			if(vTempCross.SqrLength() < 0.00001f)
			{
				vTempCross = cMath::Vector3Cross(vUp, cVector3f(0, 1, 0));
				if(vTempCross.SqrLength() < 0.00001f)
					vTempCross = cMath::Vector3Cross(vUp, cVector3f(1, 0, 0));
			}
			cVector3f vRight = cMath::Vector3Normalize(vTempCross);
			cVector3f vFwd = cMath::Vector3Cross(vRight, vUp);

			/////////////////////////
			//Update position
			for(int i=0; i<4; ++i)
				SetVec4(&pPosArray[i*4], vPrevPos + vRight * gvPosAdd[i].x*mfRadius + vUp * gvPosAdd[i].y*fLength);
			
			/////////////////////////
			//Update uv
			if(lCount==2 && (fLength < fSegmentLength || fSegmentLength==0))
			{
				//////////////////
				//No segments
				if(fSegmentLength==0)
				{
					float fYAdd = 1 - fLength/ mfLengthTileSize;

					SetVec3(&pUvArray[0*3], vTexCoords[0] - cVector3f(0,fYAdd,0));
					SetVec3(&pUvArray[1*3], vTexCoords[1] - cVector3f(0,fYAdd,0));

					SetVec3(&pUvArray[2*3], vTexCoords[2]);
					SetVec3(&pUvArray[3*3], vTexCoords[3]);
				}
				//////////////////
				//First segment of many
				else
				{
					float fYAdd = (1 - (fLength / fSegmentLength))*mfLengthTileAmount;

					SetVec3(&pUvArray[0*3], vTexCoords[0] - cVector3f(0,fYAdd,0) );
					SetVec3(&pUvArray[1*3], vTexCoords[1] - cVector3f(0,fYAdd,0) );

					SetVec3(&pUvArray[2*3], vTexCoords[2]);
					SetVec3(&pUvArray[3*3], vTexCoords[3]);
				}
			}
			else
			{
				for(int i=0; i<4; ++i)
					SetVec3(&pUvArray[i*3], vTexCoords[i]);
			}

			/////////////////////////
			//Update Normal and Tangent
			for(int i=0; i<4; ++i)
			{
				SetVec3(&pNrmArray[i*3], vFwd);
				SetVec4(&pTanArray[i*4], vRight);
			}
						
			/////////////////////////
			//Update pointers
			pPosArray += 4 * 4;
			pUvArray +=	 3 * 4;
			pNrmArray += 3 * 4;
			pTanArray += 4 * 4;

			/////////////////////////
			//Update misc
			vPrevPos = vPos;
		}

		mpVtxBuffer->SetElementNum((lCount-1) * 6);

		mpVtxBuffer->UpdateData(eVertexElementFlag_Position | eVertexElementFlag_Texture0 | eVertexElementFlag_Texture1 | eVertexElementFlag_Normal, false);

		return true;
	}

	//-----------------------------------------------------------------------

	cMatrixf* cRopeEntity::GetModelMatrix(cFrustum *apFrustum)
	{
		if(apFrustum==NULL)return &GetWorldMatrix();
		
		return NULL;
	}

	//-----------------------------------------------------------------------

	int cRopeEntity::GetMatrixUpdateCount()
	{
		return GetTransformUpdateCount();
	}

	//-----------------------------------------------------------------------

	bool cRopeEntity::IsVisible()
	{
		if(mColor.r <= 0 && mColor.g <= 0 && mColor.b <= 0) return false;

		return mbIsVisible;
	}

	
	//-----------------------------------------------------------------------


	//////////////////////////////////////////////////////////////////////////
	// 3D ROPE
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	// Retail cRopeEntity3D, 0x10072e5b0 (OS X). The last point of a ring repeats the first for the texture seam.
	cRopeEntity3D::cRopeEntity3D(const tString& asName, cResources *apResources, iPhysicsRope *apRope, int alMaxSegments, int alRingSegments)
		: cRopeEntity(asName, apResources, apRope, cMath::Max(alMaxSegments, 2))
	{
		mlRingSegments = cMath::Max(alRingSegments, 4);

		const int lVertexNum = mlMaxSegments * mlRingSegments;
		const int lIndexNum = (mlMaxSegments-1)*(mlRingSegments-1)*6 + (mlRingSegments-3)*6;
		mpVtxBuffer = new cVertexBuffer(eVertexBufferType_Hardware, eVertexBufferDrawType_Tri, eVertexBufferUsageType_Dynamic, lVertexNum, lIndexNum);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Position,eVertexBufferElementFormat_Float,4);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Normal,eVertexBufferElementFormat_Float,3);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Color0,eVertexBufferElementFormat_Float,4);
		mpVtxBuffer->CreateElementArray(eVertexBufferElement_Texture0,eVertexBufferElementFormat_Float,3);

		for(int i=0; i<lVertexNum; ++i)
		{
			mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Position,	0);
			mpVtxBuffer->AddVertexColor(eVertexBufferElement_Color0,	mColor);
			mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Texture0,	0);
			mpVtxBuffer->AddVertexVec3f(eVertexBufferElement_Normal,	cVector3f(0,0,1));
		}

		auto addTriangle = [&](int a, int b, int c) {
			mpVtxBuffer->AddIndex(a);
			mpVtxBuffer->AddIndex(b);
			mpVtxBuffer->AddIndex(c);
		};
		for(int i=0; i<mlMaxSegments-1; ++i)
		for(int j=0; j<mlRingSegments-1; ++j)
		{
			const int lRing = i*mlRingSegments + j, lNextRing = lRing + mlRingSegments;
			addTriangle(lRing, lNextRing, lRing+1);
			addTriangle(lNextRing, lNextRing+1, lRing+1);
		}
		const int lLastRing = (mlMaxSegments-1)*mlRingSegments;
		for(int j=2; j<mlRingSegments-1; ++j)
		{
			addTriangle(0, j-1, j);
			addTriangle(lLastRing, lLastRing+j, lLastRing+j-1);
		}

		mpVtxBuffer->Compile(eVertexCompileFlag_CreateTangents);
	}

	//-----------------------------------------------------------------------

	cVector3f cRopeEntity3D::GetCurvePosition(float afT, cVector3f& avTangent) const
	{
		const int lLast = (int)mvBasePositions.size() - 1;
		const float fPos = afT * lLast;
		const int lIdx = (int)fPos;
		const float t = fPos - lIdx;
		auto point = [&](int alAdd) -> const cVector3f& { return mvBasePositions[cMath::Clamp(lIdx + alAdd, 0, lLast)]; };
		const cVector3f &p0 = point(-1), &p1 = point(0), &p2 = point(1), &p3 = point(2);

		// Catmull-Rom
		const cVector3f a = p0*-0.5f + p1*1.5f - p2*1.5f + p3*0.5f;
		const cVector3f b = p0 - p1*2.5f + p2*2.0f - p3*0.5f;
		const cVector3f c = (p2 - p0)*0.5f;
		avTangent = a*(3*t*t) + b*(2*t) + c;
		return ((a*t + b)*t + c)*t + p1;
	}

	//-----------------------------------------------------------------------

	void cRopeEntity3D::UpdateGraphicsForFrame(float afFrameTime)
	{
		if(mlGeometryUpdateCount == mpRope->GetUpdateCount()) return;
		mlGeometryUpdateCount = mpRope->GetUpdateCount();

		mpRope->CalculateSmoothPositions();
		mvBasePositions.clear();
		for(cVerletParticle *pPart : mpRope->GetParticles()) mvBasePositions.push_back(pPart->GetSmoothPosition());

		float *pPos = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Position);
		float *pUv = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Texture0);
		float *pNrm = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Normal);
		float *pTan = mpVtxBuffer->GetFloatArray(eVertexBufferElement_Texture1Tangent);

		// The texture keeps its proportions: one repeat along is one circumference.
		const float fUStep = mfUVScale / (mlRingSegments-1);
		const float fVStep = mfUVScale * mpRope->GetTotalLength() / ((mlMaxSegments-1) * k2Pif * cMath::Max(mfRadius, kEpsilonf));

		cVector3f vUp(0,1,0), vRight(1,0,0);
		for(int i=0; i<mlMaxSegments; ++i)
		{
			cVector3f vTangent;
			const cVector3f vCenter = GetCurvePosition((float)i / (mlMaxSegments-1), vTangent);
			if(vTangent.Length() > kEpsilonf) vUp = cMath::Vector3Normalize(vTangent);

			// Carry the ring's direction along the curve, so that the tube does not twist.
			vRight = vRight - vUp * cMath::Vector3Dot(vRight, vUp);
			if(vRight.Length() < 0.01f)
			{
				vRight = std::abs(vUp.x) < 0.9f ? cVector3f(1,0,0) : cVector3f(0,0,1);
				vRight = vRight - vUp * cMath::Vector3Dot(vRight, vUp);
			}
			vRight.Normalize();
			const cVector3f vForward = cMath::Vector3Cross(vRight, vUp);

			for(int j=0; j<mlRingSegments; ++j)
			{
				const float fAngle = k2Pif * j / (mlRingSegments-1);
				const cVector3f vNormal = vRight*std::cos(fAngle) + vForward*std::sin(fAngle);

				SetVec4(pPos, vCenter + vNormal*mfRadius);
				SetVec3(pNrm, vNormal);
				SetVec4(pTan, cMath::Vector3Cross(vNormal, vUp));
				SetVec3(pUv, cVector3f(j*fUStep, i*fVStep, 0));
				pPos += 4; pNrm += 3; pTan += 4; pUv += 3;
			}
		}

		mpVtxBuffer->UpdateData(eVertexElementFlag_Position | eVertexElementFlag_Texture0 | eVertexElementFlag_Texture1 | eVertexElementFlag_Normal, false);
	}

	//-----------------------------------------------------------------------
}

//-----------------------------------------------------------------------
// Script reflection

#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"

namespace hpl {

void cRopeEntity::Reflect(IReflection& context) {
  auto binding = context.Class<cRopeEntity>("iRopeEntity");
  binding.Adapter<[](cRopeEntity* p) { return script::tID::FromAddress(p); }>("tID GetID()");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cRopeEntity::GetUniqueID>("int GetUniqueID()");
  binding.Adapter<[](cRopeEntity* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cRopeEntity::IsActive>("bool IsActive() const");
  binding.Method<&cRopeEntity::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cRopeEntity::IsVisible>("bool IsVisible()");
  binding.Method<&cRopeEntity::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cRopeEntity::GetVisibleVar>("bool GetVisibleVar()");
  binding.Method<&cRopeEntity::IsSaved>("bool GetScriptableIsSaved()");
  binding.Method<&cRopeEntity::SetIsSaved>("void SetScriptableIsSaved(bool abX)");
  binding.Adapter<[](cRopeEntity* self, int flag, bool set) { self->SetRenderFlagBit(flag, set); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cRopeEntity* self, int flag) -> bool { return self->GetRenderFlagBit(flag); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Method<&cRopeEntity::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cRopeEntity::GetPhysicsRope>("iPhysicsRope@ GetPhysicsRope()");
  binding.Method<&cRopeEntity::GetMaterial>("cMaterial@ GetMaterial()");
  binding.Adapter<[](cRopeEntity* self, cMaterial* material) { self->SetMaterial(RetainResource(material)); }>("void SetMaterial(cMaterial@ apMaterial)");
  binding.Method<&cRopeEntity::SetColor>("void SetColor(const cColor &in aColor)");
  binding.Method<&cRopeEntity::GetColor>("const cColor& GetColor()");
  binding.Method<&cRopeEntity::SetRadius>("void SetRadius(float afX)");
  binding.Method<&cRopeEntity::GetRadius>("float GetRadius()");
}

} // namespace hpl
