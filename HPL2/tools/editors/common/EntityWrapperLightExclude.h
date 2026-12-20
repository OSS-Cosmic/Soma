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

#ifndef HPLEDITOR_ENTITY_WRAPPER_LIGHT_EXCLUDE_H
#define HPLEDITOR_ENTITY_WRAPPER_LIGHT_EXCLUDE_H

#include "EntityWrapper.h"

//---------------------------------------------------------------

// A light exclusion box: an axis-aligned world box that the lights it names
// treat specially (cLightExcludeBox, LightExclude.slang). Shadow: their
// shadow rays ignore geometry inside it. Bounce: surfaces inside it get none
// of their light in GI. Saved as <LightExclude> (hpm Area track).

#define LightExcludePropIdStart 3000

enum eLightExcludeBool
{
	eLightExcludeBool_Shadow = LightExcludePropIdStart,
	eLightExcludeBool_Bounce,

	eLightExcludeBool_LastEnum,
};

enum eLightExcludeStr
{
	eLightExcludeStr_Lights = LightExcludePropIdStart,

	eLightExcludeStr_LastEnum,
};

//---------------------------------------------------------------

class cEntityWrapperTypeLightExclude : public iEntityWrapperType
{
public:
	cEntityWrapperTypeLightExclude();

	// Drawn as a box with an icon; there is no engine render entity.
	bool AllowNullEngineEntity() { return true; }

protected:
	iEntityWrapperData* CreateSpecificData();
};

//---------------------------------------------------------------

class cEntityWrapperDataLightExclude : public iEntityWrapperData
{
public:
	cEntityWrapperDataLightExclude(iEntityWrapperType* apType);

protected:
	iEntityWrapper* CreateSpecificEntity();
};

//---------------------------------------------------------------

class cEntityWrapperLightExclude : public iEntityWrapper
{
public:
	cEntityWrapperLightExclude(iEntityWrapperData* apData);
	~cEntityWrapperLightExclude();

	bool SetProperty(int, const bool&);
	bool SetProperty(int, const tString&);
	bool GetProperty(int, bool&);
	bool GetProperty(int, tString&);

	void UpdateEntity();

	const tString& GetLights() { return msLights; }
	void SetLights(const tString& asX);
	bool GetExcludeShadow() { return mbExcludeShadow; }
	void SetExcludeShadow(bool abX);
	bool GetExcludeBounce() { return mbExcludeBounce; }
	void SetExcludeBounce(bool abX);

	cEditorWindowEntityEditBox* CreateEditBox(cEditorEditModeSelect* apEditMode);

	void Draw(cEditorWindowViewport* apViewport, DebugDraw* apFunctions, iEditorEditMode* apEditMode, bool abIsSelected, const cColor& aHighlightCol, const cColor& aDisabledCol);

protected:
	cEntityIcon* CreateIcon();
	void OnSetActive(bool abX);
	// Mirrors the wrapper into the editor world's cLightExcludeBox, so the
	// viewport renderers show the effect live.
	void SyncBox();

	tString msLights;
	bool mbExcludeShadow;
	bool mbExcludeBounce;
	cLightExcludeBox* mpBox;
};

//---------------------------------------------------------------

#endif // HPLEDITOR_ENTITY_WRAPPER_LIGHT_EXCLUDE_H
