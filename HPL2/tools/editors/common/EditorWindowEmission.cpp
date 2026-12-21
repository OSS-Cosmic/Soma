#include "EditorWindowEmission.h"

#include "EditorEditModeEmission.h"
#include "EditorInput.h"

#include <algorithm>

using namespace hpl;

cEditorWindowEmission::cEditorWindowEmission(cEditorEditModeEmission* apEditMode) : iEditModeWindow(apEditMode), mpMode(apEditMode)
{
}

//////////////////////////////////////////////////////////////////////////

void cEditorWindowEmission::OnInitLayout()
{
	mpBGFrame->SetSize(cVector2f(210, 720));
	mpBGFrame->SetClipActive(false);

	cVector3f vPos(10, 10, 0.1f);
	const float fCol = 100;
	auto below = [&](iEditorInput* apInput) { vPos.y += apInput->GetSize().y + 4; };
	// Two inputs side by side; the row is as tall as the left one.
	auto right = [&]() { return vPos + cVector3f(fCol, 0, 0); };

	mpInpLight = CreateInputEnum(vPos, _W("Light"), "", tWStringList(), mpBGFrame, 180);
	below(mpInpLight);

	////////////////////////////////////////
	// Faces
	tWStringList modes;
	modes.push_back(_W("Glass"));
	modes.push_back(_W("Profile"));
	modes.push_back(_W("Emissive"));
	mpInpMode = CreateInputEnum(vPos, _W("Bake Mode"), "", modes, mpBGFrame, 180);
	below(mpInpMode);
	tWStringList lstRoles;
	lstRoles.push_back(_W("Glass"));
	lstRoles.push_back(_W("Occluder"));
	lstRoles.push_back(_W("Ignore"));
	lstRoles.push_back(_W("Back to rule"));
	lstRoles.push_back(_W("Emissive"));
	mpInpPaint = CreateInputEnum(vPos, _W("Click sets face to"), "", lstRoles, mpBGFrame, 90);
	mpInpThreshold = CreateInputNumber(right(), _W("Illum. threshold"), "", mpBGFrame, 50, 0.05f);
	mpInpStrength = CreateInputNumber(right(), _W("Strength"), "", mpBGFrame, 70, 0.1f);
	mpInpStrength->SetLowerBound(true, 0);
	mpInpStrength->SetUpperBound(true, 65504);
	mpInpStrength->SetDecimals(3);
	mpInpStrength->GetInputWidget()->SetToolTip(_W("Left-click to paint. Right-click a painted face to read its strength."));
	mpInpStrength->GetInputWidget()->SetToolTipEnabled(true);
	below(mpInpPaint);
	mpInpGrow = CreateInputBool(vPos, _W("Whole flat patch"), "", mpBGFrame);
	below(mpInpGrow);
	mpPaintHint = mpSet->CreateWidgetLabel(vPos, cVector2f(190, 55),
		_W("Left-click to paint. Right-click to sample strength. Use Back to rule to erase."), mpBGFrame);
	mpPaintHint->SetWordWrap(true);
	mfPaintBakeY = vPos.y + 60;

	////////////////////////////////////////
	// Emitter
	mpInpOrigin = CreateInputVec3(vPos, _W("Emitter origin"), "", mpBGFrame, 55, tWStringList(), eEditorInputLayoutStyle_RowLabelOnTop, 0.01f);
	below(mpInpOrigin);
	mpInpAxis = CreateInputVec3(vPos, _W("Emitter disk facing"), "", mpBGFrame, 55, tWStringList(), eEditorInputLayoutStyle_RowLabelOnTop, 0.1f);
	below(mpInpAxis);
	tWStringList lstShapes;
	for (const char* sShape : { "auto", "Disk", "Sphere", "Rect", "Ellipse", "Box" })
		lstShapes.push_back(cString::To16Char(sShape));
	mpInpShape = CreateInputEnum(vPos, _W("Emitter shape"), "", lstShapes, mpBGFrame, 90);
	below(mpInpShape);
	mpInpShapeSize = CreateInputVec3(vPos, _W("Emitter size (0=light)"), "", mpBGFrame, 55, tWStringList(), eEditorInputLayoutStyle_RowLabelOnTop, 0.01f);
	below(mpInpShapeSize);
	mpInpRadius = CreateInputNumber(vPos, _W("Emitter radius"), "", mpBGFrame, 50, 0.005f);
	mpInpMap = CreateInputString(right(), _W("Light axes"), "", mpBGFrame, 80);
	below(mpInpRadius);
	mpInpTubeLength = CreateInputNumber(vPos, _W("Tube length (0=light)"), "", mpBGFrame, 50, 0.05f);
	mpInpReceiverDistance = CreateInputNumber(right(), _W("Measured at"), "", mpBGFrame, 50, 0.05f);
	below(mpInpTubeLength);
	mpInpLayers = CreateInputNumber(vPos, _W("Tube layers"), "", mpBGFrame, 50, 1);
	mpInpEmitEnds = CreateInputBool(right(), _W("Tube ends emit"), "", mpBGFrame);
	below(mpInpLayers);
	mpInpPassOnMiss = CreateInputBool(vPos, _W("Open where no geometry"), "", mpBGFrame);
	below(mpInpPassOnMiss);

	////////////////////////////////////////
	// Optics
	mpInpIor = CreateInputNumber(vPos, _W("IOR"), "", mpBGFrame, 50, 0.05f);
	mpInpRoughness = CreateInputNumber(right(), _W("Roughness"), "", mpBGFrame, 50, 0.005f);
	below(mpInpIor);
	mpInpNormalStrength = CreateInputNumber(vPos, _W("Normal strength"), "", mpBGFrame, 50, 0.05f);
	mpInpUseNormalMap = CreateInputBool(right(), _W("Normal map"), "", mpBGFrame);
	below(mpInpNormalStrength);
	mpInpTint = CreateInputVec3(vPos, _W("Tint"), "", mpBGFrame, 55, tWStringList(), eEditorInputLayoutStyle_RowLabelOnTop, 0.05f);
	below(mpInpTint);

	////////////////////////////////////////
	// Bake
	tWStringList lstQuality;
	for (const emission::QualityPreset& preset : emission::QualityPresets())
		lstQuality.push_back(cString::To16Char(preset.name));
	lstQuality.push_back(_W("Custom"));
	mpInpQuality = CreateInputEnum(vPos, _W("Quality"), "", lstQuality, mpBGFrame, 90);
	below(mpInpQuality);
	mpInpSize = CreateInputNumber(vPos, _W("Size"), "", mpBGFrame, 50, 0);
	mpInpSamples = CreateInputNumber(right(), _W("Samples"), "", mpBGFrame, 50, 1);
	below(mpInpSize);
	mpInpSpotFov = CreateInputNumber(vPos, _W("Spot FOV (0=light)"), "", mpBGFrame, 50, 5);
	mpInpCircular = CreateInputBool(right(), _W("Circular"), "", mpBGFrame);
	below(mpInpSpotFov);
	mpInpWith = CreateInputString(vPos, _W("Bake together with"), "", mpBGFrame, 180);
	mpInpWith->GetInputWidget()->SetToolTip(_W("Names of other lights in this lamp, separated by commas. One set of maps holds them all."));
	mpInpWith->GetInputWidget()->SetToolTipEnabled(true);
	below(mpInpWith);
	const float fWithButtonY = vPos.y;
	vPos.y += 26;

	vPos.y += 6;
	mfBakeY = vPos.y;
	auto button = [&](const tWString& asText, float afX, float afWidth) {
		cWidgetButton* pButton = mpSet->CreateWidgetButton(cVector3f(afX, vPos.y, vPos.z), cVector2f(afWidth, 22), asText, mpBGFrame);
		pButton->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(ButtonPressed));
		return pButton;
	};
	mpBtnWithAll = button(_W("All other lights"), 10, 120);
	mpBtnWithAll->SetPosition(cVector3f(10, fWithButtonY, 0.1f));
	mpBtnBake = button(_W("Bake"), 10, 92);
	mpBtnBakeAll = button(_W("Bake all lights"), 106, 94);
	vPos.y += 26;
	mpBtnClear = button(_W("Clear face flags"), 10, 92);
	mpBtnRemove = button(_W("Remove settings"), 106, 94);
	vPos.y += 28;
	mpLblStatus = mpSet->CreateWidgetLabel(vPos, cVector2f(190, 80), _W(""), mpBGFrame);
	mpLblStatus->SetWordWrap(true);
}

