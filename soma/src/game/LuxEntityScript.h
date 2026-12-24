#ifndef LUX_ENTITY_SCRIPT_H
#define LUX_ENTITY_SCRIPT_H

// HPL3 per-entity script object. SOMA's entity types (EntityTypes.cfg) name a
// script class per type (cScrAreaCameraAnimationNode, cScrPropGrab, ...); every
// entity of that type gets its own instance. Mirrors retail SOMA's
// iLuxEntity script host: the instance gets SetupBaseInterface(<Type>@) and
// Init(), then SetupAfterLoad with the entity variables, OnAfterWorldLoad once
// the map is loaded, and from then on the per-frame and event callbacks.
//
// The instance is registered under the entity name, so other scripts reach it
// with cScript_RunGlobalFunc("<entity>", "<class>", "_Global_Func").

#include "LuxBase.h"
#include "LuxEntityMessage.h"
#include "LuxScriptObject.h"
#include <memory>

class iLuxEntity;

namespace hpl { class IReflection; }
class cLuxStateArchive;

class cLuxEntityScript
{
public:
	static void Reflect(hpl::IReflection& context);
	/** Retail iLuxEntity::OnInteract: runs the player interact callback, then the
	 * script class's OnInteract; entities without a script use iLuxEntity::OnInteract. */
	static bool EntityOnInteract(iLuxEntity *apEntity, int alType, iPhysicsBody *apBody, const cVector3f& avPos, const tString& asData);
	cLuxEntityScript(iLuxEntity *apEntity);
	~cLuxEntityScript();

	/** asBaseType: script type of mBaseObj (cLuxArea, cLuxProp, ...). */
	bool Load(const tString& asFile, const tString& asClass, const tString& asBaseType);
	bool IsLoaded() const { return mObject.IsLoaded(); }
	const tString& GetClassName() const { return mObject.GetClassName(); }
	std::weak_ptr<void> GetQueryLifetimeToken() const { return mpQueryLifetime; }
	cLuxScriptObject* GetObject() { return &mObject; }

	///////////////////////////
	// Lifecycle
	void SetupAfterLoad(cWorld *apWorld, cResourceVarsObject *apVars, cResourceVarsObject *apInstanceVars, bool abInstanceVarsArg);
	void AfterWorldLoad();
	void BeforeEntityDestruction();
	void ResetProperties();

	///////////////////////////
	// Per frame (only for active entities)
	void Update(float afTimeStep);
	void PostUpdate(float afTimeStep);

	///////////////////////////
	// Events
	void OnSetActive(bool abX);
	void OnConnectionStateChange(iLuxEntity *apEntity, int alState);
	/** The entity followed its attachment parent; a_mtxTransformAdd is the parent's movement in world space. */
	void OnAttachmentUpdate(const cMatrixf& a_mtxTransformAdd);
	bool CanInteract(int alType, iPhysicsBody *apBody, bool abDefault);
	bool OnInteract(int alType, iPhysicsBody *apBody, const cVector3f& avPos, const tString& asData, bool abDefault);
	int GetInteractIconId(int alType, iPhysicsBody *apBody, int alDefault);
	/** void OnRecieveMessage(int, cLuxEntityMessageData@) and the state machine's message functions. */
	void OnRecieveMessage(const cLuxEntityMessage& aMessage);
	void OnRecieveMessage(int alMessageId, int alX=0, const tString& asX=""){ OnRecieveMessage(cLuxEntityMessage(alMessageId, alX, asX)); }

	///////////////////////////
	// Sleep / update rate
	void WakeUp() { mbSleeping = false; }
	void SetAutoSleep(bool abX) { mbAutoSleep = abX; if(!abX) mbSleeping = false; }
	bool GetAutoSleep() const { return mbAutoSleep; }
	bool IsSleeping() const { return mbSleeping; }
	void SetVariableUpdateRate(float afX) { mfVariableUpdateRate = afX; }

	///////////////////////////
	// Area collision check (cLuxArea::SetCheckCollision)
	void SetCheckCollision(bool abX) { mbCheckCollision = abX; }
	bool GetCheckCollision() const { return mbCheckCollision; }
	void SetupCheckCollision(bool abCenterInside, bool abDynamic, bool abStatic, bool abCharacters);

	///////////////////////////
	// Interaction state
	void SetIsInteractedWith(bool abX) { mbInteractedWith = abX; }
	bool IsInteractedWith() const { return mbInteractedWith; }

	///////////////////////////
	// Entity timers (Timer_*). Numeric ids are kept as "#<id>".
	void TimerAdd(const tString& asId, bool abNumeric, uint64_t alId, float afTime, const tString& asFunc, bool abCreateIfExist, bool abRepeat);
	void TimerRemove(const tString& asId);
	bool TimerExists(const tString& asId);
	float TimerGetTimeLeft(const tString& asId);
	void TimerSetPaused(const tString& asId, bool abX);
	bool TimerTimeHasPassed(const tString& asId, bool abNumeric, uint64_t alId, float afLength);
	float TimerGetValue(const tString& asId, float afMin, float afMax);
	void TimerClearAll() { m_mapTimers.clear(); }

	static tString NumericTimerId(uint64_t alId);
	/** Timers and the like; the script object is separate (LuxScriptState.cpp). */
	void SerializeState(cLuxStateArchive &ar);

	/** Script class of an entity ("" when it has none). */
	static const tString& GetEntityClassName(iLuxEntity *apEntity);

private:
	std::shared_ptr<void> mpQueryLifetime = std::make_shared<int>(0);
	void UpdateTimers(float afTimeStep);
	void UpdateCheckCollision(float afTimeStep);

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

	iLuxEntity *mpEntity;
	cLuxScriptObject mObject;

	bool mbHasUpdate;
	bool mbHasPostUpdate;
	bool mbHasVariableUpdate;
	bool mbHasAutoSleepCheck;
	bool mbHasAttachmentUpdate;

	bool mbAutoSleep;
	bool mbSleeping;
	float mfVariableUpdateRate;
	float mfVariableUpdateCount;

	bool mbCheckCollision;
	bool mbCheckCenterInside;
	bool mbCheckDynamic;
	bool mbCheckStatic;
	bool mbCheckCharacters;
	float mfTimeSinceCheck;

	bool mbInteractedWith;

	std::map<tString, cTimer> m_mapTimers;
};

#endif // LUX_ENTITY_SCRIPT_H
