// SOMA voice system (retail cLuxVoiceHandler / cLuxVoiceSceneInstance,
// Soma.bin.x86_64 0x9ae380..0x9ccc30), ported from the decompiled behaviour.
//
// Voice data lives in <map>.voice (and maps/global_voice.voice): characters,
// scenes, subjects made of lines made of sounds. Each scene has one instance
// that plays one subject at a time; the focused scene draws subtitles and
// plays at full volume, the others fade to OutOfFocusVolumeMul.
//
// 3D voices with an .anno file move the mouth of their source entity
// (cActorAnimController).
//
// Not ported: emotions, spectrum analysis, the event database facts (barks),
// distance driven low/high pass filters, save games.

#ifndef LUX_VOICE_HANDLER_H
#define LUX_VOICE_HANDLER_H

namespace hpl { class IReflection; }

#include "LuxBase.h"

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

class asIScriptContext;
class asIScriptFunction;
class asIScriptModule;
class asIScriptObject;
class cLuxStateArchive;

//----------------------------------------------

// The function a callback name stands for in a script: LuxCallMapScript's rule.
// apObject: in the script object, out NULL when the function is a global one.
asIScriptFunction* LuxFindScriptCallback(asIScriptModule *apModule, asIScriptObject **apObject, const tString& asFunc,
										 const tString& asRet, const tString& asParams, tString *apDecl=NULL);

// Calls a callback in the current map's script like retail
// iScriptUserClassInterface::ScriptPrepare: a '$' in the name means a global
// function of the map module, otherwise a method of the map class (falling back
// to a global function). Returns false when it does not exist or throws.
bool LuxCallMapScript(const tString& asRet, const tString& asFunc, const tString& asParams,
					  const std::function<void(asIScriptContext*)>& aSetArgs, bool *apRetBool=NULL);

//----------------------------------------------

class cLuxVoiceSubject;
class cLuxVoiceLine;
class cLuxVoiceHandler;

class cLuxVoiceCharacter
{
public:
	int mlId=0;
	tString msName, msDisplayName;
	int mlEntryType=1; // HPL3 bits: world 1, worldclean 2, gui/guiworld 4
	bool mbWorldSpace=true, mbAffectedByReverb=false;
	float mfVolume=1, mfReverbVolume=1, mfSpeakerSpread=0;
	float mfMinDist=0, mfMaxDist=0, mfMaxListeningDist=-1, mfMinFreq=22000, mfMaxFreq=22000;
	tString msEntitySource;
	int mlFreqFilter=0;
};

class cLuxVoiceScene
{
public:
	int mlId=0;
	tString msName;
	int mlFocusPrio=0;
	float mfVolume=1, mfReverbVolume=1;
};

class cLuxVoiceSound
{
public:
	cLuxVoiceLine *mpLine=NULL;
	int mlIndex=0;
	bool mbHasVoice=true;
	float mfVolume=1, mfReverbVolume=1;
	float mfVoiceOffset=0, mfExtraEffectOffset=0, mfTextOffset=0, mfEndPadding=0;
	tString msExtraEffectFile, msSecondExtraEffect, msFileName;
	bool mbEndsAfterExtraEffect=false;
	float mfSecondExtraEffectStart=0, mfSecondExtraEffectEnd=0;
};

class cLuxVoiceLine
{
public:
	cLuxVoiceSubject *mpSubject=NULL;
	cLuxVoiceCharacter *mpCharacter=NULL;
	int mlIndex=0, mlPrio=0;
	bool mbPlayOnce=false, mbChangeSource=false;
	tString msCallback, msEntitySource;
	float mfMinDist=0, mfMaxDist=0, mfMaxListeningDist=-1, mfMinFreq=22000, mfMaxFreq=22000;
	int mlFreqFilter=0;
	std::vector<std::unique_ptr<cLuxVoiceSound>> mvSounds;
};

class cLuxVoiceSubject
{
public:
	int mlIdx=0, mlFileIdx=0;
	tString msName, msScenePrefix;
	bool mbUseSingleRandomLine=false;
	cLuxVoiceScene *mpScene=NULL;
	std::vector<std::unique_ptr<cLuxVoiceLine>> mvLines;
};

// Where a character's voice comes from (cLuxMap::SetVoiceSource in retail).
class cLuxVoiceSource
{
public:
	tString msEntity;
	float mfMinDist=0, mfMaxDist=0;
	bool mb3D=false;
	float mfMaxListeningDist=-1, mfMinFreq=22000, mfMaxFreq=22000;
	int mlFilter=0;
	void SerializeState(cLuxStateArchive &ar);
};

//----------------------------------------------

// One playing sound (voice, extra effect or second effect).
struct cLuxVoicePlayingSound
{
	cSoundEntry *mpEntry=NULL;
	int mlId=-1;
	tString msSourceEntity; // follows this entity when 3D
	tString msFilterCharacter; // filtered by the distance to this character's source
	bool IsValid() const;
	void FadeOut(float afSpeed);
	void Reset(){ mpEntry=NULL; mlId=-1; msSourceEntity=""; msFilterCharacter=""; }
};

