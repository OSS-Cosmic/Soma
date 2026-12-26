// Wire protocol between the game (cLuxFmodEventSystem, arm64) and
// SomaFmodHost (x86_64, runs under Rosetta). The Mac game's FMOD Ex 4.44
// libraries exist only as x86_64 dylibs, which an arm64 process cannot load,
// so the host loads them and runs each FMOD call the game forwards.
//
// A request is a RequestHeader and `size` payload bytes. Requests with
// kFlagSync get a ReplyHeader and `size` payload bytes back; the others
// (calls whose result the game ignores) get no reply. Both ends are little
// endian 64-bit, so values travel as their raw bytes. FMOD handles are the
// host's pointers, carried as uint64.

#ifndef SOMA_FMOD_HOST_PROTOCOL_H
#define SOMA_FMOD_HOST_PROTOCOL_H

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fmodhost {

enum Op : uint32_t
{
	kOp_Hello = 1,
	kOp_EventSystem_Create,
	kOp_EventSystem_Init,
	kOp_EventSystem_Release,
	kOp_EventSystem_SetMediaPath,
	kOp_EventSystem_Load,
	kOp_EventSystem_GetEvent,
	kOp_EventSystem_Update,
	kOp_EventSystem_Set3DListenerAttributes,
	kOp_EventSystem_GetSystemObject,
	kOp_Event_Start,
	kOp_Event_Stop,
	kOp_Event_GetState,
	kOp_Event_Set3DAttributes,
	kOp_Event_SetVolume,
	kOp_Event_SetPaused,
	kOp_Event_GetPropertyByIndex,
	kOp_Event_GetParameter,
	kOp_Event_GetParameterByIndex,
	kOp_EventParameter_SetValue,
	kOp_EventParameter_GetInfo,
	kOp_System_CreateDSPByType,
	kOp_System_AddDSP,
	kOp_DSP_SetParameter,
	kOp_DSP_Remove,
	kOp_DSP_Release,
	kOp_System_GetMasterChannelGroup,
	kOp_ChannelGroup_SetPitch,
	kOp_ChannelGroup_GetPitch,
	kOp_System_SetOutput,
	kOp_System_GetOutput,
	kOp_System_GetNumDrivers,
	kOp_System_GetDriverInfo,
	kOp_System_GetDriverCaps,
	kOp_System_SetDriver,
	kOp_System_SetSpeakerMode,
	kOp_System_SetDSPBufferSize,
	// A count and that many events; replies a result and a state for each.
	kOp_Event_GetStates,
	kOp_EventSystem_SetReverbProperties, // ReverbProperties
	kOp_Event_GetTopCategory, // replies the category and its name
	kOp_EventCategory_GetChannelGroup,
	kOp_ChannelGroup_AddDSP,
	kOp_Event_SetPitch,
	kOp_Event_SetReverbProperties, // EventReverbProperties
};

// kOp_Hello reply payload: a mask of what the host could load, then an error
// text (empty when the core loaded).
enum : uint32_t
{
	kHello_Core = 1u << 0,    // every symbol event playback needs
	kHello_Filter = 1u << 1,  // DSP create/add/set/remove/release
	kHello_Pitch = 1u << 2,   // master channel group pitch
	kHello_Reverb = 1u << 3,  // global reverb
	kHello_Category = 1u << 4,
	kHello_EventPitch = 1u << 5,
	kHello_EventReverb = 1u << 6,
};

const uint32_t kFlagSync = 1u << 0;
const uint32_t kProtocolVersion = 4;
// The game sends more requests before it reads this reply, so the reply must
// fit the socket's buffer (8 KB) or both ends would wait on each other.
const uint32_t kMaxGetStates = 512;
// A host that cannot answer (crashed, not started) makes every call fail with this.
const int32_t kErrHostGone = 0x7fff0001;

struct RequestHeader { uint32_t op, flags, size; };
struct ReplyHeader { int32_t result; uint32_t size; };
struct Vec3 { float x, y, z; };
// FMOD_REVERB_PROPERTIES of FMOD Ex 4.44.
struct ReverbProperties
{
	int32_t Instance, Environment;
	float EnvDiffusion;
	int32_t Room, RoomHF, RoomLF;
	float DecayTime, DecayHFRatio, DecayLFRatio;
	int32_t Reflections;
	float ReflectionsDelay;
	int32_t Reverb;
	float ReverbDelay, ModulationTime, ModulationDepth, HFReference, LFReference, Diffusion, Density;
	uint32_t Flags;
};
static_assert(sizeof(ReverbProperties) == 80);
// FMOD_REVERB_CHANNELPROPERTIES: Direct and Room in mB, -10000 is silent.
struct EventReverbProperties
{
	int32_t Direct, Room;
	uint32_t Flags;
	void *ConnectionPoint;
};

// The category just below "master" that an event is in, or master itself. T has the FMOD functions.
template<class T> int GetTopCategory(const T& aApi, void *apEvent, void **apCategory, std::string& asName)
{
	void *pCat = nullptr;
	int res = aApi.Event_GetCategory(apEvent, &pCat);
	if(res != 0 || pCat == nullptr) return res != 0 ? res : 1;
	auto Name = [&aApi](void *apCat)
	{
		int lIndex = 0; char *pName = nullptr;
		return aApi.EventCategory_GetInfo(apCat, &lIndex, &pName) == 0 && pName ? std::string(pName) : std::string();
	};
	asName = Name(pCat);
	for(int i = 0; i < 32; ++i)
	{
		void *pParent = nullptr;
		if(aApi.EventCategory_GetParentCategory(pCat, &pParent) != 0 || pParent == nullptr) break;
		const std::string sParent = Name(pParent);
		if(sParent.empty() || sParent == "master") break;
		pCat = pParent;
		asName = sParent;
	}
	*apCategory = pCat;
	return 0;
}

class Writer
{
public:
	std::vector<uint8_t> mvData;

	template<class T> void Put(const T& aValue)
	{
		const uint8_t *p = reinterpret_cast<const uint8_t*>(&aValue);
		mvData.insert(mvData.end(), p, p + sizeof(T));
	}
	void Str(const char *asText)
	{
		const uint32_t lLen = asText ? (uint32_t)strlen(asText) : 0;
		Put<uint8_t>(asText ? 1 : 0);
		Put(lLen);
		if(lLen) mvData.insert(mvData.end(), asText, asText + lLen);
	}
	// A vector argument FMOD accepts as NULL.
	void OptVec(const void *apVec)
	{
		Put<uint8_t>(apVec ? 1 : 0);
		Vec3 v = {0, 0, 0};
		if(apVec) memcpy(&v, apVec, sizeof(v));
		Put(v);
	}
};

class Reader
{
public:
	Reader(const uint8_t *apData, size_t alSize) : mpPos(apData), mpEnd(apData + alSize) {}

	template<class T> T Get()
	{
		T value{};
		if(mpEnd - mpPos < (long)sizeof(T)){ mbOk = false; return value; }
		memcpy(&value, mpPos, sizeof(T));
		mpPos += sizeof(T);
		return value;
	}
	// Returns false for a NULL string; asOut holds the text otherwise.
	bool Str(std::string& asOut)
	{
		const bool bPresent = Get<uint8_t>() != 0;
		const uint32_t lLen = Get<uint32_t>();
		if(mpEnd - mpPos < (long)lLen){ mbOk = false; return false; }
		asOut.assign(reinterpret_cast<const char*>(mpPos), lLen);
		mpPos += lLen;
		return bPresent;
	}
	bool OptVec(Vec3& aOut)
	{
		const bool bPresent = Get<uint8_t>() != 0;
		aOut = Get<Vec3>();
		return bPresent;
	}
	bool Ok() const { return mbOk; }

private:
	const uint8_t *mpPos, *mpEnd;
	bool mbOk = true;
};

}

#endif
