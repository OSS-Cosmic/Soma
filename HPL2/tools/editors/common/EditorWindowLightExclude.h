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

#ifndef HPLEDITOR_EDITOR_WINDOW_LIGHT_EXCLUDE_H
#define HPLEDITOR_EDITOR_WINDOW_LIGHT_EXCLUDE_H

#include "EditorWindow.h"

//----------------------------------------------------------

class cEditorEditModeLightExclude;

//----------------------------------------------------------

// Creation panel of the light exclusion edit mode: the values new boxes get.
class cEditorWindowLightExclude : public iEditModeObjectCreatorWindow
{
public:
	cEditorWindowLightExclude(cEditorEditModeLightExclude* apEditMode);

	tString GetLights();
	bool GetExcludeShadow();
	bool GetExcludeBounce();

protected:
	void OnInit(){}
	void OnInitLayout();
	void OnLoadLevel(){}
	void OnUpdate(float afTimeStep){}

	////////////////////////////////////////////////////
	// Data
	cEditorInputText* mpInpLights;
	cEditorInputBool* mpInpShadow;
	cEditorInputBool* mpInpBounce;
};

//----------------------------------------------------------

#endif // HPLEDITOR_EDITOR_WINDOW_LIGHT_EXCLUDE_H
