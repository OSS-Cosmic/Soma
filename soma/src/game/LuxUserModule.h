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
namespace hpl { class IReflection; }
class cLuxStateArchive;

class cLuxUserModule : public iLuxUpdateable
{
public:
	static void Reflect(hpl::IReflection& context);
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
	static const std::map<int, cLuxUserModule*>& GetAll();
	/** Calls OnGui(float) on every loaded module, in id order. */
	static void RunOnGuiAll(float afTimeStep);

	/**
	 * Reads asFile (config/Modules.cfg) and creates every listed module through
	 * Interface<cLuxBase>::Get()->AddModule / AddGlobalModule.
	 */
	static void CreateModulesFromFile(const tString& asFile);
	/** Gives every loaded module a new script object, as retail does on the way back
	 *  to the main menu: nothing a script remembers of the last game may stay. A loaded
	 *  game needs it too, as scripts expect [nosave] members to start over: GameOverHandler
	 *  takes its screen down that way. abKeepMenu leaves the menu alone, as it runs loads. */
	static void RecreateAllScripts(bool abKeepMenu = false);

	void TimerAdd(const tString& asId, bool abNumeric, uint64_t alId, float afTime, const tString& asFunc, bool abCreateIfExist, bool abRepeat);
	void TimerRemove(const tString& asId);
	bool TimerExists(const tString& asId);
	float TimerGetTimeLeft(const tString& asId);
	void TimerSetPaused(const tString& asId, bool abX);
	bool TimerTimeHasPassed(const tString& asId, bool abNumeric, uint64_t alId, float afLength);
	float TimerGetValue(const tString& asId, float afMin, float afMax, hpl::eEasing aEasing=hpl::eEasing_Linear, bool abAbsValue=false);
	void TimerClearAll() { m_mapTimers.clear(); }

	static tString NumericTimerId(uint64_t alId);
	/** Timers and the like; the script object is separate (LuxScriptState.cpp). */
	void SerializeState(cLuxStateArchive &ar);

private:
	void UpdateTimers(float afTimeStep);
	/** Gameplay modules stand still with the game; the module of the pause menu runs. */
	bool IsGamePaused();
	struct cTimer
	{
		float mfTime;
		float mfLength;
		tString msId;
		tString msFunc;
		bool mbRepeat;
		bool mbPaused;
		bool mbNumeric;
		uint64_t mlId;
		void SerializeState(cLuxStateArchive &ar);
	};

	std::map<tString, cTimer> m_mapTimers;

	int mlId;
	cLuxScriptObject mScriptObject;
};

#endif // LUX_USER_MODULE_H
