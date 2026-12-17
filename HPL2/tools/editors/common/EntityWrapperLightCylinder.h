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

#ifndef HPLEDITOR_ENTITY_WRAPPER_LIGHT_CYLINDER_H
#define HPLEDITOR_ENTITY_WRAPPER_LIGHT_CYLINDER_H

#include "EntityWrapperLight.h"

class cEditorWindowViewport;

//---------------------------------------------------------------------------

// Cylinder (tube) light, for fluorescent tubes. Saved as <CylinderLight>; the
// engine builds a cLightPoint with a SourceLength, so it carries the point
// light's full dual-backend tuning. The tube runs along the light's local X
// axis, centred on its position; its radius is the light's SourceRadius.
class cIconEntityLightCylinder : public iIconEntityLight
{
public:
	cIconEntityLightCylinder(iEntityWrapper* apParent);

	bool Create(const tString& asName);
};

//---------------------------------------------------------------------------

#define LightCylinderPropIdStart 100

enum eLightCylinderFloat
{
	eLightCylinderFloat_SourceLength = LightCylinderPropIdStart,

	eLightCylinderFloat_LastEnum,
};

enum eLightCylinderBool
{
	// End discs do not emit: side-only tube, dimming toward the axis past the ends.
	eLightCylinderBool_CapEnds = LightCylinderPropIdStart,

	eLightCylinderBool_LastEnum,
};

//---------------------------------------------------------------------------

class cEntityWrapperTypeLightCylinder : public iEntityWrapperTypeLight
{
public:
	cEntityWrapperTypeLightCylinder();

protected:
	iEntityWrapperData* CreateSpecificData();
};

//---------------------------------------------------------------------------

class cEntityWrapperDataLightCylinder : public iEntityWrapperDataLight
{
public:
	cEntityWrapperDataLightCylinder(iEntityWrapperType*);

protected:
	iEntityWrapper* CreateSpecificEntity();
};

//---------------------------------------------------------------------------

class cEntityWrapperLightCylinder : public iEntityWrapperLight
{
public:
	cEntityWrapperLightCylinder(iEntityWrapperData*);
	~cEntityWrapperLightCylinder();

	bool SetProperty(int, const float&);
	bool GetProperty(int, float&);
	bool SetProperty(int, const bool&);
	bool GetProperty(int, bool&);
	using iEntityWrapperLight::SetProperty;
	using iEntityWrapperLight::GetProperty;

	void SetSourceLength(float afX);
	inline float GetSourceLength() const { return mfSourceLength; }

	void SetCapEnds(bool abX);
	inline bool GetCapEnds() const { return mbCapEnds; }

	void SetGobo(const tString& asGoboFilename);

	void DrawLightTypeSpecific(cEditorWindowViewport* apViewport, DebugDraw* apFunctions, iEditorEditMode* apEditMode, bool abIsSelected);

protected:
	iEngineEntity* CreateSpecificEngineEntity();

	//////////////////////
	// Data
	float mfSourceLength;
	bool mbCapEnds;
};

//---------------------------------------------------------------------------

#endif // HPLEDITOR_ENTITY_WRAPPER_LIGHT_CYLINDER_H