class cLuxVoiceSceneInstance
{
	friend class cLuxVoiceHandler;
public:
	cLuxVoiceSceneInstance(cLuxVoiceHandler *apHandler, cLuxVoiceScene *apScene);
	~cLuxVoiceSceneInstance();

	bool Play(cLuxVoiceSubject *apSubject, int alLineIdx, const tString& asCallback, int alPrio);
	void Stop();
	void Update(float afTimeStep);
	void OnDraw();

	void SkipCurrentLine();
	void SkipCurrentSound();
	void SetPaused(bool abX);
	void FadeVolumeTo(float afTarget, float afTime);
	/** Loading continues the scene from the start of the sound that was playing. */
	void SerializeState(cLuxStateArchive &ar);

	bool IsActive() const { return mbActive; }
	cLuxVoiceScene* GetScene(){ return mpScene; }
	cLuxVoiceLine* GetCurrentLine(){ return mpCurLine; }
	cLuxVoiceSound* GetCurrentSound(){ return mpCurSound; }
	cLuxVoiceSubject* GetCurrentSubject(){ return mpCurSubject; }

private:
	void PlayLine(cLuxVoiceLine *apLine);
	bool PlaySound(cLuxVoiceSound *apSound);
	void PlaySoundVoice(cLuxVoiceSound *apSound);
	void PlaySoundEffect(cLuxVoiceSound *apSound);
	void PlaySoundSecondEffect(cLuxVoiceSound *apSound);
	bool StartSound(cLuxVoicePlayingSound& aOut, cLuxVoiceSound *apSound, const tString& asFile, float afVolume);
	void StartLipsync(const tString& asVoiceFile);
	void StopLipsync();
	void AddOldSound(cLuxVoicePlayingSound& aSound);
	void FadeOutSoundsPlaying();
	void CurrentLineOver();
	void CallLineCallback(cLuxVoiceLine *apLine, bool abStarting);
	void SetActive(bool abX);
	void UpdateSoundPositions();
	void UpdateFilter(cLuxVoicePlayingSound& aSound);

	cLuxVoiceHandler *mpHandler;
	cLuxVoiceScene *mpScene;

	bool mbActive=false, mbPaused=false;
	float mfVolume=1, mfTargetVolume=1, mfFadeSpeed=0;
	float mfFocusVol=1;

	cLuxVoiceSubject *mpCurSubject=NULL;
	cLuxVoiceLine *mpCurLine=NULL;
	cLuxVoiceSound *mpCurSound=NULL;
	int mlCurPrio=0, mlSoundIdx=0;
	tString msCallback;

	std::deque<cLuxVoiceLine*> mlstLineQueue;
	std::deque<cLuxVoiceSound*> mlstSoundQueue;
	std::set<cLuxVoiceLine*> m_setPlayedOnce;

	cLuxVoicePlayingSound mVoice, mEffect, mSecond;
	std::vector<cLuxVoicePlayingSound> mvOldSounds;
	float mfSecondTimeLeft=0;

	float mfVoiceDelay=0, mfEffectDelay=0, mfSecondDelay=0, mfTextDelay=0, mfEndWait=0;
	bool mbVoiceMissing=false;
	float mfFakeDuration=0, mfFakeElapsed=0;
	float mfVoiceHeard=0, mfVoiceLength=0; // To notice a voice that is cut short
	bool mbTextFullyShown=false;
	std::vector<tWString> mvTextRows;
	std::vector<int> mvChangedSourceChars;
};

//----------------------------------------------

class cLuxVoiceHandler : public iLuxUpdateable
{
	friend class cLuxVoiceSceneInstance;
public:
  static void Reflect(hpl::IReflection& context);
	cLuxVoiceHandler();
	~cLuxVoiceHandler();

	void OnStart();
	void Update(float afTimeStep);
	void Reset();
	void OnDraw(float afFrameTime);

	void LoadFonts();
	void LoadUserConfig();
	void SaveUserConfig();

	void OnMapEnter(cLuxMap *apMap);
	void OnMapLeave(cLuxMap *apMap);

	bool LoadFromFile(const tString& asMapFile);
	void SerializeState(cLuxStateArchive &ar);

