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

#include "EntityWrapperLightExclude.h"
#include "EditorWorld.h"
#include "EditorHelper.h"
#include "EntityIcon.h"
#include "EditorWindowEntityEditBoxLightExclude.h"

//------------------------------------------------------------------------------

cEntityWrapperTypeLightExclude::cEntityWrapperTypeLightExclude() : iEntityWrapperType(eEditorEntityType_LightExclude, _W("LightExclude"), "LightExclude")
{
	// Axis-aligned box: the shaders test world AABBs.
	mbCanRotate = false;

	AddString(eLightExcludeStr_Lights, "Lights", "");
	AddBool(eLightExcludeBool_Shadow, "ExcludeShadow", false);
	AddBool(eLightExcludeBool_Bounce, "ExcludeBounce", true);
}

iEntityWrapperData* cEntityWrapperTypeLightExclude::CreateSpecificData()
{
	return hplNew(cEntityWrapperDataLightExclude, (this));
}

//------------------------------------------------------------------------------

cEntityWrapperDataLightExclude::cEntityWrapperDataLightExclude(iEntityWrapperType* apType) : iEntityWrapperData(apType)
{
}

iEntityWrapper* cEntityWrapperDataLightExclude::CreateSpecificEntity()
{
	return hplNew(cEntityWrapperLightExclude,(this));
}

//------------------------------------------------------------------------------

cEntityWrapperLightExclude::cEntityWrapperLightExclude(iEntityWrapperData* apData) : iEntityWrapper(apData)
{
	mbExcludeShadow = false;
	mbExcludeBounce = true;
	mpBox = NULL;
}

cEntityWrapperLightExclude::~cEntityWrapperLightExclude()
{
	// The editor world outlives its entities (cEditorWorld clears them first).
	if(mpBox)
		GetEditorWorld()->GetWorld()->DestroyLightExcludeBox(mpBox);
}

//------------------------------------------------------------------------------

bool cEntityWrapperLightExclude::GetProperty(int alPropID, bool& abX)
{
	if(iEntityWrapper::GetProperty(alPropID, abX))
		return true;

	switch(alPropID)
	{
	case eLightExcludeBool_Shadow: abX = GetExcludeShadow(); break;
	case eLightExcludeBool_Bounce: abX = GetExcludeBounce(); break;
	default: return false;
	}
	return true;
}

bool cEntityWrapperLightExclude::GetProperty(int alPropID, tString& asX)
{
	if(iEntityWrapper::GetProperty(alPropID, asX))
		return true;

	switch(alPropID)
	{
	case eLightExcludeStr_Lights: asX = GetLights(); break;
	default: return false;
	}
	return true;
}

bool cEntityWrapperLightExclude::SetProperty(int alPropID, const bool& abX)
{
	if(iEntityWrapper::SetProperty(alPropID, abX))
		return true;

	switch(alPropID)
	{
	case eLightExcludeBool_Shadow: SetExcludeShadow(abX); break;
	case eLightExcludeBool_Bounce: SetExcludeBounce(abX); break;
	default: return false;
	}
	return true;
}

bool cEntityWrapperLightExclude::SetProperty(int alPropID, const tString& asX)
{
	if(iEntityWrapper::SetProperty(alPropID, asX))
		return true;

	switch(alPropID)
	{
	case eLightExcludeStr_Lights: SetLights(asX); break;
	default: return false;
	}
	return true;
}

//------------------------------------------------------------------------------

void cEntityWrapperLightExclude::SetLights(const tString& asX)
{
	msLights = asX;
	SyncBox();
}

void cEntityWrapperLightExclude::SetExcludeShadow(bool abX)
{
	mbExcludeShadow = abX;
	SyncBox();
}

void cEntityWrapperLightExclude::SetExcludeBounce(bool abX)
{
	mbExcludeBounce = abX;
	SyncBox();
}

void cEntityWrapperLightExclude::OnSetActive(bool abX)
{
	iEntityWrapper::OnSetActive(abX);
	SyncBox();
}

void cEntityWrapperLightExclude::UpdateEntity()
{
	iEntityWrapper::UpdateEntity();
	SyncBox();
}

void cEntityWrapperLightExclude::SyncBox()
{
	cWorld* pWorld = GetEditorWorld()->GetWorld();
	if(mpBox==NULL)
		mpBox = pWorld->CreateLightExcludeBox(msName);

	cMatrixf mtxTransform = cMath::MatrixTranslate(mvPosition);
	mpBox->SetBox(mtxTransform, mvScale);
	mpBox->SetLights(msLights);
	mpBox->SetExcludeShadow(mbExcludeShadow);
	mpBox->SetExcludeBounce(mbExcludeBounce);
	mpBox->SetActive(IsActive());
}

//------------------------------------------------------------------------------

cEditorWindowEntityEditBox* cEntityWrapperLightExclude::CreateEditBox(cEditorEditModeSelect* apEditMode)
{
	return hplNew(cEditorWindowEntityEditBoxLightExclude,(apEditMode,this));
}

cEntityIcon* cEntityWrapperLightExclude::CreateIcon()
{
	return hplNew(cEntityIcon, (this, "LightExclude"));
}

//------------------------------------------------------------------------------

void cEntityWrapperLightExclude::Draw(cEditorWindowViewport* apViewport, DebugDraw* apFunctions, iEditorEditMode* apEditMode, bool abIsSelected, const cColor& aHighlightCol, const cColor& aDisabledCol)
{
	if(cEditorHelper::GetVisibilityTypeState(eEditorVisibilityType_Areas) == false)
		return;

	iEntityWrapper::Draw(apViewport, apFunctions, apEditMode, abIsSelected, aHighlightCol, aDisabledCol);

	// Orange: shadow and bounce. Yellow: bounce only. Red: shadow only.
	cColor col = mbExcludeShadow ? (mbExcludeBounce ? cColor(1,0.6f,0,1) : cColor(1,0.25f,0.2f,1))
								 : cColor(1,0.9f,0.2f,1);
	if(abIsSelected) col = aHighlightCol;
	else if(IsActive()==false) col = aDisabledCol;

	DebugDraw::DebugDrawOptions options;
	options.m_transform = cMath::MatrixTranslate(mvPosition);
	cVector3f vHalf = mvScale*0.5f;
	apFunctions->DebugDrawBoxMinMax(vHalf*-1, vHalf, col, options);
}