//////////////////////////////////////////////////////////////////////////

void cEditorWindowEmission::OnUpdate(float afTimeStep)
{
	if (mlShownVersion == mpMode->GetSceneVersion())
		return;
	mlShownVersion = mpMode->GetSceneVersion();

	cEmissionBakeScene* pScene = mpMode->GetScene();
	mpInpLight->ClearValues();
	int lCurrent = 0;
	for (size_t i = 0; i < pScene->GetLights().size(); ++i)
	{
		mpInpLight->AddValue(cString::To16Char(pScene->GetLights()[i].msName));
		if (pScene->GetLights()[i].msName == mpMode->GetLightName())
			lCurrent = (int)i;
	}
	if (pScene->GetLights().empty())
		mpLblStatus->SetText(_W("The entity has no lights"));
	else
		mpInpLight->SetValue(lCurrent, false);
	FillInputs();
}

void cEditorWindowEmission::FillInputs()
{
	emission::LightConfig* p = mpMode->GetLightConfig();
	if (p == NULL)
		return;
	auto vec = [](const emission::Vec3& v) { return cVector3f((float)v.x, (float)v.y, (float)v.z); };
	const bool painted = p->mode == "Emissive";
	if (mpMode->mlPaintRole >= 0 && painted != (mpMode->mlPaintRole == (int)emission::Role::Emissive))
		mpMode->mlPaintRole = (int)(painted ? emission::Role::Emissive : emission::Role::Glass);
	mpInpStrength->GetHandle()->SetVisible(painted);
	iEditorInput* optics[] = {mpInpThreshold, mpInpOrigin, mpInpAxis, mpInpShape, mpInpShapeSize,
		mpInpRadius, mpInpMap, mpInpTubeLength, mpInpReceiverDistance, mpInpLayers, mpInpEmitEnds,
		mpInpPassOnMiss, mpInpIor, mpInpRoughness, mpInpNormalStrength, mpInpUseNormalMap,
		mpInpTint, mpInpQuality, mpInpSize, mpInpSamples, mpInpSpotFov, mpInpCircular};
	for (auto* input : optics)
		input->GetHandle()->SetVisible(!painted);
	mpInpWith->GetHandle()->SetVisible(p->mode == "Glass");
	mpBtnWithAll->SetVisible(p->mode == "Glass");
	mpPaintHint->SetVisible(painted);
	const float y = painted ? mfPaintBakeY : mfBakeY;
	mpBtnBake->SetPosition(cVector3f(10, y, 0.1f));
	mpBtnBakeAll->SetPosition(cVector3f(106, y, 0.1f));
	mpBtnClear->SetPosition(cVector3f(10, y + 26, 0.1f));
	mpBtnRemove->SetPosition(cVector3f(106, y + 26, 0.1f));
	mpLblStatus->SetPosition(cVector3f(10, y + 54, 0.1f));
	mpInpStrength->SetValue(mpMode->mfStrength, false);
	mpInpPaint->SetValue(mpMode->mlPaintRole < 0 ? 3 : painted ? 4 : mpMode->mlPaintRole == (int)emission::Role::Glass ? 0 : mpMode->mlPaintRole == (int)emission::Role::Occluder ? 1 : 2, false);
	mpInpGrow->SetValue(mpMode->mbGrow, false);
	mpInpThreshold->SetValue(p->rules.empty() ? 0.3f : (float)p->rules[0].threshold, false);
	mpInpOrigin->SetValue(vec(p->origin), false);
	mpInpAxis->SetValue(vec(p->axis), false);
	mpInpRadius->SetValue((float)p->radius, false);
	const char* vShapes[6] = { "auto", "Disk", "Sphere", "Rect", "Ellipse", "Box" };
	int lShape = 0;
	for (int i = 0; i < 6; ++i)
		if (p->shape == vShapes[i])
			lShape = i;
	mpInpShape->SetValue(lShape, false);
	mpInpShapeSize->SetValue(vec(p->emitterSize), false);
	mpInpMode->SetValue(painted ? 2 : p->mode == "Profile" ? 1 : 0, false);
	const emission::QualityPreset* pPreset = emission::PresetOf(*p);
	mpInpQuality->SetValue(pPreset ? (int)(pPreset - &emission::QualityPresets()[0]) : (int)emission::QualityPresets().size(), false);
	mpInpMap->SetValue(cString::To16Char(p->map), false);
	mpInpWith->SetValue(cString::To16Char(p->with), false);
	mpInpPassOnMiss->SetValue(p->passOnMiss, false);
	mpInpTubeLength->SetValue((float)p->tubeLength, false);
	mpInpEmitEnds->SetValue(p->emitEnds, false);
	mpInpReceiverDistance->SetValue((float)p->receiverDistance, false);
	mpInpLayers->SetValue((float)p->layers, false);
	mpInpIor->SetValue((float)p->ior, false);
	mpInpRoughness->SetValue((float)p->roughness, false);
	mpInpUseNormalMap->SetValue(p->useNormalMap, false);
	mpInpNormalStrength->SetValue((float)p->normalStrength, false);
	mpInpTint->SetValue(vec(p->tint), false);
	mpInpSize->SetValue((float)p->size, false);
	mpInpSamples->SetValue((float)p->samples, false);
	mpInpSpotFov->SetValue((float)p->spotFov, false);
	mpInpCircular->SetValue(p->circular, false);
}

