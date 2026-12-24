#include "LuxDialogHandler.h"
#include "system/Trace.h"

#include <algorithm>
#include <cmath>

#include "LuxVoiceHandler.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxMapHelper.h"
#include "LuxPlayer.h"
#include "LuxEntity.h"
#include "LuxScriptObject.h"
#include "Hpl3ScriptApi.h"

#include "angelscript.h"
#include <scriptarray.h>

//////////////////////////////////////////////////////////////////////////
// INSTANCE
//////////////////////////////////////////////////////////////////////////

cLuxDialogInstance::cLuxDialogInstance(const tString& asName, cLuxDialogHandler *apHandler)
	: msName(asName), mpHandler(apHandler)
{
}

cLuxDialogInstance::~cLuxDialogInstance()
{
	for(cLuxDialogCharacter& c : mvCharacters) mpHandler->RemoveActiveCharacter(c.msName);
}

//-----------------------------------------------------------------------

cLuxDialogBranch* cLuxDialogInstance::AddBranch(const tString& asName, const tString& asNext)
{
	auto b = std::make_unique<cLuxDialogBranch>();
	b->msName = asName;
	b->msNextBranch = asNext;
	mvBranches.push_back(std::move(b));
	mlCurrentBranch = 0;
	return mvBranches.back().get();
}

void cLuxDialogInstance::AddCharacter(const tString& asName)
{
	for(cLuxDialogCharacter& c : mvCharacters) if(c.msName == asName) return;
	cLuxDialogCharacter c;
	c.msName = asName;
	mvCharacters.push_back(c);
	mpHandler->AddActiveCharacter(asName);
}

int cLuxDialogInstance::FindBranch(const tString& asName)
{
	for(size_t i=0; i<mvBranches.size(); ++i) if(mvBranches[i]->msName == asName) return (int)i;
	return -1;
}

cLuxDialogBranch* cLuxDialogInstance::CurrentBranch()
{
	if(mlCurrentBranch < 0 || mlCurrentBranch >= (int)mvBranches.size())
	{
		HPL_Error("Game", false, "Invalid branch index %d in dialog '%s'", mlCurrentBranch, msName.c_str());
		return NULL;
	}
	return mvBranches[mlCurrentBranch].get();
}

cLuxDialogSubject* cLuxDialogInstance::CurrentSubject()
{
	cLuxDialogBranch *b = CurrentBranch();
	if(b==NULL) return NULL;
	if(mlCurrentSubject < 0 || mlCurrentSubject >= (int)b->mvSubjects.size())
	{
		HPL_Error("Game", false, "Invalid subject index %d in branch '%s' in dialog '%s'", mlCurrentSubject, b->msName.c_str(), msName.c_str());
		return NULL;
	}
	return b->mvSubjects[mlCurrentSubject].get();
}

//-----------------------------------------------------------------------

void cLuxDialogInstance::StopScene()
{
	if(mpSceneInstance) mpSceneInstance->Stop();
	mpSceneInstance = NULL;
}

void cLuxDialogInstance::StartCurrent()
{
	if(CurrentBranch()==NULL) return;
	mlCurrentSubject = 0;
	StopScene();
	PlayCurrentSubject();
}

bool cLuxDialogInstance::PlayCurrentSubject()
{
	cLuxDialogSubject *s = CurrentSubject();
	if(s==NULL) return false;
	mlLastLineIdx = 0;

	if(s->msSubject == "")
	{
		mbInPause = true;
		mfPauseTimer = s->mfPauseTime;
		RunCurrentSubjectCallback(true);
		return true;
	}
	mbInPause = false;

	cLuxVoiceHandler *pVoice = Interface<cLuxBase>::Get()->mpVoiceHandler;
	if(!pVoice->Play(s->msSubject, -1, "", 100)) return false; // retail: the instance stalls
	RunCurrentSubjectCallback(true);
	cLuxVoiceSubject *vs = pVoice->GetSubject(s->msSubject);
	if(vs) mpSceneInstance = pVoice->GetSceneInstance(vs->mpScene->mlId);
	return true;
}

void cLuxDialogInstance::RunCurrentSubjectCallback(bool abStart)
{
	cLuxDialogSubject *s = CurrentSubject();
	if(s==NULL || s->msCallback == "") return;
	tString sSubject = s->msSubject;
	LuxCallMapScript("void", s->msCallback, "const tString&in asSubject, bool abStartOfSubject",
		[&](asIScriptContext *c){ c->SetArgObject(0, &sSubject); c->SetArgByte(1, abStart ? 1 : 0); });
}

