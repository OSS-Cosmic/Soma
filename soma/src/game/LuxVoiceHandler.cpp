#include "LuxVoiceHandler.h"
#include "LuxVoiceTiming.h"
#include "system/Trace.h"
#include "LuxFmodEventSystem.h"
#include "engine/Interface.h"
#include "graphics/Lipsync.h"

#include <algorithm>
#include <cmath>

#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxMessageHandler.h"
#include "LuxPlayer.h"
#include "LuxEntity.h"

#include "impl/SqScript.h"
#include "resources/XmlHelper.h"
#include <tinyxml2.h>
#include "sound/SoundChannel.h"
#include "sound/SoundHandler.h"
#include "angelscript.h"

//////////////////////////////////////////////////////////////////////////
// HELPERS
//////////////////////////////////////////////////////////////////////////

namespace
{
	cLuxMap* CurrentMap()
	{
		return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : NULL;
	}

	cSoundHandler* SoundHandler()
	{
		return Interface<cEngine>::Get()->GetSound()->GetSoundHandler();
	}

	tString Pad3(int n)
	{
		if(n <= 9) return "00" + cString::ToString(n);
		if(n <= 99) return "0" + cString::ToString(n);
		return cString::ToString(n);
	}

	// The mesh a 3D voice comes from, or NULL.
	cMeshEntity* VoiceMesh(const cLuxVoicePlayingSound& aVoice)
	{
		cLuxMap *pMap = CurrentMap();
		iLuxEntity *pEntity = pMap && aVoice.msSourceEntity != "" ? pMap->GetEntityByName(aVoice.msSourceEntity) : NULL;
		return pEntity ? pEntity->GetMeshEntity() : NULL;
	}

	float StepToward(float afX, float afDest, float afStep)
	{
		if(afX < afDest) return std::min(afX + afStep, afDest);
		return std::max(afX - afStep, afDest);
	}

	int ParseEntryType(const tString& asType)
	{
		tString s = cString::ToLowerCase(asType);
		if(s == "world") return 1;
		if(s == "worldclean") return 2;
		if(s == "gui") return 4;
		if(s == "guiworld") return 8;
		HPL_Error("Game", false, "Sound entry type '%s', loaded by VoiceHandler, is not valid!", asType.c_str());
		return 1;
	}

	int ParseFreqFilter(const tString& asFilter)
	{
		tString s = cString::ToLowerCase(asFilter);
		if(s == "low pass") return 1;
		if(s == "high pass") return 2;
		if(s == "both") return 3;
		return 0;
	}

	eSoundEntryType ToHplEntryType(int alHpl3Type)
	{
		return eSoundEntryType(alHpl3Type); // engine enum uses the HPL3 bits
	}
}

//-----------------------------------------------------------------------

asIScriptFunction* LuxFindScriptCallback(asIScriptModule *apModule, asIScriptObject **apObject, const tString& asFunc,
										 const tString& asRet, const tString& asParams, tString *apDecl)
{
	bool bGlobal = asFunc.find('$') != tString::npos;
	tString sName = asFunc;
	sName.erase(std::remove(sName.begin(), sName.end(), '$'), sName.end());
	const tString sDecl = asRet + " " + sName + "(" + asParams + ")";
	if(apDecl) *apDecl = sDecl;

	asIScriptFunction *pFunc = NULL;
	if(bGlobal==false && *apObject) pFunc = (*apObject)->GetObjectType()->GetMethodByDecl(sDecl.c_str());
	if(pFunc) return pFunc;

	*apObject = NULL;
	return apModule->GetFunctionByDecl(sDecl.c_str());
}

bool LuxCallMapScript(const tString& asRet, const tString& asFunc, const tString& asParams,
					  const std::function<void(asIScriptContext*)>& aSetArgs, bool *apRetBool)
{
	cLuxMap *pMap = CurrentMap();
	if(pMap==NULL || asFunc=="") return false;
	cSqScript *pScript = dynamic_cast<cSqScript*>(pMap->GetScript());
	if(pScript==NULL || pScript->GetModule()==NULL) return false;

	tString sDecl;
	asIScriptObject *pObject = pScript->GetScriptObject();
	asIScriptFunction *pFunc = LuxFindScriptCallback(pScript->GetModule(), &pObject, asFunc, asRet, asParams, &sDecl);
	if(pFunc==NULL)
	{
		HPL_Error("Game", false, "Could not find script callback '%s' in map '%s'", sDecl.c_str(), pMap->GetName().c_str());
		return false;
	}

	asIScriptContext *pCtx = pScript->GetContext();
	bool bOwned = false;
	if(pCtx==NULL || pCtx->GetState()==asEXECUTION_ACTIVE)
	{
		pCtx = pFunc->GetEngine()->CreateContext();
		bOwned = true;
	}
	bool bOk = false;
	if(pCtx && pCtx->Prepare(pFunc) >= 0)
	{
		if(pObject) pCtx->SetObject(pObject);
		if(aSetArgs) aSetArgs(pCtx);
		int lRet = pCtx->Execute();
		if(lRet==asEXECUTION_FINISHED)
		{
			bOk = true;
			if(apRetBool) *apRetBool = pCtx->GetReturnByte() != 0;
		}
		else if(lRet==asEXECUTION_EXCEPTION)
		{
			HPL_Error("Game", false, "Script exception in '%s' (map %s): %s", sDecl.c_str(), pMap->GetName().c_str(),
				  pCtx->GetExceptionString() ? pCtx->GetExceptionString() : "");
		}
	}
	if(bOwned && pCtx) pCtx->Release();
	return bOk;
}

//////////////////////////////////////////////////////////////////////////
// PLAYING SOUND
//////////////////////////////////////////////////////////////////////////

bool cLuxVoicePlayingSound::IsValid() const
{
	return mpEntry && SoundHandler()->IsValid(mpEntry, mlId);
}

void cLuxVoicePlayingSound::FadeOut(float afSpeed)
{
	if(IsValid()) mpEntry->FadeOut(afSpeed);
}

//////////////////////////////////////////////////////////////////////////
// SCENE INSTANCE
//////////////////////////////////////////////////////////////////////////

cLuxVoiceSceneInstance::cLuxVoiceSceneInstance(cLuxVoiceHandler *apHandler, cLuxVoiceScene *apScene)
	: mpHandler(apHandler), mpScene(apScene)
{
}

cLuxVoiceSceneInstance::~cLuxVoiceSceneInstance()
{
	mVoice.FadeOut(mpHandler->mfVoiceFadeOutSpeed);
	mEffect.FadeOut(mpHandler->mfExtraEffectFadeOutSpeed);
	mSecond.FadeOut(mpHandler->mfVoiceFadeOutSpeed);
	for(cLuxVoicePlayingSound& s : mvOldSounds) s.FadeOut(mpHandler->mfOldSoundFadeOutSpeed);
}

//-----------------------------------------------------------------------

bool cLuxVoiceSceneInstance::Play(cLuxVoiceSubject *apSubject, int alLineIdx, const tString& asCallback, int alPrio)
{
	bool bBusy = mbActive && (mpCurSound || mVoice.IsValid());
	if(bBusy && alPrio <= mlCurPrio) return false;
	if(bBusy) Stop();

	mlCurPrio = alPrio;
	mpCurSubject = apSubject;
	msCallback = asCallback;
	FadeOutSoundsPlaying();
	mlstLineQueue.clear();

	std::vector<std::unique_ptr<cLuxVoiceLine>>& vLines = apSubject->mvLines;
	if(vLines.empty()) return false;

	cLuxVoiceLine *pLine = NULL;
	if(alLineIdx >= 0)
	{
		if(alLineIdx >= (int)vLines.size()) return false;
		pLine = vLines[alLineIdx].get();
	}
	else if(apSubject->mbUseSingleRandomLine)
	{
		std::vector<cLuxVoiceLine*> vCands;
		int lMaxPrio = -99999;
		for(auto& l : vLines)
		{
			if(l->mbPlayOnce && m_setPlayedOnce.count(l.get())) continue;
			if(l->mlPrio > lMaxPrio){ lMaxPrio = l->mlPrio; vCands.clear(); }
			if(l->mlPrio == lMaxPrio) vCands.push_back(l.get());
		}
		if(vCands.empty()) return false;
		int n = (int)vCands.size();
		int r = cMath::RandRectl(0, n-1);
		int& lLast = mpHandler->mvLastRandomLine[apSubject->mlIdx];
		if(n > 2 && vCands[r]->mlIndex == lLast) r = (r+1) % n;
		pLine = vCands[r];
		lLast = pLine->mlIndex;
	}
	else
	{
		pLine = vLines[0].get();
		for(size_t i=1; i<vLines.size(); ++i)
		{
			cLuxVoiceLine *pL = vLines[i].get();
			if(vLines[0]->mbPlayOnce) // retail tests line 0's flag
			{
				if(m_setPlayedOnce.count(pL)) continue;
				m_setPlayedOnce.insert(pL);
			}
			mlstLineQueue.push_back(pL);
		}
	}
	if(pLine==NULL) return false;
	if(pLine->mbPlayOnce)
	{
		if(m_setPlayedOnce.count(pLine)) return false;
		m_setPlayedOnce.insert(pLine);
	}

	cLuxVoiceHandler *h = mpHandler;
	if(h->mlForcedFocusScene < 0)
	{
		cLuxVoiceSceneInstance *pFocus = h->GetSceneInstance(h->mlFocusScene);
		if(pFocus==NULL || pFocus->mpScene->mlFocusPrio < mpScene->mlFocusPrio)
		{
			h->mlFocusScene = mpScene->mlId;
			mfFocusVol = 1.0f;
		}
	}

	PlayLine(pLine);
	return true;
}

