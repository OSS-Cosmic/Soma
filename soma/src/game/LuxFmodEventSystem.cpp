#include "LuxFmodEventSystem.h"

#include <dlfcn.h>
#include <cstring>
#include <algorithm>

#include "sound/LowLevelSound.h"
#include "sound/Sound.h"
#include "sound/SoundHandler.h"
#include "resources/FileSearcher.h"
#include "engine/Interface.h"

//////////////////////////////////////////////////////////////////////////
// FMOD EX C API (4.44), resolved at runtime
//////////////////////////////////////////////////////////////////////////

namespace
{
	typedef int FMOD_RESULT;
	const FMOD_RESULT FMOD_OK = 0;
	struct FMOD_VECTOR { float x, y, z; };

	const unsigned kInitFlags = 0x80;            // retail cLowLevelSoundFmod::Init
	const unsigned kEventModeDefault = 0x0;
	const unsigned kEventModeInfoOnly = 0x4;

	// FMOD_EVENT_STATE
	const unsigned kStateLoading = 0x2;
	const unsigned kStatePlaying = 0x8;
	const unsigned kStateChannelsActive = 0x10;

	// FMOD_EVENTPROPERTY indices (built-in, by index only)
	const int kPropMode = 14;           // FMOD_2D 0x8 / FMOD_3D 0x10
	const int kProp3DMinDistance = 17;
	const int kProp3DMaxDistance = 18;
	const int kProp3DPosition = 19;     // FMOD_3D_HEADRELATIVE 0x40000
	const unsigned kMode3D = 0x10;
	const unsigned k3DHeadRelative = 0x40000;

}

struct cFmodApi
{
	void *mpLibEx = NULL, *mpLibEvent = NULL;

	FMOD_RESULT (*EventSystem_Create)(void**);
	FMOD_RESULT (*EventSystem_Init)(void*, int, unsigned, void*, unsigned);
	FMOD_RESULT (*EventSystem_Release)(void*);
	FMOD_RESULT (*EventSystem_SetMediaPath)(void*, const char*);
	FMOD_RESULT (*EventSystem_Load)(void*, const char*, void*, void**);
	FMOD_RESULT (*EventSystem_GetEvent)(void*, const char*, unsigned, void**);
	FMOD_RESULT (*EventSystem_Update)(void*);
	FMOD_RESULT (*EventSystem_Set3DListenerAttributes)(void*, int, const FMOD_VECTOR*, const FMOD_VECTOR*, const FMOD_VECTOR*, const FMOD_VECTOR*);
	FMOD_RESULT (*Event_Start)(void*);
	FMOD_RESULT (*Event_Stop)(void*, int);
	FMOD_RESULT (*Event_GetState)(void*, unsigned*);
	FMOD_RESULT (*Event_Set3DAttributes)(void*, const FMOD_VECTOR*, const FMOD_VECTOR*, const FMOD_VECTOR*);
	FMOD_RESULT (*Event_SetVolume)(void*, float);
	FMOD_RESULT (*Event_SetPaused)(void*, int);
	FMOD_RESULT (*Event_GetPropertyByIndex)(void*, int, void*, int);
	FMOD_RESULT (*Event_GetParameter)(void*, const char*, void**);
	FMOD_RESULT (*EventParameter_SetValue)(void*, float);
	FMOD_RESULT (*EventSystem_GetSystemObject)(void*, void**);
	FMOD_RESULT (*System_SetOutput)(void*, int);
	FMOD_RESULT (*System_GetOutput)(void*, int*);
	FMOD_RESULT (*System_GetNumDrivers)(void*, int*);
	FMOD_RESULT (*System_GetDriverInfo)(void*, int, char*, int, void*);
	FMOD_RESULT (*System_GetDriverCaps)(void*, int, unsigned*, int*, int*);
	FMOD_RESULT (*System_SetDriver)(void*, int);
	FMOD_RESULT (*System_SetSpeakerMode)(void*, int);
	FMOD_RESULT (*System_SetDSPBufferSize)(void*, unsigned, int);

	// The libraries stay loaded until the process exits: unloading FMOD Ex runs its
	// static destructors, which destroy mutexes its released system already freed.
	~cFmodApi() {}

	template<class T> bool Get(T& aFunc, const char *asName)
	{
		aFunc = (T)dlsym(mpLibEvent, asName);
		if(aFunc==NULL) Error("FMOD: missing symbol %s\n", asName);
		return aFunc != NULL;
	}

