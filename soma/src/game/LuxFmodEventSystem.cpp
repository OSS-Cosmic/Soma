#include "LuxFmodEventSystem.h"
#include "system/Trace.h"

#include <dlfcn.h>
#include <cstring>
#include <algorithm>
#include <filesystem>

#include "sound/LowLevelSound.h"
#include "sound/Sound.h"
#include "sound/SoundHandler.h"
#include "resources/FileSearcher.h"
#include "engine/Interface.h"

#if defined(__APPLE__)
#include "../fmodhost/FmodHostProtocol.h"
#include <fcntl.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <mutex>
#include <poll.h>
#include <set>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
extern char **environ;
#endif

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
	const FMOD_RESULT kErrInvalidHandle = 36;    // FMOD_ERR_INVALID_HANDLE (instance stolen)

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

#if defined(__APPLE__)
//////////////////////////////////////////////////////////////////////////
// macOS: FMOD runs in SomaFmodHost
//////////////////////////////////////////////////////////////////////////

// The Mac game's FMOD Ex libraries are x86_64 only and this process is arm64,
// so they run in an x86_64 helper (Rosetta) and every FMOD call is forwarded
// over a socket (FmodHostProtocol.h). Calls whose result the game ignores are
// queued and sent in batches, at the latest with the next call that needs an
// answer or the frame's EventSystem_Update.
namespace
{
	using namespace fmodhost;

	class cFmodHostLink
	{
	public:
		uint32_t mlMask = 0;

		bool Start(tString& asError)
		{
			char sExe[PATH_MAX]; uint32_t lSize = sizeof(sExe);
			char sReal[PATH_MAX];
			if(_NSGetExecutablePath(sExe, &lSize) != 0 || realpath(sExe, sReal) == NULL){ asError = "cannot locate the executable"; return false; }
			// Not cString::GetFilePath: it returns a path without a '.' unchanged, and
			// the executable has no extension.
			const tString sDir = std::filesystem::path(sReal).parent_path().string();
			const tString sHost = sDir + "/SomaFmodHost";
			const tString sLibs = sDir + "/libs";
			if(access(sHost.c_str(), X_OK) != 0){ asError = "'" + sHost + "' not found (it is built with the game)"; return false; }
			struct stat st;
			if(stat((sLibs + "/libfmodevent.dylib").c_str(), &st) != 0 || stat((sLibs + "/libfmodex.dylib").c_str(), &st) != 0)
			{
				asError = "libfmodex.dylib / libfmodevent.dylib not in '" + sLibs + "' (deploy.sh copies them from the game's Soma.app)";
				return false;
			}

			int sv[2];
			if(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0){ asError = "socketpair failed"; return false; }
			const int lOn = 1;
			setsockopt(sv[0], SOL_SOCKET, SO_NOSIGPIPE, &lOn, sizeof(lOn));
			setsockopt(sv[1], SOL_SOCKET, SO_NOSIGPIPE, &lOn, sizeof(lOn));
			fcntl(sv[0], F_SETFD, FD_CLOEXEC);

			// Only stdio and the socket (as fd 3) reach the host.
			posix_spawn_file_actions_t actions;
			posix_spawnattr_t attr;
			posix_spawn_file_actions_init(&actions);
			posix_spawnattr_init(&attr);
			posix_spawnattr_setflags(&attr, POSIX_SPAWN_CLOEXEC_DEFAULT);
			for(int fd = 0; fd < 3; ++fd) posix_spawn_file_actions_adddup2(&actions, fd, fd);
			posix_spawn_file_actions_adddup2(&actions, sv[1], 3);
			char *vArgs[] = { const_cast<char*>(sHost.c_str()), const_cast<char*>(sLibs.c_str()), NULL };
			pid_t pid = 0;
			const int lErr = posix_spawn(&pid, sHost.c_str(), &actions, &attr, vArgs, environ);
			posix_spawn_file_actions_destroy(&actions);
			posix_spawnattr_destroy(&attr);
			close(sv[1]);
			if(lErr != 0)
			{
				close(sv[0]);
				asError = lErr == EBADARCH ? tString("SomaFmodHost is x86_64 and needs Rosetta 2 (softwareupdate --install-rosetta)")
										   : "could not start '" + sHost + "': " + strerror(lErr);
				return false;
			}
			mFd = sv[0];

			std::vector<uint8_t> vOut;
			if(Call(kOp_Hello, Writer(), &vOut) != 0){ asError = "SomaFmodHost did not answer"; return false; }
			Reader r(vOut.data(), vOut.size());
			const uint32_t lVersion = r.Get<uint32_t>();
			mlMask = r.Get<uint32_t>();
			std::string sHostError;
			r.Str(sHostError);
			if(lVersion != kProtocolVersion){ asError = "SomaFmodHost speaks another protocol version (rebuild it)"; return false; }
			if((mlMask & kHello_Core) == 0){ asError = "SomaFmodHost could not load FMOD: " + sHostError; return false; }
			HPL_Info("Game", "FMOD: running in SomaFmodHost (pid %d)", (int)pid);
			return true;
		}

		// A call whose result (and outputs) the game reads.
		int32_t Call(uint32_t alOp, const Writer& aArgs, std::vector<uint8_t> *apOut)
		{
			std::lock_guard<std::mutex> lock(mMutex);
			if(mFd < 0) return kErrHostGone;
			if(ReceiveStates(true) == false) return kErrHostGone; // replies come in order
			Queue(alOp, kFlagSync, aArgs);
			if(FlushLocked() == false) return kErrHostGone;
			ReplyHeader reply;
			if(ReadAll(&reply, sizeof(reply)) == false) return kErrHostGone;
			std::vector<uint8_t> vDiscard;
			std::vector<uint8_t>& vOut = apOut ? *apOut : vDiscard;
			vOut.resize(reply.size);
			if(reply.size && ReadAll(vOut.data(), reply.size) == false) return kErrHostGone;
			return reply.result;
		}

		// A call whose result the game ignores: queued, answered with FMOD_OK.
		int32_t Post(uint32_t alOp, const Writer& aArgs)
		{
			std::lock_guard<std::mutex> lock(mMutex);
			if(mFd < 0) return kErrHostGone;
			Queue(alOp, 0, aArgs);
			if(mvQueue.size() > 64 * 1024) FlushLocked();
			return FMOD_OK;
		}

