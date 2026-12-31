// SOMA sound events through the FMOD Ex 4.44 event runtime the game ships
// (libfmodex64-4.44.62.so, libfmodevent64-4.44.62.so). The libraries are
// loaded with dlopen from the executable's library path (libs/), so the port
// builds and runs without them; sound events are then silent.
//
// Windows: the same runtime is fmodex64.dll and fmod_event64.dll, loaded from
// the executable's folder or libs/ (deploy.ps1 copies them from the game).
//
// macOS: the game's FMOD Ex is x86_64 only (Soma.app/Contents/Frameworks,
// copied into libs/ by deploy.sh) and cannot load into the arm64 game, so the
// calls are forwarded to SomaFmodHost, an x86_64 helper run by Rosetta
// (soma/src/fmodhost/).
//
// Behaviour follows retail cLowLevelSoundFmod / cFmodSoundEvent
// (Soma.bin.x86_64): EventSystem init flags 0x80, positions passed as is and
// the listener forward/up negated (FMOD is left handed). Projects
// (<name>.fev) load on first use, with the media path set to their folder.

#ifndef LUX_FMOD_EVENT_SYSTEM_H
#define LUX_FMOD_EVENT_SYSTEM_H

#include "LuxBase.h"
#include "sound/SoundEvent.h"

#include <map>
#include <set>
#include <memory>
#include <vector>

#include "LuxReverbPresets.h"

struct cFmodApi;
class cLuxFmodEvent;

class cLuxFmodEventSystem : public iLuxUpdateable, public iSoundEventSystem
{
	friend class cLuxFmodEvent;
public:
	cLuxFmodEventSystem();
	~cLuxFmodEventSystem();

	bool IsActive(){ return mpSystem != NULL; }

	// iLuxUpdateable
	void Update(float afTimeStep);
	void OnMapLeave(cLuxMap *apMap);

	// iSoundEventSystem
	iSoundEvent* CreateEvent(const tString& asName, bool abGui);
	void DestroyEvent(iSoundEvent* apEvent, bool abKeepPlaying);
	bool EventExists(const tString& asName);
	void PreloadProject(const tString& asName);
	bool PlayOneShot(const tString& asName, float afVolume, bool abGui, const cVector3f& avPos);
	void StopAll();
	void SetGamePaused(bool abX) override;
    void SetUnderwater(bool active, bool transitions);
    void Reset() override;
	/** Fades the global reverb to a preset. afAmount scales how loud it is (above 1 is louder than the preset).
	    Does nothing when that is the current target. */
	void SetReverb(int alPreset, float afAmount, float afFadeTime);

private:
	void ConfigureOutput(void *apLowSystem);
	bool LoadLibraries();
	bool LoadProject(const tString& asName);
	void *GetRawEvent(const tString& asName, unsigned alMode);
	void UpdateSystem();
    void UpdateUnderwater(float dt);
    void ReleaseUnderwater();
	void UpdateReverb(float afTimeStep);
	void ApplyReverb();
	int GetEventType(const tString& asName, void *apEvent, bool abGui);
	void AddUnderwaterFilters();
	void ApplyWorldMuffle();
	float GetWaterCutoff() const;
	std::map<void*, void*> mWaterFilters;      // world category -> its low pass, NULL above water
	std::map<tString, int> m_mapEventTypes;    // lower case name -> eSoundEntryType
	bool mbWaterFiltered = false;
	int mlReverbPreset = 0;
	float mfReverbAmount = 1, mfReverbFade = 1, mfReverbFadeSpeed = 0; // mfReverbFade: 0-1, 1 is done
	cLuxReverbProperties mReverb = gvLuxReverbPresets[0].mProps, mReverbFrom = mReverb, mReverbTo = mReverb;
    iSoundEvent *mpHelmet = nullptr;
    void *mpWaterGroup = nullptr;
    float mfWaterMix = 0, mfWaterFade = 0.1f, mfWaterCutoff = 800;
    float mfWaterVolume = 1, mfWaterPitch = 1, mfOriginalPitch = 1;
    bool mbUnderwater = false;
	float GetVolumeMul(int alType, bool abGlobal);

	std::unique_ptr<cFmodApi> mpApi;
	void *mpSystem = NULL;

	struct cFmodProject
	{
		bool mbLoaded = false;
		tString msDir;                          // folder of the .fev, '/' terminated
	};
	std::map<tString, cFmodProject> m_mapProjects; // lower case name -> project
	std::set<tString> m_setGetEventErrors;     // events whose GetEvent failure was logged
	tString msMediaPath;                       // media path currently set
	std::map<tString, bool> m_mapEventExists;  // lower case name -> exists
	std::vector<cLuxFmodEvent*> mvEvents;      // live wrappers
	std::vector<cLuxFmodEvent*> mvOneShots;    // owned fire-and-forget events
	bool mbContainerPaused = false;            // world events: not in the game container
	bool mbGamePaused = false;
};

#endif // LUX_FMOD_EVENT_SYSTEM_H