	bool Load()
	{
		// libfmodex has no SONAME: loading it by file name first lets the
		// event library's dependency resolve to it. The executable's
		// RUNPATH ($ORIGIN/libs) is searched.
		mpLibEx = dlopen("libfmodex64-4.44.62.so", RTLD_NOW | RTLD_GLOBAL);
		if(mpLibEx==NULL){ Log("FMOD: %s\n", dlerror()); return false; }
		mpLibEvent = dlopen("libfmodevent64-4.44.62.so", RTLD_NOW | RTLD_GLOBAL);
		if(mpLibEvent==NULL){ Log("FMOD: %s\n", dlerror()); return false; }

		bool bOk = true;
		bOk &= Get(EventSystem_Create, "FMOD_EventSystem_Create");
		bOk &= Get(EventSystem_Init, "FMOD_EventSystem_Init");
		bOk &= Get(EventSystem_Release, "FMOD_EventSystem_Release");
		bOk &= Get(EventSystem_SetMediaPath, "FMOD_EventSystem_SetMediaPath");
		bOk &= Get(EventSystem_Load, "FMOD_EventSystem_Load");
		bOk &= Get(EventSystem_GetEvent, "FMOD_EventSystem_GetEvent");
		bOk &= Get(EventSystem_Update, "FMOD_EventSystem_Update");
		bOk &= Get(EventSystem_Set3DListenerAttributes, "FMOD_EventSystem_Set3DListenerAttributes");
		bOk &= Get(Event_Start, "FMOD_Event_Start");
		bOk &= Get(Event_Stop, "FMOD_Event_Stop");
		bOk &= Get(Event_GetState, "FMOD_Event_GetState");
		bOk &= Get(Event_Set3DAttributes, "FMOD_Event_Set3DAttributes");
		bOk &= Get(Event_SetVolume, "FMOD_Event_SetVolume");
		bOk &= Get(Event_SetPaused, "FMOD_Event_SetPaused");
		bOk &= Get(Event_GetPropertyByIndex, "FMOD_Event_GetPropertyByIndex");
		bOk &= Get(Event_GetParameter, "FMOD_Event_GetParameter");
		bOk &= Get(EventParameter_SetValue, "FMOD_EventParameter_SetValue");
		bOk &= Get(EventSystem_GetSystemObject, "FMOD_EventSystem_GetSystemObject");
		bOk &= Get(System_SetOutput, "FMOD_System_SetOutput");
		bOk &= Get(System_GetOutput, "FMOD_System_GetOutput");
		bOk &= Get(System_GetNumDrivers, "FMOD_System_GetNumDrivers");
		bOk &= Get(System_GetDriverInfo, "FMOD_System_GetDriverInfo");
		bOk &= Get(System_GetDriverCaps, "FMOD_System_GetDriverCaps");
		bOk &= Get(System_SetDriver, "FMOD_System_SetDriver");
		bOk &= Get(System_SetSpeakerMode, "FMOD_System_SetSpeakerMode");
		bOk &= Get(System_SetDSPBufferSize, "FMOD_System_SetDSPBufferSize");
		return bOk;
	}
};

//////////////////////////////////////////////////////////////////////////
// EVENT
//////////////////////////////////////////////////////////////////////////

class cLuxFmodEvent : public iSoundEvent
{
public:
	cLuxFmodEvent(cLuxFmodEventSystem *apSystem, const tString& asName, void *apEvent, bool abGui)
		: mpSystem(apSystem), msName(asName), mpEvent(apEvent), mbGui(abGui)
	{
		cFmodApi *api = mpSystem->mpApi.get();
		unsigned lMode = 0, lPos = 0;
		float fMin = 0, fMax = 0;
		api->Event_GetPropertyByIndex(mpEvent, kPropMode, &lMode, 0);
		api->Event_GetPropertyByIndex(mpEvent, kProp3DPosition, &lPos, 0);
		api->Event_GetPropertyByIndex(mpEvent, kProp3DMinDistance, &fMin, 0);
		api->Event_GetPropertyByIndex(mpEvent, kProp3DMaxDistance, &fMax, 0);
		mb3D = (lMode & kMode3D) && (lPos & k3DHeadRelative)==0 && mbGui==false;
		mfMinDist = fMin;
		mfMaxDist = fMax;
	}