		void Flush()
		{
			std::lock_guard<std::mutex> lock(mMutex);
			if(mFd >= 0) FlushLocked();
		}

		// Asks for the state of many events at once without waiting for the answer,
		// which a later CachedState picks up. Skipped while an answer is still due.
		void RequestStates(const std::vector<void*>& avEvents)
		{
			std::lock_guard<std::mutex> lock(mMutex);
			if(mFd < 0 || ReceiveStates(false) == false || mvAsked.empty() == false || avEvents.empty()) return;
			mvAsked.assign(avEvents.begin(), avEvents.begin() + std::min<size_t>(avEvents.size(), kMaxGetStates));
			Writer w;
			w.Put<uint32_t>((uint32_t)mvAsked.size());
			for(void *e : mvAsked) w.Put(reinterpret_cast<uint64_t>(e));
			++mlRequest;
			Queue(kOp_Event_GetStates, kFlagSync, w);
			FlushLocked();
		}
		// Number of the last RequestStates: states asked for up to it are older than now.
		uint64_t StateRequest()
		{
			std::lock_guard<std::mutex> lock(mMutex);
			return mlRequest;
		}
		// The last answer for apEvent, if it was asked for after request alAfter.
		bool CachedState(void *apEvent, uint64_t alAfter, int32_t *apResult, uint32_t *apState)
		{
			std::lock_guard<std::mutex> lock(mMutex);
			if(mFd < 0 || ReceiveStates(false) == false || mlAnswered <= alAfter) return false;
			auto it = m_mapStates.find(apEvent);
			if(it == m_mapStates.end()) return false;
			*apResult = it->second.first;
			*apState = it->second.second;
			return true;
		}

	private:
		std::vector<void*> mvAsked; // events of the request whose answer is still due
		uint64_t mlRequest = 0, mlAnswered = 0;
		std::unordered_map<void*, std::pair<int32_t, uint32_t>> m_mapStates; // of request mlAnswered

		// Reads the answer to RequestStates if one is due (and, unless abWait, has
		// arrived). Returns false when the host is gone.
		bool ReceiveStates(bool abWait)
		{
			if(mvAsked.empty()) return true;
			if(abWait == false)
			{
				pollfd p = { mFd, POLLIN, 0 };
				if(poll(&p, 1, 0) <= 0) return true;
			}
			ReplyHeader reply;
			if(ReadAll(&reply, sizeof(reply)) == false) return false;
			std::vector<uint8_t> vData(reply.size);
			if(reply.size && ReadAll(vData.data(), reply.size) == false) return false;
			Reader r(vData.data(), vData.size());
			m_mapStates.clear();
			for(void *e : mvAsked)
			{
				const int32_t lResult = r.Get<int32_t>();
				const uint32_t lState = r.Get<uint32_t>();
				if(r.Ok()) m_mapStates[e] = { lResult, lState };
			}
			mvAsked.clear();
			mlAnswered = mlRequest;
			return true;
		}

		int mFd = -1;
		std::mutex mMutex;
		std::vector<uint8_t> mvQueue;

		void Queue(uint32_t alOp, uint32_t alFlags, const Writer& aArgs)
		{
			RequestHeader header = { alOp, alFlags, (uint32_t)aArgs.mvData.size() };
			const uint8_t *p = reinterpret_cast<const uint8_t*>(&header);
			mvQueue.insert(mvQueue.end(), p, p + sizeof(header));
			mvQueue.insert(mvQueue.end(), aArgs.mvData.begin(), aArgs.mvData.end());
		}
		bool FlushLocked()
		{
			size_t lDone = 0;
			while(lDone < mvQueue.size())
			{
				ssize_t n = write(mFd, mvQueue.data() + lDone, mvQueue.size() - lDone);
				if(n < 0 && errno == EINTR) continue;
				if(n <= 0){ Lost(); return false; }
				lDone += (size_t)n;
			}
			mvQueue.clear();
			return true;
		}
		bool ReadAll(void *apData, size_t alSize)
		{
			uint8_t *p = static_cast<uint8_t*>(apData);
			while(alSize > 0)
			{
				ssize_t n = read(mFd, p, alSize);
				if(n < 0 && errno == EINTR) continue;
				if(n <= 0){ Lost(); return false; }
				p += n;
				alSize -= (size_t)n;
			}
			return true;
		}
		void Lost()
		{
			HPL_Error("Game", false, "FMOD: lost SomaFmodHost; sound events are silent from now on");
			close(mFd);
			mFd = -1;
			mvQueue.clear();
			mvAsked.clear();
		}
	};

	cFmodHostLink gHost;
	std::mutex gNameMutex;
	std::set<std::string> gParamNames; // stable storage for EventParameter_GetInfo names

	void *H(uint64_t alHandle){ return reinterpret_cast<void*>(alHandle); }
	uint64_t U(void *apHandle){ return reinterpret_cast<uint64_t>(apHandle); }

	// A sync call that returns one handle.
	FMOD_RESULT CallHandle(uint32_t alOp, const Writer& w, void **apOut)
	{
		std::vector<uint8_t> o;
		FMOD_RESULT r = gHost.Call(alOp, w, &o);
		Reader rd(o.data(), o.size());
		uint64_t l = rd.Get<uint64_t>();
		if(apOut) *apOut = rd.Ok() ? H(l) : NULL;
		return r;
	}
	Writer Args(void *apHandle){ Writer w; w.Put(U(apHandle)); return w; }