//-----------------------------------------------------------------------

void cLuxVoiceSceneInstance::PlayLine(cLuxVoiceLine *apLine)
{
	if(apLine->mvSounds.empty()) return;
	mlstSoundQueue.clear();
	mpCurLine = apLine;
	mlSoundIdx = 0;

	cLuxVoiceCharacter *c = apLine->mpCharacter;
	if(apLine->mbChangeSource && apLine->msEntitySource != "" && c)
	{
		mpHandler->SetVoiceSource(c->msName, apLine->msEntitySource, apLine->mfMinDist, apLine->mfMaxDist, c->mbWorldSpace,
								  apLine->mfMaxListeningDist, apLine->mfMinFreq, apLine->mfMaxFreq, apLine->mlFreqFilter);
		mvChangedSourceChars.push_back(c->mlId);
	}

	if(PlaySound(apLine->mvSounds[0].get())==false) return;
	if(apLine->msCallback != "") CallLineCallback(apLine, true);
	for(size_t i=1; i<apLine->mvSounds.size(); ++i) mlstSoundQueue.push_back(apLine->mvSounds[i].get());
	SetActive(true);
}

//-----------------------------------------------------------------------

bool cLuxVoiceSceneInstance::PlaySound(cLuxVoiceSound *apSound)
{
	if(!apSound->mbHasVoice && apSound->msExtraEffectFile=="") return false;
	mpCurSound = apSound;
	mbVoiceMissing = false;

	AddOldSound(mVoice);
	if(apSound->msExtraEffectFile != "") AddOldSound(mEffect);
	if(apSound->msSecondExtraEffect != "") AddOldSound(mSecond);

	mfVoiceDelay = apSound->mfVoiceOffset;
	mfEffectDelay = apSound->mfExtraEffectOffset;
	mfSecondDelay = apSound->mfSecondExtraEffectStart;
	mfTextDelay = apSound->mfTextOffset;
	mfEndWait = apSound->mfEndPadding < 0 ? -apSound->mfEndPadding : 0;

	if(mfVoiceDelay <= 0) PlaySoundVoice(apSound);
	if(mfEffectDelay <= 0) PlaySoundEffect(apSound);
	if(mfSecondDelay <= 0) PlaySoundSecondEffect(apSound);

	mbTextFullyShown = false;
	tWString sText = mpHandler->GetText(apSound);
	if(!mpHandler->mbForceShowCharName && sText.find(L'*') != tWString::npos)
	{
		// *sound descriptions* are only shown with the character names forced on
		tWString sOut;
		bool bInside = false;
		for(wchar_t ch : sText)
		{
			if(ch == L'*'){ bInside = !bInside; continue; }
			if(!bInside) sOut += ch;
		}
		size_t b = sOut.find_first_not_of(L' '), e = sOut.find_last_not_of(L' ');
		sText = b == tWString::npos ? tWString(_W(" ")) : sOut.substr(b, e - b + 1);
	}
	mvTextRows.clear();
	iFontData *pFont = mpHandler->mpFont;
	if(pFont)
	{
		float fSize = mpHandler->mbUseLargeFont ? mpHandler->mfLargeFontSize : mpHandler->mfFontSize;
		pFont->GetWordWrapRows(mpHandler->mfMaxTextWidth, fSize + 2, cVector2f(fSize), sText, &mvTextRows);
	}
	if(mvTextRows.empty()) mvTextRows.push_back(_W(" "));

	return apSound->mbHasVoice ? true : mEffect.IsValid();
}

//-----------------------------------------------------------------------

bool cLuxVoiceSceneInstance::StartSound(cLuxVoicePlayingSound& aOut, cLuxVoiceSound *apSound, const tString& asFile, float afVolume)
{
	aOut.Reset();
	if(asFile=="") return false;

	cLuxVoiceCharacter *c = apSound->mpLine->mpCharacter;
	eSoundEntryType type = ToHplEntryType(c ? c->mlEntryType : 1);
	cLuxVoiceSource *pSrc = c ? mpHandler->GetVoiceSource(c->msName) : NULL;
	iLuxEntity *pSrcEnt = pSrc ? mpHandler->GetSourceEntity(pSrc) : NULL;

	cSoundEntry *pEntry = NULL;
	if(c && c->mbWorldSpace && pSrc && pSrc->mb3D && pSrcEnt && pSrcEnt->GetAttachEntity())
	{
		cVector3f vPos = pSrcEnt->GetAttachEntity()->GetWorldPosition();
		float fMax = pSrc->mfMaxDist > 0 ? pSrc->mfMaxDist : 10.0f;
		pEntry = SoundHandler()->Play(asFile, false, afVolume, vPos, pSrc->mfMinDist, fMax, type, false, true, 0, true);
		aOut.msSourceEntity = pSrc->msEntity;
	}
	else
	{
		pEntry = SoundHandler()->PlayGuiStream(asFile, false, afVolume, cVector3f(0,0,1), type);
	}
	if(pEntry==NULL) return false;
	aOut.mpEntry = pEntry;
	aOut.mlId = pEntry->GetId();
	pEntry->SetVolumeMul(mfVolume * mfFocusVol);
	if(iSoundChannel *pChannel = pEntry->GetChannel())
	{
		pChannel->SetReverbAmount(apSound->mfReverbVolume * (c ? c->mfReverbVolume : 1.0f) * mpScene->mfReverbVolume);
		if(c) pChannel->SetSpeakerSpread(c->mfSpeakerSpread);
	}
	if(pSrc && pSrc->mlFilter != 0) aOut.msFilterCharacter = c->msName;
	UpdateFilter(aOut);
	return true;
}

void cLuxVoiceSceneInstance::PlaySoundVoice(cLuxVoiceSound *apSound)
{
	if(!apSound->mbHasVoice) return;
	tString sFile = mpHandler->GetSoundFileName(apSound);
	bool bFound = Interface<cEngine>::Get()->GetResources()->GetFileSearcher()->GetFilePath(cString::GetFileName(sFile)) != _W("");
	cLuxVoiceCharacter *c = apSound->mpLine->mpCharacter;
	float fVol = apSound->mfVolume * (c ? c->mfVolume : 1.0f) * mpScene->mfVolume;
	if(bFound && StartSound(mVoice, apSound, cString::GetFileName(sFile), fVol))
	{
		mfVoiceHeard = mfVoiceLength = 0;
		StartLipsync(sFile);
		return;
	}

	HPL_Info("Game", "Missing voice file: '%s'", sFile.c_str());
	mbVoiceMissing = true;
	mfFakeDuration = (float)mpHandler->GetText(apSound).length() * 0.09f + 0.5f;
	mfFakeElapsed = 0;
}

// Retail cLuxVoiceSceneInstance::PlayLipsync
void cLuxVoiceSceneInstance::StartLipsync(const tString& asVoiceFile)
{
	cMeshEntity *pMesh = VoiceMesh(mVoice);
	if(pMesh==NULL || pMesh->GetAnimationStateNum() < 2) return;
	cActorAnimController *pController = pMesh->GetActorAnimController();
	if(pController->HasVisemes()==false) return;

	// A line without a track must not keep the mouth of the previous one.
	pController->StopLipsync();

	const tString sName = cString::SetFileExt(cString::GetFileName(asVoiceFile), "anno");
	const tWString sPath = Interface<cEngine>::Get()->GetResources()->GetFileSearcher()->GetFilePath(
		cString::GetFilePath(asVoiceFile) + "lipsync/" + sName);
	if(sPath==_W("")) return;

	std::vector<uint8_t> vData;
	if(FILE *pFile = cPlatform::OpenFile(sPath, _W("rb")))
	{
		uint8_t vBuffer[4096];
		for(size_t lRead; (lRead = fread(vBuffer, 1, sizeof(vBuffer), pFile)) > 0;)
			vData.insert(vData.end(), vBuffer, vBuffer + lRead);
		fclose(pFile);
	}

	auto pLipsync = std::make_shared<cLipsync>();
	std::string sError;
	if(pLipsync->Load(std::move(vData), &sError)==false)
	{
		HPL_Warning("Game", false, "Could not load lipsync '%s': %s", sName.c_str(), sError.c_str());
		return;
	}
	pController->BeginLipsync(pLipsync);
}

