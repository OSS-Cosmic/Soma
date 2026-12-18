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

#include "EntityWrapperLightBoxEmitter.h"

#include "EditorWorld.h"
#include "EditorBaseClasses.h"
#include "EditorWindowViewport.h"
#include "EditorHelper.h"

#include <cmath>

//---------------------------------------------------------------------------

// Default box: a 50 x 50 cm, 5 cm deep light panel (X/Y face, thin along Z).
static const cVector3f kDefaultBoxSize(0.5f, 0.5f, 0.05f);

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// ICON ENTITY BOX EMITTER LIGHT
/////////////////////////////////////////////////////////////////////////////

cIconEntityLightBoxEmitter::cIconEntityLightBoxEmitter(iEntityWrapper* apParent) : iIconEntityLight(apParent, "Point")
{
}

bool cIconEntityLightBoxEmitter::Create(const tString& asName)
{
	cWorld* pWorld = mpParent->GetEditorWorld()->GetWorld();
	cLightPoint* pLight = pWorld->CreateLightPoint(asName);
	pLight->SetSourceBox(kDefaultBoxSize);
	mpEntity = pLight;

	return true;
}

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// BOX EMITTER LIGHT TYPE
/////////////////////////////////////////////////////////////////////////////

cEntityWrapperTypeLightBoxEmitter::cEntityWrapperTypeLightBoxEmitter() : iEntityWrapperTypeLight("BoxEmitterLight",
																								  eEditorEntityLightType_BoxEmitter,
																								  eLightSchema_Dual)
{
	// Rotation orients the box; its size is a property, not a scale.
	mScaleType = eScaleType_None;

	AddVec3f(eLightBoxEmitterVec3f_SourceSize, "SourceSize", kDefaultBoxSize);
}

iEntityWrapperData* cEntityWrapperTypeLightBoxEmitter::CreateSpecificData()
{
	return hplNew(cEntityWrapperDataLightBoxEmitter,(this));
}

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// BOX EMITTER LIGHT DATA
/////////////////////////////////////////////////////////////////////////////

cEntityWrapperDataLightBoxEmitter::cEntityWrapperDataLightBoxEmitter(iEntityWrapperType* apType) : iEntityWrapperDataLight(apType)
{
	SetName("BoxEmitterLight");
}

iEntityWrapper* cEntityWrapperDataLightBoxEmitter::CreateSpecificEntity()
{
	return hplNew(cEntityWrapperLightBoxEmitter,(this));
}

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// BOX EMITTER LIGHT : CONSTRUCTORS
/////////////////////////////////////////////////////////////////////////////

cEntityWrapperLightBoxEmitter::cEntityWrapperLightBoxEmitter(iEntityWrapperData* apData) : iEntityWrapperLight(apData)
{
	mvSourceSize = kDefaultBoxSize;
}

cEntityWrapperLightBoxEmitter::~cEntityWrapperLightBoxEmitter()
{
}

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// BOX EMITTER LIGHT : PUBLIC METHODS
/////////////////////////////////////////////////////////////////////////////

bool cEntityWrapperLightBoxEmitter::SetProperty(int alPropID, const cVector3f& avX)
{
	switch(alPropID)
	{
	case eLightBoxEmitterVec3f_SourceSize:
		SetSourceSize(avX);
		break;
	default:
		return iEntityWrapperLight::SetProperty(alPropID, avX);
	}

	return true;
}

bool cEntityWrapperLightBoxEmitter::GetProperty(int alPropID, cVector3f& avX)
{
	switch(alPropID)
	{
	case eLightBoxEmitterVec3f_SourceSize:
		avX = GetSourceSize();
		break;
	default:
		return iEntityWrapperLight::GetProperty(alPropID, avX);
	}

	return true;
}

//---------------------------------------------------------------------------

void cEntityWrapperLightBoxEmitter::SetSourceSize(const cVector3f& avX)
{
	// A box needs all three sides; 1 mm minimum keeps a flat panel a box.
	mvSourceSize = cVector3f(cMath::Max(avX.x, 0.001f), cMath::Max(avX.y, 0.001f), cMath::Max(avX.z, 0.001f));

	((cLightPoint*)mpEngineEntity->GetEntity())->SetSourceBox(mvSourceSize);
}

//---------------------------------------------------------------------------

void cEntityWrapperLightBoxEmitter::SetGobo(const tString& asGoboFilename)
{
	// Same cube-map gobo as a point light, centred on the box.
	Image* pTex = NULL;

	if(asGoboFilename != "" &&
	   cEditorHelper::LoadTextureResource(eEditorTextureResourceType_CubeMap, asGoboFilename, &pTex, msGoboAnimMode, mfGoboAnimFrameTime))
		msGoboFilename = asGoboFilename;
	else
		msGoboFilename = "";

	((cLightPoint*)mpEngineEntity->GetEntity())->SetGoboTexture(pTex);
}

//---------------------------------------------------------------------------

void cEntityWrapperLightBoxEmitter::DrawLightTypeSpecific(cEditorWindowViewport* apViewport, DebugDraw* apFunctions,
														   iEditorEditMode* apEditMode, bool abIsSelected)
{
	if(abIsSelected==false) return;

	// The emitter box (oriented by the light's rotation), then its reach.
	cLightPoint* pLight = (cLightPoint*)mpEngineEntity->GetEntity();
	cVector3f vAxes[3], vHalf;
	if(pLight->GetWorldSourceBox(vAxes, vHalf)==false) return;

	const cVector3f vX = vAxes[0]*vHalf.x, vY = vAxes[1]*vHalf.y, vZ = vAxes[2]*vHalf.z;
	cVector3f vCorners[8];
	for(int i=0; i<8; ++i)
		vCorners[i] = mvPosition + vX*((i&1)?1.0f:-1.0f) + vY*((i&2)?1.0f:-1.0f) + vZ*((i&4)?1.0f:-1.0f);
	// 12 edges: corners differing in exactly one bit.
	for(int i=0; i<8; ++i)
		for(int b=1; b<8; b<<=1)
			if((i & b)==0)
				apFunctions->DebugDrawLine(vCorners[i], vCorners[i|b], cColor(1, 1, 0, 1));

	// Reach from the box: the bounding sphere of the box grown by the reach.
	const float fHalfDiag = vHalf.Length();
	apFunctions->DebugDrawSphere(mvPosition, mfRadius + fHalfDiag, mcolDiffuseColor);
	if(UsesRayTracedLightClass() && IsRayTracedOnly()==false)
	{
		float fReach = GetEffectiveReach();
		if(fReach > 0.0f && fabsf(fReach - mfRadius) > 0.001f)
			apFunctions->DebugDrawSphere(mvPosition, fReach + fHalfDiag,
				cColor(mcolDiffuseColor.r*0.5f, mcolDiffuseColor.g*0.5f, mcolDiffuseColor.b*0.5f, mcolDiffuseColor.a));
	}
}

//---------------------------------------------------------------------------

/////////////////////////////////////////////////////////////////////////////
// BOX EMITTER LIGHT : PROTECTED METHODS
/////////////////////////////////////////////////////////////////////////////

iEngineEntity* cEntityWrapperLightBoxEmitter::CreateSpecificEngineEntity()
{
	return hplNew(cIconEntityLightBoxEmitter,(this));
}

//---------------------------------------------------------------------------
