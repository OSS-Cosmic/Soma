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

#include "EntityWrapperLightCylinder.h"

#include "EditorWorld.h"
#include "EditorBaseClasses.h"
#include "EditorWindowViewport.h"
#include "EditorHelper.h"

#include <cmath>

//---------------------------------------------------------------------------

// Default tube: a standard 4 ft fluorescent lamp (T8: 1.2 m long, ~26 mm across).
static constexpr float kDefaultTubeLength = 1.2f;

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// ICON ENTITY CYLINDER LIGHT
/////////////////////////////////////////////////////////////////////////////

cIconEntityLightCylinder::cIconEntityLightCylinder(iEntityWrapper* apParent) : iIconEntityLight(apParent, "Point")
{
}

bool cIconEntityLightCylinder::Create(const tString& asName)
{
	cWorld* pWorld = mpParent->GetEditorWorld()->GetWorld();
	cLightPoint* pLight = pWorld->CreateLightPoint(asName);
	pLight->SetSourceLength(kDefaultTubeLength);
	mpEntity = pLight;

	return true;
}

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// CYLINDER LIGHT TYPE
/////////////////////////////////////////////////////////////////////////////

cEntityWrapperTypeLightCylinder::cEntityWrapperTypeLightCylinder() : iEntityWrapperTypeLight("CylinderLight",
																							  eEditorEntityLightType_Cylinder,
																							  eLightSchema_Dual)
{
	// Rotation orients the tube; its length is a property, not a scale.
	mScaleType = eScaleType_None;

	AddFloat(eLightCylinderFloat_SourceLength, "SourceLength", kDefaultTubeLength);
	AddBool(eLightCylinderBool_CapEnds, "CapEnds", false);
}

iEntityWrapperData* cEntityWrapperTypeLightCylinder::CreateSpecificData()
{
	return hplNew(cEntityWrapperDataLightCylinder,(this));
}

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// CYLINDER LIGHT DATA
/////////////////////////////////////////////////////////////////////////////

cEntityWrapperDataLightCylinder::cEntityWrapperDataLightCylinder(iEntityWrapperType* apType) : iEntityWrapperDataLight(apType)
{
	SetName("CylinderLight");
}

iEntityWrapper* cEntityWrapperDataLightCylinder::CreateSpecificEntity()
{
	return hplNew(cEntityWrapperLightCylinder,(this));
}

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// CYLINDER LIGHT : CONSTRUCTORS
/////////////////////////////////////////////////////////////////////////////

cEntityWrapperLightCylinder::cEntityWrapperLightCylinder(iEntityWrapperData* apData) : iEntityWrapperLight(apData)
{
	mfSourceLength = kDefaultTubeLength;
	mbCapEnds = false;
}

cEntityWrapperLightCylinder::~cEntityWrapperLightCylinder()
{
}

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// CYLINDER LIGHT : PUBLIC METHODS
/////////////////////////////////////////////////////////////////////////////

bool cEntityWrapperLightCylinder::SetProperty(int alPropID, const float& afX)
{
	switch(alPropID)
	{
	case eLightCylinderFloat_SourceLength:
		SetSourceLength(afX);
		break;
	default:
		return iEntityWrapperLight::SetProperty(alPropID, afX);
	}

	return true;
}

bool cEntityWrapperLightCylinder::GetProperty(int alPropID, float& afX)
{
	switch(alPropID)
	{
	case eLightCylinderFloat_SourceLength:
		afX = GetSourceLength();
		break;
	default:
		return iEntityWrapperLight::GetProperty(alPropID, afX);
	}

	return true;
}

//---------------------------------------------------------------------------

bool cEntityWrapperLightCylinder::SetProperty(int alPropID, const bool& abX)
{
	switch(alPropID)
	{
	case eLightCylinderBool_CapEnds:
		SetCapEnds(abX);
		break;
	default:
		return iEntityWrapperLight::SetProperty(alPropID, abX);
	}

	return true;
}

bool cEntityWrapperLightCylinder::GetProperty(int alPropID, bool& abX)
{
	switch(alPropID)
	{
	case eLightCylinderBool_CapEnds:
		abX = GetCapEnds();
		break;
	default:
		return iEntityWrapperLight::GetProperty(alPropID, abX);
	}

	return true;
}

//---------------------------------------------------------------------------

void cEntityWrapperLightCylinder::SetCapEnds(bool abX)
{
	mbCapEnds = abX;

	((cLightPoint*)mpEngineEntity->GetEntity())->SetCapEnds(mbCapEnds);
}

//---------------------------------------------------------------------------