void cLuxDialogInstance::EndDialog()
{
	if(!mbActive) return;
	mbActive = false;
	mbInPause = false;
	if(mpSceneInstance) mpSceneInstance->Stop();
}

void cLuxDialogInstance::SwitchToBranch(const tString& asName)
{
	if(asName == ""){ EndDialog(); return; }
	int lIdx = FindBranch(asName);
	if(lIdx < 0)
	{
		HPL_Error("Game", false, "Could not find branch '%s' in dialog instance '%s'", asName.c_str(), msName.c_str());
		EndDialog();
		return;
	}
	mlCurrentBranch = lIdx;
	mlCurrentSubject = 0;
	StopScene();
	PlayCurrentSubject();
}

//-----------------------------------------------------------------------

void cLuxDialogInstance::Update(float afTimeStep)
{
	if(!mbActive) return;
	if(mpSceneInstance==NULL && !mbInPause) return;
	if(mbWaitingForResponse) return;

	bool bStillPlaying = false;
	if(mbInPause)
	{
		mfPauseTimer -= afTimeStep;
		if(mfPauseTimer > 0) bStillPlaying = true;
		else mbInPause = false;
	}
	if(!bStillPlaying && mpSceneInstance && mpSceneInstance->IsActive()) bStillPlaying = true;

	if(!bStillPlaying)
	{
		RunCurrentSubjectCallback(false);
		if(!mbActive) return;
		if(CheckEvents(true)) return;
		if(CheckResponseSelection()) return;

		cLuxDialogBranch *b = CurrentBranch();
		if(b==NULL){ EndDialog(); return; }
		++mlCurrentSubject;
		if(mlCurrentSubject < (int)b->mvSubjects.size()){ PlayCurrentSubject(); return; }

		SwitchToBranch(b->msNextBranch);
		return;
	}

	cLuxDialogBranch *b = CurrentBranch();
	if(b==NULL || b->mvSubjects.empty())
	{
		HPL_Error("Game", false, "Branch '%s' in dialog '%s' is empty. Stopping dialog.", b ? b->msName.c_str() : "", msName.c_str());
		EndDialog();
		return;
	}
	mfLookCheckTimer += afTimeStep;
	if(mfLookCheckTimer >= 0.2f){ mfLookCheckTimer = 0; UpdatePlayerLooking(0.2f); }
	if(mpSceneInstance==NULL) return;
	cLuxVoiceLine *pLine = mpSceneInstance->GetCurrentLine();
	int lLine = pLine ? pLine->mlIndex : -1;
	if(lLine != mlLastLineIdx)
	{
		mlLastLineIdx = lLine;
		CheckEvents(false);
	}
}

//-----------------------------------------------------------------------

bool cLuxDialogInstance::CheckEvents(bool abEnd)
{
	cLuxDialogSubject *s = CurrentSubject();
	if(s==NULL) return false;
	// Copy: a branch switch can run script that builds or ends dialogs.
	std::vector<cLuxDialogBranchEvent> vEvents = s->mvEvents;
	for(cLuxDialogBranchEvent& ev : vEvents)
	{
		if(ev.mbAtEndOfSubject != abEnd) continue;
		if(CheckBranchEvent(ev)){ SwitchToBranch(ev.msNewBranch); return true; }
	}
	return false;
}

