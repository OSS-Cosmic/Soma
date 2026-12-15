// SOMA sound events through the FMOD Ex 4.44 event runtime the game ships
// (libfmodex64-4.44.62.so, libfmodevent64-4.44.62.so). The libraries are
// loaded with dlopen from the executable's library path (libs/), so the port
// builds and runs without them; sound events are then silent.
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
#include <memory>
#include <vector>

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

private:
	void ConfigureOutput(void *apLowSystem);
	bool LoadLibraries();
	bool LoadProject(const tString& asName);
	void *GetRawEvent(const tString& asName, unsigned alMode);
	void UpdateSystem();
	float GetVolumeMul(bool abGui);

	std::unique_ptr<cFmodApi> mpApi;
	void *mpSystem = NULL;

	std::map<tString, bool> m_mapProjects;     // lower case name -> loaded
	std::map<tString, bool> m_mapEventExists;  // lower case name -> exists
	std::vector<cLuxFmodEvent*> mvEvents;      // live wrappers
	std::vector<cLuxFmodEvent*> mvOneShots;    // owned fire-and-forget events
	bool mbPaused = false;
};

#endif // LUX_FMOD_EVENT_SYSTEM_H
