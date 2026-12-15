#include "LuxScriptPlayerState.h"

#include "LuxPlayer.h"

#include <cstddef>
#include <cstdlib>

static_assert(offsetof(cLuxScriptPlayerStateData, mpPlayer) == sizeof(void*), "cLuxPlayerState script layout");
static_assert(offsetof(cLuxScriptMoveStateData, mfMaxSidwaySpeedMul) == sizeof(void*) * 2 + sizeof(float) * 11,
			  "cLuxMoveState script layout");

//////////////////////////////////////////////////////////////////////////
// PLAYER STATE
//////////////////////////////////////////////////////////////////////////

cLuxScriptPlayerState::cLuxScriptPlayerState(const tString& asName, const tString& asScriptFile, const tString& asScriptClass,
											 int alId, cLuxPlayer *apPlayer)
	: msName(asName), msScriptFile(asScriptFile), msScriptClass(asScriptClass)
{
	mData.mlId = alId;
	mData.mpPlayer = apPlayer;
	mData.mpOwner = this;
}

cLuxScriptPlayerState::~cLuxScriptPlayerState()
{
	mScript.Unload();
}

bool cLuxScriptPlayerState::LoadScript()
{
	return mScript.Load(msName, msScriptFile, msScriptClass, "cLuxPlayerState", &mData);
}

//-----------------------------------------------------------------------

void cLuxScriptPlayerState::OnEnterState(int alPrevStateId){ mScript.CallInt("void OnEnterState(int)", alPrevStateId); }
void cLuxScriptPlayerState::OnLeaveState(int alNextStateId){ mScript.CallInt("void OnLeaveState(int)", alNextStateId); }

bool cLuxScriptPlayerState::OnSubAction(int alAction, bool abPressed)
{
	return mScript.CallBoolIntBool("bool OnAction(int, bool)", alAction, abPressed, true);
}
bool cLuxScriptPlayerState::OnSubAnalogInput(int alAnalogId, const cVector3f& avAmount)
{
	return mScript.CallBoolIntVector3("bool OnAnalogInput(int, const cVector3f&in)", alAnalogId, avAmount, true);
}
bool cLuxScriptPlayerState::OnSubExitPressed()
{
	cLuxScriptObject *pS = &mScript;
	if(pS->HasMethod("bool OnExitPressed()")==false) return true;
	// No bool/no-arg helper: treat as handled-through.
	pS->CallVoid("bool OnExitPressed()");
	return true;
}

void cLuxScriptPlayerState::Update(float afTimeStep)
{
	mScript.CallFloat("void Update(float)", afTimeStep);
}
void cLuxScriptPlayerState::PostUpdate(float afTimeStep){ mScript.CallFloat("void PostUpdate(float)", afTimeStep); }
void cLuxScriptPlayerState::VariableUpdate(float afTimeStep){ mScript.CallFloat("void VariableUpdate(float)", afTimeStep); }
void cLuxScriptPlayerState::OnDraw(float afFrameTime){ mScript.CallFloat("void OnDraw(float)", afFrameTime); }
void cLuxScriptPlayerState::OnGui(float afTimeStep){ mScript.CallFloat("void OnGui(float)", afTimeStep); }
void cLuxScriptPlayerState::Reset(){ mScript.CallVoid("void Reset()"); }
void cLuxScriptPlayerState::OnMapEnter(cLuxMap *apMap){ mScript.CallObject("void OnMapEnter(cLuxMap@)", apMap); }
void cLuxScriptPlayerState::OnMapLeave(cLuxMap *apMap){ mScript.CallObject("void OnMapLeave(cLuxMap@)", apMap); }
void cLuxScriptPlayerState::CreateWorldEntities(cLuxMap *apMap){ mScript.CallObject("void CreateWorldEntities(cLuxMap@)", apMap); }
void cLuxScriptPlayerState::DestroyWorldEntities(cLuxMap *apMap){ mScript.CallObject("void DestroyWorldEntities(cLuxMap@)", apMap); }
void cLuxScriptPlayerState::PreloadData(cLuxMap *apMap){ mScript.CallObject("void PreloadData(cLuxMap@)", apMap); }
void cLuxScriptPlayerState::LoadUserConfig(){ mScript.CallVoid("void LoadUserConfig()"); }
void cLuxScriptPlayerState::SaveUserConfig(){ mScript.CallVoid("void SaveUserConfig()"); }
float cLuxScriptPlayerState::DrawDebugOutput(cGuiSet *apSet, iFontData *apFont, float afStartY)
{
	return mScript.CallFloatGuiFont("float DrawDebugOutput(cGuiSet@, iFontData@, float)", apSet, apFont, afStartY, afStartY);
}

//////////////////////////////////////////////////////////////////////////
// MOVE STATE
//////////////////////////////////////////////////////////////////////////

cLuxScriptMoveState::cLuxScriptMoveState(const tString& asName, const tString& asScriptFile, const tString& asScriptClass,
										 int alId, cLuxPlayer *apPlayer)
	: msName(asName), msScriptFile(asScriptFile), msScriptClass(asScriptClass), mbAutoUpdateSpeedSettings(true)
{
	mData.mlId = alId;
	mData.mpPlayer = apPlayer;
	mData.mfMaxForwardSpeed = 2.5f;
	mData.mfMaxBackwardSpeed = 2.0f;
	mData.mfMaxSidwaySpeed = 2.25f;
	mData.mfForwardAcc = 8.0f;
	mData.mfSidewayAcc = 8.0f;
	mData.mfForwardDeacc = 11.0f;
	mData.mfSidewayDeacc = 11.0f;
	mData.mfForwardOppositeDirAccMul = 1.0f;
	mData.mfSidewayOppositeDirAccMul = 1.0f;
	mData.mfMaxForwardSpeedMul = 1.0f;
	mData.mfMaxBackwardSpeedMul = 1.0f;
	mData.mfMaxSidwaySpeedMul = 1.0f;
	mData.mpOwner = this;
}