	FMOD_RESULT P_EventSystem_Create(void **apOut){ return CallHandle(kOp_EventSystem_Create, Writer(), apOut); }
	FMOD_RESULT P_EventSystem_Init(void *s, int lMax, unsigned lFlags, void *, unsigned lEvFlags)
	{
		Writer w = Args(s); w.Put<int32_t>(lMax); w.Put<uint32_t>(lFlags); w.Put<uint32_t>(lEvFlags);
		return gHost.Call(kOp_EventSystem_Init, w, NULL);
	}
	FMOD_RESULT P_EventSystem_Release(void *s){ return gHost.Call(kOp_EventSystem_Release, Args(s), NULL); }
	FMOD_RESULT P_EventSystem_SetMediaPath(void *s, const char *p){ Writer w = Args(s); w.Str(p); return gHost.Call(kOp_EventSystem_SetMediaPath, w, NULL); }
	FMOD_RESULT P_EventSystem_Load(void *s, const char *p, void *, void **apOut){ Writer w = Args(s); w.Str(p); return CallHandle(kOp_EventSystem_Load, w, apOut); }
	FMOD_RESULT P_EventSystem_GetEvent(void *s, const char *p, unsigned lMode, void **apOut)
	{
		Writer w = Args(s); w.Str(p); w.Put<uint32_t>(lMode);
		return CallHandle(kOp_EventSystem_GetEvent, w, apOut);
	}
	FMOD_RESULT P_EventSystem_Update(void *s)
	{
		gHost.Post(kOp_EventSystem_Update, Args(s));
		gHost.Flush(); // end of the frame's FMOD work
		return FMOD_OK;
	}
	FMOD_RESULT P_EventSystem_Set3DListenerAttributes(void *s, int l, const FMOD_VECTOR *a, const FMOD_VECTOR *b, const FMOD_VECTOR *c, const FMOD_VECTOR *d)
	{
		Writer w = Args(s); w.Put<int32_t>(l); w.OptVec(a); w.OptVec(b); w.OptVec(c); w.OptVec(d);
		return gHost.Post(kOp_EventSystem_Set3DListenerAttributes, w);
	}
	FMOD_RESULT P_EventSystem_GetSystemObject(void *s, void **apOut){ return CallHandle(kOp_EventSystem_GetSystemObject, Args(s), apOut); }
	FMOD_RESULT P_Event_Start(void *e){ return gHost.Call(kOp_Event_Start, Args(e), NULL); }
	FMOD_RESULT P_Event_Stop(void *e, int b){ Writer w = Args(e); w.Put<int32_t>(b); return gHost.Post(kOp_Event_Stop, w); }
	FMOD_RESULT P_Event_GetState(void *e, unsigned *apOut)
	{
		std::vector<uint8_t> o;
		FMOD_RESULT r = gHost.Call(kOp_Event_GetState, Args(e), &o);
		Reader rd(o.data(), o.size());
		if(apOut) *apOut = rd.Get<uint32_t>();
		return r;
	}
	FMOD_RESULT P_Event_Set3DAttributes(void *e, const FMOD_VECTOR *a, const FMOD_VECTOR *b, const FMOD_VECTOR *c)
	{
		Writer w = Args(e); w.OptVec(a); w.OptVec(b); w.OptVec(c);
		return gHost.Post(kOp_Event_Set3DAttributes, w);
	}
	FMOD_RESULT P_Event_SetVolume(void *e, float f){ Writer w = Args(e); w.Put(f); return gHost.Post(kOp_Event_SetVolume, w); }
	FMOD_RESULT P_Event_SetPaused(void *e, int b){ Writer w = Args(e); w.Put<int32_t>(b); return gHost.Post(kOp_Event_SetPaused, w); }
	FMOD_RESULT P_Event_GetPropertyByIndex(void *e, int lIdx, void *apValue, int lThis)
	{
		Writer w = Args(e); w.Put<int32_t>(lIdx); w.Put<int32_t>(lThis);
		std::vector<uint8_t> o;
		FMOD_RESULT r = gHost.Call(kOp_Event_GetPropertyByIndex, w, &o);
		if(apValue && o.size() >= 4) memcpy(apValue, o.data(), 4); // 4-byte properties only (see the host)
		return r;
	}
	FMOD_RESULT P_Event_GetParameter(void *e, const char *p, void **apOut){ Writer w = Args(e); w.Str(p); return CallHandle(kOp_Event_GetParameter, w, apOut); }
	FMOD_RESULT P_EventParameter_SetValue(void *p, float f){ Writer w = Args(p); w.Put(f); return gHost.Post(kOp_EventParameter_SetValue, w); }
	FMOD_RESULT P_Event_GetParameterByIndex(void *e, int lIdx, void **apOut){ Writer w = Args(e); w.Put<int32_t>(lIdx); return CallHandle(kOp_Event_GetParameterByIndex, w, apOut); }
	FMOD_RESULT P_EventParameter_GetInfo(void *p, int *apIndex, char **apName)
	{
		std::vector<uint8_t> o;
		FMOD_RESULT r = gHost.Call(kOp_EventParameter_GetInfo, Args(p), &o);
		Reader rd(o.data(), o.size());
		int32_t lIndex = rd.Get<int32_t>();
		std::string sName;
		const bool bName = rd.Str(sName);
		if(apIndex) *apIndex = lIndex;
		if(apName)
		{
			std::lock_guard<std::mutex> lock(gNameMutex);
			*apName = bName ? const_cast<char*>(gParamNames.insert(sName).first->c_str()) : NULL;
		}
		return r;
	}
	FMOD_RESULT P_System_CreateDSPByType(void *s, int t, void **apOut){ Writer w = Args(s); w.Put<int32_t>(t); return CallHandle(kOp_System_CreateDSPByType, w, apOut); }
	FMOD_RESULT P_System_AddDSP(void *s, void *d, void **apOut){ Writer w = Args(s); w.Put(U(d)); return CallHandle(kOp_System_AddDSP, w, apOut); }
	FMOD_RESULT P_DSP_SetParameter(void *d, int i, float f){ Writer w = Args(d); w.Put<int32_t>(i); w.Put(f); return gHost.Call(kOp_DSP_SetParameter, w, NULL); }
	FMOD_RESULT P_DSP_Remove(void *d){ return gHost.Call(kOp_DSP_Remove, Args(d), NULL); }
	FMOD_RESULT P_DSP_Release(void *d){ return gHost.Call(kOp_DSP_Release, Args(d), NULL); }
	FMOD_RESULT P_System_GetMasterChannelGroup(void *s, void **apOut){ return CallHandle(kOp_System_GetMasterChannelGroup, Args(s), apOut); }
	FMOD_RESULT P_ChannelGroup_SetPitch(void *g, float f){ Writer w = Args(g); w.Put(f); return gHost.Post(kOp_ChannelGroup_SetPitch, w); }
	FMOD_RESULT P_ChannelGroup_GetPitch(void *g, float *apOut)
	{
		std::vector<uint8_t> o;
		FMOD_RESULT r = gHost.Call(kOp_ChannelGroup_GetPitch, Args(g), &o);
		Reader rd(o.data(), o.size());
		if(apOut) *apOut = rd.Get<float>();
		return r;
	}
	FMOD_RESULT P_System_SetOutput(void *s, int t){ Writer w = Args(s); w.Put<int32_t>(t); return gHost.Call(kOp_System_SetOutput, w, NULL); }
	FMOD_RESULT GetInt(uint32_t alOp, void *s, int *apOut)
	{
		std::vector<uint8_t> o;
		FMOD_RESULT r = gHost.Call(alOp, Args(s), &o);
		Reader rd(o.data(), o.size());
		if(apOut) *apOut = rd.Get<int32_t>();
		return r;
	}
	FMOD_RESULT P_System_GetOutput(void *s, int *apOut){ return GetInt(kOp_System_GetOutput, s, apOut); }
	FMOD_RESULT P_System_GetNumDrivers(void *s, int *apOut){ return GetInt(kOp_System_GetNumDrivers, s, apOut); }
	FMOD_RESULT P_System_GetDriverInfo(void *s, int lId, char *apName, int alLen, void *)
	{
		Writer w = Args(s); w.Put<int32_t>(lId);
		std::vector<uint8_t> o;
		FMOD_RESULT r = gHost.Call(kOp_System_GetDriverInfo, w, &o);
		Reader rd(o.data(), o.size());
		std::string sName;
		rd.Str(sName);
		if(apName && alLen > 0){ strncpy(apName, sName.c_str(), alLen - 1); apName[alLen - 1] = 0; }
		return r;
	}
	FMOD_RESULT P_System_GetDriverCaps(void *s, int lId, unsigned *apCaps, int *apRate, int *apSpeakerMode)
	{
		Writer w = Args(s); w.Put<int32_t>(lId);
		std::vector<uint8_t> o;
		FMOD_RESULT r = gHost.Call(kOp_System_GetDriverCaps, w, &o);
		Reader rd(o.data(), o.size());
		const uint32_t lCaps = rd.Get<uint32_t>(); const int32_t lRate = rd.Get<int32_t>(), lMode = rd.Get<int32_t>();
		if(apCaps) *apCaps = lCaps;
		if(apRate) *apRate = lRate;
		if(apSpeakerMode) *apSpeakerMode = lMode;
		return r;
	}
	FMOD_RESULT P_System_SetDriver(void *s, int d){ Writer w = Args(s); w.Put<int32_t>(d); return gHost.Call(kOp_System_SetDriver, w, NULL); }
	FMOD_RESULT P_System_SetSpeakerMode(void *s, int m){ Writer w = Args(s); w.Put<int32_t>(m); return gHost.Call(kOp_System_SetSpeakerMode, w, NULL); }
	FMOD_RESULT P_System_SetDSPBufferSize(void *s, unsigned l, int n){ Writer w = Args(s); w.Put<uint32_t>(l); w.Put<int32_t>(n); return gHost.Call(kOp_System_SetDSPBufferSize, w, NULL); }
}
#endif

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
	FMOD_RESULT (*Event_GetParameterByIndex)(void*, int, void**);
	FMOD_RESULT (*EventParameter_GetInfo)(void*, int*, char**);
	FMOD_RESULT (*EventSystem_GetSystemObject)(void*, void**);
	FMOD_RESULT (*System_CreateDSPByType)(void*, int, void**);
    FMOD_RESULT (*System_AddDSP)(void*, void*, void**);
    FMOD_RESULT (*DSP_SetParameter)(void*, int, float);
    FMOD_RESULT (*DSP_Remove)(void*);
    FMOD_RESULT (*DSP_Release)(void*);
    FMOD_RESULT (*System_GetMasterChannelGroup)(void*, void**);
    FMOD_RESULT (*ChannelGroup_SetPitch)(void*, float);
    FMOD_RESULT (*ChannelGroup_GetPitch)(void*, float*);
    bool hasFilter = false, hasPitch = false;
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
		if(aFunc==NULL) HPL_Error("Game", false, "FMOD: missing symbol %s", asName);
		return aFunc != NULL;
	}

	bool Load()
	{
#if defined(__APPLE__)
		tString sError;
		if(gHost.Start(sError) == false){ HPL_Info("Game", "FMOD: %s", sError.c_str()); return false; }
		EventSystem_Create = P_EventSystem_Create;
		EventSystem_Init = P_EventSystem_Init;
		EventSystem_Release = P_EventSystem_Release;
		EventSystem_SetMediaPath = P_EventSystem_SetMediaPath;
		EventSystem_Load = P_EventSystem_Load;
		EventSystem_GetEvent = P_EventSystem_GetEvent;
		EventSystem_Update = P_EventSystem_Update;
		EventSystem_Set3DListenerAttributes = P_EventSystem_Set3DListenerAttributes;
		Event_Start = P_Event_Start;
		Event_Stop = P_Event_Stop;
		Event_GetState = P_Event_GetState;
		Event_Set3DAttributes = P_Event_Set3DAttributes;
		Event_SetVolume = P_Event_SetVolume;
		Event_SetPaused = P_Event_SetPaused;
		Event_GetPropertyByIndex = P_Event_GetPropertyByIndex;
		Event_GetParameter = P_Event_GetParameter;
		EventParameter_SetValue = P_EventParameter_SetValue;
		Event_GetParameterByIndex = P_Event_GetParameterByIndex;
		EventParameter_GetInfo = P_EventParameter_GetInfo;
		EventSystem_GetSystemObject = P_EventSystem_GetSystemObject;
		System_CreateDSPByType = P_System_CreateDSPByType;
		System_AddDSP = P_System_AddDSP;
		DSP_SetParameter = P_DSP_SetParameter;
		DSP_Remove = P_DSP_Remove;
		DSP_Release = P_DSP_Release;
		System_GetMasterChannelGroup = P_System_GetMasterChannelGroup;
		ChannelGroup_SetPitch = P_ChannelGroup_SetPitch;
		ChannelGroup_GetPitch = P_ChannelGroup_GetPitch;
		System_SetOutput = P_System_SetOutput;
		System_GetOutput = P_System_GetOutput;
		System_GetNumDrivers = P_System_GetNumDrivers;
		System_GetDriverInfo = P_System_GetDriverInfo;
		System_GetDriverCaps = P_System_GetDriverCaps;
		System_SetDriver = P_System_SetDriver;
		System_SetSpeakerMode = P_System_SetSpeakerMode;
		System_SetDSPBufferSize = P_System_SetDSPBufferSize;
		hasFilter = (gHost.mlMask & fmodhost::kHello_Filter) != 0;
		hasPitch = (gHost.mlMask & fmodhost::kHello_Pitch) != 0;
		return true;
#else
		// libfmodex has no SONAME: loading it by file name first lets the
		// event library's dependency resolve to it. The executable's
		// RUNPATH ($ORIGIN/libs) is searched.
		mpLibEx = dlopen("libfmodex64-4.44.62.so", RTLD_NOW | RTLD_GLOBAL);
		if(mpLibEx==NULL){ HPL_Info("Game", "FMOD: %s", dlerror()); return false; }
		mpLibEvent = dlopen("libfmodevent64-4.44.62.so", RTLD_NOW | RTLD_GLOBAL);
		if(mpLibEvent==NULL){ HPL_Info("Game", "FMOD: %s", dlerror()); return false; }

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
		bOk &= Get(Event_GetParameterByIndex, "FMOD_Event_GetParameterByIndex");
		bOk &= Get(EventParameter_GetInfo, "FMOD_EventParameter_GetInfo");
		bOk &= Get(EventSystem_GetSystemObject, "FMOD_EventSystem_GetSystemObject");
		bOk &= Get(System_SetOutput, "FMOD_System_SetOutput");
		bOk &= Get(System_GetOutput, "FMOD_System_GetOutput");
		bOk &= Get(System_GetNumDrivers, "FMOD_System_GetNumDrivers");
		bOk &= Get(System_GetDriverInfo, "FMOD_System_GetDriverInfo");
		bOk &= Get(System_GetDriverCaps, "FMOD_System_GetDriverCaps");
		bOk &= Get(System_SetDriver, "FMOD_System_SetDriver");
		bOk &= Get(System_SetSpeakerMode, "FMOD_System_SetSpeakerMode");
		bOk &= Get(System_SetDSPBufferSize, "FMOD_System_SetDSPBufferSize");
		// Optional mixer functions must not prevent event playback.
        hasFilter = Get(System_CreateDSPByType, "FMOD_System_CreateDSPByType") &&
            Get(System_AddDSP, "FMOD_System_AddDSP") &&
            Get(DSP_SetParameter, "FMOD_DSP_SetParameter") &&
            Get(DSP_Remove, "FMOD_DSP_Remove") && Get(DSP_Release, "FMOD_DSP_Release");
        hasPitch = Get(System_GetMasterChannelGroup, "FMOD_System_GetMasterChannelGroup") &&
            Get(ChannelGroup_GetPitch, "FMOD_ChannelGroup_GetPitch") &&
            Get(ChannelGroup_SetPitch, "FMOD_ChannelGroup_SetPitch");
        return bOk;
#endif
	}
};