void cEditorWindowEmission::ReadPaint()
{
	const int vPaint[5] = { (int)emission::Role::Glass, (int)emission::Role::Occluder, (int)emission::Role::Ignore, -1, (int)emission::Role::Emissive };
	mpMode->mlPaintRole = vPaint[std::min(std::max(mpInpPaint->GetValue(), 0), 4)];
	mpMode->mfStrength = mpInpStrength->GetValue();
	mpMode->mbGrow = mpInpGrow->GetValue();
}

void cEditorWindowEmission::ReadInputs()
{
	emission::LightConfig* p = mpMode->GetLightConfig();
	if (p == NULL)
		return;
	auto vec = [](const cVector3f& v) { return emission::Vec3(v.x, v.y, v.z); };
	ReadPaint();
	// The threshold shown is the first rule's; the default rule set has just that one.
	if (p->rules.empty())
		p->rules.push_back(emission::FaceRule());
	p->rules[0].threshold = mpInpThreshold->GetValue();
	p->origin = vec(mpInpOrigin->GetValue());
	p->axis = vec(mpInpAxis->GetValue());
	p->radius = mpInpRadius->GetValue();
	const char* vShapes[6] = { "auto", "Disk", "Sphere", "Rect", "Ellipse", "Box" };
	p->shape = vShapes[std::min(std::max(mpInpShape->GetValue(), 0), 5)];
	p->emitterSize = vec(mpInpShapeSize->GetValue());
	p->mode = mpInpMode->GetValue() == 2 ? "Emissive" : mpInpMode->GetValue() == 1 ? "Profile" : "Glass";
	p->map = cString::To8Char(mpInpMap->GetValue());
	p->with = cString::To8Char(mpInpWith->GetValue());
	p->passOnMiss = mpInpPassOnMiss->GetValue();
	p->tubeLength = mpInpTubeLength->GetValue();
	p->emitEnds = mpInpEmitEnds->GetValue();
	p->receiverDistance = mpInpReceiverDistance->GetValue();
	p->layers = (int)mpInpLayers->GetValue();
	p->ior = mpInpIor->GetValue();
	p->roughness = mpInpRoughness->GetValue();
	p->useNormalMap = mpInpUseNormalMap->GetValue();
	p->normalStrength = mpInpNormalStrength->GetValue();
	p->tint = vec(mpInpTint->GetValue());
	p->size = (int)mpInpSize->GetValue();
	p->samples = (int)mpInpSamples->GetValue();
	p->spotFov = mpInpSpotFov->GetValue();
	p->circular = mpInpCircular->GetValue();
}

