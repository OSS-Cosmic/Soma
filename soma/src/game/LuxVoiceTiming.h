#ifndef LUX_VOICE_TIMING_H
#define LUX_VOICE_TIMING_H

// When a sound of a voice line is over. Free of engine types so it can be tested alone.

struct cLuxVoiceTrack
{
	bool mbPlaying = false;            // false: ended, or never there
	double mfElapsed = 0, mfTotal = 0; // total 0: unknown (sound events)
};

// A positive end padding ends the track that much before its end.
inline bool LuxVoiceTrackDone(const cLuxVoiceTrack& aTrack, float afEndPadding)
{
	if(aTrack.mbPlaying == false) return true;
	return afEndPadding > 0 && aTrack.mfTotal > 0 && aTrack.mfTotal - aTrack.mfElapsed < afEndPadding;
}

// The effect often runs under several lines, the last of which ends after it. It
// may be over before that line is, which must still be heard to its end.
inline bool LuxVoiceSoundDone(const cLuxVoiceTrack& aVoice, const cLuxVoiceTrack& aEffect,
							  bool abEndsAfterEffect, float afEndPadding)
{
	return LuxVoiceTrackDone(aVoice, afEndPadding) &&
		   (abEndsAfterEffect == false || LuxVoiceTrackDone(aEffect, afEndPadding));
}

#endif // LUX_VOICE_TIMING_H
