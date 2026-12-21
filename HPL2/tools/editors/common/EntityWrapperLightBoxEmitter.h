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

#ifndef HPLEDITOR_ENTITY_WRAPPER_LIGHT_BOX_EMITTER_H
#define HPLEDITOR_ENTITY_WRAPPER_LIGHT_BOX_EMITTER_H

#include "EntityWrapperLight.h"

class cEditorWindowViewport;

//---------------------------------------------------------------------------

// Box emitter light, for light panels and glowing blocks. Saved as
// <BoxEmitterLight>; the engine builds a cLightPoint with a SourceBox, so it
// carries the point light's full dual-backend tuning. The box is centred on
// the light and oriented by its rotation; every face emits.
class cIconEntityLightBoxEmitter : public iIconEntityLight
{
public:
	cIconEntityLightBoxEmitter(iEntityWrapper* apParent);

	bool Create(const tString& asName);
};

//---------------------------------------------------------------------------

#define LightBoxEmitterPropIdStart 110

enum eLightBoxEmitterVec3f
{
	eLightBoxEmitterVec3f_SourceSize = LightBoxEmitterPropIdStart,

	eLightBoxEmitterVec3f_LastEnum,
};

//---------------------------------------------------------------------------

class cEntityWrapperTypeLightBoxEmitter : public iEntityWrapperTypeLight
{
public:
	// The baked light is a box emitter under another element name.
	cEntityWrapperTypeLightBoxEmitter(const tString& asElement="BoxEmitterLight", int alSubType=eEditorEntityLightType_BoxEmitter);

protected:
	iEntityWrapperData* CreateSpecificData();
};

//---------------------------------------------------------------------------

class cEntityWrapperDataLightBoxEmitter : public iEntityWrapperDataLight
{
public:
	cEntityWrapperDataLightBoxEmitter(iEntityWrapperType*);

protected:
	iEntityWrapper* CreateSpecificEntity();
};

//---------------------------------------------------------------------------

class cEntityWrapperLightBoxEmitter : public iEntityWrapperLight
{
public:
	cEntityWrapperLightBoxEmitter(iEntityWrapperData*);
	~cEntityWrapperLightBoxEmitter();

	bool SetProperty(int, const cVector3f&);
	bool GetProperty(int, cVector3f&);
	using iEntityWrapperLight::SetProperty;
	using iEntityWrapperLight::GetProperty;

	void SetSourceSize(const cVector3f& avX);
	inline const cVector3f& GetSourceSize() const { return mvSourceSize; }

	void SetGobo(const tString& asGoboFilename);

	void DrawLightTypeSpecific(cEditorWindowViewport* apViewport, DebugDraw* apFunctions, iEditorEditMode* apEditMode, bool abIsSelected);

protected:
	iEngineEntity* CreateSpecificEngineEntity();

	//////////////////////
	// Data
	cVector3f mvSourceSize;
};

//---------------------------------------------------------------------------

#endif // HPLEDITOR_ENTITY_WRAPPER_LIGHT_BOX_EMITTER_H