	void Start()
	{
		if(mb3D) ApplyPosition();
		ApplyVolume();
		FMOD_RESULT r = mpSystem->mpApi->Event_Start(mpEvent);
		if(r != FMOD_OK) Log("FMOD: could not start '%s' (%d)\n", msName.c_str(), r);
		mbStarted = (r == FMOD_OK);
	}
	void Stop(bool abImmediate)
	{
		mpSystem->mpApi->Event_Stop(mpEvent, abImmediate ? 1 : 0);
	}
	bool IsPlaying()
	{
		unsigned lState = 0;
		if(mpSystem->mpApi->Event_GetState(mpEvent, &lState) != FMOD_OK) return false; // stolen / invalid
		return (lState & (kStatePlaying | kStateLoading | kStateChannelsActive)) != 0;
	}
	bool IsOneShot(){ return false; }
	bool Is3D(){ return mb3D; }

	void SetPosition(const cVector3f& avPos)
	{
		mvPos = avPos;
		if(mb3D) ApplyPosition();
	}
	void SetVolume(float afVolume){ mfVolume = afVolume; ApplyVolume(); }
	void SetPaused(bool abX){ mpSystem->mpApi->Event_SetPaused(mpEvent, abX ? 1 : 0); }
	void SetParam(const tString& asName, float afValue)
	{
		void *pParam = NULL;
		if(mpSystem->mpApi->Event_GetParameter(mpEvent, asName.c_str(), &pParam) == FMOD_OK && pParam)
			mpSystem->mpApi->EventParameter_SetValue(pParam, afValue);
	}
	float GetMinDistance(){ return mfMinDist; }
	float GetMaxDistance(){ return mfMaxDist; }
	const tString& GetName(){ return msName; }

	void ApplyVolume()
	{
		mpSystem->mpApi->Event_SetVolume(mpEvent, mfVolume * mpSystem->GetVolumeMul(mbGui));
	}
	void ApplyPosition()
	{
		FMOD_VECTOR pos = { mvPos.x, mvPos.y, mvPos.z };
		FMOD_VECTOR vel = { 0, 0, 0 };
		mpSystem->mpApi->Event_Set3DAttributes(mpEvent, &pos, &vel, NULL);
	}

	cLuxFmodEventSystem *mpSystem;
	tString msName;
	void *mpEvent;
	bool mbGui;
	bool mb3D = false, mbStarted = false;
	float mfVolume = 1, mfMinDist = 0, mfMaxDist = 0;
	cVector3f mvPos = 0;
};

//////////////////////////////////////////////////////////////////////////
// SYSTEM
//////////////////////////////////////////////////////////////////////////

cLuxFmodEventSystem::cLuxFmodEventSystem() : iLuxUpdateable("LuxFmodEventSystem")
{
	if(std::getenv("HPL_NO_FMOD")) return;
	if(LoadLibraries()==false)
	{
		Log("FMOD event runtime not available: SOMA sound events are silent. Put libfmodex64-4.44.62.so and libfmodevent64-4.44.62.so (from the game's lib64/) in libs/.\n");
		mpApi.reset();
		return;
	}
	Interface<iSoundEventSystem>::Register(this);
}

cLuxFmodEventSystem::~cLuxFmodEventSystem()
{
	if(Interface<iSoundEventSystem>::Get() == this) Interface<iSoundEventSystem>::UnRegister(this);
	for(cLuxFmodEvent *e : mvOneShots) delete e;
	mvOneShots.clear();
	if(mpSystem) mpApi->EventSystem_Release(mpSystem);
	mpSystem = NULL;
}

// As retail cLowLevelSoundFmod::Init: pick the output (PulseAudio, else ALSA
// preferring its "sysdefault" device), then match the mixer to the driver:
// its speaker mode, and a larger DSP buffer when the hardware is emulated.
// FMOD's defaults (stereo mixer, small buffers) do not match what the driver
// reports on current Linux sound servers, and the mixer then writes past its
// buffers into the heap.
void cLuxFmodEventSystem::ConfigureOutput(void *apLowSystem)
{
	const int kOutputs[] = { 13 /*PULSEAUDIO*/, 11 /*ALSA*/ };
	int lOutput = 0, lDriver = 0;
	if(const char *sOut = std::getenv("HPL_FMOD_OUTPUT")) lOutput = atoi(sOut);
	else
	{
		for(int lType : kOutputs)
		{
			int lNum = 0;
			if(mpApi->System_SetOutput(apLowSystem, lType) != FMOD_OK) continue;
			if(mpApi->System_GetNumDrivers(apLowSystem, &lNum) != FMOD_OK || lNum <= 0) continue;
			lOutput = lType;
			lDriver = 0;
			for(int i = 0; i < lNum; ++i)
			{
				char sName[256] = {0};
				if(mpApi->System_GetDriverInfo(apLowSystem, i, sName, sizeof(sName), NULL) != FMOD_OK) continue;
				if(strstr(sName, "sysdefault")){ lDriver = i; break; }
			}
			break;
		}
	}
	if(mpApi->System_SetOutput(apLowSystem, lOutput) != FMOD_OK || mpApi->System_SetDriver(apLowSystem, lDriver) != FMOD_OK)
	{
		lOutput = 0; lDriver = 0;
		mpApi->System_SetOutput(apLowSystem, 0);
		mpApi->System_SetDriver(apLowSystem, 0);
	}

	unsigned lCaps = 0;
	int lRate = 0, lSpeakerMode = 2; // FMOD_SPEAKERMODE_STEREO
	if(mpApi->System_GetDriverCaps(apLowSystem, lDriver, &lCaps, &lRate, &lSpeakerMode) == FMOD_OK)
	{
		mpApi->System_SetSpeakerMode(apLowSystem, lSpeakerMode);
		if(lCaps & 0x2) // FMOD_CAPS_HARDWARE_EMULATED
			mpApi->System_SetDSPBufferSize(apLowSystem, 1024, 10);
	}
	Log("FMOD: output %d, driver %d, speaker mode %d, caps 0x%x\n", lOutput, lDriver, lSpeakerMode, lCaps);
}

