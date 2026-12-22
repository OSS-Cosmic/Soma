#ifndef LUX_SCRIPT_PLAYER_STATE_H
#define LUX_SCRIPT_PLAYER_STATE_H

// SOMA (HPL3) style player states: thin native wrappers around script classes
// registered by cScrPlayer.Init() through cLuxPlayer::AddState / AddMoveState.
// Retail: cLuxPlayerState / cLuxMoveState (Soma.bin.x86_64 0xb21440, 0x9e8710).
//
// Scripts see these as the HPL3 types "cLuxPlayerState" / "cLuxMoveState". Their
// field properties are registered at fixed offsets (R_cLuxPlayerState /
// R_cLuxMoveState in Hpl3ScriptDeclarations.cpp), so the pointer handed to
// scripts is the leading data block, which must keep that exact layout.

#include "LuxBase.h"
#include "LuxScriptObject.h"

class cLuxPlayer;
class cLuxScriptPlayerState;
class cLuxStateArchive;
class cLuxScriptMoveState;

//----------------------------------------------

/** Layout of R_cLuxPlayerState, plus a back pointer. Script handle = this. */
struct cLuxScriptPlayerStateData
{
	int mlId;
	cLuxPlayer *mpPlayer;

	cLuxScriptPlayerState *mpOwner;
};

/** Layout of R_cLuxMoveState, plus extras. Script handle = this. */
struct cLuxScriptMoveStateData
{
	int mlId;
	cLuxPlayer *mpPlayer;
	float mfMaxForwardSpeed;
	float mfMaxBackwardSpeed;
	float mfMaxSidwaySpeed;
	float mfForwardAcc;
	float mfSidewayAcc;
	float mfForwardDeacc;
	float mfSidewayDeacc;
	float mfForwardOppositeDirAccMul;
	float mfSidewayOppositeDirAccMul;
	float mfMaxForwardSpeedMul;
	float mfMaxBackwardSpeedMul;
	float mfMaxSidwaySpeedMul;

	cLuxScriptMoveState *mpOwner;
};

//----------------------------------------------

class cLuxScriptPlayerState
{
public:
	cLuxScriptPlayerState(const tString& asName, const tString& asScriptFile, const tString& asScriptClass,
						  int alId, cLuxPlayer *apPlayer);
	~cLuxScriptPlayerState();

	bool LoadScript();

	const tString& GetName(){ return msName; }
	int GetId(){ return mData.mlId; }
	cLuxScriptPlayerStateData* GetScriptHandle(){ return &mData; }
	cLuxScriptObject* GetScript(){ return &mScript; }

	void OnEnterState(int alPrevStateId);
	void OnLeaveState(int alNextStateId);

	/** True = pass the input on to the move state / player script. */
	bool OnSubAction(int alAction, bool abPressed);
	bool OnSubAnalogInput(int alAnalogId, const cVector3f& avAmount);
	bool OnSubExitPressed();

	void Update(float afTimeStep);
	void PostUpdate(float afTimeStep);
	void VariableUpdate(float afTimeStep);
	void OnDraw(float afFrameTime);
	void OnGui(float afTimeStep);
	void Reset();
	void OnMapEnter(cLuxMap *apMap);
	void OnMapLeave(cLuxMap *apMap);
	void CreateWorldEntities(cLuxMap *apMap);
	void DestroyWorldEntities(cLuxMap *apMap);
	void PreloadData(cLuxMap *apMap);
	void LoadUserConfig();
	void SaveUserConfig();
	float DrawDebugOutput(cGuiSet *apSet, iFontData *apFont, float afStartY);

private:
	cLuxScriptPlayerStateData mData;
	tString msName;
	tString msScriptFile;
	tString msScriptClass;
	cLuxScriptObject mScript;
};

//----------------------------------------------

class cLuxScriptMoveState
{
public:
	cLuxScriptMoveState(const tString& asName, const tString& asScriptFile, const tString& asScriptClass,
						int alId, cLuxPlayer *apPlayer);
	~cLuxScriptMoveState();

	bool LoadScript();

	const tString& GetName(){ return msName; }
	int GetId(){ return mData.mlId; }
	cLuxScriptMoveStateData* GetScriptHandle(){ return &mData; }
	cLuxScriptObject* GetScript(){ return &mScript; }

	void SerializeState(cLuxStateArchive &ar);
	void SetAutoUpdateSpeedSettings(bool abX){ mbAutoUpdateSpeedSettings = abX; }

	void OnEnterState(int alPrevStateId);
	void OnLeaveState(int alNextStateId);

	bool OnSubAction(int alAction, bool abPressed);
	bool OnSubAnalogInput(int alAnalogId, const cVector3f& avAmount);

	/** Script Update, then pushes the speed fields to the character body. */
	void Update(float afTimeStep);
	void PostUpdate(float afTimeStep);
	void VariableUpdate(float afTimeStep);
	void OnDraw(float afFrameTime);
	void OnGui(float afTimeStep);
	void Reset();
	void OnMapEnter(cLuxMap *apMap);
	void OnMapLeave(cLuxMap *apMap);
	void CreateWorldEntities(cLuxMap *apMap);
	void DestroyWorldEntities(cLuxMap *apMap);
	void PreloadData(cLuxMap *apMap);
	void LoadUserConfig();
	void SaveUserConfig();
	float DrawDebugOutput(cGuiSet *apSet, iFontData *apFont, float afStartY);

private:
	void ApplySpeedSettings();

	cLuxScriptMoveStateData mData;
	tString msName;
	tString msScriptFile;
	tString msScriptClass;
	bool mbAutoUpdateSpeedSettings;
	cLuxScriptObject mScript;
};

#endif // LUX_SCRIPT_PLAYER_STATE_H