//////////////////////////////////////////////////////////////////////////
// EVENT
//////////////////////////////////////////////////////////////////////////

class cLuxFmodEvent : public iSoundEvent
{
public:
	// apInfo is an info-only handle: properties are read from it, while the
	// playable instance is taken from the event's pool when the event starts.
	// Taking instances at creation lets entities that share an event steal
	// each other's instance before any of them plays.
	cLuxFmodEvent(cLuxFmodEventSystem *apSystem, const tString& asName, void *apInfo, bool abGui)
		: mpSystem(apSystem), msName(asName), mbGui(abGui)
	{
		cFmodApi *api = mpSystem->mpApi.get();
		unsigned lMode = 0, lPos = 0;
		float fMin = 0, fMax = 0;
		api->Event_GetPropertyByIndex(apInfo, kPropMode, &lMode, 0);
		api->Event_GetPropertyByIndex(apInfo, kProp3DPosition, &lPos, 0);
		api->Event_GetPropertyByIndex(apInfo, kProp3DMinDistance, &fMin, 0);
		api->Event_GetPropertyByIndex(apInfo, kProp3DMaxDistance, &fMax, 0);
		mb3D = (lMode & kMode3D) && (lPos & k3DHeadRelative)==0 && mbGui==false;
		mfMinDist = fMin;
		mfMaxDist = fMax;
		for(int i = 0; i < 32; ++i)
		{
			void *pParam = NULL;
			char *pName = NULL;
			if(api->Event_GetParameterByIndex(apInfo, i, &pParam) != FMOD_OK || pParam==NULL) break;
			if(api->EventParameter_GetInfo(pParam, NULL, &pName) != FMOD_OK || pName==NULL) break;
			mvParamNames.push_back(pName);
		}
	}