bool cLuxDialogInstance::CheckBranchEvent(cLuxDialogBranchEvent& aEvent)
{
	int v = (int)std::round(aEvent.mfValue);
	cLuxVoiceHandler *pVoice = Interface<cLuxBase>::Get()->mpVoiceHandler;
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	switch(aEvent.mlType)
	{
	case eLuxDialogBranchEvent_OutOfRange:
	{
		cCamera *pCam = Interface<cLuxBase>::Get()->mpPlayer ? Interface<cLuxBase>::Get()->mpPlayer->GetCamera() : NULL;
		if(pMap==NULL || pCam==NULL) return false;
		int n = 0, lFar = 0;
		for(cLuxDialogCharacter& c : mvCharacters)
		{
			cLuxVoiceSource *pSrc = pVoice->GetVoiceSource(c.msName);
			iLuxEntity *pEnt = pSrc ? pMap->GetEntityByName(pSrc->msEntity) : NULL;
			if(pEnt==NULL || pEnt->GetAttachEntity()==NULL) continue;
			++n;
			float fDist = cMath::Vector3Dist(pEnt->GetAttachEntity()->GetWorldPosition(), pCam->GetPosition());
			if(pSrc->mfMaxListeningDist > 0 && fDist > pSrc->mfMaxListeningDist) ++lFar;
		}
		return n > 0 && lFar == n;
	}
	case eLuxDialogBranchEvent_PlayerNotLooking:
	{
		int n = 0, k = 0;
		for(cLuxDialogCharacter& c : mvCharacters)
		{
			cLuxVoiceSource *pSrc = pVoice->GetVoiceSource(c.msName);
			if(pSrc==NULL || pMap==NULL || pMap->GetEntityByName(pSrc->msEntity)==NULL) continue;
			++n;
			if(c.mfNotLookingTime > 2.0f) ++k;
		}
		return n > 0 && k == n;
	}
	case eLuxDialogBranchEvent_SetVar: mpHandler->SetVar(aEvent.msVar, v); return false;
	case eLuxDialogBranchEvent_IncVar: mpHandler->IncVar(aEvent.msVar, v); return false;
	case eLuxDialogBranchEvent_VarEquals: return mpHandler->GetVar(aEvent.msVar) == v;
	case eLuxDialogBranchEvent_VarLesser: return mpHandler->GetVar(aEvent.msVar) < v;
	case eLuxDialogBranchEvent_VarGreater: return mpHandler->GetVar(aEvent.msVar) > v;
	case eLuxDialogBranchEvent_Callback:
	{
		if(aEvent.msVar == "") return false;
		cLuxDialogBranch *b = CurrentBranch();
		cLuxDialogSubject *s = CurrentSubject();
		tString sBranch = b ? b->msName : tString("");
		tString sSubject = s ? s->msSubject : tString("");
		tString sNew = aEvent.msNewBranch;
		int lLine = mlLastLineIdx;
		bool bRet = false;
		LuxCallMapScript("bool", aEvent.msVar,
			"const tString&in asBranch, const tString&in asBranchSubject, int alLineIndex, const tString&in asNewBranch",
			[&](asIScriptContext *c){ c->SetArgObject(0, &sBranch); c->SetArgObject(1, &sSubject);
									  c->SetArgDWord(2, (asDWORD)lLine); c->SetArgObject(3, &sNew); }, &bRet);
		return bRet;
	}
	}
	return false;
}

//-----------------------------------------------------------------------

void cLuxDialogInstance::UpdatePlayerLooking(float afStep)
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap();
	cCamera *pCam = Interface<cLuxBase>::Get()->mpPlayer ? Interface<cLuxBase>::Get()->mpPlayer->GetCamera() : NULL;
	if(pMap==NULL || pCam==NULL) return;
	for(cLuxDialogCharacter& c : mvCharacters)
	{
		cLuxVoiceSource *pSrc = Interface<cLuxBase>::Get()->mpVoiceHandler->GetVoiceSource(c.msName);
		iLuxEntity *pEnt = pSrc ? pMap->GetEntityByName(pSrc->msEntity) : NULL;
		if(pEnt==NULL) continue;
		cMeshEntity *pMesh = pEnt->GetMeshEntity();
		cBoundingVolume *pBV = pMesh ? pMesh->GetBoundingVolume() : NULL;
		if(pBV==NULL) continue;

		bool bSeen = false;
		if(pCam->GetFrustum()->CollideBoundingVolume(pBV) != eCollision_Outside)
		{
			// Retail casts five async rays (centre, +-up, +-right); one sync ray to the centre here.
			bSeen = Interface<cLuxBase>::Get()->mpMapHelper->CheckLineOfSight(pCam->GetPosition(), pBV->GetWorldCenter(), false);
		}
		if(bSeen) c.mfNotLookingTime = 0;
		else c.mfNotLookingTime += afStep;
	}
}

//-----------------------------------------------------------------------

bool cLuxDialogInstance::CheckOptionConditions(cLuxDialogResponseOption& aOption)
{
	for(cLuxDialogVarRule& r : aOption.mvConditions)
	{
		int lVal = mpHandler->GetVar(r.msVar);
		if(r.mlType == 0 && !(lVal == r.mlValue)) return false;
		if(r.mlType == 1 && !(lVal < r.mlValue)) return false;
		if(r.mlType == 2 && !(lVal > r.mlValue)) return false;
	}
	return true;
}

void cLuxDialogInstance::RunOptionEvents(cLuxDialogResponseOption& aOption)
{
	for(cLuxDialogVarRule& r : aOption.mvEvents)
	{
		if(r.mlType == 0) mpHandler->SetVar(r.msVar, r.mlValue);
		else if(r.mlType == 1) mpHandler->IncVar(r.msVar, r.mlValue);
	}
}

