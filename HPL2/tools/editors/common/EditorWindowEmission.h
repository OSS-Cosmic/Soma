#ifndef EDITOR_WINDOW_EMISSION_H
#define EDITOR_WINDOW_EMISSION_H

#include "EditorWindow.h"

class cEditorEditModeEmission;

// Side panel of the emission edit mode: the selected light's bake settings,
// what a click on a face does, and the bake itself.
class cEditorWindowEmission : public iEditModeWindow
{
public:
	cEditorWindowEmission(cEditorEditModeEmission* apEditMode);

protected:
	void OnInitLayout();
	void OnUpdate(float afTimeStep);
	bool WindowSpecificInputCallback(iEditorInput* apInput);

	bool ButtonPressed(iWidget* apWidget, const cGuiMessageData& aData);
	kGuiCallbackDeclarationEnd(ButtonPressed);

	void FillInputs();
	void ReadInputs();
	void ReadPaint();

	cEditorEditModeEmission* mpMode;
	int mlShownVersion = -1;

	cEditorInputEnum* mpInpLight;
	cEditorInputEnum* mpInpPaint;
	cEditorInputBool* mpInpGrow;
	cEditorInputNumber* mpInpThreshold;
	cEditorInputNumber* mpInpStrength;

	cEditorInputVec3* mpInpOrigin;
	cEditorInputVec3* mpInpAxis;
	cEditorInputNumber* mpInpRadius;
	cEditorInputEnum* mpInpShape;
	cEditorInputVec3* mpInpShapeSize;
	cEditorInputEnum* mpInpMode;
	cEditorInputEnum* mpInpQuality;
	cEditorInputText* mpInpMap;
	cEditorInputBool* mpInpPassOnMiss;
	cEditorInputNumber* mpInpTubeLength;
	cEditorInputBool* mpInpEmitEnds;
	cEditorInputNumber* mpInpReceiverDistance;
	cEditorInputNumber* mpInpLayers;

	cEditorInputNumber* mpInpIor;
	cEditorInputNumber* mpInpRoughness;
	cEditorInputBool* mpInpUseNormalMap;
	cEditorInputNumber* mpInpNormalStrength;
	cEditorInputVec3* mpInpTint;

	cEditorInputNumber* mpInpSize;
	cEditorInputNumber* mpInpSamples;
	cEditorInputNumber* mpInpSpotFov;
	cEditorInputBool* mpInpCircular;
	cEditorInputText* mpInpWith;

	hpl::cWidgetButton* mpBtnBake;
	hpl::cWidgetButton* mpBtnBakeAll;
	hpl::cWidgetButton* mpBtnWithAll;
	hpl::cWidgetButton* mpBtnRemove;
	hpl::cWidgetButton* mpBtnClear;
	hpl::cWidgetLabel* mpLblStatus;
	hpl::cWidgetLabel* mpPaintHint;
	float mfBakeY;
	float mfPaintBakeY;
};

#endif