bool cLuxFmodEventSystem::LoadLibraries()
{
	mpApi = std::make_unique<cFmodApi>();
	if(mpApi->Load()==false) return false;

	FMOD_RESULT r = mpApi->EventSystem_Create(&mpSystem);
	if(r != FMOD_OK || mpSystem==NULL){ Error("FMOD: EventSystem_Create failed (%d)\n", r); mpSystem = NULL; return false; }
	void *pLowSystem = NULL;
	if(mpApi->EventSystem_GetSystemObject(mpSystem, &pLowSystem) == FMOD_OK && pLowSystem)
		ConfigureOutput(pLowSystem);
	r = mpApi->EventSystem_Init(mpSystem, 256, kInitFlags, NULL, 0);
	if(r == FMOD_OK && pLowSystem)
	{
		int lOutput = -1;
		mpApi->System_GetOutput(pLowSystem, &lOutput);
		Log("FMOD: output type %d\n", lOutput);
	}
	if(r != FMOD_OK)
	{
		Error("FMOD: EventSystem_Init failed (%d)\n", r);
		mpApi->EventSystem_Release(mpSystem);
		mpSystem = NULL;
		return false;
	}
	Log("FMOD event system initialized (FMOD Ex 4.44.62)\n");
	return true;
}

//-----------------------------------------------------------------------

bool cLuxFmodEventSystem::LoadProject(const tString& asName)
{
	tString sLow = cString::ToLowerCase(asName);
	auto it = m_mapProjects.find(sLow);
	if(it != m_mapProjects.end()) return it->second;

	bool bOk = false;
	tWString sPath = gpBase->mpEngine->GetResources()->GetFileSearcher()->GetFilePath(asName + ".fev");
	if(sPath != _W(""))
	{
		tString sFile = cString::To8Char(sPath);
		tString sDir = cString::GetFilePath(sFile);
		if(sDir != "" && sDir[sDir.size()-1] != '/') sDir += "/";
		mpApi->EventSystem_SetMediaPath(mpSystem, sDir.c_str());
		void *pProject = NULL;
		FMOD_RESULT r = mpApi->EventSystem_Load(mpSystem, cString::GetFileName(sFile).c_str(), NULL, &pProject);
		bOk = (r == FMOD_OK);
		if(bOk) Log("FMOD: loaded project '%s'\n", sFile.c_str());
		else Error("FMOD: could not load project '%s' (%d)\n", sFile.c_str(), r);
	}
	m_mapProjects[sLow] = bOk;
	return bOk;
}

void *cLuxFmodEventSystem::GetRawEvent(const tString& asName, unsigned alMode)
{
	if(mpSystem==NULL) return NULL;
	size_t lSlash = asName.find('/');
	if(lSlash == tString::npos || lSlash == 0) return NULL;
	if(LoadProject(asName.substr(0, lSlash))==false) return NULL;

	void *pEvent = NULL;
	if(mpApi->EventSystem_GetEvent(mpSystem, asName.c_str(), alMode, &pEvent) != FMOD_OK) return NULL;
	return pEvent;
}

bool cLuxFmodEventSystem::EventExists(const tString& asName)
{
	if(mpSystem==NULL) return false;
	tString sLow = cString::ToLowerCase(asName);
	auto it = m_mapEventExists.find(sLow);
	if(it != m_mapEventExists.end()) return it->second;
	bool bExists = GetRawEvent(asName, kEventModeInfoOnly) != NULL;
	m_mapEventExists[sLow] = bExists;
	return bExists;
}