// Retail cLuxVoiceSceneInstance::FadeOutLipsync: one that is about to end is left alone.
void cLuxVoiceSceneInstance::StopLipsync()
{
	if(mVoice.IsValid()==false) return; // Another voice may be using the mouth by now
	cMeshEntity *pMesh = VoiceMesh(mVoice);
	if(pMesh==NULL || pMesh->GetAnimationStateNum() < 2) return;
	cActorAnimController *pController = pMesh->GetActorAnimController();
	if(pController->GetLipsyncTimeLeft() > 0.5f) pController->StopLipsync();
}

void cLuxVoiceSceneInstance::PlaySoundEffect(cLuxVoiceSound *apSound)
{
	if(apSound->msExtraEffectFile=="") return;
	StartSound(mEffect, apSound, apSound->msExtraEffectFile, apSound->mfVolume);
}

void cLuxVoiceSceneInstance::PlaySoundSecondEffect(cLuxVoiceSound *apSound)
{
	float fLength = apSound->mfSecondExtraEffectEnd - apSound->mfSecondExtraEffectStart;
	if(apSound->msSecondExtraEffect=="" || fLength <= 0) return;
	if(StartSound(mSecond, apSound, apSound->msSecondExtraEffect, apSound->mfVolume))
		mfSecondTimeLeft = fLength;
}

//-----------------------------------------------------------------------

void cLuxVoiceSceneInstance::AddOldSound(cLuxVoicePlayingSound& aSound)
{
	if(aSound.IsValid()) mvOldSounds.push_back(aSound);
	aSound.Reset();
}

void cLuxVoiceSceneInstance::FadeOutSoundsPlaying()
{
	mlstSoundQueue.clear();
	mbVoiceMissing = false;
	StopLipsync();
	mEffect.FadeOut(mpHandler->mfExtraEffectFadeOutSpeed);
	mVoice.FadeOut(mpHandler->mfVoiceFadeOutSpeed);
	mSecond.FadeOut(mpHandler->mfVoiceFadeOutSpeed);
	for(cLuxVoicePlayingSound& s : mvOldSounds) s.FadeOut(mpHandler->mfOldSoundFadeOutSpeed);
	mVoice.Reset(); mEffect.Reset(); mSecond.Reset();
	mvOldSounds.clear();
}

//-----------------------------------------------------------------------

void cLuxVoiceSceneInstance::CallLineCallback(cLuxVoiceLine *apLine, bool abStarting)
{
	tString sScene = mpScene->msName;
	tString sSubject = apLine->mpSubject->msName;
	int lIdx = apLine->mlIndex;
	LuxCallMapScript("void", apLine->msCallback,
		"const tString &in asScene, const tString &in asSubject, int alLineIndex, bool abLineStarting",
		[&](asIScriptContext *c){ c->SetArgObject(0, &sScene); c->SetArgObject(1, &sSubject);
								  c->SetArgDWord(2, (asDWORD)lIdx); c->SetArgByte(3, abStarting ? 1 : 0); });
}

void cLuxVoiceSceneInstance::CurrentLineOver()
{
	cLuxVoiceLine *pLine = mpCurLine;
	mpCurSound = NULL;
	mpCurLine = NULL;
	if(pLine && pLine->msCallback != "") CallLineCallback(pLine, false);
}

//-----------------------------------------------------------------------

void cLuxVoiceSceneInstance::SetActive(bool abX)
{
	if(mbActive == abX) return;
	if(abX)
	{
		mbActive = true;
		return;
	}

	mbActive = false;
	FadeOutSoundsPlaying();

	cLuxVoiceSubject *pSubject = mpCurSubject;
	mpCurSubject = NULL;
	mbPaused = false;
	mlCurPrio = 0;

	if(mpHandler->mlFocusScene == mpScene->mlId && mpHandler->mlForcedFocusScene < 0)
		mpHandler->mlFocusScene = -1;

	// Clear before calling: the callback may start another subject.
	if(msCallback != "")
	{
		tString sCallback = msCallback;
		msCallback = "";
		tString sScene = mpScene->msName;
		tString sSubject = pSubject ? pSubject->msName : tString("");
		LuxCallMapScript("void", sCallback, "const tString &in asScene, const tString &in asSubject",
			[&](asIScriptContext *c){ c->SetArgObject(0, &sScene); c->SetArgObject(1, &sSubject); });
	}
}

//-----------------------------------------------------------------------

void cLuxVoiceSceneInstance::Stop()
{
	if(!mbActive) return;
	CurrentLineOver();
	mlstLineQueue.clear();
	FadeOutSoundsPlaying();
	mlstSoundQueue.clear();
	SetActive(false);
}

void cLuxVoiceSceneInstance::SkipCurrentLine()
{
	if(!mbActive) return;
	FadeOutSoundsPlaying();
	mlstSoundQueue.clear();
}

void cLuxVoiceSceneInstance::SkipCurrentSound()
{
	mEffect.FadeOut(mpHandler->mfExtraEffectFadeOutSpeed);
	mVoice.FadeOut(mpHandler->mfVoiceFadeOutSpeed);
	mSecond.FadeOut(mpHandler->mfVoiceFadeOutSpeed);
	mVoice.Reset(); mEffect.Reset(); mSecond.Reset();
	if(mbVoiceMissing) mfFakeElapsed = mfFakeDuration;
	mfVoiceDelay = mfEffectDelay = mfEndWait = 0;
}

void cLuxVoiceSceneInstance::SetPaused(bool abX)
{
	mbPaused = abX;
	for(cLuxVoicePlayingSound *s : {&mVoice, &mEffect, &mSecond})
		if(s->IsValid()) s->mpEntry->SetPaused(abX);
}

void cLuxVoiceSceneInstance::FadeVolumeTo(float afTarget, float afTime)
{
	mfTargetVolume = afTarget;
	if(afTime <= 0){ mfVolume = afTarget; mfFadeSpeed = 0; }
	else mfFadeSpeed = std::fabs(mfVolume - afTarget) / afTime;
}

//-----------------------------------------------------------------------

// Retail cLuxVoiceHandler::Update: the cutoff goes from the frequency at the minimum distance to that
// at the maximum distance (radios and voices behind walls get narrower the further away they are).
void cLuxVoiceSceneInstance::UpdateFilter(cLuxVoicePlayingSound& aSound)
{
	if(aSound.msFilterCharacter=="" || !aSound.IsValid() || aSound.mpEntry->GetChannel()==NULL) return;
	cLuxVoiceSource *pSrc = mpHandler->GetVoiceSource(aSound.msFilterCharacter);
	iLuxEntity *pEnt = pSrc ? mpHandler->GetSourceEntity(pSrc) : NULL;
	if(pEnt==NULL || pEnt->GetAttachEntity()==NULL) return;

	const cVector3f vListener = Interface<cEngine>::Get()->GetSound()->GetLowLevel()->GetListenerPosition();
	const float fDist = cMath::Vector3Dist(pEnt->GetAttachEntity()->GetWorldPosition(), vListener);
	const float t = (fDist - pSrc->mfMinDist) / std::max(pSrc->mfMaxDist - pSrc->mfMinDist, 0.0001f);
	const float fFreq = std::clamp(pSrc->mfMinFreq * (1 - t) + pSrc->mfMaxFreq * t, 10.0f, 22000.0f);
	aSound.mpEntry->GetChannel()->SetCutoffs((pSrc->mlFilter & 1) ? fFreq : 0, (pSrc->mlFilter & 2) ? fFreq : 0);
}

void cLuxVoiceSceneInstance::UpdateSoundPositions()
{
	for(cLuxVoicePlayingSound *s : {&mVoice, &mEffect, &mSecond})
	{
		UpdateFilter(*s);
		if(s->msSourceEntity=="" || !s->IsValid() || s->mpEntry->GetChannel()==NULL) continue;
		cLuxMap *pMap = CurrentMap();
		iLuxEntity *pEnt = pMap ? pMap->GetEntityByName(s->msSourceEntity) : NULL;
		if(pEnt && pEnt->GetAttachEntity()) s->mpEntry->GetChannel()->SetPosition(pEnt->GetAttachEntity()->GetWorldPosition());
	}
}

