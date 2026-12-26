// SomaFmodHost: runs SOMA's FMOD Ex 4.44 event runtime for the macOS arm64
// game. The Mac game ships libfmodex.dylib / libfmodevent.dylib for x86_64
// only, so this x86_64 program (run by Rosetta) loads them and executes the
// FMOD calls the game sends over the socket it inherits as fd 3. See
// FmodHostProtocol.h. It mixes and outputs the audio itself.
//
// Usage: SomaFmodHost <library dir>   (spawned by cLuxFmodEventSystem)

#include "FmodHostProtocol.h"

#include <AudioUnit/AudioUnit.h>
#include <CoreServices/CoreServices.h>
#include <dlfcn.h>
#include <mach-o/loader.h>
#include <mach-o/nlist.h>
#include <mach/mach.h>
#include <signal.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <string>

using namespace fmodhost;

//////////////////////////////////////////////////////////////////////////
// Core Audio output for FMOD Ex
//////////////////////////////////////////////////////////////////////////

// FMOD Ex (2015) opens its Core Audio output unit through the Carbon
// Component Manager. On current macOS a unit opened by OpenAComponent fails
// AudioUnitInitialize (-66740), so EventSystem_Init fails with
// FMOD_ERR_OUTPUT_INIT on every device. The same unit opened through the
// AudioComponent API works, and the two APIs share the description layout:
// FMOD's three Component Manager imports are repointed at it once the
// library is loaded (RebindComponentImports).
namespace
{
	Component Host_FindNextComponent(Component aPrev, ComponentDescription *apDesc)
	{
		return (Component)AudioComponentFindNext((AudioComponent)aPrev, (AudioComponentDescription*)apDesc);
	}
	OSErr Host_OpenAComponent(Component aComp, ComponentInstance *apOut)
	{
		AudioComponentInstance inst = NULL;
		const OSStatus s = AudioComponentInstanceNew((AudioComponent)aComp, &inst);
		if(apOut) *apOut = (ComponentInstance)inst;
		return (OSErr)s;
	}
	OSErr Host_CloseComponent(ComponentInstance aInst)
	{
		return (OSErr)AudioComponentInstanceDispose((AudioComponentInstance)aInst);
	}