bool cLuxDialogInstance::CheckResponseSelection()
{
	cLuxDialogSubject *s = CurrentSubject();
	if(s==NULL || s->mvOptions.empty()) return false;
	mvVisibleResponses.clear();
	for(size_t i=0; i<s->mvOptions.size(); ++i)
		if(CheckOptionConditions(s->mvOptions[i])) mvVisibleResponses.push_back((int)i);
	if(mvVisibleResponses.empty()) return false;

	int n = 0;
	for(int idx : mvVisibleResponses) if(s->mvOptions[idx].msEntry != "") ++n;
	if(n <= 1)
	{
		cLuxDialogResponseOption opt = s->mvOptions[mvVisibleResponses[0]];
		RunOptionEvents(opt);
		SwitchToBranch(opt.msBranch);
		return true;
	}

	hpl3script::SetGlobalFuncArgString(0, cString::ToString(s->mfResponseTimeLimit, -1, false));
	hpl3script::SetGlobalFuncArgString(1, cString::ToString(n));
	int k = 0;
	for(int idx : mvVisibleResponses)
	{
		if(s->mvOptions[idx].msEntry == "") break;
		hpl3script::SetGlobalFuncArgString(2 + k++, s->mvOptions[idx].msEntry);
	}
	const tString sState = Interface<cLuxBase>::Get()->mpPlayer ? Interface<cLuxBase>::Get()->mpPlayer->GetCurrentStateName() : tString("");
	if(cLuxScriptObject::RunGlobalFunc(sState, "", "_Global_StartResponseSelection"))
	{
		mbWaitingForResponse = true;
		return true;
	}
	return false;
}

void cLuxDialogInstance::ReturnResponseSelectChoice(int alChoice)
{
	mbWaitingForResponse = false;
	cLuxDialogSubject *s = CurrentSubject();
	if(s==NULL) return;
	if(alChoice >= (int)mvVisibleResponses.size())
	{
		HPL_Error("Game", false, "Selected response option %d for subject '%s' in dialog '%s' is out of bounds!", alChoice, s->msSubject.c_str(), msName.c_str());
		return;
	}
	cLuxDialogResponseOption *pOpt = NULL;
	if(alChoice >= 0) pOpt = &s->mvOptions[mvVisibleResponses[alChoice]];
	else
	{
		for(int idx : mvVisibleResponses)
			if(s->mvOptions[idx].msEntry == ""){ pOpt = &s->mvOptions[idx]; break; }
	}
	// Copy before switching: the switch can run script.
	cLuxDialogResponseOption opt = pOpt ? *pOpt : cLuxDialogResponseOption();
	tString sSubject = s->msSubject;
	if(pOpt) RunOptionEvents(opt);
	SwitchToBranch(pOpt ? opt.msBranch : tString(""));

	// Port: call the chosen option's callback (retail indexes mvOptions with the raw choice).
	if(alChoice >= 0 && opt.msCallback != "")
	{
		tString sBranch = (mlCurrentBranch >= 0 && mlCurrentBranch < (int)mvBranches.size()) ? mvBranches[mlCurrentBranch]->msName : tString("");
		int lId = opt.mlOptionId;
		LuxCallMapScript("void", opt.msCallback, "const tString&in asBranch, const tString&in asBranchSubject, int alOptionId",
			[&](asIScriptContext *c){ c->SetArgObject(0, &sBranch); c->SetArgObject(1, &sSubject); c->SetArgDWord(2, (asDWORD)lId); });
	}
}

//////////////////////////////////////////////////////////////////////////
// HANDLER
//////////////////////////////////////////////////////////////////////////

cLuxDialogHandler::cLuxDialogHandler() : iLuxUpdateable("LuxDialogHandler")
{
}

cLuxDialogHandler::~cLuxDialogHandler()
{
}

void cLuxDialogHandler::Update(float afTimeStep)
{
	if(Interface<cLuxBase>::Get()->GetGamePaused()) return;

	// Index loop: instance updates run script that may add instances.
	for(size_t i=0; i<mvInstances.size(); ++i)
	{
		cLuxDialogInstance *pInst = mvInstances[i].get();
		if(pInst == mpBuildInstance) continue; // still being built
		pInst->Update(afTimeStep);
	}
	mvInstances.erase(std::remove_if(mvInstances.begin(), mvInstances.end(),
		[this](const std::unique_ptr<cLuxDialogInstance>& p){ return !p->mbActive && p.get() != mpBuildInstance; }), mvInstances.end());
}