void cLuxVoiceSceneInstance::Update(float afTimeStep)
{
	if(mbPaused) return;

	if(mfVolume != mfTargetVolume) mfVolume = StepToward(mfVolume, mfTargetVolume, mfFadeSpeed * afTimeStep);
	bool bHasFocus = mpHandler->mlFocusScene == mpScene->mlId;
	if(bHasFocus) mfFocusVol = std::min(1.0f, mfFocusVol + mpHandler->mfSceneFocusFadeInSpeed * afTimeStep);
	else mfFocusVol = StepToward(mfFocusVol, mpHandler->mfOutOfFocusVolumeMul, mpHandler->mfSceneFocusFadeInSpeed * afTimeStep);

	// Old sounds that ran out are dropped.
	mvOldSounds.erase(std::remove_if(mvOldSounds.begin(), mvOldSounds.end(),
									 [](const cLuxVoicePlayingSound& s){ return !s.IsValid(); }), mvOldSounds.end());

	if(!mbActive || mpCurSound==NULL) return;

	if(mVoice.IsValid())
	{
		mfVoiceHeard += afTimeStep;
		if(iSoundChannel *pChannel = mVoice.mpEntry->GetChannel()) mfVoiceLength = (float)pChannel->GetTotalTime();
	}
	else
	{
		// Skipped and stopped voices were reset already. Slow frames make the time heard a bit short.
		if(mVoice.mpEntry && mfVoiceHeard < mfVoiceLength*0.75f - 0.1f)
			HPL_Warning("Game", false, "Voice '%s' ended after %.2f of %.2f seconds", mpHandler->GetSoundFileName(mpCurSound).c_str(), mfVoiceHeard, mfVoiceLength);
		mVoice.Reset();
	}
	if(!mEffect.IsValid()) mEffect.Reset();
	if(!mSecond.IsValid()) mSecond.Reset();
	if(mbVoiceMissing) mfFakeElapsed += afTimeStep;

	for(cLuxVoicePlayingSound *s : {&mVoice, &mEffect, &mSecond})
		if(s->IsValid()) s->mpEntry->SetVolumeMul(mfVolume * mfFocusVol);
	UpdateSoundPositions();

	if(mSecond.IsValid() && mfSecondTimeLeft > 0)
	{
		mfSecondTimeLeft -= afTimeStep;
		if(mfSecondTimeLeft <= 0){ mSecond.FadeOut(mpHandler->mfVoiceFadeOutSpeed); mSecond.Reset(); }
	}

	bool bStarted = true;
	if(mfVoiceDelay > 0){ mfVoiceDelay -= afTimeStep; if(mfVoiceDelay <= 0) PlaySoundVoice(mpCurSound); else bStarted = false; }
	if(mfEffectDelay > 0){ mfEffectDelay -= afTimeStep; if(mfEffectDelay <= 0) PlaySoundEffect(mpCurSound); else bStarted = false; }
	if(mfSecondDelay > 0){ mfSecondDelay -= afTimeStep; if(mfSecondDelay <= 0) PlaySoundSecondEffect(mpCurSound); }
	if(mfTextDelay > 0) mfTextDelay -= afTimeStep;
	if(!bStarted) return;

	auto Track = [](const cLuxVoicePlayingSound& aSound)
	{
		cLuxVoiceTrack track;
		if(aSound.IsValid()==false) return track;
		iSoundChannel *pChannel = aSound.mpEntry->GetChannel();
		track.mbPlaying = pChannel==NULL || pChannel->IsPlaying() || aSound.mpEntry->IsFirstTime();
		if(pChannel)
		{
			track.mfElapsed = pChannel->GetElapsedTime();
			track.mfTotal = pChannel->GetTotalTime();
		}
		return track;
	};
	cLuxVoiceTrack voice = Track(mVoice);
	if(mbVoiceMissing) voice.mbPlaying = mfFakeElapsed < mfFakeDuration;
	if(LuxVoiceSoundDone(voice, Track(mEffect), mpCurSound->mbEndsAfterExtraEffect, mpCurSound->mfEndPadding)==false) return;

	if(mfEndWait > 0){ mfEndWait -= afTimeStep; if(mfEndWait > 0) return; }

	// Sound over
	if(!mlstSoundQueue.empty())
	{
		cLuxVoiceSound *pNext = mlstSoundQueue.front();
		mlstSoundQueue.pop_front();
		++mlSoundIdx;
		PlaySound(pNext);
		return;
	}
	CurrentLineOver();
	if(!mbActive) return; // the line callback stopped us
	if(!mlstLineQueue.empty())
	{
		cLuxVoiceLine *pNext = mlstLineQueue.front();
		mlstLineQueue.pop_front();
		PlayLine(pNext);
		if(mpCurSound) return;
	}
	for(int lId : mvChangedSourceChars)
	{
		auto it = mpHandler->m_mapCharacters.find(lId);
		if(it==mpHandler->m_mapCharacters.end()) continue;
		cLuxVoiceCharacter *c = it->second.get();
		if(c->msEntitySource != "")
			mpHandler->SetVoiceSource(c->msName, c->msEntitySource, c->mfMinDist, c->mfMaxDist, c->mbWorldSpace,
									  c->mfMaxDist, c->mfMinFreq, c->mfMaxFreq, c->mlFreqFilter);
	}
	mvChangedSourceChars.clear();
	SetActive(false);
}

//-----------------------------------------------------------------------

void cLuxVoiceSceneInstance::OnDraw()
{
	cLuxVoiceHandler *h = mpHandler;
	if(mbPaused || !h->mbShowSubtitles || h->mpFont==NULL || mpCurLine==NULL) return;
	if(!mVoice.IsValid() && !mbVoiceMissing) return;
	if(mfTextDelay > 0) return;

	cLuxVoiceCharacter *c = mpCurLine->mpCharacter;
	cLuxVoiceSource *pSrc = c ? h->GetVoiceSource(c->msName) : NULL;
	iLuxEntity *pSrcEnt = pSrc ? h->GetSourceEntity(pSrc) : NULL;
	if(pSrcEnt && pSrcEnt->GetAttachEntity() && Interface<cLuxBase>::Get()->mpPlayer && Interface<cLuxBase>::Get()->mpPlayer->GetCamera() && pSrc->mfMaxListeningDist > 0)
	{
		float fDist = cMath::Vector3Dist(Interface<cLuxBase>::Get()->mpPlayer->GetCamera()->GetPosition(), pSrcEnt->GetAttachEntity()->GetWorldPosition());
		if(fDist > pSrc->mfMaxListeningDist) return; // too far to hear
	}

	cGuiSet *pSet = Interface<cLuxBase>::Get()->mpGameHudSet;
	iFontData *pFont = h->mpFont;
	float fs = h->mbUseLargeFont ? h->mfLargeFontSize : h->mfFontSize;
	float fTextY = h->mbUseLargeFont ? h->mfLargeFontTextY : h->mfTextY;
	float fShadow = h->mfFontShadowOffset;
	float fCenterX = Interface<cLuxBase>::Get()->mvHudVirtualCenterSize.x * 0.5f;
	size_t lRows = mvTextRows.size();
	float fYOff = lRows >= 2 ? -(fs + 2) : 0;

	auto Draw = [&](const tWString& asText, const cVector3f& avPos, eFontAlign aAlign)
	{
		if(fShadow != 0)
			pSet->DrawFont(asText, pFont, avPos + cVector3f(fShadow, fShadow, -0.1f), cVector2f(fs), cColor(0,1), aAlign);
		pSet->DrawFont(asText, pFont, avPos, cVector2f(fs), cColor(1,1), aAlign);
	};

	// Speaker name
	if(h->mbForceShowCharName || mbVoiceMissing)
	{
		tWString sName = c ? kTranslateOr("SubtitleCharNames", c->msName, _W("")) : _W("NULL");
		if(sName==_W("") && c) sName = cString::To16Char(c->msDisplayName);
		if(sName != _W("") && sName[0] != L'_')
			Draw(sName + _W(":"), cVector3f(fCenterX, fTextY - (fs+2) + fYOff, 5), eFontAlign_Center);
	}

	// Gradual reveal of long lines
	int lTotal = 0;
	for(auto& r : mvTextRows) lTotal += (int)r.length();
	int lVisible = lTotal;
	if(h->mbGraduallyDisplaySubtitles && !mbTextFullyShown && lTotal >= 70)
	{
		float fFrac = 1;
		if(mbVoiceMissing) fFrac = mfFakeDuration > 2 ? mfFakeElapsed / (mfFakeDuration - 2) : 1;
		else if(mVoice.IsValid() && mVoice.mpEntry->GetChannel())
		{
			float fTotal = (float)mVoice.mpEntry->GetChannel()->GetTotalTime();
			float fElapsed = (float)mVoice.mpEntry->GetChannel()->GetElapsedTime();
			fFrac = fTotal <= 3 ? 1 : fElapsed / (fTotal - 3);
		}
		if(fFrac >= 1){ mbTextFullyShown = true; lVisible = lTotal; }
		else lVisible = (int)std::round(fFrac * lTotal);
	}

	float fMaxW = 0;
	for(auto& r : mvTextRows) fMaxW = std::max(fMaxW, pFont->GetLength(cVector2f(fs), r.c_str()));
	float fX = fCenterX - 0.5f * fMaxW;

	// At most the last two rows that have begun revealing.
	int lUsed = 0, lLastStarted = 0;
	for(size_t r=0; r<lRows; ++r){ if(lUsed < lVisible || r==0) lLastStarted = (int)r; lUsed += (int)mvTextRows[r].length(); }
	int lFirst = std::max(0, lLastStarted - 1);
	float fY = fTextY + fYOff;
	lUsed = 0;
	for(size_t r=0; r<lRows; ++r)
	{
		int lLen = (int)mvTextRows[r].length();
		if((int)r >= lFirst && (int)r <= lFirst + 1)
		{
			int lShow = std::max(0, std::min(lLen, lVisible - lUsed));
			Draw(mvTextRows[r].substr(0, lShow), cVector3f(fX, fY, 5), eFontAlign_Left);
			fY += fs * 1.1f;
		}
		lUsed += lLen;
	}
}

