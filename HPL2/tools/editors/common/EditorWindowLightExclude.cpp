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

#include "EditorWindowLightExclude.h"
#include "EditorEditModeLightExclude.h"
#include "EditorInput.h"

//---------------------------------------------------------------------------

cEditorWindowLightExclude::cEditorWindowLightExclude(cEditorEditModeLightExclude* apEditMode) : iEditModeObjectCreatorWindow(apEditMode)
{
}

//---------------------------------------------------------------------------

tString cEditorWindowLightExclude::GetLights() { return cString::To8Char(mpInpLights->GetValue()); }
bool cEditorWindowLightExclude::GetExcludeShadow() { return mpInpShadow->GetValue(); }
bool cEditorWindowLightExclude::GetExcludeBounce() { return mpInpBounce->GetValue(); }

//---------------------------------------------------------------------------

void cEditorWindowLightExclude::OnInitLayout()
{
	mpBGFrame->SetSize(cVector2f(200,600));
	mpBGFrame->SetClipActive(false);

	cVector3f vPos = cVector3f(15,15,0.1f);

	mpInpLights = CreateInputString(vPos, _W("Lights"), "", mpBGFrame, 170);
	vPos.y += mpInpLights->GetSize().y+5;
	mpInpShadow = CreateInputBool(vPos, _W("Exclude shadow"), "", mpBGFrame);
	vPos.y += mpInpShadow->GetSize().y+5;
	mpInpBounce = CreateInputBool(vPos, _W("Exclude bounce"), "", mpBGFrame);
	mpInpBounce->SetValue(true, false);
}
