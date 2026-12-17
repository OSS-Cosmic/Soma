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

#include "EditorWindowEntityEditBoxLight.h"

#include "EditorHelper.h"
#include "EditorWindowFactory.h"
#include "EditorWindowTextureBrowser.h"

#include "EntityWrapperLight.h"
#include "EntityWrapperLightSpot.h"
#include "EntityWrapperLightArea.h"
#include "EntityWrapperLightBox.h"
#include "EntityWrapperLightDirectional.h"
#include "EntityWrapperLightCylinder.h"

#include "EditorAction.h"

#include "EditorInput.h"

//------------------------------------------------------------

cEditorWindowEntityEditBoxLight::cEditorWindowEntityEditBoxLight(cEditorEditModeSelect* apEditMode, iEntityWrapperLight* apLight) : cEditorWindowEntityEditBox(apEditMode,apLight)
{
	mpLight = apLight;

	mpInpRadius = NULL;
	mpInpIntensity = NULL;
	mpInpSourceRadius = NULL;
	mpGroupShadows = NULL;
	mpGroupGobo = NULL;
	mpInpGobo = NULL;
	mpInpGoboAnimMode = NULL;
	mpInpGoboAnimFrameTime = NULL;
	mpGroupFalloff = NULL;
	mpInpFalloffMap = NULL;
	mpInpSpotFalloffMap = NULL;
	mpInpBoxBlendFunc = NULL;
	mpInpDirectionalAngularRadius = NULL;
	mpInpCylinderLength = NULL;
	mpInpCylinderCapEnds = NULL;

	// Box and area lights never build the Raytraced group, but OnUpdate still
	// tests these.
	mpGroupRayTraced = NULL;
	mpInpReduxIntensity = NULL;
	mpInpReduxReach = NULL;
	mpInpReduxReachDerived = NULL;
	mpInpReduxSourceRadius = NULL;
	mpInpReduxIntensityRetail = NULL;
	mpInpBrightness = NULL;
	mpInpFalloffPow = NULL;
	mpInpSpotFalloffPow = NULL;
}

//------------------------------------------------------------