	void Start()
	{
		StateChanged();
		FMOD_RESULT r = kErrInvalidHandle;
		// Restart the current instance if it is still ours, else take a new one
		// (once more if that one is stolen before it starts).
		for(int i = 0; i < 2 && r == kErrInvalidHandle; ++i)
		{
			if(mpEvent==NULL || HandleValid()==false)
			{
				mpEvent = mpSystem->GetRawEvent(msName, kEventModeDefault);
				if(mpEvent==NULL)
				{
					// No instance (GetRawEvent logged why, e.g. max playbacks reached).
					mbStarted = false;
					return;
				}
				ApplyInstanceState();
			}
			if(mb3D) ApplyPosition();
			ApplyVolume();
			r = mpSystem->mpApi->Event_Start(mpEvent);
			if(r == kErrInvalidHandle) mpEvent = NULL;
		}
		if(r != FMOD_OK) HPL_Info("Game", "FMOD: could not start '%s' (%d)", msName.c_str(), r);
		mbStarted = (r == FMOD_OK);
	}
	void Stop(bool abImmediate)
	{
		// A fade out would only be heard once the game resumes.
		if(mPause.Has(eSoundPauseReason_Game)) abImmediate = true;
		StateChanged();
		if(mpEvent) mpSystem->mpApi->Event_Stop(mpEvent, abImmediate ? 1 : 0);
	}
	bool IsPlaying()
	{
		if(mpEvent==NULL) return false;
		unsigned lState = 0;
		FMOD_RESULT r = FMOD_OK;
#if defined(__APPLE__)
		// Asking the host waits for it, so use the state it sent for the last update
		// unless the event was started or stopped since.
		if(gHost.CachedState(mpEvent, mlStateChanged, &r, &lState) == false)
#endif
			r = mpSystem->mpApi->Event_GetState(mpEvent, &lState);
		if(r != FMOD_OK) return false; // stolen / invalid
		return (lState & (kStatePlaying | kStateLoading | kStateChannelsActive)) != 0;
	}
	bool IsOneShot(){ return false; }
	bool Is3D(){ return mb3D; }