void cLuxDialogHandler::Reset()
{
	mvInstances.clear();
	mvActiveCharacters.clear();
	mpBuildInstance = NULL;
	mpBuildBranch = NULL;
	mpBuildSubject = NULL;
	m_mapVars.clear();
}

void cLuxDialogHandler::OnMapLeave(cLuxMap *apMap)
{
	Reset();
}

//-----------------------------------------------------------------------

void cLuxDialogHandler::Begin(const tString& asName)
{
	if(mpBuildInstance)
	{
		HPL_Error("Game", false, "Cannot call another DialogHandler::Begin before DialogHandler::End has been called!");
		return;
	}
	mvInstances.push_back(std::make_unique<cLuxDialogInstance>(asName, this));
	mpBuildInstance = mvInstances.back().get();
	mpBuildInstance->mbActive = true;
}

void cLuxDialogHandler::End(const tString& asStartBranch)
{
	if(mpBuildInstance==NULL)
	{
		HPL_Error("Game", false, "Cannot call DialogHandler::End without DialogHandler::Begin!");
		return;
	}
	cLuxDialogInstance *inst = mpBuildInstance;
	cLuxVoiceHandler *pVoice = Interface<cLuxBase>::Get()->mpVoiceHandler;

	for(auto& b : inst->mvBranches)
		for(auto& s : b->mvSubjects)
		{
			if(s->msSubject == "") continue;
			cLuxVoiceSubject *vs = pVoice->GetSubject(s->msSubject);
			if(vs==NULL)
			{
				HPL_Error("Game", false, "Subject '%s' used in dialog '%s' branch '%s' does not exist!", s->msSubject.c_str(), inst->msName.c_str(), b->msName.c_str());
				continue;
			}
			for(auto& l : vs->mvLines) if(l->mpCharacter) inst->AddCharacter(l->mpCharacter->msName);
		}

	if(asStartBranch != "")
	{
		int lIdx = inst->FindBranch(asStartBranch);
		if(lIdx >= 0){ inst->mlCurrentBranch = lIdx; inst->mlCurrentSubject = 0; }
		else HPL_Error("Game", false, "Could not find branch '%s' in dialog instance '%s'", asStartBranch.c_str(), inst->msName.c_str());
	}

	mpBuildInstance = NULL;
	mpBuildBranch = NULL;
	mpBuildSubject = NULL;

	inst->StartCurrent();
}

void cLuxDialogHandler::AddBranch(const tString& asName, const tString& asNextBranch)
{
	if(mpBuildInstance==NULL){ HPL_Error("Game", false, "DialogHandler::AddBranch called outside Begin/End!"); return; }
	mpBuildBranch = mpBuildInstance->AddBranch(asName, asNextBranch);
	mpBuildSubject = NULL;
}

void cLuxDialogHandler::AddBranchSubject(const tString& asSubject, const tString& asCallback)
{
	if(mpBuildBranch==NULL){ HPL_Error("Game", false, "DialogHandler::AddBranchSubject called without a branch!"); return; }
	auto s = std::make_unique<cLuxDialogSubject>();
	s->msSubject = asSubject;
	s->msCallback = asCallback;
	mpBuildSubject = s.get();
	mpBuildBranch->mvSubjects.push_back(std::move(s));
}

void cLuxDialogHandler::AddBranchPause(float afTime, const tString& asCallback)
{
	if(mpBuildBranch==NULL){ HPL_Error("Game", false, "DialogHandler::AddBranchPause called without a branch!"); return; }
	auto s = std::make_unique<cLuxDialogSubject>();
	s->msCallback = asCallback;
	s->mfPauseTime = afTime;
	mpBuildSubject = s.get();
	mpBuildBranch->mvSubjects.push_back(std::move(s));
}

void cLuxDialogHandler::AddBranchEvent(int alType, float afVar, const tString& asVar, const tString& asNewBranch, bool abOnlyCheckEndOfSubject)
{
	if(mpBuildSubject==NULL){ HPL_Error("Game", false, "DialogHandler::AddBranchEvent called without a subject!"); return; }
	cLuxDialogBranchEvent ev;
	ev.mlType = alType;
	ev.mfValue = afVar;
	ev.msVar = asVar;
	ev.msNewBranch = asNewBranch;
	ev.mbAtEndOfSubject = abOnlyCheckEndOfSubject;
	mpBuildSubject->mvEvents.push_back(ev);
}