	// Rewrites the image's symbol pointers (lazy and non-lazy) that import the
	// three functions. dyld does not apply an executable's __interpose to a
	// library opened later with dlopen, so they are patched in place, before
	// FMOD first calls them. Returns how many pointers were changed.
	int RebindComponentImports(const void *apImage)
	{
		struct Replacement { const char *msName; void *mpFunc; };
		const Replacement kReplacements[] = {
			{ "_FindNextComponent", (void*)&Host_FindNextComponent },
			{ "_OpenAComponent", (void*)&Host_OpenAComponent },
			{ "_CloseComponent", (void*)&Host_CloseComponent },
		};

		const mach_header_64 *pHeader = static_cast<const mach_header_64*>(apImage);
		if(pHeader == nullptr || pHeader->magic != MH_MAGIC_64) return 0;

		const segment_command_64 *pText = nullptr, *pLinkEdit = nullptr;
		const symtab_command *pSymtab = nullptr;
		const dysymtab_command *pDysymtab = nullptr;
		const uint8_t *pCmd = reinterpret_cast<const uint8_t*>(pHeader + 1);
		for(uint32_t i = 0; i < pHeader->ncmds; ++i)
		{
			const load_command *lc = reinterpret_cast<const load_command*>(pCmd);
			if(lc->cmd == LC_SEGMENT_64)
			{
				const segment_command_64 *seg = reinterpret_cast<const segment_command_64*>(lc);
				if(strcmp(seg->segname, SEG_TEXT) == 0) pText = seg;
				else if(strcmp(seg->segname, SEG_LINKEDIT) == 0) pLinkEdit = seg;
			}
			else if(lc->cmd == LC_SYMTAB) pSymtab = reinterpret_cast<const symtab_command*>(lc);
			else if(lc->cmd == LC_DYSYMTAB) pDysymtab = reinterpret_cast<const dysymtab_command*>(lc);
			pCmd += lc->cmdsize;
		}
		if(!pText || !pLinkEdit || !pSymtab || !pDysymtab) return 0;

		const intptr_t lSlide = reinterpret_cast<intptr_t>(pHeader) - (intptr_t)pText->vmaddr;
		const uintptr_t lLinkEditBase = (uintptr_t)(lSlide + pLinkEdit->vmaddr - pLinkEdit->fileoff);
		const nlist_64 *pSymbols = reinterpret_cast<const nlist_64*>(lLinkEditBase + pSymtab->symoff);
		const char *pStrings = reinterpret_cast<const char*>(lLinkEditBase + pSymtab->stroff);
		const uint32_t *pIndirect = reinterpret_cast<const uint32_t*>(lLinkEditBase + pDysymtab->indirectsymoff);

		int lPatched = 0;
		pCmd = reinterpret_cast<const uint8_t*>(pHeader + 1);
		for(uint32_t i = 0; i < pHeader->ncmds; ++i)
		{
			const load_command *lc = reinterpret_cast<const load_command*>(pCmd);
			pCmd += lc->cmdsize;
			if(lc->cmd != LC_SEGMENT_64) continue;
			const segment_command_64 *seg = reinterpret_cast<const segment_command_64*>(lc);
			const section_64 *pSect = reinterpret_cast<const section_64*>(seg + 1);
			for(uint32_t s = 0; s < seg->nsects; ++s, ++pSect)
			{
				const uint32_t lType = pSect->flags & SECTION_TYPE;
				if(lType != S_LAZY_SYMBOL_POINTERS && lType != S_NON_LAZY_SYMBOL_POINTERS) continue;
				void **pPointers = reinterpret_cast<void**>(lSlide + pSect->addr);
				const uint32_t *pIdx = pIndirect + pSect->reserved1;
				for(uint64_t k = 0; k < pSect->size / sizeof(void*); ++k)
				{
					const uint32_t lSym = pIdx[k];
					if(lSym & (INDIRECT_SYMBOL_ABS | INDIRECT_SYMBOL_LOCAL)) continue;
					const char *sName = pStrings + pSymbols[lSym].n_un.n_strx;
					for(const Replacement& r : kReplacements)
					{
						if(strcmp(sName, r.msName) != 0) continue;
						vm_protect(mach_task_self(), (vm_address_t)&pPointers[k], sizeof(void*), false,
								   VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
						pPointers[k] = r.mpFunc;
						++lPatched;
					}
				}
			}
		}
		return lPatched;
	}
}

namespace
{

typedef int FMOD_RESULT;
const int kSocketFd = 3;

struct Api
{
	FMOD_RESULT (*EventSystem_Create)(void**) = nullptr;
	FMOD_RESULT (*EventSystem_Init)(void*, int, unsigned, void*, unsigned) = nullptr;
	FMOD_RESULT (*EventSystem_Release)(void*) = nullptr;
	FMOD_RESULT (*EventSystem_SetMediaPath)(void*, const char*) = nullptr;
	FMOD_RESULT (*EventSystem_Load)(void*, const char*, void*, void**) = nullptr;
	FMOD_RESULT (*EventSystem_GetEvent)(void*, const char*, unsigned, void**) = nullptr;
	FMOD_RESULT (*EventSystem_Update)(void*) = nullptr;
	FMOD_RESULT (*EventSystem_Set3DListenerAttributes)(void*, int, const Vec3*, const Vec3*, const Vec3*, const Vec3*) = nullptr;
	FMOD_RESULT (*EventSystem_GetSystemObject)(void*, void**) = nullptr;
	FMOD_RESULT (*EventSystem_SetReverbProperties)(void*, const ReverbProperties*) = nullptr;
	FMOD_RESULT (*Event_Start)(void*) = nullptr;
	FMOD_RESULT (*Event_Stop)(void*, int) = nullptr;
	FMOD_RESULT (*Event_GetState)(void*, unsigned*) = nullptr;
	FMOD_RESULT (*Event_Set3DAttributes)(void*, const Vec3*, const Vec3*, const Vec3*) = nullptr;
	FMOD_RESULT (*Event_SetVolume)(void*, float) = nullptr;
	FMOD_RESULT (*Event_SetPaused)(void*, int) = nullptr;
	FMOD_RESULT (*Event_GetPropertyByIndex)(void*, int, void*, int) = nullptr;
	FMOD_RESULT (*Event_GetParameter)(void*, const char*, void**) = nullptr;
	FMOD_RESULT (*Event_GetParameterByIndex)(void*, int, void**) = nullptr;
	FMOD_RESULT (*EventParameter_SetValue)(void*, float) = nullptr;
	FMOD_RESULT (*EventParameter_GetInfo)(void*, int*, char**) = nullptr;
	FMOD_RESULT (*Event_GetCategory)(void*, void**) = nullptr;
	FMOD_RESULT (*EventCategory_GetInfo)(void*, int*, char**) = nullptr;
	FMOD_RESULT (*EventCategory_GetParentCategory)(void*, void**) = nullptr;
	FMOD_RESULT (*EventCategory_GetChannelGroup)(void*, void**) = nullptr;
	FMOD_RESULT (*ChannelGroup_AddDSP)(void*, void*, void**) = nullptr;
	FMOD_RESULT (*Event_SetPitch)(void*, float, int) = nullptr;
	FMOD_RESULT (*Event_SetReverbProperties)(void*, const EventReverbProperties*) = nullptr;
	FMOD_RESULT (*System_CreateDSPByType)(void*, int, void**) = nullptr;
	FMOD_RESULT (*System_AddDSP)(void*, void*, void**) = nullptr;
	FMOD_RESULT (*DSP_SetParameter)(void*, int, float) = nullptr;
	FMOD_RESULT (*DSP_Remove)(void*) = nullptr;
	FMOD_RESULT (*DSP_Release)(void*) = nullptr;
	FMOD_RESULT (*System_GetMasterChannelGroup)(void*, void**) = nullptr;
	FMOD_RESULT (*ChannelGroup_SetPitch)(void*, float) = nullptr;
	FMOD_RESULT (*ChannelGroup_GetPitch)(void*, float*) = nullptr;
	FMOD_RESULT (*System_SetOutput)(void*, int) = nullptr;
	FMOD_RESULT (*System_GetOutput)(void*, int*) = nullptr;
	FMOD_RESULT (*System_GetNumDrivers)(void*, int*) = nullptr;
	FMOD_RESULT (*System_GetDriverInfo)(void*, int, char*, int, void*) = nullptr;
	FMOD_RESULT (*System_GetDriverCaps)(void*, int, unsigned*, int*, int*) = nullptr;
	FMOD_RESULT (*System_SetDriver)(void*, int) = nullptr;
	FMOD_RESULT (*System_SetSpeakerMode)(void*, int) = nullptr;
	FMOD_RESULT (*System_SetDSPBufferSize)(void*, unsigned, int) = nullptr;