//////////////////////////////////////////////////////////////////////////
// HANDLER
//////////////////////////////////////////////////////////////////////////

cLuxVoiceHandler::cLuxVoiceHandler() : iLuxUpdateable("LuxVoiceHandler")
{
	cConfigFile *pCfg = Interface<cLuxBase>::Get()->mpGameCfg;
	mbGraduallyDisplaySubtitles = pCfg->GetBool("Voice", "GraduallyDisplaySubtitles", true);
	mfVoiceFadeOutSpeed = pCfg->GetFloat("Voice", "VoiceFadeOutSpeed", 2);
	mfExtraEffectFadeOutSpeed = pCfg->GetFloat("Voice", "ExtraEffectFadeOutSpeed", 2);
	mfOldSoundFadeOutSpeed = pCfg->GetFloat("Voice", "OldSoundFadeOutSpeed", 2);
	mfChangeFocusDelay = pCfg->GetFloat("Voice", "ChangeFocusDelay", 2);
	mfOutOfFocusVolumeMul = pCfg->GetFloat("Voice", "OutOfFocusVolumeMul", 0.5f);
	mfSceneFocusFadeInSpeed = pCfg->GetFloat("Voice", "SceneFocusFadeInSpeed", 0.5f);
	mfMaxTextWidth = pCfg->GetFloat("Voice", "MaxTextWidth", 860);
	mfTextY = pCfg->GetFloat("Voice", "TextY", 700);
	mfFontSize = pCfg->GetFloat("Voice", "FontSize", 26);
	mfLargeFontSize = pCfg->GetFloat("Voice", "LargeFontSize", 32);
	mfLargeFontTextY = pCfg->GetFloat("Voice", "LargeFontTextY", 690);
	mfFontShadowOffset = pCfg->GetFloat("Voice", "FontShadowOffset", 1);
	msFontFile = pCfg->GetString("Voice", "Font", "default_small.fnt");
	msGlobalFileName = pCfg->GetString("Voice", "GlobalFileName", "global_voice.voice");
}

cLuxVoiceHandler::~cLuxVoiceHandler()
{
}

//-----------------------------------------------------------------------

void cLuxVoiceHandler::OnStart() {}

void cLuxVoiceHandler::LoadFonts()
{
	tString sLang = Interface<cLuxBase>::Get()->mpUserConfig ? cString::SetFileExt(Interface<cLuxBase>::Get()->mpUserConfig->GetString("Main", "StartLanguage", ""), "") : "";
	tString sFont = sLang != "" ? Interface<cLuxBase>::Get()->mpGameCfg->GetString("Voice", "Font_" + sLang, "") : "";
	if(sFont == "") sFont = msFontFile;
	mpFont = LoadFont(sFont);
	if(mpFont==NULL)
	{
		HPL_Error("Game", false, "Could not create font '%s' for voice handler!", sFont.c_str());
		mpFont = Interface<cLuxBase>::Get()->mpDefaultFont.Get();
	}
}

void cLuxVoiceHandler::LoadUserConfig()
{
	mbForceShowCharName = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Sound", "ForceShowSubtitleCharacterName", false);
	mbShowSubtitles = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Sound", "ShowSubtitles", true);
	mbUseLargeFont = Interface<cLuxBase>::Get()->mpUserConfig->GetBool("Sound", "UseLargeFont", false);
}

void cLuxVoiceHandler::SaveUserConfig()
{
	Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Sound", "ForceShowSubtitleCharacterName", mbForceShowCharName);
	Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Sound", "ShowSubtitles", mbShowSubtitles);
	Interface<cLuxBase>::Get()->mpUserConfig->SetBool("Sound", "UseLargeFont", mbUseLargeFont);
}

//-----------------------------------------------------------------------

void cLuxVoiceHandler::SwitchUnderwater(bool active, bool transitions)
{
    if (!active && HasUnderwaterUsers()) return;
    mbUnderwaterEffects = active;
    if (auto *events = dynamic_cast<cLuxFmodEventSystem*>(Interface<iSoundEventSystem>::Get()))
        events->SetUnderwater(active, transitions);
    if (Interface<cLuxBase>::Get()->mpPlayer) Interface<cLuxBase>::Get()->mpPlayer->OnUnderwaterEffectActive(active, transitions);
}

void cLuxVoiceHandler::Reset()
{
    mlUnderwaterUsers = 0;
    SwitchUnderwater(false, false);
    ResetVoiceData();
}

void cLuxVoiceHandler::ResetVoiceData()
{
	mvSceneInstances.clear();
	mvCharCallbacks.clear();
	m_mapCharacters.clear();
	m_mapScenes.clear();
	mvSubjects.clear();
	m_mapSubjectNameToIdx.clear();
	mvFileNames.clear();
	mvLastRandomLine.clear();
	msLoadedVoiceFile = "";
	mlActiveCount = 0;
	mlFocusScene = mlForcedFocusScene = -1;
	mfFocusTimer = 0;
}

void cLuxVoiceHandler::OnMapEnter(cLuxMap *apMap)
{
	if(apMap) LoadFromFile(apMap->GetFileName());
}

void cLuxVoiceHandler::OnMapLeave(cLuxMap *apMap)
{
	StopAll();
	Reset();
	m_mapVoiceSources.clear();
}

//-----------------------------------------------------------------------

bool cLuxVoiceHandler::LoadFromFile(const tString& asMapFile)
{
	ResetVoiceData();
	cFileSearcher *pSearcher = Interface<cEngine>::Get()->GetResources()->GetFileSearcher();

	bool bOk = false;
	tString sVoiceFile = cString::SetFileExt(cString::GetFileName(asMapFile), "voice");
	tWString sPath = pSearcher->GetFilePath(sVoiceFile);
	if(sPath != _W(""))
	{
		bOk = LoadFromSpecificFile(cString::To8Char(sPath), cString::SetFileExt(sVoiceFile, ""));
		msLoadedVoiceFile = asMapFile;
	}
	else
	{
		HPL_Info("Game", "Skipping map specific voice file '%s', not found!", sVoiceFile.c_str());
	}

	if(msGlobalFileName != "")
	{
		tWString sGlobalPath = pSearcher->GetFilePath(msGlobalFileName);
		if(sGlobalPath == _W("") || !LoadFromSpecificFile(cString::To8Char(sGlobalPath), "global"))
			HPL_Error("Game", false, "Could not load global voice file '%s'", msGlobalFileName.c_str());
	}

	mvLastRandomLine.assign(mvSubjects.size(), -1);
	return bOk;
}

//-----------------------------------------------------------------------

