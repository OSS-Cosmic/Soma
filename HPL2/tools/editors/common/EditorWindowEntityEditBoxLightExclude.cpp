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

#include "EditorWindowEntityEditBoxLightExclude.h"
#include "EditorHelper.h"
#include "EditorWorld.h"
#include "EntityWrapperLightExclude.h"
#include "EditorInput.h"

#include <algorithm>

//----------------------------------------------------------------------------

cEditorWindowEntityEditBoxLightExclude::cEditorWindowEntityEditBoxLightExclude(cEditorEditModeSelect* apEditMode, cEntityWrapperLightExclude* apBox) : cEditorWindowEntityEditBox(apEditMode,apBox)
{
	mpBox = apBox;
}

cEditorWindowEntityEditBoxLightExclude::~cEditorWindowEntityEditBoxLightExclude()
{
}

//----------------------------------------------------------------------------

void cEditorWindowEntityEditBoxLightExclude::Create()
{
	cWidgetTab* pTabGeneral = mpTabs->AddTab(_W("General"));
	cWidgetTab* pTab = mpTabs->AddTab(_W("Light Exclude"));

	AddPropertyName(pTabGeneral);
	AddPropertyActive(pTabGeneral);
	AddPropertyPosition(pTabGeneral);
	AddPropertyScale(pTabGeneral);
	mpInpScale->SetLabel(_W("Size"));

	cVector3f vPos = cVector3f(10,10,0.1f);
	mpInpName->SetPosition(vPos);
	vPos.y += mpInpName->GetSize().y+5;
	mpInpActive->SetPosition(vPos);
	vPos.y += mpInpActive->GetSize().y+5;
	mpInpPosition->SetPosition(vPos);
	vPos.y += mpInpPosition->GetSize().y+5;
	mpInpScale->SetPosition(vPos);

	vPos = cVector3f(10,10,0.1f);
	mpInpLights = CreateInputString(vPos, _W("Lights (names, * ? wildcards)"), "", pTab, 180);
	vPos.y += mpInpLights->GetSize().y+5;
	mpInpLightPicker = CreateInputEnum(vPos, _W("Add light"), "", tWStringList(), pTab, 180);
	mpInpLightPicker->SetMaxShownItems(20);
	vPos.y += mpInpLightPicker->GetSize().y+10;
	mpInpShadow = CreateInputBool(vPos, _W("Exclude shadow (box casts no shadow)"), "", pTab);
	vPos.y += mpInpShadow->GetSize().y+5;
	mpInpBounce = CreateInputBool(vPos, _W("Exclude bounce (box does not glow in GI)"), "", pTab);

	FillLightPicker();
}

//----------------------------------------------------------------------------

void cEditorWindowEntityEditBoxLightExclude::FillLightPicker()
{
	tStringVec vNames;
	tEntityWrapperMap& mapEntities = mpEditor->GetActiveEditorWorld()->GetEntities();
	for(tEntityWrapperMapIt it = mapEntities.begin(); it != mapEntities.end(); ++it)
	{
		iEntityWrapper* pEnt = it->second;
		if(pEnt && pEnt->GetTypeID()==eEditorEntityType_Light)
			vNames.push_back(pEnt->GetName());
	}
	std::sort(vNames.begin(), vNames.end());

	mpInpLightPicker->ClearValues();
	mpInpLightPicker->AddValue(_W("(pick a light to add)"));
	for(const tString& sName : vNames)
		mpInpLightPicker->AddValue(cString::To16Char(sName));
	mpInpLightPicker->SetValue(0, false);
}

//----------------------------------------------------------------------------

void cEditorWindowEntityEditBoxLightExclude::OnUpdate(float afTimeStep)
{
	cEditorWindowEntityEditBox::OnUpdate(afTimeStep);

	mpInpLights->SetValue(cString::To16Char(mpBox->GetLights()), false);
	mpInpShadow->SetValue(mpBox->GetExcludeShadow(), false);
	mpInpBounce->SetValue(mpBox->GetExcludeBounce(), false);
}

//----------------------------------------------------------------------------

bool cEditorWindowEntityEditBoxLightExclude::WindowSpecificInputCallback(iEditorInput* apInput)
{
	if(cEditorWindowEntityEditBox::WindowSpecificInputCallback(apInput))
		return true;

	iEditorAction* pAction = NULL;

	if(apInput==mpInpLights)
	{
		pAction = mpEntity->CreateSetPropertyActionString(eLightExcludeStr_Lights, cString::To8Char(mpInpLights->GetValue()));
	}
	else if(apInput==mpInpLightPicker)
	{
		int lIdx = mpInpLightPicker->GetValue();
		if(lIdx <= 0) return true;
		tString sName = cString::To8Char(mpInpLightPicker->GetEnumValue(lIdx));
		mpInpLightPicker->SetValue(0, false);

		// Append unless already listed.
		tString sSeparators = " ,";
		tStringVec vNames;
		cString::GetStringVec(mpBox->GetLights(), vNames, &sSeparators);
		if(std::find(vNames.begin(), vNames.end(), sName) != vNames.end()) return true;
		tString sLights = mpBox->GetLights();
		if(sLights != "") sLights += " ";
		sLights += sName;
		pAction = mpEntity->CreateSetPropertyActionString(eLightExcludeStr_Lights, sLights);
	}
	else if(apInput==mpInpShadow)
	{
		pAction = mpEntity->CreateSetPropertyActionBool(eLightExcludeBool_Shadow, mpInpShadow->GetValue());
	}
	else if(apInput==mpInpBounce)
	{
		pAction = mpEntity->CreateSetPropertyActionBool(eLightExcludeBool_Bounce, mpInpBounce->GetValue());
	}
	else
		return false;

	mpEditor->AddAction(pAction);
	return true;
}
