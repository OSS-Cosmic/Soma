#ifndef LUX_ENTITY_MESSAGE_H
#define LUX_ENTITY_MESSAGE_H

#include "LuxBase.h"
#include <cstdint>

// HPL3 eLuxEntityMessage (script enum values).
enum eLuxEntityMessage
{
	eLuxEntityMessage_MoveToPos = 0,
	eLuxEntityMessage_StuckCounterIsAtMax = 1,
	eLuxEntityMessage_EndOfPath = 2,
	eLuxEntityMessage_AnimationOver = 3,
	eLuxEntityMessage_AnimationMessageEvent = 13,
	eLuxEntityMessage_SoundHeard = 4,
	eLuxEntityMessage_TurningDone = 5,
	eLuxEntityMessage_StopTurning = 6,
	eLuxEntityMessage_ProceduralAnimPause = 7,
	eLuxEntityMessage_PlayerDetected = 8,
	eLuxEntityMessage_PlayerUndetected = 9,
	eLuxEntityMessage_PlayerDead = 10,
	eLuxEntityMessage_AtTrackNode = 11,
	eLuxEntityMessage_EndOfTrack = 12,
	eLuxEntityMessage_HitByProp = 16, // mvX: speed, mass, 0
	eLuxEntityMessage_SensesDeactivated = 17,
	eLuxEntityMessage_NearDoor = 18,
};

// One message and its data (script class cLuxEntityMessageData).
struct cLuxEntityMessage
{
	explicit cLuxEntityMessage(int alId, int alX=0, const tString& asX="") : mlId(alId), mlX(alX), msX(asX) {}

	int mlId;
	cVector3f mvX = 0;
	int mlX;
	uint64_t mID = ~0ull; // script tID, invalid by default
	tString msX;
};

#endif // LUX_ENTITY_MESSAGE_H