bool cLuxVoiceHandler::LoadFromSpecificFile(const tString& asPath, const tString& asName)
{
	tinyxml2::XMLDocument doc;
	if(LoadXmlFile(doc, cString::To16Char(asPath))==false || doc.RootElement()==NULL)
	{
		HPL_Error("Game", false, "Could not load voice file '%s'", asPath.c_str());
		return false;
	}
	tinyxml2::XMLElement *pRoot = doc.RootElement();

	mvFileNames.push_back(asName);
	int lFileIdx = (int)mvFileNames.size() - 1;
	int lCharOff = m_mapCharacters.empty() ? 0 : m_mapCharacters.rbegin()->first + 1;
	int lSceneOff = m_mapScenes.empty() ? 0 : m_mapScenes.rbegin()->first + 1;

	// Characters
	if(tinyxml2::XMLElement *pChars = pRoot->FirstChildElement("Characters"))
	{
		for(tinyxml2::XMLElement *e = pChars->FirstChildElement("Character"); e; e = e->NextSiblingElement("Character"))
		{
			auto c = std::make_unique<cLuxVoiceCharacter>();
			c->mlId = GetAttributeInt(e, "ID", 0) + lCharOff;
			c->msName = GetAttributeString(e, "Name", "");
			c->msDisplayName = GetAttributeString(e, "DisplayName", "");
			c->mlEntryType = ParseEntryType(GetAttributeString(e, "EntryType", "World"));
			c->mbWorldSpace = GetAttributeBool(e, "WorldSpace", true);
			c->mbAffectedByReverb = GetAttributeBool(e, "AffectedByReverb", false);
			c->mfVolume = GetAttributeFloat(e, "Volume", 1);
			c->mfReverbVolume = GetAttributeFloat(e, "ReverbVolume", 1);
			c->mfSpeakerSpread = cMath::ToRad(GetAttributeFloat(e, "SpeakerSpread", 40));
			c->mfMinDist = GetAttributeFloat(e, "MinDist", 0);
			c->mfMaxDist = GetAttributeFloat(e, "MaxDist", 0);
			c->mfMaxListeningDist = GetAttributeFloat(e, "MaxListeningDist", -1);
			if(c->mfMaxListeningDist < 0) c->mfMaxListeningDist = c->mfMaxDist;
			c->mfMinFreq = GetAttributeFloat(e, "MinFreq", 22000);
			c->mfMaxFreq = GetAttributeFloat(e, "MaxFreq", 22000);
			c->msEntitySource = GetAttributeString(e, "EntitySource", "");
			c->mlFreqFilter = ParseFreqFilter(GetAttributeString(e, "FrequencyFilter", "None"));
			if(m_mapCharacters.count(c->mlId))
			{
				HPL_Error("Game", false, "Voice character \"%s\" uses a duplicate ID (%d), discarding...", c->msName.c_str(), c->mlId);
				continue;
			}
			if(c->msEntitySource != "" && CurrentMap())
				SetVoiceSource(c->msName, c->msEntitySource, c->mfMinDist, c->mfMaxDist, c->mbWorldSpace,
							   c->mfMaxDist, c->mfMinFreq, c->mfMaxFreq, c->mlFreqFilter);
			int lId = c->mlId;
			m_mapCharacters[lId] = std::move(c);
		}
	}

	// Scenes
	if(tinyxml2::XMLElement *pScenes = pRoot->FirstChildElement("Scenes"))
	{
		for(tinyxml2::XMLElement *e = pScenes->FirstChildElement("Scene"); e; e = e->NextSiblingElement("Scene"))
		{
			auto s = std::make_unique<cLuxVoiceScene>();
			s->mlId = GetAttributeInt(e, "ID", 0) + lSceneOff;
			s->msName = GetAttributeString(e, "Name", "");
			s->mlFocusPrio = GetAttributeInt(e, "FocusPrio", 0);
			s->mfVolume = GetAttributeFloat(e, "Volume", 1);
			s->mfReverbVolume = GetAttributeFloat(e, "ReverbVolume", 1);
			if(m_mapScenes.count(s->mlId))
			{
				HPL_Error("Game", false, "Voice scene \"%s\" uses a duplicate ID (%d), discarding...", s->msName.c_str(), s->mlId);
				continue;
			}
			int lId = s->mlId;
			m_mapScenes[lId] = std::move(s);
		}
	}

	// One instance per scene, indexed by scene id. Existing instances (from an
	// earlier file) are kept.
	int lMaxScene = m_mapScenes.empty() ? -1 : m_mapScenes.rbegin()->first;
	mvSceneInstances.resize(lMaxScene + 1);
	for(auto& it : m_mapScenes)
		if(!mvSceneInstances[it.first])
			mvSceneInstances[it.first] = std::make_unique<cLuxVoiceSceneInstance>(this, it.second.get());

	// Subjects
	if(tinyxml2::XMLElement *pSubjects = pRoot->FirstChildElement("Subjects"))
	{
		for(tinyxml2::XMLElement *e = pSubjects->FirstChildElement("Subject"); e; e = e->NextSiblingElement("Subject"))
		{
			auto s = std::make_unique<cLuxVoiceSubject>();
			s->msName = GetAttributeString(e, "Name", "");
			s->mbUseSingleRandomLine = GetAttributeBool(e, "UseSingleRandomLine", false);
			s->mlFileIdx = lFileIdx;
			int lSceneId = GetAttributeInt(e, "SceneId", -1) + lSceneOff;
			auto sceneIt = m_mapScenes.find(lSceneId);
			if(sceneIt == m_mapScenes.end())
			{
				HPL_Error("Game", false, "Scene id %d for subject '%s' does not exist! Subject not loaded", lSceneId, s->msName.c_str());
				continue;
			}
			s->mpScene = sceneIt->second.get();
			s->msScenePrefix = s->mpScene->msName + "_";

			bool bOk = true;
			int lLineIdx = 0;
			for(tinyxml2::XMLElement *le = e->FirstChildElement("Line"); le && bOk; le = le->NextSiblingElement("Line"), ++lLineIdx)
			{
				auto l = std::make_unique<cLuxVoiceLine>();
				l->mpSubject = s.get();
				l->mlIndex = lLineIdx;
				int lCharId = GetAttributeInt(le, "CharacterId", -1) + lCharOff;
				auto charIt = m_mapCharacters.find(lCharId);
				if(charIt == m_mapCharacters.end())
				{
					HPL_Error("Game", false, "Character id %d for line %d in subject %s does not exist! Subject not loaded", lCharId, lLineIdx, s->msName.c_str());
					bOk = false;
					break;
				}
				l->mpCharacter = charIt->second.get();
				l->mlPrio = GetAttributeInt(le, "Prio", 0);
				l->mbPlayOnce = GetAttributeBool(le, "PlayOnce", false);
				l->msCallback = GetAttributeString(le, "Callback", "");
				l->mbChangeSource = GetAttributeBool(le, "ChangeSource", false);
				l->mfMinDist = GetAttributeFloat(le, "MinDist", 0);
				l->mfMaxDist = GetAttributeFloat(le, "MaxDist", 0);
				tString sMaxListen = GetAttributeString(le, "MaxListeningDist", "-1");
				l->mfMaxListeningDist = sMaxListen == "-" ? -1.0f : cString::ToFloat(sMaxListen.c_str(), -1.0f);
				if(l->mfMaxListeningDist < 0) l->mfMaxListeningDist = l->mfMaxDist;
				l->mfMinFreq = GetAttributeFloat(le, "MinFreq", 22000);
				l->mfMaxFreq = GetAttributeFloat(le, "MaxFreq", 22000);
				l->msEntitySource = GetAttributeString(le, "EntitySource", "");
				l->mlFreqFilter = ParseFreqFilter(GetAttributeString(le, "FrequencyFilter", "None"));

				int lSoundIdx = 0;
				for(tinyxml2::XMLElement *se = le->FirstChildElement("Sound"); se; se = se->NextSiblingElement("Sound"), ++lSoundIdx)
				{
					auto snd = std::make_unique<cLuxVoiceSound>();
					snd->mpLine = l.get();
					snd->mlIndex = lSoundIdx;
					snd->mbHasVoice = GetAttributeBool(se, "HasVoice", true);
					snd->mfVolume = GetAttributeFloat(se, "Volume", 1);
					snd->mfReverbVolume = GetAttributeFloat(se, "ReverbVolume", 1);
					snd->mfVoiceOffset = GetAttributeFloat(se, "VoiceOffset", 0);
					snd->mfExtraEffectOffset = GetAttributeFloat(se, "ExtraEffectOffset", 0);
					snd->mfTextOffset = GetAttributeFloat(se, "TextOffset", 0);
					snd->msExtraEffectFile = GetAttributeString(se, "ExtraEffectFile", "");
					snd->mbEndsAfterExtraEffect = GetAttributeBool(se, "EndsAfterExtraEffect", false);
					snd->mfEndPadding = GetAttributeFloat(se, "EndPadding", 0);
					snd->msSecondExtraEffect = GetAttributeString(se, "SecondExtraEffect", "");
					snd->mfSecondExtraEffectStart = GetAttributeFloat(se, "SecondExtraEffectStart", 0);
					snd->mfSecondExtraEffectEnd = GetAttributeFloat(se, "SecondExtraEffectEnd", 0);
					snd->msFileName = GetAttributeString(se, "FileName", "");
					l->mvSounds.push_back(std::move(snd));
				}
				s->mvLines.push_back(std::move(l));
			}
			if(!bOk) continue;

			s->mlIdx = (int)mvSubjects.size();
			m_mapSubjectNameToIdx.insert(std::make_pair(s->msName, s->mlIdx)); // first file wins
			mvSubjects.push_back(std::move(s));
		}
	}

	// Subtitle text: category Voices_<name> in the .lang next to the .voice.
	tString sLangPath = cString::SetFileExt(asPath, "lang");
	if(m_setAddedLangFiles.count(sLangPath)==0)
	{
		if(Interface<cEngine>::Get()->GetResources()->AddLanguageFile(sLangPath, false))
			m_setAddedLangFiles.insert(sLangPath);
	}
	return true;
}