	void SetPosition(const cVector3f& avPos)
	{
		mvPos = avPos;
		if(mb3D && mpEvent) ApplyPosition();
	}
	void SetVolume(float afVolume){ mfVolume = afVolume; ApplyVolume(); }
	void SetGlobalVolumeUsed(bool abX){ mbGlobalVolume = abX; }
	void SetPaused(bool abX){ SetPauseReason(eSoundPauseReason_Script, abX); }
	void SetPauseReason(eSoundPauseReason aReason, bool abX)
	{
		mPause.Set(aReason, abX);
		if(mpEvent) mpSystem->mpApi->Event_SetPaused(mpEvent, mPause.IsPaused() ? 1 : 0);
	}
	void SetParam(const tString& asName, float afValue)
	{
		m_mapParams[asName] = afValue;
		if(mpEvent) ApplyParam(asName, afValue);
	}
	tString GetParamName(int alIdx)
	{
		return alIdx >= 0 && alIdx < (int)mvParamNames.size() ? mvParamNames[alIdx] : tString();
	}
	float GetMinDistance(){ return mfMinDist; }
	float GetMaxDistance(){ return mfMaxDist; }
	const tString& GetName(){ return msName; }

	// Started or stopped: states asked for before now no longer hold.
	void StateChanged()
	{
#if defined(__APPLE__)
		mlStateChanged = gHost.StateRequest();
#endif
	}
	bool HandleValid()
	{
		unsigned lState = 0;
		return mpSystem->mpApi->Event_GetState(mpEvent, &lState) == FMOD_OK;
	}
	void ApplyInstanceState()
	{
		for(auto& it : m_mapParams) ApplyParam(it.first, it.second);
		if(mPause.IsPaused()) mpSystem->mpApi->Event_SetPaused(mpEvent, 1);
	}
	void ApplyParam(const tString& asName, float afValue)
	{
		void *pParam = NULL;
		if(mpSystem->mpApi->Event_GetParameter(mpEvent, asName.c_str(), &pParam) == FMOD_OK && pParam)
			mpSystem->mpApi->EventParameter_SetValue(pParam, afValue);
	}
	void ApplyVolume()
	{
		if(mpEvent) mpSystem->mpApi->Event_SetVolume(mpEvent, mfVolume * mpSystem->GetVolumeMul(mbGui, mbGlobalVolume));
	}
	void ApplyPosition()
	{
		FMOD_VECTOR pos = { mvPos.x, mvPos.y, mvPos.z };
		FMOD_VECTOR vel = { 0, 0, 0 };
		mpSystem->mpApi->Event_Set3DAttributes(mpEvent, &pos, &vel, NULL);
	}

	cLuxFmodEventSystem *mpSystem;
	tString msName;
	void *mpEvent = NULL;
	uint64_t mlStateChanged = 0;
	bool mbGui;
	bool mb3D = false, mbStarted = false;
	bool mbGlobalVolume = true;
	cSoundPauseState mPause;
	float mfVolume = 1, mfMinDist = 0, mfMaxDist = 0;
	cVector3f mvPos = 0;
	std::map<tString, float> m_mapParams;
	std::vector<tString> mvParamNames;
};

//////////////////////////////////////////////////////////////////////////
// SYSTEM
//////////////////////////////////////////////////////////////////////////

cLuxFmodEventSystem::cLuxFmodEventSystem() : iLuxUpdateable("LuxFmodEventSystem")
{
	if(std::getenv("HPL_NO_FMOD")) return;
	if(LoadLibraries()==false)
	{
#if defined(__APPLE__)
		HPL_Info("Game", "FMOD event runtime not available: SOMA sound events are silent (see the FMOD line above; deploy.sh installs SomaFmodHost's libraries).");
#else
		HPL_Info("Game", "FMOD event runtime not available: SOMA sound events are silent. Put libfmodex64-4.44.62.so and libfmodevent64-4.44.62.so (from the game's lib64/) in libs/.");
#endif
		mpApi.reset();
		return;
	}
	Interface<iSoundEventSystem>::Register(this);
}

