#ifndef LUX_USER_MODULE_H
#define LUX_USER_MODULE_H

// HPL3 script user module (retail cLuxUserModule). config/Modules.cfg lists
// script classes (MenuHandler, HintHandler, ...) that run as engine modules:
// each is an iLuxUpdateable that hosts one script object and forwards the
// update callbacks to it. Scripts reach them through
// cLux_GetUserModuleFromID / cLux_GetUserModuleFromName.

#include "LuxBase.h"
#include "LuxScriptObject.h"

class asIScriptObject;

class cLuxUserModule : public iLuxUpdateable
{
public:
	cLuxUserModule(const tString& asName, int alId);
	~cLuxUserModule();

	bool Load(const tString& asScriptFile, const tString& asScriptClass);

	int GetId() const { return mlId; }
	cLuxScriptObject* GetScriptObject() { return &mScriptObject; }

	/** The hosted script object, or NULL if it failed to load. Not AddRef'd. */
	asIScriptObject* GetScriptInstance();

	///////////////////////////////
	// iUpdateable / iLuxUpdateable
	void OnStart();
	void Reset();
	void Update(float afTimeStep);
	void PostUpdate(float afTimeStep);
	void OnDraw(float afFrameTime);
	void OnPostRender(float afFrameTime);
	void OnEnterContainer(const tString& asOldContainer);
	void OnLeaveContainer(const tString& asNewContainer);
	void OnGameStart();
	void OnMapEnter(cLuxMap *apMap);
	void OnMapLeave(cLuxMap *apMap);
	void CreateWorldEntities(cLuxMap *apMap);
	void DestroyWorldEntities(cLuxMap *apMap);
	void LoadUserConfig();
	void SaveUserConfig();
	void OnAction(int alAction, bool abPressed) override;

	///////////////////////////////
	// Registry
	static cLuxUserModule* GetFromID(int alId);
	static cLuxUserModule* GetFromName(const tString& asName);
	/** Calls OnGui(float) on every loaded module, in id order. */
	static void RunOnGuiAll(float afTimeStep);

	/**
	 * Reads asFile (config/Modules.cfg) and creates every listed module through
	 * gpBase->AddModule / AddGlobalModule.
	 */
	static void CreateModulesFromFile(const tString& asFile);

private:
	int mlId;
	cLuxScriptObject mScriptObject;
};

#endif // LUX_USER_MODULE_H