//-----------------------------------------------------------------------

tString cLuxVoiceHandler::GetLangEntry(cLuxVoiceSound *apSound)
{
	if(apSound->msFileName != "") return apSound->msFileName;
	cLuxVoiceLine *l = apSound->mpLine;
	cLuxVoiceSubject *s = l->mpSubject;
	return s->msScenePrefix + s->msName + "_" + Pad3(l->mlIndex + 1) + "_" +
		   (l->mpCharacter ? l->mpCharacter->msName : tString("NULL")) + "_" + Pad3(apSound->mlIndex + 1);
}

tString cLuxVoiceHandler::GetSoundFileName(cLuxVoiceSound *apSound)
{
	return cString::SetFileExt(mvFileNames[apSound->mpLine->mpSubject->mlFileIdx] + "/" + GetLangEntry(apSound), "ogg");
}

tWString cLuxVoiceHandler::GetText(cLuxVoiceSound *apSound)
{
	return kTranslateOr("Voices_" + mvFileNames[apSound->mpLine->mpSubject->mlFileIdx], GetLangEntry(apSound), _W(""));
}

//-----------------------------------------------------------------------

void cLuxVoiceHandler::Update(float afTimeStep)
{
	if(Interface<cLuxBase>::Get()->GetGamePaused()) return;

	mlActiveCount = 0;
	for(size_t i=0; i<mvSceneInstances.size(); ++i)
	{
		cLuxVoiceSceneInstance *pInst = mvSceneInstances[i].get();
		if(pInst==NULL) continue;
		pInst->Update(afTimeStep);
		if(pInst->mbActive) ++mlActiveCount;
	}

	cLuxVoiceSceneInstance *pFocus = GetSceneInstance(mlFocusScene);
	if(mlActiveCount > 0 && mlForcedFocusScene < 0 && !(pFocus && pFocus->mbActive))
	{
		mfFocusTimer += afTimeStep;
		if(mfFocusTimer >= mfChangeFocusDelay)
		{
			mfFocusTimer = 0;
			int lBest = -1, lBestPrio = -99999;
			for(auto& inst : mvSceneInstances)
				if(inst && inst->mbActive && inst->mpScene->mlFocusPrio > lBestPrio)
				{
					lBestPrio = inst->mpScene->mlFocusPrio;
					lBest = inst->mpScene->mlId;
				}
			mlFocusScene = lBest;
		}
	}
	else mfFocusTimer = 0;

	// Character speaking callbacks
	for(size_t i=0; i<mvCharCallbacks.size(); ++i)
	{
		if(mvCharCallbacks[i].mbRemove) continue;
		bool bNow = CharacterIsSpeaking(mvCharCallbacks[i].msChar);
		if(bNow == mvCharCallbacks[i].mbSpeaking) continue;
		mvCharCallbacks[i].mbSpeaking = bNow;
		tString sChar = mvCharCallbacks[i].msChar;
		bool bRet = false;
		if(!LuxCallMapScript("bool", mvCharCallbacks[i].msFunc, "const tString &in asCharacter, bool abStartedTalking",
				[&](asIScriptContext *c){ c->SetArgObject(0, &sChar); c->SetArgByte(1, bNow ? 1 : 0); }, &bRet) || !bRet)
		{
			if(i < mvCharCallbacks.size()) mvCharCallbacks[i].mbRemove = true;
		}
	}
	mvCharCallbacks.erase(std::remove_if(mvCharCallbacks.begin(), mvCharCallbacks.end(),
										 [](const cCharCallback& c){ return c.mbRemove; }), mvCharCallbacks.end());
}

void cLuxVoiceHandler::OnDraw(float afFrameTime)
{
	if(mlActiveCount == 0) return;
	cLuxVoiceSceneInstance *pInst = GetSceneInstance(mlFocusScene);
	if(pInst && pInst->mbActive && pInst->mfVolume > 0) pInst->OnDraw();
}

//-----------------------------------------------------------------------

cLuxVoiceSubject* cLuxVoiceHandler::GetSubject(const tString& asName)
{
	auto it = m_mapSubjectNameToIdx.find(asName);
	return it == m_mapSubjectNameToIdx.end() ? NULL : mvSubjects[it->second].get();
}

cLuxVoiceSceneInstance* cLuxVoiceHandler::GetSceneInstance(int alSceneId)
{
	if(alSceneId < 0 || alSceneId >= (int)mvSceneInstances.size()) return NULL;
	return mvSceneInstances[alSceneId].get();
}

cLuxVoiceSceneInstance* cLuxVoiceHandler::GetInstanceByName(const tString& asScene)
{
	for(auto& inst : mvSceneInstances)
		if(inst && inst->mpScene->msName == asScene) return inst.get();
	return NULL;
}

cLuxVoiceCharacter* cLuxVoiceHandler::GetCharacterByName(const tString& asName)
{
	for(auto& it : m_mapCharacters)
		if(it.second->msName == asName) return it.second.get();
	return NULL;
}

//-----------------------------------------------------------------------

bool cLuxVoiceHandler::Play(const tString& asSubject, int alSpecificLine, const tString& asCallback, int alPrio)
{
	cLuxVoiceSubject *s = GetSubject(asSubject);
	if(s==NULL)
	{
		HPL_Error("Game", false, "Voice  subject '%s' could not be found in voicehandler", asSubject.c_str());
		return false;
	}
	cLuxVoiceSceneInstance *pInst = GetSceneInstance(s->mpScene->mlId);
	if(pInst==NULL) return false;
	bool bRet = pInst->Play(s, alSpecificLine, asCallback, alPrio);
	HPL_Info("Game", "Voice: play '%s' (scene '%s', prio %d) %s", asSubject.c_str(), s->mpScene->msName.c_str(), alPrio, bRet ? "started" : "refused");
	return bRet;
}

int cLuxVoiceHandler::GetSubjectLineNumber(const tString& asSubject)
{
	cLuxVoiceSubject *s = GetSubject(asSubject);
	if(s==NULL)
	{
		HPL_Error("Game", false, "Voice  subject '%s' could not be found in voicehandler", asSubject.c_str());
		return 0;
	}
	return (int)s->mvLines.size();
}

const tString& cLuxVoiceHandler::GetSubjectSceneName(const tString& asSubject)
{
	static const tString sEmpty;
	cLuxVoiceSubject *s = GetSubject(asSubject);
	if(s==NULL)
	{
		HPL_Error("Game", false, "Voice  subject '%s' could not be found in voicehandler", asSubject.c_str());
		return sEmpty;
	}
	return s->mpScene->msName;
}

bool cLuxVoiceHandler::SubjectExists(const tString& asSubject)
{
	return m_mapSubjectNameToIdx.count(asSubject) != 0;
}

void cLuxVoiceHandler::StopAll()
{
	for(auto& inst : mvSceneInstances) if(inst) inst->Stop();
	mlActiveCount = 0;
}

void cLuxVoiceHandler::Stop(const tString& asScene)
{
	cLuxVoiceSceneInstance *pInst = GetInstanceByName(asScene);
	if(pInst==NULL){ HPL_Info("Game", "Could not find voice scene '%s' for Stop", asScene.c_str()); return; }
	if(pInst->mbActive) pInst->Stop();
}

void cLuxVoiceHandler::SkipCurrentLine(const tString& asScene)
{
	cLuxVoiceSceneInstance *pInst = GetInstanceByName(asScene);
	if(pInst && pInst->mbActive) pInst->SkipCurrentLine();
}

void cLuxVoiceHandler::SkipCurrentSound(const tString& asScene)
{
	cLuxVoiceSceneInstance *pInst = GetInstanceByName(asScene);
	if(pInst==NULL){ HPL_Info("Game", "Could not find voice scene '%s' for SkipCurrentSound", asScene.c_str()); return; }
	if(pInst->mbActive) pInst->SkipCurrentSound();
}