cLuxFmodEventSystem::~cLuxFmodEventSystem()
{
	ReleaseUnderwater();
	if(Interface<iSoundEventSystem>::Get() == this) Interface<iSoundEventSystem>::UnRegister(this);
	// The engine's sound entries outlive this system and stop their events later.
	for(cLuxFmodEvent *e : mvEvents) e->mpEvent = NULL;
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
	int lOutput = 0, lDriver = 0;
	if(const char *sOut = std::getenv("HPL_FMOD_OUTPUT")) lOutput = atoi(sOut);
#if !defined(__APPLE__) // macOS: autodetect picks Core Audio's default device
	else
	{
		const int kOutputs[] = { 13 /*PULSEAUDIO*/, 11 /*ALSA*/ };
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
#endif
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
	HPL_Info("Game", "FMOD: output %d, driver %d, speaker mode %d, caps 0x%x", lOutput, lDriver, lSpeakerMode, lCaps);
}

bool cLuxFmodEventSystem::LoadLibraries()
{
	mpApi = std::make_unique<cFmodApi>();
	if(mpApi->Load()==false) return false;

	FMOD_RESULT r = mpApi->EventSystem_Create(&mpSystem);
	if(r != FMOD_OK || mpSystem==NULL){ HPL_Error("Game", false, "FMOD: EventSystem_Create failed (%d)", r); mpSystem = NULL; return false; }
	void *pLowSystem = NULL;
	if(mpApi->EventSystem_GetSystemObject(mpSystem, &pLowSystem) == FMOD_OK && pLowSystem)
		ConfigureOutput(pLowSystem);
	r = mpApi->EventSystem_Init(mpSystem, 256, kInitFlags, NULL, 0);
	if(r == FMOD_OK && pLowSystem)
	{
		int lOutput = -1;
		mpApi->System_GetOutput(pLowSystem, &lOutput);
		HPL_Info("Game", "FMOD: output type %d", lOutput);
	}
	if(r != FMOD_OK)
	{
		HPL_Error("Game", false, "FMOD: EventSystem_Init failed (%d)", r);
		mpApi->EventSystem_Release(mpSystem);
		mpSystem = NULL;
		return false;
	}
	HPL_Info("Game", "FMOD event system initialized (FMOD Ex 4.44.62)");
	return true;
}

//-----------------------------------------------------------------------

// Number of wave banks (<project>*.fsb) next to a project file. Some
// projects ship twice (sounds/entities and sounds/level both hold
// Entities_Station.fev); the copy that has its banks beside it is the one
// the game loads.
static int CountProjectBanks(const tString& asDir, const tString& asProject)
{
	int lCount = 0;
	tString sProjectLow = cString::ToLowerCase(asProject);
	std::error_code ec;
	for(const auto& entry : std::filesystem::directory_iterator(asDir, ec))
	{
		tString sName = cString::ToLowerCase(entry.path().filename().string());
		if(cString::GetFileExt(sName) == "fsb" && sName.compare(0, sProjectLow.size(), sProjectLow) == 0) ++lCount;
	}
	return lCount;
}

bool cLuxFmodEventSystem::LoadProject(const tString& asName)
{
	tString sLow = cString::ToLowerCase(asName);
	auto it = m_mapProjects.find(sLow);
	if(it != m_mapProjects.end()) return it->second.mbLoaded;

	cFmodProject project;
	tWStringVec vPaths;
	Interface<cEngine>::Get()->GetResources()->GetFileSearcher()->GetAllFilePaths(asName + ".fev", vPaths);

	tString sFile;
	int lBestBanks = -1;
	for(const tWString& sPath : vPaths)
	{
		tString sCandidate = cString::To8Char(sPath);
		int lBanks = CountProjectBanks(cString::GetFilePath(sCandidate), asName);
		if(lBanks > lBestBanks){ lBestBanks = lBanks; sFile = sCandidate; }
	}
	if(vPaths.size() > 1) HPL_Info("Game", "FMOD: %d copies of project '%s', using '%s'", (int)vPaths.size(), asName.c_str(), sFile.c_str());

	if(sFile != "")
	{
		project.msDir = cString::GetFilePath(sFile);
		if(project.msDir != "" && project.msDir[project.msDir.size()-1] != '/') project.msDir += "/";
		mpApi->EventSystem_SetMediaPath(mpSystem, project.msDir.c_str());
		msMediaPath = project.msDir;
		void *pProject = NULL;
		FMOD_RESULT r = mpApi->EventSystem_Load(mpSystem, cString::GetFileName(sFile).c_str(), NULL, &pProject);
		project.mbLoaded = (r == FMOD_OK);
		if(project.mbLoaded) HPL_Info("Game", "FMOD: loaded project '%s'", sFile.c_str());
		else HPL_Error("Game", false, "FMOD: could not load project '%s' (%d)", sFile.c_str(), r);
	}
	m_mapProjects[sLow] = project;
	return project.mbLoaded;
}

void *cLuxFmodEventSystem::GetRawEvent(const tString& asName, unsigned alMode)
{
	if(mpSystem==NULL) return NULL;
	size_t lSlash = asName.find('/');
	if(lSlash == tString::npos || lSlash == 0) return NULL;
	tString sProject = asName.substr(0, lSlash);
	if(LoadProject(sProject)==false) return NULL;

	// FMOD opens a project's wave banks when an event of it is first got, from
	// the media path at that time: point it at this project's folder.
	if(alMode != kEventModeInfoOnly)
	{
		const tString& sDir = m_mapProjects[cString::ToLowerCase(sProject)].msDir;
		if(sDir != msMediaPath)
		{
			mpApi->EventSystem_SetMediaPath(mpSystem, sDir.c_str());
			msMediaPath = sDir;
		}
	}

	void *pEvent = NULL;
	FMOD_RESULT r = mpApi->EventSystem_GetEvent(mpSystem, asName.c_str(), alMode, &pEvent);
	if(r != FMOD_OK)
	{
		if(m_setGetEventErrors.insert(cString::ToLowerCase(asName)).second)
			HPL_Info("Game", "FMOD: GetEvent '%s' failed (%d)", asName.c_str(), r);
		return NULL;
	}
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
	void *pRaw = GetRawEvent(asName, kEventModeInfoOnly); // instance taken on Start
	if(pRaw==NULL) return NULL;
	cLuxFmodEvent *pEvent = new cLuxFmodEvent(this, asName, pRaw, abGui);
	if(abGui==false)
	{
		pEvent->SetPauseReason(eSoundPauseReason_Game, mbGamePaused);
		pEvent->SetPauseReason(eSoundPauseReason_Container, mbContainerPaused);
	}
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

void cLuxFmodEventSystem::SetGamePaused(bool abX)
{
	if(mbGamePaused == abX) return;
	mbGamePaused = abX;
	for(cLuxFmodEvent *e : mvEvents) e->SetPauseReason(eSoundPauseReason_Game, abX);
}

//-----------------------------------------------------------------------

float cLuxFmodEventSystem::GetVolumeMul(bool abGui, bool abGlobal)
{
	cSound *pSound = Interface<cEngine>::Get()->GetSound();
	float fMaster = pSound->GetLowLevel()->GetVolume();
	cSoundHandler *pHandler = pSound->GetSoundHandler();
	float fGlobal = abGlobal ? pHandler->GetGlobalVolume(abGui ? eSoundEntryType_Gui : eSoundEntryType_World) : 1.f;
	return (1.f + mfWaterMix * (mfWaterVolume-1.f)) * fMaster * fGlobal;
}

void cLuxFmodEventSystem::UpdateSystem()
{
	if(mpSystem==NULL) return;

	// Listener, as retail SetListenerAttributes: forward and up negated.
	iLowLevelSound *pLowLevel = Interface<cEngine>::Get()->GetSound()->GetLowLevel();
	const cVector3f& vPos = pLowLevel->GetListenerPosition();
	const cVector3f& vVel = pLowLevel->GetListenerVelocity();
	const cVector3f& vFwd = pLowLevel->GetListenerForward();
	const cVector3f& vUp = pLowLevel->GetListenerUp();
	FMOD_VECTOR pos = { vPos.x, vPos.y, vPos.z };
	FMOD_VECTOR vel = { vVel.x, vVel.y, vVel.z };
	FMOD_VECTOR fwd = { -vFwd.x, -vFwd.y, -vFwd.z };
	FMOD_VECTOR up = { -vUp.x, -vUp.y, -vUp.z };
	mpApi->EventSystem_Set3DListenerAttributes(mpSystem, 0, &pos, &vel, &fwd, &up);

	// World events pause outside the game container. The game pause is set by SetGamePaused.
	bool bPause = Interface<cEngine>::Get()->GetUpdater()->GetCurrentContainerName() != "Default";
	if(bPause != mbContainerPaused)
	{
		mbContainerPaused = bPause;
		for(cLuxFmodEvent *e : mvEvents) if(e->mbGui==false) e->SetPauseReason(eSoundPauseReason_Container, bPause);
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

#if defined(__APPLE__)
	std::vector<void*> vPlaying;
	for(cLuxFmodEvent *e : mvEvents) if(e->mpEvent && e->mbStarted) vPlaying.push_back(e->mpEvent);
	gHost.RequestStates(vPlaying);
#endif
}

void cLuxFmodEventSystem::Update(float afTimeStep) {
    if (!mbGamePaused) UpdateUnderwater(afTimeStep);
    UpdateSystem();
}

void cLuxFmodEventSystem::OnMapLeave(cLuxMap *apMap)
{
	Reset();
	// Map sound entities destroy their events; stop leftover one shots.
	for(cLuxFmodEvent *e : mvOneShots) if(e->mbGui==false) e->Stop(true);
}

void cLuxFmodEventSystem::SetUnderwater(bool active, bool transitions)
{
    if (!mpSystem || active == mbUnderwater) return;
    mbUnderwater = active;
    auto *cfg = Interface<cLuxBase>::Get()->mpGameCfg;
    constexpr auto section = "UnderwaterEffect";
    mfWaterFade = cfg->GetFloat(section, "FadeTime", 0.1f);
    if (transitions) {
        auto name = cfg->GetString(section, active ? "StartSound" : "EndSound", "");
        if (!name.empty()) PlayOneShot(name, 1, true, 0);
    }
    if (active) {
        mfWaterVolume = cfg->GetFloat(section,"VolumeMul",1);
        mfWaterPitch = cfg->GetFloat(section,"FreqMul",1);
        mfWaterCutoff = std::clamp(cfg->GetFloat(section,"LowPass_CutOff",800),10.f,22000.f);
        auto loop = cfg->GetString(section,"LoopSound","");
        if (!mpHelmet && !loop.empty()) {
            mpHelmet = CreateEvent(loop, true);
            if (mpHelmet) {
                mpHelmet->SetVolume(mfWaterMix);
                mpHelmet->Start();
            }
        }
        void *system = nullptr;
        if (mpApi->EventSystem_GetSystemObject(mpSystem,&system)==FMOD_OK && system) {
            if (!mpWaterGroup && mfWaterPitch != 1 && mpApi->hasPitch) {
                void *group = nullptr;
                if (mpApi->System_GetMasterChannelGroup(system,&group)==FMOD_OK &&
                    mpApi->ChannelGroup_GetPitch(group,&mfOriginalPitch)==FMOD_OK)
                    mpWaterGroup = group;
            }
            if (!mpWaterFilter && mpApi->hasFilter && cfg->GetBool(section,"LowPass_Active",true)) {
                constexpr int lowPass = 3; // FMOD Ex 4.44 FMOD_DSP_TYPE_LOWPASS
                void *filter = nullptr;
                if (mpApi->System_CreateDSPByType(system,lowPass,&filter)==FMOD_OK) {
                    float resonance=cfg->GetFloat(section,"LowPass_Resonance",1);
                    if (mpApi->DSP_SetParameter(filter,0,22000)==FMOD_OK &&
                        mpApi->DSP_SetParameter(filter,1,resonance)==FMOD_OK &&
                        mpApi->System_AddDSP(system,filter,nullptr)==FMOD_OK)
                        mpWaterFilter=filter;
                    else {
                        HPL_Warning("Game", false, "FMOD: could not attach underwater low pass");
                        mpApi->DSP_Release(filter);
                    }
                }
            }
        }
    }
    UpdateUnderwater(0);
}

void cLuxFmodEventSystem::UpdateUnderwater(float dt)
{
    float goal = mbUnderwater ? 1.f : 0.f;
    if (goal != mfWaterMix) {
        float step = mfWaterFade > 0 ? dt/mfWaterFade : 1.f;
        mfWaterMix += std::clamp(goal-mfWaterMix,-step,step);
        if (mpHelmet) mpHelmet->SetVolume(mfWaterMix);
        if (mpWaterGroup) mpApi->ChannelGroup_SetPitch(mpWaterGroup,mfOriginalPitch*(1+(mfWaterPitch-1)*mfWaterMix));
        if (mpWaterFilter) mpApi->DSP_SetParameter(mpWaterFilter,0,22000+(mfWaterCutoff-22000)*mfWaterMix);
    }
    if (!mbUnderwater && mfWaterMix == 0 && (mpHelmet || mpWaterFilter || mpWaterGroup))
        ReleaseUnderwater();
}

void cLuxFmodEventSystem::ReleaseUnderwater()
{
    if (mpHelmet) DestroyEvent(mpHelmet,false);
    if (mpWaterGroup) mpApi->ChannelGroup_SetPitch(mpWaterGroup,mfOriginalPitch);
    if (mpWaterFilter) {
        mpApi->DSP_Remove(mpWaterFilter);
        mpApi->DSP_Release(mpWaterFilter);
    }
    mpHelmet = nullptr;
    mpWaterFilter = mpWaterGroup = nullptr;
    mfWaterMix = 0;
    mbUnderwater = false;
}

void cLuxFmodEventSystem::Reset() { ReleaseUnderwater(); }