	// Script API
	bool Play(const tString& asSubject, int alSpecificLine, const tString& asCallback, int alPrio);
	int GetSubjectLineNumber(const tString& asSubject);
	const tString& GetSubjectSceneName(const tString& asSubject);
	bool SubjectExists(const tString& asSubject);
	void StopAll();
	void Stop(const tString& asScene);
	void SkipCurrentLine(const tString& asScene);
	void SkipCurrentSound(const tString& asScene);
	void AdvanceFromCurrentSound(const tString& asScene);
	void SetPaused(const tString& asScene, bool abX);
	void SetPausedAll(bool abX);
	void SetFocusScene(const tString& asScene);
	void FadeSceneVolumeTo(const tString& asScene, float afVolume, float afTime);
	bool CharacterIsSpeaking(const tString& asName);
	/** Loudness per frequency band of what the scene / the character says now, for bars on screens.
		False, and avOut is left empty, when nothing is said. */
	bool GetSpectrumFromScene(const tString& asScene, std::vector<float>& avOut, int alNumSamples);
	bool GetSpectrumFromSpeakingCharacter(const tString& asCharacter, std::vector<float>& avOut, int alNumSamples);
	bool SubjectIsPlaying(const tString& asName);
	bool SceneIsActive(const tString& asScene);
	bool SceneInvolvingCharacterIsActive(const tString& asCharacter);
	bool AnySceneIsActive();
	void AddCharacterSpeakingCallback(const tString& asCharacter, const tString& asCallback);
	void RemoveCharacterSpeakingCallback(const tString& asCharacter);
	void AddUnderwaterUser() { ++mlUnderwaterUsers; }
    void RemoveUnderwaterUser() { if (mlUnderwaterUsers > 0) --mlUnderwaterUsers; }
    bool HasUnderwaterUsers() const { return mlUnderwaterUsers > 0; }
    void SwitchUnderwater(bool active, bool transitions);
    bool GetUnderwaterEffectsActive(){ return mbUnderwaterEffects; }
	void SetUnderwaterEffectsActive(bool abX){ SwitchUnderwater(abX, false); }

	// Voice sources (cLuxMap::SetVoiceSource / GetVoiceSource in retail)
	void SetVoiceSource(const tString& asCharacter, const tString& asEntity, float afMinDist, float afMaxDist,
						bool ab3D, float afMaxListeningDist, float afMinFreq, float afMaxFreq, int alFilter);
	cLuxVoiceSource* GetVoiceSource(const tString& asCharacter);

	// Used by the dialog handler
	cLuxVoiceSubject* GetSubject(const tString& asName);
	cLuxVoiceSceneInstance* GetSceneInstance(int alSceneId);

	bool GetShowSubtitles(){ return mbShowSubtitles; }

private:
	bool LoadFromSpecificFile(const tString& asPath, const tString& asName);
	cLuxVoiceSceneInstance* GetInstanceByName(const tString& asScene);
	cLuxVoiceCharacter* GetCharacterByName(const tString& asName);
	bool CharacterIsSpeakingById(int alId);
	bool GetSpectrumFromInstance(cLuxVoiceSceneInstance *apInst, std::vector<float>& avOut, int alNumSamples);

	tString GetLangEntry(cLuxVoiceSound *apSound);
	tString GetSoundFileName(cLuxVoiceSound *apSound);
	tWString GetText(cLuxVoiceSound *apSound);
	iLuxEntity* GetSourceEntity(cLuxVoiceSource *apSource);

	// config
	bool mbGraduallyDisplaySubtitles=true;
	float mfVoiceFadeOutSpeed=2, mfExtraEffectFadeOutSpeed=2, mfOldSoundFadeOutSpeed=2;
	float mfChangeFocusDelay=2, mfOutOfFocusVolumeMul=0.5f, mfSceneFocusFadeInSpeed=0.5f;
	float mfMaxTextWidth=860, mfTextY=700, mfFontSize=26, mfLargeFontSize=32, mfLargeFontTextY=690;
	float mfFontShadowOffset=1;
	tString msFontFile, msGlobalFileName;
	iFontData *mpFont=NULL;

	// user config
	bool mbForceShowCharName=false, mbShowSubtitles=true, mbUseLargeFont=false;

	// data
	std::vector<tString> mvFileNames;
	std::map<int, std::unique_ptr<cLuxVoiceCharacter>> m_mapCharacters;
	std::map<int, std::unique_ptr<cLuxVoiceScene>> m_mapScenes;
	std::vector<std::unique_ptr<cLuxVoiceSubject>> mvSubjects;
	std::map<tString, int> m_mapSubjectNameToIdx;
	std::vector<std::unique_ptr<cLuxVoiceSceneInstance>> mvSceneInstances; // by scene id
	std::vector<int> mvLastRandomLine;
	std::set<tString> m_setAddedLangFiles;
	tString msLoadedVoiceFile;

	std::map<tString, cLuxVoiceSource> m_mapVoiceSources; // by character name (lower case)

	int mlActiveCount=0;
	int mlFocusScene=-1, mlForcedFocusScene=-1;
	float mfFocusTimer=0;
	void ResetVoiceData();
    int mlUnderwaterUsers = 0;
    bool mbUnderwaterEffects=false;

	struct cCharCallback { tString msChar, msFunc; bool mbSpeaking=false, mbRemove=false; void SerializeState(cLuxStateArchive &ar); };
	std::vector<cCharCallback> mvCharCallbacks;
};

//----------------------------------------------

#endif // LUX_VOICE_HANDLER_H