void cLuxVoiceHandler::AdvanceFromCurrentSound(const tString& asScene)
{
	cLuxVoiceSceneInstance *pInst = GetInstanceByName(asScene);
	if(pInst==NULL || !pInst->mbActive) return;
	if(!pInst->mbTextFullyShown && mbShowSubtitles) pInst->mbTextFullyShown = true;
	else pInst->SkipCurrentSound();
}

void cLuxVoiceHandler::SetPaused(const tString& asScene, bool abX)
{
	cLuxVoiceSceneInstance *pInst = GetInstanceByName(asScene);
	if(pInst==NULL){ HPL_Info("Game", "Could not find voice scene '%s' for SetPaused", asScene.c_str()); return; }
	if(pInst->mbActive) pInst->SetPaused(abX);
}

void cLuxVoiceHandler::SetPausedAll(bool abX)
{
	for(auto& inst : mvSceneInstances) if(inst && inst->mbActive) inst->SetPaused(abX);
}

void cLuxVoiceHandler::SetFocusScene(const tString& asScene)
{
	if(asScene == "")
	{
		if(mlForcedFocusScene >= 0) mlFocusScene = -1;
		mlForcedFocusScene = -1;
		return;
	}
	cLuxVoiceSceneInstance *pInst = GetInstanceByName(asScene);
	if(pInst==NULL){ HPL_Error("Game", false, "Could not find voice scene '%s' for SetFocusScene", asScene.c_str()); return; }
	mlForcedFocusScene = mlFocusScene = pInst->mpScene->mlId;
}

void cLuxVoiceHandler::FadeSceneVolumeTo(const tString& asScene, float afVolume, float afTime)
{
	cLuxVoiceSceneInstance *pInst = GetInstanceByName(asScene);
	if(pInst==NULL){ HPL_Error("Game", false, "Could not find voice scene '%s' for FadeSceneVolumeTo", asScene.c_str()); return; }
	pInst->FadeVolumeTo(afVolume, afTime);
}

bool cLuxVoiceHandler::CharacterIsSpeakingById(int alId)
{
	for(auto& inst : mvSceneInstances)
		if(inst && inst->mbActive && inst->mpCurSound && inst->mpCurLine && inst->mpCurLine->mpCharacter &&
		   inst->mpCurLine->mpCharacter->mlId == alId) return true;
	return false;
}

bool cLuxVoiceHandler::CharacterIsSpeaking(const tString& asName)
{
	cLuxVoiceCharacter *c = GetCharacterByName(asName);
	if(c==NULL)
	{
		HPL_Info("Game", "Character with name %s does not exist in voice handler!", asName.c_str());
		return false;
	}
	return CharacterIsSpeakingById(c->mlId);
}

// Retail: the voice, the effect and the second sound of the line added together.
bool cLuxVoiceHandler::GetSpectrumFromInstance(cLuxVoiceSceneInstance *apInst, std::vector<float>& avOut, int alNumSamples)
{
	avOut.clear();
	if(apInst==NULL || apInst->mbActive==false || alNumSamples <= 0) return false;

	std::vector<float> vSound;
	for(const cLuxVoicePlayingSound *pSound : { &apInst->mVoice, &apInst->mEffect, &apInst->mSecond })
	{
		if(pSound->IsValid()==false) continue;
		avOut.resize(alNumSamples, 0.0f);
		iSoundChannel *pChannel = pSound->mpEntry->GetChannel();
		if(pChannel==NULL || pChannel->IsPlaying()==false) continue;
		pChannel->GetAverageSpectrum(vSound, alNumSamples);
		for(size_t i=0; i<avOut.size() && i<vSound.size(); ++i) avOut[i] += vSound[i];
	}
	return avOut.empty()==false;
}

bool cLuxVoiceHandler::GetSpectrumFromScene(const tString& asScene, std::vector<float>& avOut, int alNumSamples)
{
	return GetSpectrumFromInstance(GetInstanceByName(asScene), avOut, alNumSamples);
}

bool cLuxVoiceHandler::GetSpectrumFromSpeakingCharacter(const tString& asCharacter, std::vector<float>& avOut, int alNumSamples)
{
	avOut.clear();
	cLuxVoiceCharacter *c = GetCharacterByName(asCharacter);
	if(c==NULL) return false;
	for(auto& inst : mvSceneInstances)
		if(inst && inst->mbActive && inst->mpCurLine && inst->mpCurLine->mpCharacter == c)
			return GetSpectrumFromInstance(inst.get(), avOut, alNumSamples);
	return false;
}

bool cLuxVoiceHandler::SubjectIsPlaying(const tString& asName)
{
	for(auto& inst : mvSceneInstances)
		if(inst && inst->mbActive && inst->mpCurSound && inst->mpCurLine && inst->mpCurLine->mpSubject->msName == asName)
			return true;
	return false;
}

bool cLuxVoiceHandler::SceneIsActive(const tString& asScene)
{
	cLuxVoiceSceneInstance *pInst = GetInstanceByName(asScene);
	return pInst && pInst->mbActive;
}

bool cLuxVoiceHandler::SceneInvolvingCharacterIsActive(const tString& asCharacter)
{
	cLuxVoiceCharacter *c = GetCharacterByName(asCharacter);
	if(c==NULL)
	{
		HPL_Info("Game", "Character with name %s does not exist in voice handler!", asCharacter.c_str());
		return false;
	}
	for(auto& inst : mvSceneInstances)
	{
		if(!inst || !inst->mbActive || inst->mpCurSubject==NULL) continue;
		// retail: any subject of the active scene with a line by this character
		for(auto& s : mvSubjects)
		{
			if(s->mpScene != inst->mpScene) continue;
			for(auto& l : s->mvLines) if(l->mpCharacter == c) return true;
		}
	}
	return false;
}

bool cLuxVoiceHandler::AnySceneIsActive()
{
	for(auto& inst : mvSceneInstances) if(inst && inst->mbActive) return true;
	return false;
}

void cLuxVoiceHandler::AddCharacterSpeakingCallback(const tString& asCharacter, const tString& asCallback)
{
	for(cCharCallback& cb : mvCharCallbacks)
		if(cb.msChar == asCharacter){ cb.msFunc = asCallback; cb.mbRemove = false; return; }
	if(GetCharacterByName(asCharacter)==NULL)
	{
		HPL_Info("Game", "Character with name '%s' does not exist in voice handler!", asCharacter.c_str());
		return;
	}
	cCharCallback cb;
	cb.msChar = asCharacter;
	cb.msFunc = asCallback;
	mvCharCallbacks.push_back(cb);
}

void cLuxVoiceHandler::RemoveCharacterSpeakingCallback(const tString& asCharacter)
{
	for(cCharCallback& cb : mvCharCallbacks)
		if(cb.msChar == asCharacter){ cb.mbRemove = true; return; }
	HPL_Error("Game", false, "Couldn't find character speaking callback for character '%s'", asCharacter.c_str());
}

//-----------------------------------------------------------------------

void cLuxVoiceHandler::SetVoiceSource(const tString& asCharacter, const tString& asEntity, float afMinDist, float afMaxDist,
									  bool ab3D, float afMaxListeningDist, float afMinFreq, float afMaxFreq, int alFilter)
{
	cLuxMap *pMap = CurrentMap();
	if(pMap && pMap->GetEntityByName(asEntity)==NULL)
		HPL_Error("Game", false, "Entity '%s' does not exist and could not be set as voice source for character '%s'", asEntity.c_str(), asCharacter.c_str());

	cLuxVoiceSource& src = m_mapVoiceSources[cString::ToLowerCase(asCharacter)];
	src.msEntity = asEntity;
	src.mfMinDist = afMinDist;
	src.mfMaxDist = afMaxDist;
	src.mb3D = ab3D;
	src.mfMaxListeningDist = afMaxListeningDist;
	src.mfMinFreq = afMinFreq;
	src.mfMaxFreq = afMaxFreq;
	src.mlFilter = alFilter;
}

cLuxVoiceSource* cLuxVoiceHandler::GetVoiceSource(const tString& asCharacter)
{
	auto it = m_mapVoiceSources.find(cString::ToLowerCase(asCharacter));
	return it == m_mapVoiceSources.end() ? NULL : &it->second;
}

iLuxEntity* cLuxVoiceHandler::GetSourceEntity(cLuxVoiceSource *apSource)
{
	cLuxMap *pMap = CurrentMap();
	return pMap && apSource ? pMap->GetEntityByName(apSource->msEntity) : NULL;
}