//////////////////////////////////////////////////////////////////////////

bool cEditorWindowEmission::WindowSpecificInputCallback(iEditorInput* apInput)
{
	cEmissionBakeScene* pScene = mpMode->GetScene();
	if (apInput == mpInpLight)
	{
		int lIdx = mpInpLight->GetValue();
		if (lIdx >= 0 && lIdx < (int)pScene->GetLights().size())
			mpMode->SetLightName(pScene->GetLights()[lIdx].msName);
		return true;
	}
	// What a click does is not a setting of the light.
	if (apInput == mpInpPaint || apInput == mpInpGrow || apInput == mpInpStrength)
	{
		ReadPaint();
		if (apInput == mpInpPaint && mpMode->mlPaintRole >= 0)
		{
			auto* cfg = mpMode->GetLightConfig();
			const bool painted = mpMode->mlPaintRole == (int)emission::Role::Emissive;
			if (cfg && painted != (cfg->mode == "Emissive"))
			{
				cfg->mode = painted ? "Emissive" : "Glass";
				mpMode->Commit();
				FillInputs();
			}
		}
		return true;
	}
	ReadInputs();
	if (apInput == mpInpMode)
		mpMode->mlPaintRole = (int)(mpInpMode->GetValue() == 2 ? emission::Role::Emissive : emission::Role::Glass);
	if (apInput == mpInpQuality)
	{
		// A preset sets both numbers; "Custom" leaves them as typed.
		const int lPreset = mpInpQuality->GetValue();
		if (emission::LightConfig* p = mpMode->GetLightConfig())
			if (lPreset >= 0 && lPreset < (int)emission::QualityPresets().size())
			{
				p->size = emission::QualityPresets()[lPreset].size;
				p->samples = emission::QualityPresets()[lPreset].samples;
			}
	}
	mpMode->Commit();
	FillInputs();
	return true;
}