cLuxScriptMoveState::~cLuxScriptMoveState()
{
	mScript.Unload();
}

bool cLuxScriptMoveState::LoadScript()
{
	return mScript.Load(msName, msScriptFile, msScriptClass, "cLuxMoveState", &mData);
}

//-----------------------------------------------------------------------

void cLuxScriptMoveState::OnEnterState(int alPrevStateId){ mScript.CallInt("void OnEnterState(int)", alPrevStateId); }
void cLuxScriptMoveState::OnLeaveState(int alNextStateId){ mScript.CallInt("void OnLeaveState(int)", alNextStateId); }

bool cLuxScriptMoveState::OnSubAction(int alAction, bool abPressed)
{
	return mScript.CallBoolIntBool("bool OnAction(int, bool)", alAction, abPressed, true);
}
bool cLuxScriptMoveState::OnSubAnalogInput(int alAnalogId, const cVector3f& avAmount)
{
	return mScript.CallBoolIntVector3("bool OnAnalogInput(int, const cVector3f&in)", alAnalogId, avAmount, true);
}

// Retail 0x9ec600: script Update, then the speed fields go to the body.
void cLuxScriptMoveState::Update(float afTimeStep)
{
	mScript.CallFloat("void Update(float)", afTimeStep);
	if(mbAutoUpdateSpeedSettings) ApplySpeedSettings();
}

void cLuxScriptMoveState::ApplySpeedSettings()
{
	iCharacterBody *pBody = mData.mpPlayer ? mData.mpPlayer->GetCharacterBody() : NULL;
	if(pBody==NULL) return;

	pBody->SetMaxPositiveMoveSpeed(eCharDir_Forward, mData.mfMaxForwardSpeed * mData.mfMaxForwardSpeedMul);
	pBody->SetMaxNegativeMoveSpeed(eCharDir_Forward, -(mData.mfMaxBackwardSpeed * mData.mfMaxBackwardSpeedMul));
	pBody->SetMaxPositiveMoveSpeed(eCharDir_Right, mData.mfMaxSidwaySpeed * mData.mfMaxSidwaySpeedMul);
	pBody->SetMaxNegativeMoveSpeed(eCharDir_Right, -(mData.mfMaxSidwaySpeed * mData.mfMaxSidwaySpeedMul));
	pBody->SetMoveAcc(eCharDir_Forward, mData.mfForwardAcc);
	pBody->SetMoveAcc(eCharDir_Right, mData.mfSidewayAcc);
	pBody->SetMoveDeacc(eCharDir_Forward, mData.mfForwardDeacc);
	pBody->SetMoveDeacc(eCharDir_Right, mData.mfSidewayDeacc);
	pBody->SetMoveOppositeDirAccMul(eCharDir_Forward, mData.mfForwardOppositeDirAccMul);
	pBody->SetMoveOppositeDirAccMul(eCharDir_Right, mData.mfSidewayOppositeDirAccMul);
}

void cLuxScriptMoveState::PostUpdate(float afTimeStep){ mScript.CallFloat("void PostUpdate(float)", afTimeStep); }
void cLuxScriptMoveState::VariableUpdate(float afTimeStep){ mScript.CallFloat("void VariableUpdate(float)", afTimeStep); }
void cLuxScriptMoveState::OnDraw(float afFrameTime){ mScript.CallFloat("void OnDraw(float)", afFrameTime); }
void cLuxScriptMoveState::OnGui(float afTimeStep){ mScript.CallFloat("void OnGui(float)", afTimeStep); }
void cLuxScriptMoveState::Reset(){ mScript.CallVoid("void Reset()"); }
void cLuxScriptMoveState::OnMapEnter(cLuxMap *apMap){ mScript.CallObject("void OnMapEnter(cLuxMap@)", apMap); }
void cLuxScriptMoveState::OnMapLeave(cLuxMap *apMap){ mScript.CallObject("void OnMapLeave(cLuxMap@)", apMap); }
void cLuxScriptMoveState::CreateWorldEntities(cLuxMap *apMap){ mScript.CallObject("void CreateWorldEntities(cLuxMap@)", apMap); }
void cLuxScriptMoveState::DestroyWorldEntities(cLuxMap *apMap){ mScript.CallObject("void DestroyWorldEntities(cLuxMap@)", apMap); }
void cLuxScriptMoveState::PreloadData(cLuxMap *apMap){ mScript.CallObject("void PreloadData(cLuxMap@)", apMap); }
void cLuxScriptMoveState::LoadUserConfig(){ mScript.CallVoid("void LoadUserConfig()"); }
void cLuxScriptMoveState::SaveUserConfig(){ mScript.CallVoid("void SaveUserConfig()"); }
float cLuxScriptMoveState::DrawDebugOutput(cGuiSet *apSet, iFontData *apFont, float afStartY)
{
	return mScript.CallFloatGuiFont("float DrawDebugOutput(cGuiSet@, iFontData@, float)", apSet, apFont, afStartY, afStartY);
}