void cLuxFmodEventSystem::PreloadProject(const tString& asName)
{
	if(mpSystem) LoadProject(asName);
}

//-----------------------------------------------------------------------

iSoundEvent* cLuxFmodEventSystem::CreateEvent(const tString& asName, bool abGui)
{
	void *pRaw = GetRawEvent(asName, kEventModeDefault);
	if(pRaw==NULL) return NULL;
	cLuxFmodEvent *pEvent = new cLuxFmodEvent(this, asName, pRaw, abGui);
	mvEvents.push_back(pEvent);
	return pEvent;
}

void cLuxFmodEventSystem::DestroyEvent(iSoundEvent* apEvent, bool abKeepPlaying)
{
	cLuxFmodEvent *pEvent = static_cast<cLuxFmodEvent*>(apEvent);
	if(pEvent==NULL) return;
	if(!abKeepPlaying && mpSystem) pEvent->Stop(true);
	mvEvents.erase(std::remove(mvEvents.begin(), mvEvents.end(), pEvent), mvEvents.end());
	delete pEvent;
}

bool cLuxFmodEventSystem::PlayOneShot(const tString& asName, float afVolume, bool abGui, const cVector3f& avPos)
{
	cLuxFmodEvent *pEvent = static_cast<cLuxFmodEvent*>(CreateEvent(asName, abGui));
	if(pEvent==NULL) return false;
	pEvent->mvPos = avPos;
	pEvent->mfVolume = afVolume;
	pEvent->Start();
	mvOneShots.push_back(pEvent);
	return true;
}

void cLuxFmodEventSystem::StopAll()
{
	for(cLuxFmodEvent *e : mvEvents) e->Stop(true);
}

//-----------------------------------------------------------------------

float cLuxFmodEventSystem::GetVolumeMul(bool abGui)
{
	cSound *pSound = gpBase->mpEngine->GetSound();
	float fMaster = pSound->GetLowLevel()->GetVolume();
	cSoundHandler *pHandler = pSound->GetSoundHandler();
	return fMaster * pHandler->GetGlobalVolume(abGui ? eSoundEntryType_Gui : eSoundEntryType_World);
}

void cLuxFmodEventSystem::UpdateSystem()
{
	if(mpSystem==NULL) return;

	// Listener, as retail SetListenerAttributes: forward and up negated.
	iLowLevelSound *pLowLevel = gpBase->mpEngine->GetSound()->GetLowLevel();
	const cVector3f& vPos = pLowLevel->GetListenerPosition();
	const cVector3f& vVel = pLowLevel->GetListenerVelocity();
	const cVector3f& vFwd = pLowLevel->GetListenerForward();
	const cVector3f& vUp = pLowLevel->GetListenerUp();
	FMOD_VECTOR pos = { vPos.x, vPos.y, vPos.z };
	FMOD_VECTOR vel = { vVel.x, vVel.y, vVel.z };
	FMOD_VECTOR fwd = { -vFwd.x, -vFwd.y, -vFwd.z };
	FMOD_VECTOR up = { -vUp.x, -vUp.y, -vUp.z };
	mpApi->EventSystem_Set3DListenerAttributes(mpSystem, 0, &pos, &vel, &fwd, &up);

	// World events pause with the game (menus run in other containers).
	bool bPause = gpBase->mbGamePaused || gpBase->mpEngine->GetUpdater()->GetCurrentContainerName() != "Default";
	if(bPause != mbPaused)
	{
		mbPaused = bPause;
		for(cLuxFmodEvent *e : mvEvents) if(e->mbGui==false) e->SetPaused(bPause);
	}

	// Global (script faded) volumes.
	for(cLuxFmodEvent *e : mvEvents) e->ApplyVolume();

	// Finished one shots.
	for(size_t i=0; i<mvOneShots.size();)
	{
		cLuxFmodEvent *e = mvOneShots[i];
		if(e->IsPlaying()){ ++i; continue; }
		mvOneShots[i] = mvOneShots.back();
		mvOneShots.pop_back();
		DestroyEvent(e, true);
	}

	mpApi->EventSystem_Update(mpSystem);
}

void cLuxFmodEventSystem::Update(float afTimeStep) { UpdateSystem(); }

void cLuxFmodEventSystem::OnMapLeave(cLuxMap *apMap)
{
	// Map sound entities destroy their events; stop leftover one shots.
	for(cLuxFmodEvent *e : mvOneShots) if(e->mbGui==false) e->Stop(true);
}