bool cEditorWindowEmission::ButtonPressed(iWidget* apWidget, const cGuiMessageData& aData)
{
	if (apWidget == mpBtnBake || apWidget == mpBtnBakeAll)
		mpLblStatus->SetText(mpMode->Bake(apWidget == mpBtnBakeAll));
	else if (apWidget == mpBtnWithAll)
	{
		if (emission::LightConfig* p = mpMode->GetLightConfig())
		{
			p->with.clear();
			for (const cEmissionLight& light : mpMode->GetScene()->GetLights())
				if (light.msName != mpMode->GetLightName())
					p->with += (p->with.empty() ? "" : ",") + light.msName;
			mpMode->Commit();
			FillInputs();
		}
	}
	else if (apWidget == mpBtnClear)
	{
		if (emission::LightConfig* p = mpMode->GetLightConfig())
		{
			p->overrides.clear();
			mpMode->Commit();
			mpLblStatus->SetText(_W("Face flags cleared; the rules decide"));
		}
	}
	else if (apWidget == mpBtnRemove)
	{
		mpMode->RemoveSettings();
		mpLblStatus->SetText(_W("Settings removed from the light; its profile is kept"));
	}
	return true;
}
kGuiCallbackDeclaredFuncEnd(cEditorWindowEmission, ButtonPressed);
