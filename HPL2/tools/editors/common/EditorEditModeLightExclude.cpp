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

#include "EditorEditModeLightExclude.h"
#include "EditorBaseClasses.h"
#include "EditorWindowLightExclude.h"
#include "EntityWrapperLightExclude.h"
#include "EditorWorld.h"

//------------------------------------------------------------------------------

cEditorEditModeLightExclude::cEditorEditModeLightExclude(iEditorBase* apEditor,
										   iEditorWorld* apEditorWorld) : iEditorEditModeObjectCreator(apEditor, "LightExclude", apEditorWorld)
{
}

//------------------------------------------------------------------------------

iEditorWindow* cEditorEditModeLightExclude::CreateSpecificWindow()
{
	return hplNew(cEditorWindowLightExclude,(this));
}

//------------------------------------------------------------------------------

bool cEditorEditModeLightExclude::SetUpCreationData(iEntityWrapperData* apData)
{
	if(iEditorEditModeObjectCreator::SetUpCreationData(apData)==false)
		return false;

	cEditorWindowLightExclude* pWin = (cEditorWindowLightExclude*)mpWindow;
	apData->SetString(eLightExcludeStr_Lights, pWin->GetLights());
	apData->SetBool(eLightExcludeBool_Shadow, pWin->GetExcludeShadow());
	apData->SetBool(eLightExcludeBool_Bounce, pWin->GetExcludeBounce());

	return true;
}

//------------------------------------------------------------------------------

void cEditorEditModeLightExclude::CreateTypes()
{
	mvTypes.push_back(hplNew(cEntityWrapperTypeLightExclude,()));
}