void cEntityWrapperLightCylinder::SetSourceLength(float afX)
{
	mfSourceLength = afX > 0.0f ? afX : 0.0f;

	((cLightPoint*)mpEngineEntity->GetEntity())->SetSourceLength(mfSourceLength);
}

//---------------------------------------------------------------------------

void cEntityWrapperLightCylinder::SetGobo(const tString& asGoboFilename)
{
	// Same cube-map gobo as a point light, centred on the tube's midpoint.
	Image* pTex = NULL;

	if(asGoboFilename != "" &&
	   cEditorHelper::LoadTextureResource(eEditorTextureResourceType_CubeMap, asGoboFilename, &pTex, msGoboAnimMode, mfGoboAnimFrameTime))
		msGoboFilename = asGoboFilename;
	else
		msGoboFilename = "";

	((cLightPoint*)mpEngineEntity->GetEntity())->SetGoboTexture(pTex);
}

//---------------------------------------------------------------------------

void cEntityWrapperLightCylinder::DrawLightTypeSpecific(cEditorWindowViewport* apViewport, DebugDraw* apFunctions,
														 iEditorEditMode* apEditMode, bool abIsSelected)
{
	if(abIsSelected==false) return;

	// The tube (at its radius), then its reach.
	cMatrixf mtx = ((cLightPoint*)mpEngineEntity->GetEntity())->GetWorldMatrix();
	cVector3f vAxis(mtx.m[0][0], mtx.m[1][0], mtx.m[2][0]);
	cVector3f vSide(mtx.m[0][1], mtx.m[1][1], mtx.m[2][1]);
	cVector3f vUp(mtx.m[0][2], mtx.m[1][2], mtx.m[2][2]);
	vAxis.Normalize();
	vSide.Normalize();
	vUp.Normalize();

	const cVector3f vHalf = vAxis * (mfSourceLength * 0.5f);
	const cVector3f vA = mvPosition - vHalf;
	const cVector3f vB = mvPosition + vHalf;

	// The capsule bounce rays hit (engine default when none is authored); a
	// thin tube is invisible at its real radius, so draw at least 2 cm.
	const float fTubeRadius = cMath::Max(GetEmitterRadius(), 0.02f);

	// End rings plus four lengthwise lines.
	const int kSegments = 12;
	cVector3f vPrevA, vPrevB;
	for(int i=0; i<=kSegments; ++i)
	{
		const float fAngle = (float)i / (float)kSegments * k2Pif;
		const cVector3f vOffset = (vSide * std::cos(fAngle) + vUp * std::sin(fAngle)) * fTubeRadius;
		const cVector3f vRingA = vA + vOffset;
		const cVector3f vRingB = vB + vOffset;
		if(i > 0)
		{
			apFunctions->DebugDrawLine(vPrevA, vRingA, mcolDiffuseColor);
			apFunctions->DebugDrawLine(vPrevB, vRingB, mcolDiffuseColor);
		}
		if(i % (kSegments/4) == 0 && i < kSegments)
			apFunctions->DebugDrawLine(vRingA, vRingB, mcolDiffuseColor);
		vPrevA = vRingA;
		vPrevB = vRingB;
	}

	// Reach: a capsule around the tube — a sphere at each end joined by lines.
	auto drawReach = [&](float afReach, const cColor& aCol)
	{
		apFunctions->DebugDrawSphere(vA, afReach, aCol);
		apFunctions->DebugDrawSphere(vB, afReach, aCol);
		apFunctions->DebugDrawLine(vA + vSide*afReach, vB + vSide*afReach, aCol);
		apFunctions->DebugDrawLine(vA - vSide*afReach, vB - vSide*afReach, aCol);
		apFunctions->DebugDrawLine(vA + vUp*afReach, vB + vUp*afReach, aCol);
		apFunctions->DebugDrawLine(vA - vUp*afReach, vB - vUp*afReach, aCol);
	};
	drawReach(mfRadius, mcolDiffuseColor);

	// Ray traced: the light grid culls at the reach, which can differ from the retail radius.
	if(UsesRayTracedLightClass() && IsRayTracedOnly()==false)
	{
		float fReach = GetEffectiveReach();
		if(fReach > 0.0f && fabsf(fReach - mfRadius) > 0.001f)
			drawReach(fReach, cColor(mcolDiffuseColor.r*0.5f, mcolDiffuseColor.g*0.5f, mcolDiffuseColor.b*0.5f, mcolDiffuseColor.a));
	}
}

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// CYLINDER LIGHT : PROTECTED METHODS
/////////////////////////////////////////////////////////////////////////////

iEngineEntity* cEntityWrapperLightCylinder::CreateSpecificEngineEntity()
{
	return hplNew(cIconEntityLightCylinder,(this));
}

//---------------------------------------------------------------------------
