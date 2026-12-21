// Edit mode of the ModelEditor for baked emission profiles. Shows every
// triangle of the entity's mesh tinted by what it does to light, lets a click
// flag one (or a flat patch of them), and bakes the profile of one of the
// entity's lights. The settings are kept on the light and saved with it.
#ifndef EDITOR_EDIT_MODE_EMISSION_H
#define EDITOR_EDIT_MODE_EMISSION_H

#include "EditorEditMode.h"

#include "EmissionBakeScene.h"

class cModelEditorWorld;

class cEditorEditModeEmission : public iEditorEditMode
{
public:
	cEditorEditModeEmission(iEditorBase* apEditor, cModelEditorWorld* apWorld);

	// What a click does: one of emission::Role, or -1 to hand the face back to the rules.
	int mlPaintRole = (int)emission::Role::Glass;
	float mfStrength = 1;
	bool mbGrow = true; // also flag the connected faces in the same plane

	// The entity as it is in the editor now.
	cEmissionBakeScene* GetScene();
	const hpl::tString& GetLightName() { return msLight; }
	void SetLightName(const hpl::tString& asName);
	// The settings shown for the current light: its own, or the defaults while it
	// has none. NULL without a light. Call Commit() after changing them.
	emission::LightConfig* GetLightConfig();
	bool LightHasSettings();
	// Store the shown settings on the light.
	void Commit();
	// Drop the light's settings; the entity is then saved without them.
	void RemoveSettings();
	// Counts up whenever the lights or the shown settings may have changed.
	int GetSceneVersion() { GetScene(); return mlSceneVersion; }

	// Bake the current light, or every light that has settings. Returns a line for the status label.
	hpl::tWString Bake(bool abAll);

	void OnSetCurrent(bool abX);
	void OnViewportMouseDown(int alButtons);
	void DrawPostGrid(cEditorWindowViewport* apViewport, hpl::DebugDraw* apFunctions, const hpl::cVector3f& avPos);

protected:
	iEditorWindow* CreateSpecificWindow();
	void LoadCurrent();
	void RefreshRoles();

	cModelEditorWorld* mpWorld;
	cEmissionBakeScene mScene;
	bool mbSceneValid = false;
	unsigned int mlSeenModifications = 0;
	size_t mlSeenEntities = 0;
	int mlSceneVersion = 0;
	hpl::tString msLight;
	emission::LightConfig mCurrent; // of msLight
	std::vector<emission::Role> mvRoles; // per triangle, masks decided
};

#endif