cEditorWindowEntityEditBoxLight::~cEditorWindowEntityEditBoxLight()
{
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::Create()
{
	mpTabGeneral = mpTabs->AddTab(_W("General"));
	cWidgetTab* pTab;

	AddPropertyName(mpTabGeneral);
	AddPropertyActive(mpTabGeneral);
	AddPropertyPosition(mpTabGeneral);

	AddPropertyDiffuseColor(mpTabGeneral);


	const int lLightType = mpLight->GetLightType();
	if(lLightType==eEditorEntityLightType_Point)
	{
		pTab = mpTabs->AddTab(_W("Point"));
		AddPropertySetPoint(pTab);
	}
	else if(lLightType==eEditorEntityLightType_Spot)
	{
		pTab = mpTabs->AddTab(_W("Spot"));
		AddPropertySetSpot(pTab);
	}
	else if(lLightType==eEditorEntityLightType_Area)
	{
		pTab = mpTabs->AddTab(_W("Area"));
		AddPropertySetArea(pTab);
	}
	else if(lLightType==eEditorEntityLightType_Box)
	{
		pTab = mpTabs->AddTab(_W("Box"));
		AddPropertySetBox(pTab);
	}
	else if(lLightType==eEditorEntityLightType_Directional)
	{
		pTab = mpTabs->AddTab(_W("Directional"));
		AddPropertySetDirectional(pTab);
	}
	else if(lLightType==eEditorEntityLightType_Cylinder)
	{
		pTab = mpTabs->AddTab(_W("Cylinder"));
		AddPropertySetCylinder(pTab);
	}

	mpTabFlicker = mpTabs->AddTab(_W("Flicker"));
	AddPropertySetFlicker(mpTabFlicker);

	// Box and directional lights have no gobo. The Falloff Map field is not
	// shown: the engine's falloff is analytic and never reads the texture
	// (the FalloffMap attribute still loads and saves unchanged).
	if(lLightType!=eEditorEntityLightType_Box && lLightType!=eEditorEntityLightType_Directional)
	{
		AddPropertyGobo(mpTabGeneral);
	}

	cVector3f vPos = cVector3f(10,10,0.1f);
	mpInpName->SetPosition(vPos);
	vPos.y += mpInpName->GetSize().y+5;
	mpInpActive->SetPosition(vPos);
	vPos.y += mpInpActive->GetSize().y+5;
	mpInpPosition->SetPosition(vPos);
	vPos.y += mpInpPosition->GetSize().y+5;
	if(mpGroupGobo)
	{
		mpGroupGobo->SetPosition(vPos);
		vPos.y += mpGroupGobo->GetSize().y + 5;
	}
	if(mpGroupFalloff)
	{
		mpGroupFalloff->SetPosition(vPos);
		vPos.y += mpGroupFalloff->GetSize().y + 5;
	}
	mpGroupDiffuse->SetPosition(vPos);
	vPos.y += mpGroupDiffuse->GetSize().y + 5;

}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertyGobo(cWidgetTab *apParentTab)
{
	mpGroupGobo = mpSet->CreateWidgetDummy(0,apParentTab);

	cVector3f vPos = cVector3f(0,0,0.1f);


	mpInpGobo = CreateInputFile(vPos, _W("Gobo"), "", mpGroupGobo, 120);
	mpInpGobo->SetInitialPath(mpEditor->GetMainLookUpDir(eDir_Lights));
	mpInpGobo->SetBrowserType(eEditorResourceType_Texture);
	if(mpLight->GetLightType()==eEditorEntityLightType_Point || mpLight->GetLightType()==eEditorEntityLightType_Cylinder)
		mpInpGobo->SetBrowserSubType(eEditorTextureResourceType_CubeMap);
	else
		mpInpGobo->SetBrowserSubType(eEditorTextureResourceType_2D);

	vPos.y += mpInpGobo->GetSize().y;

	mpInpGoboAnimMode = CreateInputEnum(vPos, _W("Anim Mode"), "", tWStringList(), mpGroupGobo, 75);
	mpInpGoboAnimMode->AddValue(_W("None"));
	mpInpGoboAnimMode->AddValue(_W("Loop"));
	mpInpGoboAnimMode->AddValue(_W("Oscillate"));

	vPos.x += mpInpGoboAnimMode->GetSize().x+5;

    mpInpGoboAnimFrameTime = CreateInputNumber(vPos, _W("Frame Time"), "", mpGroupGobo);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertyFalloffMap(cWidgetTab* apParentTab)
{
	mpGroupFalloff = mpSet->CreateWidgetDummy(0,apParentTab);

	mpInpFalloffMap = CreateInputFile(cVector3f(0,0,0.1f), _W("Falloff Map"), "", mpGroupFalloff,120);
	mpInpFalloffMap->SetInitialPath(mpEditor->GetMainLookUpDir(eDir_Lights));
	mpInpFalloffMap->SetBrowserSubType(eEditorTextureResourceType_1D);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertyRadius(cWidgetTab* apParentTab)
{
	mpGroupRadius = mpSet->CreateWidgetDummy(0,apParentTab);

	// The radius of a legacy light, the reach of a ray-traced one.
	mpInpRadius = CreateInputNumber(cVector3f(0,0,0.1f), _W("Radius"), "", mpGroupRadius, 50, 0.5f);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertyIntensity(cWidgetTab* apParentTab)
{
	mpGroupIntensity = mpSet->CreateWidgetDummy(0, apParentTab);

	mpInpIntensity = CreateInputNumber(cVector3f(0, 0, 0.1f), _W("Intensity"), "", mpGroupIntensity, 50, 0.5f);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertySourceRadius(cWidgetTab* apParentTab)
{
	mpGroupSourceRadius = mpSet->CreateWidgetDummy(0, apParentTab);

	mpInpSourceRadius = CreateInputNumber(cVector3f(0, 0, 0.1f), _W("Source Radius"), "", mpGroupSourceRadius, 50, 0.5f);
}

//------------------------------------------------------------

cVector3f cEditorWindowEntityEditBoxLight::AddPropertyLightValues(cWidgetTab* apParentTab, cVector3f avPos)
{
	// Point and spot lights edit their retail fields (Radius, Brightness,
	// FalloffPow, SpotFalloffPow), which the engine promotes for both
	// renderers, plus optional direct Re_ overrides.
	if(mpLight->SupportsReduxOverrides())
		return AddPropertyRayTracedGroup(apParentTab, avPos);

	AddPropertyRadius(apParentTab);
	mpGroupRadius->SetPosition(avPos);
	avPos.y += mpGroupRadius->GetSize().y + 5;

	// The area light has no retail half: its plain values are the model's.
	if(mpLight->IsRayTracedOnly())
	{
		AddPropertyIntensity(apParentTab);
		mpGroupIntensity->SetPosition(avPos);
		avPos.y += mpGroupIntensity->GetSize().y + 5;

		AddPropertySourceRadius(apParentTab);
		mpGroupSourceRadius->SetPosition(avPos);
		avPos.y += mpGroupSourceRadius->GetSize().y + 5;
	}
	return avPos;
}

//------------------------------------------------------------

cVector3f cEditorWindowEntityEditBoxLight::AddPropertyRayTracedGroup(cWidgetTab* apParentTab, cVector3f avPos)
{
	// The height is set once the rows are in: cWidgetGroup neither auto-fits
	// nor clips, so a hardcoded one silently spills over the border.
	mpGroupRayTraced = mpSet->CreateWidgetGroup(avPos, cVector2f(175, 175), _W("Lighting"), apParentTab);
	mpGroupRayTraced->SetDefaultFontSize(iEditorInput::GetFontSize());

	// Retail SOMA fields first: they are the light, and the engine promotes
	// them for both renderers.
	cVector3f vPos(10, 10, 0.1f);
	mpInpRadius = CreateInputNumber(vPos, _W("Radius"), "", mpGroupRayTraced, 50, 0.5f);
	vPos.y += mpInpRadius->GetSize().y + 5;
	vPos = AddPropertyRetailRows(mpGroupRayTraced, vPos);
	vPos.y += 5;

	// Direct values (Re_): override the promoted ones when authored.
	mpInpReduxIntensityRetail = CreateInputBool(vPos, _W("Intensity from retail"), "", mpGroupRayTraced);
	vPos.y += mpInpReduxIntensityRetail->GetSize().y + 5;

	mpInpReduxIntensity = CreateInputNumber(vPos, _W("Intensity"), "", mpGroupRayTraced, 50, 0.5f);
	vPos.y += mpInpReduxIntensity->GetSize().y + 5;

	mpInpReduxReach = CreateInputNumber(vPos, _W("Reach"), "", mpGroupRayTraced, 50, 0.5f);
	vPos.y += mpInpReduxReach->GetSize().y + 5;

	mpInpReduxReachDerived = CreateInputBool(vPos, _W("Derive from intensity"), "", mpGroupRayTraced);
	vPos.y += mpInpReduxReachDerived->GetSize().y + 5;

	mpInpReduxSourceRadius = CreateInputNumber(vPos, _W("Source Radius"), "", mpGroupRayTraced, 50, 0.1f);
	vPos.y += mpInpReduxSourceRadius->GetSize().y;

	// The flicker off intensity is edited on the Flicker tab, like every other
	// shape's off value.
	mpGroupRayTraced->SetSize(cVector2f(175, vPos.y + 10));

	avPos.y += mpGroupRayTraced->GetSize().y + 5;
	return avPos;
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::UpdateRayTracedGroupState()
{
	if(mpInpReduxReach==NULL) return;
	// The reach is typed only when it is not derived from the intensity, and
	// the intensity only when it does not follow the retail fields.
	mpInpReduxReach->SetCanEdit(mpInpReduxReachDerived->GetValue()==false);
	if(mpInpReduxIntensityRetail)
		mpInpReduxIntensity->SetCanEdit(mpInpReduxIntensityRetail->GetValue()==false);
}

//------------------------------------------------------------

cVector3f cEditorWindowEntityEditBoxLight::AddPropertyRetailRows(iWidget* apParent, cVector3f avPos)
{
	mpInpBrightness = CreateInputNumber(avPos, _W("Brightness"), "", apParent, 50, 0.1f);
	mpInpBrightness->SetLowerBound(true, 0);
	avPos.y += mpInpBrightness->GetSize().y + 5;

	mpInpFalloffPow = CreateInputNumber(avPos, _W("Falloff"), "", apParent, 50, 0.1f);
	mpInpFalloffPow->SetLowerBound(true, 0);
	avPos.y += mpInpFalloffPow->GetSize().y + 5;

	if(mpLight->GetLightType()==eEditorEntityLightType_Spot)
	{
		// 0 = not authored: the smooth (Amnesia) cone.
		mpInpSpotFalloffPow = CreateInputNumber(avPos, _W("Spot Falloff"), "", apParent, 50, 0.1f);
		mpInpSpotFalloffPow->SetLowerBound(true, 0);
		avPos.y += mpInpSpotFalloffPow->GetSize().y + 5;
	}
	return avPos;
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertyDiffuseColor(cWidgetTab* apParentTab)
{
	cColor col = mpLight->GetDiffuseColor();

	mpGroupDiffuse= mpSet->CreateWidgetDummy(0,apParentTab);

	mpInpDiffuse = CreateInputColorFrame(cVector3f(0,0,0.1f), _W("Diffuse color"), "", mpGroupDiffuse);
}

//------------------------------------------------------------

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertyCastShadows(cWidgetTab* apParentTab)
{
	mpGroupShadows = mpSet->CreateWidgetDummy(0, apParentTab);

	cVector3f vPos = cVector3f(0,0,0.1f);

	mpInpCastShadows = CreateInputBool(vPos, _W("Cast Shadows"), "", mpGroupShadows);

	vPos.y += mpInpCastShadows->GetSize().y + 5;

	mpInpShadowAffectStatic = CreateInputBool(vPos, _W("Shadows affect static"), "", mpGroupShadows);
	vPos.y += mpInpShadowAffectStatic->GetSize().y + 5;
	mpInpShadowAffectDynamic = CreateInputBool(vPos, _W("Shadows affect dynamic"), "", mpGroupShadows);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertySetFlicker(cWidgetTab* apParentTab)
{
	cVector3f vPos = cVector3f(10,30,0.1f);

	mpInpFlickerActive = CreateInputBool(vPos, _W("Flicker Active"), "", apParentTab);
	
	///////////////////////////////////////
	// On Parameters
	vPos.y += mpInpFlickerActive->GetSize().y;
	mpGFlickerOn = mpSet->CreateWidgetDummy(vPos, apParentTab);

	vPos = cVector3f(0,0,0.1f);
	
	mpInpFlickerOnMinLength = CreateInputNumber(vPos, _W("On Min time"), "", mpGFlickerOn,50, 0.1f);
	mpInpFlickerOnMinLength->SetLowerBound(true, 0);
	vPos.x += mpInpFlickerOnMinLength->GetSize().x + 10;
	mpInpFlickerOnMaxLength = CreateInputNumber(vPos, _W("On Max time"), "", mpGFlickerOn, 50, 0.1f);
	mpInpFlickerOnMaxLength->SetLowerBound(true, 0);
	vPos.x=0;
	vPos.y += mpInpFlickerOnMinLength->GetSize().y + 10;
	// Time Params
	mpInpFlickerOnSound = CreateInputFile(vPos, _W("On Sound"), "", mpGFlickerOn);
	mpInpFlickerOnSound->SetBrowserType(eEditorResourceType_Sound);
	mpInpFlickerOnSound->SetInitialPath(mpEditor->GetMainLookUpDir(eDir_Sounds));
	vPos.y += mpInpFlickerOnSound->GetSize().y;
	mpInpFlickerOnPS = CreateInputFile(vPos, _W("On PS"), "", mpGFlickerOn);
	mpInpFlickerOnPS->SetBrowserType(eEditorResourceType_ParticleSystem);
	mpInpFlickerOnPS->SetInitialPath(mpEditor->GetMainLookUpDir(eDir_Particles));

	////////////////////////////////////////////
	// Off Parameters
	vPos = mpGFlickerOn->GetLocalPosition() + cVector3f(0,mpGFlickerOn->GetSize().y + 10,0);
	mpGFlickerOff = mpSet->CreateWidgetDummy(vPos, apParentTab);

	// Radius
	vPos = cVector3f(0,0,0.1f);
	mpInpFlickerOffMinLength = CreateInputNumber(vPos, _W("Off Min time"), "", mpGFlickerOff, 50, 0.1f);
	mpInpFlickerOffMinLength->SetLowerBound(true, 0);
	vPos.x += mpInpFlickerOffMinLength->GetSize().x + 10;
	mpInpFlickerOffMaxLength = CreateInputNumber(vPos, _W("Off Max time"), "", mpGFlickerOff, 50, 0.1f);
	mpInpFlickerOffMaxLength->SetLowerBound(true, 0);
	vPos.x=0;
	vPos.y += mpInpFlickerOffMinLength->GetSize().y + 10;
	// Time Params
	mpInpFlickerOffSound = CreateInputFile(vPos, _W("Off Sound"), "", mpGFlickerOff);
	mpInpFlickerOffSound->SetBrowserType(eEditorResourceType_Sound);
	mpInpFlickerOffSound->SetInitialPath(mpEditor->GetMainLookUpDir(eDir_Sounds));

	vPos.y += mpInpFlickerOffSound->GetSize().y;

	mpInpFlickerOffPS = CreateInputFile(vPos, _W("Off PS"), "", mpGFlickerOff);
	mpInpFlickerOffPS->SetBrowserType(eEditorResourceType_ParticleSystem);
	mpInpFlickerOffPS->SetInitialPath(mpEditor->GetMainLookUpDir(eDir_Particles));

	vPos.y += mpInpFlickerOffPS->GetSize().y + 10;

	// The ray-traced counterpart lives in the Raytraced group box.
	mpInpFlickerOffRadius = CreateInputNumber(vPos, mpLight->IsRayTracedOnly() ? _W("Off Intensity") : _W("Off Radius"), "", mpGFlickerOff, 50, 0.1f);
	vPos.y += mpInpFlickerOffRadius->GetSize().y + 10;
	mpInpFlickerOffColor = CreateInputColorFrame(vPos, _W("Off Color"), "", mpGFlickerOff);

	////////////////////////////////////////
	// Fade Parameters
	vPos = mpGFlickerOff->GetLocalPosition() + cVector3f(0,mpGFlickerOff->GetSize().y + 10,0);
	
	mpGFlickerFade = mpSet->CreateWidgetDummy(vPos, apParentTab);

	vPos = cVector3f(0,0,0.1f);

	mpInpFlickerFade = CreateInputBool(vPos, _W("Fade"), "", mpGFlickerFade);

	vPos.y += mpInpFlickerFade->GetSize().y;

	mpInpFlickerFadeOnMinLength = CreateInputNumber(vPos, _W("On Min time"), "", mpGFlickerFade,50, 0.1f);
	mpInpFlickerFadeOnMinLength->SetLowerBound(true, 0);
	vPos.x += mpInpFlickerFadeOnMinLength->GetSize().x+10;
	mpInpFlickerFadeOnMaxLength = CreateInputNumber(vPos, _W("On Max time"), "", mpGFlickerFade,50, 0.1f);
	mpInpFlickerFadeOnMaxLength->SetLowerBound(true, 0);
	
	vPos.x = 0;
	vPos.y += mpInpFlickerFadeOnMaxLength->GetSize().y+10;

	mpInpFlickerFadeOffMinLength = CreateInputNumber(vPos, _W("Off Min time"), "", mpGFlickerFade, 50, 0.1f);
	mpInpFlickerFadeOffMinLength->SetLowerBound(true, 0);
	vPos.x += mpInpFlickerFadeOffMinLength->GetSize().x+10;
	mpInpFlickerFadeOffMaxLength = CreateInputNumber(vPos, _W("Off Max time"), "", mpGFlickerFade, 50, 0.1f);
	mpInpFlickerFadeOffMaxLength->SetLowerBound(true, 0);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertySetPoint(cWidgetTab* apParentTab)
{
	cVector3f vPos = cVector3f(10,10,0.1f);
	AddPropertyRotation(apParentTab);
	mpInpRotation->SetPosition(vPos);
	vPos.y += mpInpRotation->GetSize().y+10;

	AddPropertyCastShadows(apParentTab);
	mpGroupShadows->SetPosition(vPos);
	vPos.y += mpGroupShadows->GetSize().y + 5;

	vPos = AddPropertyLightValues(apParentTab, vPos);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertySetSpot(cWidgetTab* apParentTab)
{
	cVector3f vPos = cVector3f(10,10,0.1f);
	AddPropertyRotation(apParentTab);
	mpInpRotation->SetPosition(vPos);

	vPos.y += mpInpRotation->GetSize().y + 5;

	AddPropertyCastShadows(apParentTab);
	mpGroupShadows->SetPosition(vPos);
	vPos.y += mpGroupShadows->GetSize().y + 5;

	vPos = AddPropertyLightValues(apParentTab, vPos);

	mpInpSpotNearClipPlane = CreateInputNumber(vPos, _W("Near Clip Plane"), "", apParentTab, 50, 0.1f);
	vPos.y += mpInpSpotNearClipPlane->GetSize().y + 5;

	mpInpSpotFOV = CreateInputNumber(vPos, _W("FOV"), "", apParentTab, 50, 15);
	mpInpSpotFOV->SetDecimals(3);
	vPos.y += mpInpSpotFOV->GetSize().y + 5;

	mpInpSpotAspect = CreateInputNumber(vPos, _W("Aspect"), "", apParentTab, 50, 0.1f);

	vPos.y += mpInpSpotAspect->GetSize().y + 5;

	// No Spot Falloff Map field: the engine's cone falloff is analytic
	// (SpotFalloffPow / smoothstep) and never reads the texture. The attribute
	// still loads and saves unchanged.
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertySetArea(cWidgetTab* apParentTab)
{
	cVector3f vPos = cVector3f(10,10,0.1f);
	AddPropertyRotation(apParentTab);
	mpInpRotation->SetPosition(vPos);
	vPos.y += mpInpRotation->GetSize().y + 5;

	vPos = AddPropertyLightValues(apParentTab, vPos);

	mpInpAreaWidth = CreateInputNumber(vPos, _W("Source Width"), "", apParentTab, 50, 0.1f);
	vPos.y += mpInpAreaWidth->GetSize().y + 5;
	mpInpAreaHeight = CreateInputNumber(vPos, _W("Source Height"), "", apParentTab, 50, 0.1f);
	vPos.y += mpInpAreaHeight->GetSize().y + 5;

	mpInpAreaBarnDoorAngle = CreateInputNumber(vPos, _W("Barn Door Angle"), "", apParentTab, 50, 1.0f);
	vPos.y += mpInpAreaBarnDoorAngle->GetSize().y + 5;
	mpInpAreaBarnDoorLength = CreateInputNumber(vPos, _W("Barn Door Length"), "", apParentTab, 50, 0.1f);
	vPos.y += mpInpAreaBarnDoorLength->GetSize().y + 5;

	mpInpAreaSourceTex = CreateInputFile(vPos, _W("Source Texture"), "", apParentTab);
	mpInpAreaSourceTex->SetInitialPath(mpEditor->GetMainLookUpDir(eDir_Lights));
	mpInpAreaSourceTex->SetBrowserSubType(eEditorTextureResourceType_2D);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertySetDirectional(cWidgetTab* apParentTab)
{
	cVector3f vPos = cVector3f(10,10,0.1f);
	AddPropertyRotation(apParentTab);
	mpInpRotation->SetPosition(vPos);
	vPos.y += mpInpRotation->GetSize().y + 5;

	AddPropertyCastShadows(apParentTab);
	mpGroupShadows->SetPosition(vPos);
	vPos.y += mpGroupShadows->GetSize().y + 5;

	// Only the intensity: a directional light has no reach and no source size.
	AddPropertyIntensity(apParentTab);
	mpGroupIntensity->SetPosition(vPos);
	vPos.y += mpGroupIntensity->GetSize().y + 5;

	// Degrees in the UI, radians in the file. Sets the soft-shadow width.
	mpInpDirectionalAngularRadius = CreateInputNumber(vPos, _W("Angular Radius"), "", apParentTab, 50, 0.1f);
	mpInpDirectionalAngularRadius->SetDecimals(3);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertySetCylinder(cWidgetTab* apParentTab)
{
	cVector3f vPos = cVector3f(10,10,0.1f);
	// Rotation orients the tube, which runs along the light's local X axis.
	AddPropertyRotation(apParentTab);
	mpInpRotation->SetPosition(vPos);
	vPos.y += mpInpRotation->GetSize().y+10;

	// Tube length (world units). Its radius is the ray-traced Source Radius.
	mpInpCylinderLength = CreateInputNumber(vPos, _W("Tube Length"), "", apParentTab, 50, 0.1f);
	mpInpCylinderLength->SetDecimals(3);
	vPos.y += mpInpCylinderLength->GetSize().y + 5;

	// Capped: the end discs do not emit, so light dims toward the axis past the ends.
	mpInpCylinderCapEnds = CreateInputBool(vPos, _W("Cap Ends"), "", apParentTab);
	vPos.y += mpInpCylinderCapEnds->GetSize().y + 5;

	AddPropertyCastShadows(apParentTab);
	mpGroupShadows->SetPosition(vPos);
	vPos.y += mpGroupShadows->GetSize().y + 5;

	vPos = AddPropertyLightValues(apParentTab, vPos);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::AddPropertySetBox(cWidgetTab* apParentTab)
{
	cVector3f vPos = cVector3f(10,10,0.1f);

	// Size follows the scale, as the retail maps author both.
	AddPropertyScale(apParentTab);
	mpInpScale->SetLabel(_W("Size"));
	mpInpScale->SetPosition(vPos);
	vPos.y += mpInpScale->GetSize().y + 5;

	mpInpBoxBlendFunc = CreateInputEnum(vPos, _W("Blend Function"), "", tWStringList(), apParentTab);
	mpInpBoxBlendFunc->AddValue(_W("Replace"));
	mpInpBoxBlendFunc->AddValue(_W("Add"));
	vPos.y += mpInpBoxBlendFunc->GetSize().y + 10;

	// Box lights can no longer be created (the light type list skips them): the
	// engine keeps them only so scripts can look them up by name and never
	// shades them. Existing ones load and save unchanged.
	mpSet->CreateWidgetLabel(vPos, 0, _W("Unused by engine: never rendered."), apParentTab);
	mpInpScale->SetCanEdit(false);
}

//------------------------------------------------------------

void cEditorWindowEntityEditBoxLight::OnUpdate(float afTimeStep)
{
	if(mpLight==NULL)
		return;

	cEditorWindowEntityEditBox::OnUpdate(afTimeStep);

	if(mpGroupGobo)
	{
		mpInpGobo->SetValue(cString::To16Char(mpLight->GetGoboFilename()),false);
		((iEditorInput*)mpInpGoboAnimMode)->SetValue(cString::To16Char(mpLight->GetGoboAnimMode()), false);
		mpInpGoboAnimFrameTime->SetValue(mpLight->GetGoboAnimFrameTime(), false);
	}
		
	if(mpGroupFalloff)
	{
		mpInpFalloffMap->SetValue(cString::To16Char(mpLight->GetFalloffMap()), false);
	}

	/////////////////////////////////////////////
	// Shadow options
	if(mpGroupShadows)
	{
		mpInpCastShadows->SetValue(mpLight->GetCastShadows(), false);
		mpInpShadowAffectStatic->SetValue(mpLight->GetShadowsAffectStatic(),false);
		mpInpShadowAffectDynamic->SetValue(mpLight->GetShadowsAffectDynamic(),false);
	}

	mpInpDiffuse->SetValue(mpLight->GetDiffuseColor(), false);

	mpInpFlickerActive->SetValue(mpLight->GetFlickerActive(), false);
	
	mpInpFlickerOnMinLength->SetValue(mpLight->GetFlickerOnMinLength(), false);
	mpInpFlickerOnMaxLength->SetValue(mpLight->GetFlickerOnMaxLength(), false);
	mpInpFlickerOnSound->SetValue(cString::To16Char(mpLight->GetFlickerOnSound()), false);
	mpInpFlickerOnPS->SetValue(cString::To16Char(mpLight->GetFlickerOnPS()), false);

	mpInpFlickerOffMinLength->SetValue(mpLight->GetFlickerOffMinLength(), false);
	mpInpFlickerOffMaxLength->SetValue(mpLight->GetFlickerOffMaxLength(), false);
	mpInpFlickerOffSound->SetValue(cString::To16Char(mpLight->GetFlickerOffSound()), false);
	mpInpFlickerOffPS->SetValue(cString::To16Char(mpLight->GetFlickerOffPS()), false);

	mpInpFlickerOffRadius->SetValue(mpLight->IsRayTracedOnly() ? mpLight->GetFlickerOffValue()
															   : mpLight->GetFlickerOffRadius(), false);
	mpInpFlickerOffColor->SetValue(mpLight->GetFlickerOffColor(), false);
	
	mpInpFlickerFade->SetValue(mpLight->GetFlickerFade(), false);

	mpInpFlickerFadeOnMinLength->SetValue(mpLight->GetFlickerOnFadeMinLength(), false);
	mpInpFlickerFadeOnMaxLength->SetValue(mpLight->GetFlickerOnFadeMaxLength(), false);
	mpInpFlickerFadeOffMinLength->SetValue(mpLight->GetFlickerOffFadeMinLength(), false);
	mpInpFlickerFadeOffMaxLength->SetValue(mpLight->GetFlickerOffFadeMaxLength(), false);

	if(mpInpRadius) mpInpRadius->SetValue(mpLight->GetRadius(), false);
	if(mpInpIntensity) mpInpIntensity->SetValue(mpLight->GetIntensity(), false);
	if(mpInpSourceRadius) mpInpSourceRadius->SetValue(mpLight->GetSourceRadius(), false);

	// Raytraced group: show the effective values whether or not they are
	// authored, so enabling the override never moves the light.
	if(mpInpBrightness) mpInpBrightness->SetValue(mpLight->GetBrightness(), false);
	if(mpInpFalloffPow) mpInpFalloffPow->SetValue(mpLight->GetFalloffPow(), false);
	if(mpInpSpotFalloffPow)
		mpInpSpotFalloffPow->SetValue(((cEntityWrapperLightSpot*)mpLight)->GetSpotFalloffPow(), false);
	if(mpInpReduxIntensityRetail)
		mpInpReduxIntensityRetail->SetValue(mpLight->HasReduxOverride(eVariableType_Float, eLightFloat_Intensity)==false, false);

	if(mpInpReduxIntensity)
	{
		mpInpReduxIntensity->SetValue(mpLight->GetEffectiveIntensity(), false);
		mpInpReduxReach->SetValue(mpLight->GetEffectiveReach(), false);
		mpInpReduxReachDerived->SetValue(mpLight->HasReduxOverride(eVariableType_Float, eLightFloat_Radius)==false, false);
		mpInpReduxSourceRadius->SetValue(mpLight->GetEffectiveSourceRadius(), false);
		UpdateRayTracedGroupState();
	}

	int lightType = mpLight->GetLightType();
	////////////
	// Spot
	if(lightType==eEditorEntityLightType_Spot)
	{
		cEntityWrapperLightSpot* pLight = (cEntityWrapperLightSpot*)mpLight;
		mpInpSpotFOV->SetValue(cMath::ToDeg(pLight->GetFOV()), false);
		mpInpSpotAspect->SetValue(pLight->GetAspect(), false);
		mpInpSpotNearClipPlane->SetValue(pLight->GetNearClipPlane(), false);
		if(mpInpSpotFalloffMap)
			mpInpSpotFalloffMap->SetValue(cString::To16Char(pLight->GetSpotFalloffMap()), false);
	}
	////////////
	// Area
	else if(lightType==eEditorEntityLightType_Area)
	{
		cEntityWrapperLightArea* pLight = (cEntityWrapperLightArea*)mpLight;
		mpInpAreaWidth->SetValue(pLight->GetWidth(), false);
		mpInpAreaHeight->SetValue(pLight->GetHeight(), false);
		mpInpAreaBarnDoorAngle->SetValue(cMath::ToDeg(pLight->GetBarnDoorAngle()), false);
		mpInpAreaBarnDoorLength->SetValue(pLight->GetBarnDoorLength(), false);
		mpInpAreaSourceTex->SetValue(cString::To16Char(pLight->GetSourceTexture()), false);
	}
	////////////
	// Box
	else if(lightType==eEditorEntityLightType_Box)
	{
		mpInpBoxBlendFunc->SetValue(((cEntityWrapperLightBox*)mpLight)->GetBlendFunc(), false);
	}
	////////////
	// Directional
	else if(lightType==eEditorEntityLightType_Directional)
	{
		cEntityWrapperLightDirectional* pLight = (cEntityWrapperLightDirectional*)mpLight;
		mpInpDirectionalAngularRadius->SetValue(cMath::ToDeg(pLight->GetAngularRadius()), false);
	}
	////////////
	// Cylinder
	else if(lightType==eEditorEntityLightType_Cylinder)
	{
		mpInpCylinderLength->SetValue(((cEntityWrapperLightCylinder*)mpLight)->GetSourceLength(), false);
		mpInpCylinderCapEnds->SetValue(((cEntityWrapperLightCylinder*)mpLight)->GetCapEnds(), false);
	}
}

//------------------------------------------------------------

bool cEditorWindowEntityEditBoxLight::InputCallback(iWidget* apWidget, const cGuiMessageData& aData)
{
	iEditorAction* pAction=NULL;

	iEditorWorld* pWorld = mpEditMode->GetEditorWorld();
	int lID = mpEntity->GetID();
	tString strFilename = cString::To8Char(apWidget->GetText());
	bool bEmptyString = (strFilename=="");

	mpEditor->AddAction(pAction);

	return true;
}
kGuiCallbackDeclaredFuncEnd(cEditorWindowEntityEditBoxLight,InputCallback);

//------------------------------------------------------------

bool cEditorWindowEntityEditBoxLight::WindowSpecificInputCallback(iEditorInput* apInput)
{
	if(cEditorWindowEntityEditBox::WindowSpecificInputCallback(apInput))
		return true;

	iEditorAction* pAction = NULL;
	int lID = mpEntity->GetID();
	iEditorWorld* pWorld = mpEditMode->GetEditorWorld();

	tString strFilename;

	/////////////////////////////////////////////////////
	// General Inputs

	///////////////////////////////////
	// Gobo related
	if(apInput==mpInpGobo)
	{
		strFilename = cString::To8Char(mpInpGobo->GetValue());

		eEditorTextureResourceType texType = (mpLight->GetLightType()==eEditorEntityLightType_Point ||
											  mpLight->GetLightType()==eEditorEntityLightType_Cylinder)?
										eEditorTextureResourceType_CubeMap :
										eEditorTextureResourceType_2D;

		
		if(strFilename=="" || cEditorHelper::LoadTextureResource(texType, strFilename, NULL))
		{
			pAction = mpEntity->CreateSetPropertyActionString(eLightStr_Gobo, strFilename);
		}
		else
			mpInpGobo->SetValue(_W(""), false);
	}
	// Gobo Anim Mode
	else if(apInput==mpInpGoboAnimMode)
	{
		pAction = mpEntity->CreateSetPropertyActionString(eLightStr_GoboAnimMode, cString::To8Char(mpInpGoboAnimMode->GetEnumValue(mpInpGoboAnimMode->GetValue())));
	}
	// Gobo Anim Frame Time
	else if(apInput==mpInpGoboAnimFrameTime)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_GoboAnimFrameTime, mpInpGoboAnimFrameTime->GetValue());
	}
	///////////////////////////////////
	// Falloff map file
	else if(apInput==mpInpFalloffMap)
	{
		strFilename = cString::To8Char(mpInpFalloffMap->GetValue());

		if(strFilename=="" || cEditorHelper::LoadTextureResource(eEditorTextureResourceType_1D, strFilename, NULL))
			pAction = mpEntity->CreateSetPropertyActionString(eLightStr_FalloffMap, strFilename);
		else
			mpInpFalloffMap->SetValue(_W(""), false);
	}

	///////////////////////////////////
	// Shadow related

	// Cast Shadows
	else if(apInput==mpInpCastShadows)
	{
		pAction = mpEntity->CreateSetPropertyActionBool(eLightBool_CastShadows, mpInpCastShadows->GetValue());
	}
	// Shadow affect static
	else if(apInput==mpInpShadowAffectStatic)
	{
		pAction = mpEntity->CreateSetPropertyActionBool(eLightBool_ShadowsAffectStatic, mpInpShadowAffectStatic->GetValue());
	}
	// Shadow affect dynamic
	else if(apInput==mpInpShadowAffectDynamic)
	{
		pAction = mpEntity->CreateSetPropertyActionBool(eLightBool_ShadowsAffectDynamic, mpInpShadowAffectDynamic->GetValue());
	}
	///////////////////////////////////
	// Diffuse
	else if(apInput==mpInpDiffuse)
	{
		pAction = mpEntity->CreateSetPropertyActionColor(eLightCol_Diffuse, mpInpDiffuse->GetValue());
	}
	/////////////////////////////////
	// Radius
	else if(apInput==mpInpBoxBlendFunc)
	{
		pAction = mpEntity->CreateSetPropertyActionInt(eLightBoxInt_BlendFunc, mpInpBoxBlendFunc->GetValue());
	}
	else if(apInput==mpInpRadius)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_Radius, mpInpRadius->GetValue());
	}

	/////////////////////////////////
	// Intensity (ray-traced lights)
	else if (apInput == mpInpIntensity)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_Intensity, mpInpIntensity->GetValue());
	}

	/////////////////////////////////
	// Source Radius
	else if (apInput == mpInpSourceRadius)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_SourceRadius, mpInpSourceRadius->GetValue());
	}

	/////////////////////////////////
	// Flicker Related

	// Active
	else if(apInput==mpInpFlickerActive)
	{
		pAction = mpEntity->CreateSetPropertyActionBool(eLightBool_FlickerActive, mpInpFlickerActive->GetValue());
	}

	// On Min Length
	else if(apInput==mpInpFlickerOnMinLength)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_FlickerOnMinLength, mpInpFlickerOnMinLength->GetValue());
	}

	// On Max Length
	else if(apInput==mpInpFlickerOnMaxLength)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_FlickerOnMaxLength, mpInpFlickerOnMaxLength->GetValue());
	}

	// Off Min Length
	else if(apInput==mpInpFlickerOffMinLength)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_FlickerOffMinLength, mpInpFlickerOffMinLength->GetValue());
	}

	// Off Max Length
	else if(apInput==mpInpFlickerOffMaxLength)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_FlickerOffMaxLength, mpInpFlickerOffMaxLength->GetValue());
	}

	// On Sound
	else if(apInput==mpInpFlickerOnSound)
	{
		pAction = mpEntity->CreateSetPropertyActionString(eLightStr_FlickerOnSound, cString::To8Char(mpInpFlickerOnSound->GetValue()));
	}

	// On PS
	else if(apInput==mpInpFlickerOnPS)
	{
		pAction = mpEntity->CreateSetPropertyActionString(eLightStr_FlickerOnPS, cString::To8Char(mpInpFlickerOnPS->GetValue()));
	}

	// Off Sound
	else if(apInput==mpInpFlickerOffSound)
	{
		pAction = mpEntity->CreateSetPropertyActionString(eLightStr_FlickerOffSound, cString::To8Char(mpInpFlickerOffSound->GetValue()));
	}

	// Off PS
	else if(apInput==mpInpFlickerOffPS)
	{
		pAction = mpEntity->CreateSetPropertyActionString(eLightStr_FlickerOffPS, cString::To8Char(mpInpFlickerOffPS->GetValue()));
	}

	///////////////////////////
	// Retail fields and the direct Re_ overrides of point and spot lights.
	else if(apInput==mpInpReduxReachDerived)
	{
		// "Derived" is the absence of an authored reach, exactly as in the file.
		const int lSetId = mpLight->GetReduxSetPropId(eVariableType_Float, eLightFloat_Radius);
		if(lSetId>=0)
			pAction = mpEntity->CreateSetPropertyActionBool(lSetId, mpInpReduxReachDerived->GetValue()==false);
	}
	else if(apInput==mpInpReduxIntensityRetail)
	{
		// "From retail" is the absence of an authored Re_Intensity.
		const int lSetId = mpLight->GetReduxSetPropId(eVariableType_Float, eLightFloat_Intensity);
		if(lSetId>=0)
			pAction = mpEntity->CreateSetPropertyActionBool(lSetId, mpInpReduxIntensityRetail->GetValue()==false);
	}
	else if(apInput==mpInpBrightness)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_Brightness, mpInpBrightness->GetValue());
	}
	else if(apInput==mpInpFalloffPow)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_FalloffPow, mpInpFalloffPow->GetValue());
	}
	else if(apInput==mpInpSpotFalloffPow)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightSpotFloat_SpotFalloffPow, mpInpSpotFalloffPow->GetValue());
	}
	else if(apInput==mpInpReduxIntensity)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_Intensity + LightReduxPropIdOffset,
														 mpInpReduxIntensity->GetValue());
	}
	else if(apInput==mpInpReduxReach)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_Radius + LightReduxPropIdOffset,
														 mpInpReduxReach->GetValue());
	}
	else if(apInput==mpInpReduxSourceRadius)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_SourceRadius + LightReduxPropIdOffset,
														 mpInpReduxSourceRadius->GetValue());
	}

	// Off value: the area light's own intensity; the retail radius for every
	// light with retail fields (an authored Re_FlickerOffIntensity still wins).
	else if(apInput==mpInpFlickerOffRadius)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(mpLight->IsRayTracedOnly() ? eLightFloat_FlickerOffIntensity
														 : eLightFloat_FlickerOffRadius,
														 mpInpFlickerOffRadius->GetValue());
	}

	// Off Color
	else if(apInput==mpInpFlickerOffColor)
	{
		pAction = mpEntity->CreateSetPropertyActionColor(eLightCol_FlickerOff, mpInpFlickerOffColor->GetValue());
	}

	// Flicker Fade active
	else if(apInput==mpInpFlickerFade)
	{
		pAction = mpEntity->CreateSetPropertyActionBool(eLightBool_FlickerFade, mpInpFlickerFade->GetValue());
	}

	// Fade On Min Length
	else if(apInput==mpInpFlickerFadeOnMinLength)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_FlickerOnFadeMinLength, mpInpFlickerFadeOnMinLength->GetValue());
	}

	// Fade On Max Length
	else if(apInput==mpInpFlickerFadeOnMaxLength)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_FlickerOnFadeMaxLength, mpInpFlickerFadeOnMaxLength->GetValue());
	}

	// Fade Off Min Length
	else if(apInput==mpInpFlickerFadeOffMinLength)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_FlickerOffFadeMinLength, mpInpFlickerFadeOffMinLength->GetValue());
	}

	// Fade Off Max Length
	else if(apInput==mpInpFlickerFadeOffMaxLength)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightFloat_FlickerOffFadeMaxLength, mpInpFlickerFadeOffMaxLength->GetValue());
	}

	////////////////////////////////////////////////////
	// Spot

	// FOV
	else if(apInput==mpInpSpotFOV)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightSpotFloat_FOV, cMath::ToRad(mpInpSpotFOV->GetValue()));
	}

	// Aspect
	else if(apInput==mpInpSpotAspect)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightSpotFloat_Aspect, mpInpSpotAspect->GetValue());
	}

	// Near Clip Plane
	else if(apInput==mpInpSpotNearClipPlane)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightSpotFloat_NearClipPlane, mpInpSpotNearClipPlane->GetValue());
	}

	// Spot Falloff Map
	else if(mpInpSpotFalloffMap && apInput==mpInpSpotFalloffMap)
	{
		strFilename = cString::To8Char(mpInpSpotFalloffMap->GetValue());

		if(strFilename=="" || cEditorHelper::LoadTextureResource(eEditorTextureResourceType_1D, strFilename, NULL))
		{
			pAction = mpEntity->CreateSetPropertyActionString(eLightSpotStr_FalloffMap, strFilename);
		}
		else
			mpInpSpotFalloffMap->SetValue(_W(""), false);
	}

	///////////////////////////////////
	// Area

	// Source Width
	else if(apInput==mpInpAreaWidth)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightAreaFloat_SourceWidth, mpInpAreaWidth->GetValue());
	}
	// Source Height
	else if(apInput==mpInpAreaHeight)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightAreaFloat_SourceHeight, mpInpAreaHeight->GetValue());
	}
	// Barn Door Angle (UI in degrees, stored in radians)
	else if(apInput==mpInpAreaBarnDoorAngle)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightAreaFloat_BarnDoorAngle, cMath::ToRad(mpInpAreaBarnDoorAngle->GetValue()));
	}
	// Barn Door Length
	else if(apInput==mpInpAreaBarnDoorLength)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightAreaFloat_BarnDoorLength, mpInpAreaBarnDoorLength->GetValue());
	}
	// Directional angular radius (UI in degrees, stored in radians)
	// Cylinder tube length
	else if(mpInpCylinderCapEnds && apInput==mpInpCylinderCapEnds)
	{
		pAction = mpEntity->CreateSetPropertyActionBool(eLightCylinderBool_CapEnds, mpInpCylinderCapEnds->GetValue());
	}
	else if(mpInpCylinderLength && apInput==mpInpCylinderLength)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightCylinderFloat_SourceLength, mpInpCylinderLength->GetValue());
	}
	else if(mpInpDirectionalAngularRadius && apInput==mpInpDirectionalAngularRadius)
	{
		pAction = mpEntity->CreateSetPropertyActionFloat(eLightDirectionalFloat_AngularRadius, cMath::ToRad(mpInpDirectionalAngularRadius->GetValue()));
	}
	// Source texture
	else if(apInput==mpInpAreaSourceTex)
	{
		strFilename = cString::To8Char(mpInpAreaSourceTex->GetValue());

		if(strFilename=="" || cEditorHelper::LoadTextureResource(eEditorTextureResourceType_2D, strFilename, NULL))
			pAction = mpEntity->CreateSetPropertyActionString(eLightAreaStr_SourceTexture, strFilename);
		else
			mpInpAreaSourceTex->SetValue(_W(""), false);
	}

	mpEditor->AddAction(pAction);

	return true;
}

//----------------------------------------------------------------------------