void cLuxDialogHandler::SetResponseTimeLimit(float afTime)
{
	if(mpBuildSubject==NULL){ HPL_Error("Game", false, "DialogHandler::SetResponseTimeLimit called without a subject!"); return; }
	mpBuildSubject->mfResponseTimeLimit = afTime;
}

void cLuxDialogHandler::AddResponseOption(const tString& asEntry, const tString& asBranch, int alId, const tString& asCallback)
{
	if(mpBuildSubject==NULL){ HPL_Error("Game", false, "DialogHandler::AddResponseOption called without a subject!"); return; }
	cLuxDialogResponseOption opt;
	opt.msEntry = asEntry;
	opt.msBranch = asBranch;
	opt.mlOptionId = alId;
	opt.msCallback = asCallback;
	mpBuildSubject->mvOptions.push_back(opt);
}

void cLuxDialogHandler::AddResponseCondition(int alCondition, const tString& asVarName, int alValue)
{
	if(mpBuildSubject==NULL || mpBuildSubject->mvOptions.empty()){ HPL_Error("Game", false, "DialogHandler::AddResponseCondition called without a response option!"); return; }
	mpBuildSubject->mvOptions.back().mvConditions.push_back({alCondition, asVarName, alValue});
}

void cLuxDialogHandler::AddResponseEvent(int alEvent, const tString& asVarName, int alValue)
{
	if(mpBuildSubject==NULL || mpBuildSubject->mvOptions.empty()){ HPL_Error("Game", false, "DialogHandler::AddResponseEvent called without a response option!"); return; }
	mpBuildSubject->mvOptions.back().mvEvents.push_back({alEvent, asVarName, alValue});
}

//-----------------------------------------------------------------------

bool cLuxDialogHandler::CharacterIsActive(const tString& asName)
{
	return std::find(mvActiveCharacters.begin(), mvActiveCharacters.end(), asName) != mvActiveCharacters.end();
}

void cLuxDialogHandler::Stop(const tString& asName)
{
	for(auto& inst : mvInstances)
		if(inst->msName == asName && inst->mbActive) inst->EndDialog();
}

void cLuxDialogHandler::StopAll()
{
	for(auto& inst : mvInstances) inst->EndDialog();
}

tString cLuxDialogHandler::GetCharacterScene(const tString& asCharacterName)
{
	for(auto& inst : mvInstances)
	{
		if(inst->mpSceneInstance==NULL) continue;
		for(cLuxDialogCharacter& c : inst->mvCharacters)
			if(c.msName == asCharacterName) return inst->mpSceneInstance->GetScene()->msName;
	}
	return "";
}

void cLuxDialogHandler::GetCharactersInSubject(const tString& asSubject, CScriptArray *apOut)
{
	if(apOut==NULL) return;
	apOut->Resize(0);
	cLuxVoiceSubject *vs = Interface<cLuxBase>::Get()->mpVoiceHandler->GetSubject(asSubject);
	if(vs==NULL){ HPL_Error("Game", false, "Dialog subject '%s' does not exist!", asSubject.c_str()); return; }
	std::vector<tString> vAdded;
	for(auto& l : vs->mvLines)
	{
		if(l->mpCharacter==NULL) continue;
		tString sName = l->mpCharacter->msName;
		if(std::find(vAdded.begin(), vAdded.end(), sName) != vAdded.end()) continue;
		vAdded.push_back(sName);
		apOut->InsertLast(&sName);
	}
}

void cLuxDialogHandler::ReturnResponseSelectChoice(int alSelectedOption)
{
	for(auto& inst : mvInstances)
		if(inst->mbWaitingForResponse){ inst->ReturnResponseSelectChoice(alSelectedOption); return; }
	HPL_Error("Game", false, "Calling DialogHandler::ReturnResponseSelectChoice when there is no dialog instance waiting for response!");
}

int cLuxDialogHandler::GetVar(const tString& asName)
{
	auto it = m_mapVars.find(asName);
	return it == m_mapVars.end() ? 0 : it->second;
}

void cLuxDialogHandler::AddActiveCharacter(const tString& asName)
{
	if(!CharacterIsActive(asName)) mvActiveCharacters.push_back(asName);
}

void cLuxDialogHandler::RemoveActiveCharacter(const tString& asName)
{
	mvActiveCharacters.erase(std::remove(mvActiveCharacters.begin(), mvActiveCharacters.end(), asName), mvActiveCharacters.end());
}