	uint32_t mlMask = 0;
	std::string msError;
	std::string msMissing;

	template<class T> bool Get(void *apLib, T& aFunc, const char *asName)
	{
		aFunc = (T)dlsym(apLib, asName);
		if(aFunc == nullptr) msMissing += std::string(msMissing.empty() ? "" : ", ") + asName;
		return aFunc != nullptr;
	}

	void Load(const std::string& asDir)
	{
		// libfmodevent depends on @rpath/libfmodex.dylib; the executable's
		// rpath (@executable_path/libs) resolves it, and loading it first by
		// path keeps the two from ever being different copies.
		const std::string sEx = asDir + "/libfmodex.dylib";
		const std::string sEvent = asDir + "/libfmodevent.dylib";
		void *pEx = dlopen(sEx.c_str(), RTLD_NOW | RTLD_GLOBAL);
		if(pEx == nullptr){ msError = dlerror(); return; }
		// Locate the image by one of its exports, then fix its Core Audio output.
		Dl_info info = {};
		void *pAnchor = dlsym(pEx, "FMOD_System_Create");
		if(pAnchor == nullptr || dladdr(pAnchor, &info) == 0 || RebindComponentImports(info.dli_fbase) == 0)
			fprintf(stderr, "SomaFmodHost: could not redirect FMOD's Component Manager calls; audio output may fail\n");
		void *pEvent = dlopen(sEvent.c_str(), RTLD_NOW | RTLD_GLOBAL);
		if(pEvent == nullptr){ msError = dlerror(); return; }

		bool bCore = true;
		bCore &= Get(pEvent, EventSystem_Create, "FMOD_EventSystem_Create");
		bCore &= Get(pEvent, EventSystem_Init, "FMOD_EventSystem_Init");
		bCore &= Get(pEvent, EventSystem_Release, "FMOD_EventSystem_Release");
		bCore &= Get(pEvent, EventSystem_SetMediaPath, "FMOD_EventSystem_SetMediaPath");
		bCore &= Get(pEvent, EventSystem_Load, "FMOD_EventSystem_Load");
		bCore &= Get(pEvent, EventSystem_GetEvent, "FMOD_EventSystem_GetEvent");
		bCore &= Get(pEvent, EventSystem_Update, "FMOD_EventSystem_Update");
		bCore &= Get(pEvent, EventSystem_Set3DListenerAttributes, "FMOD_EventSystem_Set3DListenerAttributes");
		bCore &= Get(pEvent, EventSystem_GetSystemObject, "FMOD_EventSystem_GetSystemObject");
		bCore &= Get(pEvent, Event_Start, "FMOD_Event_Start");
		bCore &= Get(pEvent, Event_Stop, "FMOD_Event_Stop");
		bCore &= Get(pEvent, Event_GetState, "FMOD_Event_GetState");
		bCore &= Get(pEvent, Event_Set3DAttributes, "FMOD_Event_Set3DAttributes");
		bCore &= Get(pEvent, Event_SetVolume, "FMOD_Event_SetVolume");
		bCore &= Get(pEvent, Event_SetPaused, "FMOD_Event_SetPaused");
		bCore &= Get(pEvent, Event_GetPropertyByIndex, "FMOD_Event_GetPropertyByIndex");
		bCore &= Get(pEvent, Event_GetParameter, "FMOD_Event_GetParameter");
		bCore &= Get(pEvent, Event_GetParameterByIndex, "FMOD_Event_GetParameterByIndex");
		bCore &= Get(pEvent, EventParameter_SetValue, "FMOD_EventParameter_SetValue");
		bCore &= Get(pEvent, EventParameter_GetInfo, "FMOD_EventParameter_GetInfo");
		bCore &= Get(pEvent, System_SetOutput, "FMOD_System_SetOutput");
		bCore &= Get(pEvent, System_GetOutput, "FMOD_System_GetOutput");
		bCore &= Get(pEvent, System_GetNumDrivers, "FMOD_System_GetNumDrivers");
		bCore &= Get(pEvent, System_GetDriverInfo, "FMOD_System_GetDriverInfo");
		bCore &= Get(pEvent, System_GetDriverCaps, "FMOD_System_GetDriverCaps");
		bCore &= Get(pEvent, System_SetDriver, "FMOD_System_SetDriver");
		bCore &= Get(pEvent, System_SetSpeakerMode, "FMOD_System_SetSpeakerMode");
		bCore &= Get(pEvent, System_SetDSPBufferSize, "FMOD_System_SetDSPBufferSize");
		if(bCore) mlMask |= kHello_Core;
		else msError = "missing symbols: " + msMissing;

		const bool bFilter = Get(pEvent, System_CreateDSPByType, "FMOD_System_CreateDSPByType") &&
			Get(pEvent, System_AddDSP, "FMOD_System_AddDSP") && Get(pEvent, DSP_SetParameter, "FMOD_DSP_SetParameter") &&
			Get(pEvent, DSP_Remove, "FMOD_DSP_Remove") && Get(pEvent, DSP_Release, "FMOD_DSP_Release");
		if(bFilter) mlMask |= kHello_Filter;
		const bool bPitch = Get(pEvent, System_GetMasterChannelGroup, "FMOD_System_GetMasterChannelGroup") &&
			Get(pEvent, ChannelGroup_GetPitch, "FMOD_ChannelGroup_GetPitch") &&
			Get(pEvent, ChannelGroup_SetPitch, "FMOD_ChannelGroup_SetPitch");
		if(bPitch) mlMask |= kHello_Pitch;
		if(Get(pEvent, EventSystem_SetReverbProperties, "FMOD_EventSystem_SetReverbProperties")) mlMask |= kHello_Reverb;
		if(Get(pEvent, Event_GetCategory, "FMOD_Event_GetCategory") &&
			Get(pEvent, EventCategory_GetInfo, "FMOD_EventCategory_GetInfo") &&
			Get(pEvent, EventCategory_GetParentCategory, "FMOD_EventCategory_GetParentCategory") &&
			Get(pEvent, EventCategory_GetChannelGroup, "FMOD_EventCategory_GetChannelGroup") &&
			Get(pEvent, ChannelGroup_AddDSP, "FMOD_ChannelGroup_AddDSP")) mlMask |= kHello_Category;
		if(Get(pEvent, Event_SetPitch, "FMOD_Event_SetPitch")) mlMask |= kHello_EventPitch;
		if(Get(pEvent, Event_SetReverbProperties, "FMOD_Event_SetReverbProperties")) mlMask |= kHello_EventReverb;
	}
};

Api gApi;

bool ReadAll(void *apData, size_t alSize)
{
	uint8_t *p = static_cast<uint8_t*>(apData);
	while(alSize > 0)
	{
		ssize_t n = read(kSocketFd, p, alSize);
		if(n < 0 && errno == EINTR) continue;
		if(n <= 0) return false;
		p += n;
		alSize -= (size_t)n;
	}
	return true;
}

bool WriteAll(const void *apData, size_t alSize)
{
	const uint8_t *p = static_cast<const uint8_t*>(apData);
	while(alSize > 0)
	{
		ssize_t n = write(kSocketFd, p, alSize);
		if(n < 0 && errno == EINTR) continue;
		if(n <= 0) return false;
		p += n;
		alSize -= (size_t)n;
	}
	return true;
}

void *H(uint64_t alHandle){ return reinterpret_cast<void*>(alHandle); }
uint64_t U(void *apHandle){ return reinterpret_cast<uint64_t>(apHandle); }

// A call whose function the host could not load.
const FMOD_RESULT kErrUnsupported = 1; // FMOD_ERR_ALREADYLOCKED-ish: any non-OK value

#define CALL(func, ...) (gApi.func ? gApi.func(__VA_ARGS__) : kErrUnsupported)

// Runs one request; fills aOut with the reply payload and returns the result.
FMOD_RESULT Dispatch(uint32_t alOp, Reader& r, Writer& aOut)
{
	switch(alOp)
	{
	case kOp_Hello:
		aOut.Put(kProtocolVersion);
		aOut.Put(gApi.mlMask);
		aOut.Str(gApi.msError.c_str());
		return 0;

	case kOp_EventSystem_Create: { void *p = nullptr; FMOD_RESULT res = CALL(EventSystem_Create, &p); aOut.Put(U(p)); return res; }
	case kOp_EventSystem_Init:
	{
		void *sys = H(r.Get<uint64_t>()); int lMax = r.Get<int32_t>(); unsigned lFlags = r.Get<uint32_t>(); unsigned lEvFlags = r.Get<uint32_t>();
		return CALL(EventSystem_Init, sys, lMax, lFlags, nullptr, lEvFlags);
	}
	case kOp_EventSystem_Release: return CALL(EventSystem_Release, H(r.Get<uint64_t>()));
	case kOp_EventSystem_SetMediaPath:
	{
		void *sys = H(r.Get<uint64_t>()); std::string s; bool b = r.Str(s);
		return CALL(EventSystem_SetMediaPath, sys, b ? s.c_str() : nullptr);
	}
	case kOp_EventSystem_Load:
	{
		void *sys = H(r.Get<uint64_t>()); std::string s; bool b = r.Str(s); void *p = nullptr;
		FMOD_RESULT res = CALL(EventSystem_Load, sys, b ? s.c_str() : nullptr, nullptr, &p);
		aOut.Put(U(p));
		return res;
	}
	case kOp_EventSystem_GetEvent:
	{
		void *sys = H(r.Get<uint64_t>()); std::string s; bool b = r.Str(s); unsigned lMode = r.Get<uint32_t>(); void *p = nullptr;
		FMOD_RESULT res = CALL(EventSystem_GetEvent, sys, b ? s.c_str() : nullptr, lMode, &p);
		aOut.Put(U(p));
		return res;
	}
	case kOp_EventSystem_Update: return CALL(EventSystem_Update, H(r.Get<uint64_t>()));
	case kOp_EventSystem_Set3DListenerAttributes:
	{
		void *sys = H(r.Get<uint64_t>()); int lListener = r.Get<int32_t>();
		Vec3 v[4]; bool b[4];
		for(int i = 0; i < 4; ++i) b[i] = r.OptVec(v[i]);
		return CALL(EventSystem_Set3DListenerAttributes, sys, lListener, b[0] ? &v[0] : nullptr, b[1] ? &v[1] : nullptr,
					b[2] ? &v[2] : nullptr, b[3] ? &v[3] : nullptr);
	}
	case kOp_EventSystem_GetSystemObject: { void *p = nullptr; FMOD_RESULT res = CALL(EventSystem_GetSystemObject, H(r.Get<uint64_t>()), &p); aOut.Put(U(p)); return res; }

	case kOp_Event_Start: return CALL(Event_Start, H(r.Get<uint64_t>()));
	case kOp_Event_Stop: { void *e = H(r.Get<uint64_t>()); int b = r.Get<int32_t>(); return CALL(Event_Stop, e, b); }
	case kOp_Event_GetState: { unsigned l = 0; FMOD_RESULT res = CALL(Event_GetState, H(r.Get<uint64_t>()), &l); aOut.Put<uint32_t>(l); return res; }
	case kOp_Event_GetStates:
	{
		const uint32_t lCount = r.Get<uint32_t>();
		for(uint32_t i = 0; i < lCount && i < kMaxGetStates; ++i)
		{
			unsigned l = 0;
			const FMOD_RESULT res = CALL(Event_GetState, H(r.Get<uint64_t>()), &l);
			aOut.Put<int32_t>(res);
			aOut.Put<uint32_t>(l);
		}
		return 0;
	}
	case kOp_Event_Set3DAttributes:
	{
		void *e = H(r.Get<uint64_t>());
		Vec3 v[3]; bool b[3];
		for(int i = 0; i < 3; ++i) b[i] = r.OptVec(v[i]);
		return CALL(Event_Set3DAttributes, e, b[0] ? &v[0] : nullptr, b[1] ? &v[1] : nullptr, b[2] ? &v[2] : nullptr);
	}
	case kOp_Event_SetVolume: { void *e = H(r.Get<uint64_t>()); float f = r.Get<float>(); return CALL(Event_SetVolume, e, f); }
	case kOp_Event_SetPaused: { void *e = H(r.Get<uint64_t>()); int b = r.Get<int32_t>(); return CALL(Event_SetPaused, e, b); }
	case kOp_Event_GetPropertyByIndex:
	{
		// The game reads only 4-byte properties (mode, 3D position flags, min/max
		// distance); the larger buffer keeps any other property from overflowing.
		void *e = H(r.Get<uint64_t>()); int lIdx = r.Get<int32_t>(); int lThis = r.Get<int32_t>();
		uint8_t value[16] = {0};
		FMOD_RESULT res = CALL(Event_GetPropertyByIndex, e, lIdx, value, lThis);
		aOut.mvData.insert(aOut.mvData.end(), value, value + 4);
		return res;
	}
	case kOp_Event_GetParameter:
	{
		void *e = H(r.Get<uint64_t>()); std::string s; bool b = r.Str(s); void *p = nullptr;
		FMOD_RESULT res = CALL(Event_GetParameter, e, b ? s.c_str() : nullptr, &p);
		aOut.Put(U(p));
		return res;
	}
	case kOp_Event_GetParameterByIndex:
	{
		void *e = H(r.Get<uint64_t>()); int lIdx = r.Get<int32_t>(); void *p = nullptr;
		FMOD_RESULT res = CALL(Event_GetParameterByIndex, e, lIdx, &p);
		aOut.Put(U(p));
		return res;
	}
	case kOp_EventParameter_SetValue: { void *p = H(r.Get<uint64_t>()); float f = r.Get<float>(); return CALL(EventParameter_SetValue, p, f); }
	case kOp_EventParameter_GetInfo:
	{
		int lIndex = 0; char *pName = nullptr;
		FMOD_RESULT res = CALL(EventParameter_GetInfo, H(r.Get<uint64_t>()), &lIndex, &pName);
		aOut.Put<int32_t>(lIndex);
		aOut.Str(pName);
		return res;
	}

	case kOp_Event_GetTopCategory:
	{
		void *e = H(r.Get<uint64_t>()); void *p = nullptr; std::string s;
		FMOD_RESULT res = (gApi.mlMask & kHello_Category) ? GetTopCategory(gApi, e, &p, s) : kErrUnsupported;
		aOut.Put(U(p));
		aOut.Str(s.c_str());
		return res;
	}
	case kOp_EventCategory_GetChannelGroup: { void *p = nullptr; FMOD_RESULT res = CALL(EventCategory_GetChannelGroup, H(r.Get<uint64_t>()), &p); aOut.Put(U(p)); return res; }
	case kOp_ChannelGroup_AddDSP:
	{
		void *g = H(r.Get<uint64_t>()); void *d = H(r.Get<uint64_t>()); void *p = nullptr;
		FMOD_RESULT res = CALL(ChannelGroup_AddDSP, g, d, &p);
		aOut.Put(U(p));
		return res;
	}
	case kOp_Event_SetPitch: { void *e = H(r.Get<uint64_t>()); float f = r.Get<float>(); int u = r.Get<int32_t>(); return CALL(Event_SetPitch, e, f, u); }
	case kOp_Event_SetReverbProperties:
	{
		void *e = H(r.Get<uint64_t>());
		EventReverbProperties props = { r.Get<int32_t>(), r.Get<int32_t>(), 0, nullptr };
		return CALL(Event_SetReverbProperties, e, &props);
	}

	case kOp_System_CreateDSPByType: { void *s = H(r.Get<uint64_t>()); int t = r.Get<int32_t>(); void *p = nullptr; FMOD_RESULT res = CALL(System_CreateDSPByType, s, t, &p); aOut.Put(U(p)); return res; }
	case kOp_System_AddDSP:
	{
		void *s = H(r.Get<uint64_t>()); void *d = H(r.Get<uint64_t>()); void *p = nullptr;
		FMOD_RESULT res = CALL(System_AddDSP, s, d, &p);
		aOut.Put(U(p));
		return res;
	}
	case kOp_DSP_SetParameter: { void *d = H(r.Get<uint64_t>()); int i = r.Get<int32_t>(); float f = r.Get<float>(); return CALL(DSP_SetParameter, d, i, f); }
	case kOp_DSP_Remove: return CALL(DSP_Remove, H(r.Get<uint64_t>()));
	case kOp_DSP_Release: return CALL(DSP_Release, H(r.Get<uint64_t>()));
	case kOp_System_GetMasterChannelGroup: { void *p = nullptr; FMOD_RESULT res = CALL(System_GetMasterChannelGroup, H(r.Get<uint64_t>()), &p); aOut.Put(U(p)); return res; }
	case kOp_ChannelGroup_SetPitch: { void *g = H(r.Get<uint64_t>()); float f = r.Get<float>(); return CALL(ChannelGroup_SetPitch, g, f); }
	case kOp_ChannelGroup_GetPitch: { float f = 1; FMOD_RESULT res = CALL(ChannelGroup_GetPitch, H(r.Get<uint64_t>()), &f); aOut.Put(f); return res; }

	case kOp_System_SetOutput: { void *s = H(r.Get<uint64_t>()); int t = r.Get<int32_t>(); return CALL(System_SetOutput, s, t); }
	case kOp_System_GetOutput: { int t = 0; FMOD_RESULT res = CALL(System_GetOutput, H(r.Get<uint64_t>()), &t); aOut.Put<int32_t>(t); return res; }
	case kOp_System_GetNumDrivers: { int n = 0; FMOD_RESULT res = CALL(System_GetNumDrivers, H(r.Get<uint64_t>()), &n); aOut.Put<int32_t>(n); return res; }
	case kOp_System_GetDriverInfo:
	{
		void *s = H(r.Get<uint64_t>()); int lId = r.Get<int32_t>();
		char sName[256] = {0};
		FMOD_RESULT res = CALL(System_GetDriverInfo, s, lId, sName, (int)sizeof(sName) - 1, nullptr);
		aOut.Str(sName);
		return res;
	}
	case kOp_System_GetDriverCaps:
	{
		void *s = H(r.Get<uint64_t>()); int lId = r.Get<int32_t>();
		unsigned lCaps = 0; int lRate = 0, lSpeakerMode = 0;
		FMOD_RESULT res = CALL(System_GetDriverCaps, s, lId, &lCaps, &lRate, &lSpeakerMode);
		aOut.Put<uint32_t>(lCaps); aOut.Put<int32_t>(lRate); aOut.Put<int32_t>(lSpeakerMode);
		return res;
	}
	case kOp_System_SetDriver: { void *s = H(r.Get<uint64_t>()); int d = r.Get<int32_t>(); return CALL(System_SetDriver, s, d); }
	case kOp_System_SetSpeakerMode: { void *s = H(r.Get<uint64_t>()); int m = r.Get<int32_t>(); return CALL(System_SetSpeakerMode, s, m); }
	case kOp_EventSystem_SetReverbProperties: { void *s = H(r.Get<uint64_t>()); ReverbProperties p = r.Get<ReverbProperties>(); return CALL(EventSystem_SetReverbProperties, s, &p); }
	case kOp_System_SetDSPBufferSize: { void *s = H(r.Get<uint64_t>()); unsigned l = r.Get<uint32_t>(); int n = r.Get<int32_t>(); return CALL(System_SetDSPBufferSize, s, l, n); }
	}
	fprintf(stderr, "SomaFmodHost: unknown request %u\n", alOp);
	return kErrUnsupported;
}

}

int main(int argc, char **argv)
{
	signal(SIGPIPE, SIG_IGN);
	gApi.Load(argc > 1 ? argv[1] : ".");

	std::vector<uint8_t> vPayload;
	for(;;)
	{
		RequestHeader header;
		// The game closed its end (quit or crash): leave without running FMOD's
		// static destructors, which crash once its system is released.
		if(ReadAll(&header, sizeof(header)) == false) _exit(0);
		vPayload.resize(header.size);
		if(header.size && ReadAll(vPayload.data(), header.size) == false) _exit(0);

		Reader r(vPayload.data(), vPayload.size());
		Writer out;
		const FMOD_RESULT res = Dispatch(header.op, r, out);
		if(header.flags & kFlagSync)
		{
			ReplyHeader reply = { res, (uint32_t)out.mvData.size() };
			if(WriteAll(&reply, sizeof(reply)) == false) _exit(0);
			if(reply.size && WriteAll(out.mvData.data(), reply.size) == false) _exit(0);
		}
	}
}
