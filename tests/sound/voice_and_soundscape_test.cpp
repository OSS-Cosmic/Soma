#include "sound/CutoffFilter.h"
#include "LuxSoundscapeLayers.h"
#include "LuxVoiceTiming.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x) do { if(!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while(0)

// Level in dB of a tone after the filter.
static float ToneGain(float afLowPass, float afHighPass, float afFreq, int alChannels, size_t alChunk)
{
	const int lRate = 48000, lFrames = 48000;
	std::vector<int16_t> vData(lFrames * alChannels);
	for(int i=0; i<lFrames; ++i)
		for(int c=0; c<alChannels; ++c) vData[i*alChannels+c] = (int16_t)(10000 * std::sin(2*M_PI*afFreq*i/lRate));
	hpl::cCutoffFilter filter;
	filter.SetCutoffs(afLowPass, afHighPass);
	for(size_t i=0; i<(size_t)lFrames; i+=alChunk)
		filter.Process(vData.data() + i*alChannels, (int)std::min(alChunk, lFrames-i), alChannels, lRate);
	double fSum = 0;
	for(int i=lFrames/2; i<lFrames; ++i) fSum += (double)vData[i*alChannels] * vData[i*alChannels];
	return (float)(20*std::log10(std::sqrt(fSum/(lFrames/2)) / (10000/std::sqrt(2.0)) + 1e-9));
}

static bool Near(float a, float b, float e){ return std::fabs(a-b) <= e; }

int main()
{
	// Cutoffs, against what the retail FMOD library does to a tone with its low and high pass.
	CHECK(Near(ToneGain(2000, 0, 200, 1, 512), 0, 0.1f));
	CHECK(Near(ToneGain(1250, 0, 1000, 1, 512), -0.7f, 0.2f));
	CHECK(Near(ToneGain(2000, 0, 2000, 1, 512), -3, 0.2f));
	CHECK(Near(ToneGain(1250, 0, 1500, 1, 512), -7.3f, 0.2f));
	CHECK(Near(ToneGain(1250, 0, 3000, 1, 512), -30.8f, 0.3f));
	CHECK(Near(ToneGain(0, 300, 100, 2, 333), -18.7f, 0.2f));
	CHECK(Near(ToneGain(0, 300, 200, 2, 333), -5.9f, 0.2f));
	CHECK(Near(ToneGain(0, 300, 300, 2, 333), 0, 0.2f));
	CHECK(Near(ToneGain(0, 300, 400, 2, 333), 1.2f, 0.2f));
	CHECK(Near(ToneGain(0, 300, 1000, 2, 333), 0.4f, 0.2f));
	CHECK(Near(ToneGain(0, 1250, 700, 2, 333), -9.0f, 0.2f));
	CHECK(Near(ToneGain(0, 0, 500, 2, 333), 0, 0.01f));
	CHECK(ToneGain(4000, 1000, 100, 2, 333) < -35);
	CHECK(ToneGain(4000, 1000, 16000, 2, 333) < -45);
	CHECK(Near(ToneGain(22000, 0, 5000, 2, 333), 0, 0.2f));

	// One area per level; the higher priority, and of equal ones the first entered, wins.
	const std::vector<cLuxSoundscapeLayer> vLayers = { {1,0,0.5f}, {2,0,0.25f}, {2,5,1}, {2,5,1}, {3,0,0.1f} };
	CHECK((LuxPickSoundscapes(vLayers, {}) == tLuxSoundscapePick{-1,-1,-1,-1}));
	CHECK((LuxPickSoundscapes(vLayers, {1,0}) == tLuxSoundscapePick{-1,0,1,-1}));
	CHECK((LuxPickSoundscapes(vLayers, {0,1,3,2,4}) == tLuxSoundscapePick{-1,0,3,4}));
	CHECK((LuxPickSoundscapes(vLayers, {2,3,1}) == tLuxSoundscapePick{-1,-1,2,-1}));
	const tLuxSoundscapePick pick = LuxPickSoundscapes(vLayers, {0,1,4});
	CHECK(Near(LuxSoundscapeParentVolume(vLayers, pick, 0), 0.5f*0.25f*0.1f, 1e-6f));
	CHECK(Near(LuxSoundscapeParentVolume(vLayers, pick, 1), 0.25f*0.1f, 1e-6f));
	CHECK(Near(LuxSoundscapeParentVolume(vLayers, pick, 3), 1, 1e-6f));

	// End of a voice sound. Events (the effects) have no known length.
	const cLuxVoiceTrack over, event = {true, 0, 0}, early = {true, 1, 3}, late = {true, 2.8, 3};
	CHECK(LuxVoiceSoundDone(over, event, false, 0));	// The effect goes on under the next line
	CHECK(!LuxVoiceSoundDone(over, event, true, 0));	// Voice over first: wait for the effect
	CHECK(!LuxVoiceSoundDone(early, over, true, 0));	// Effect over first, or none: the voice is not cut
	CHECK(!LuxVoiceSoundDone(late, over, true, 0));
	CHECK(LuxVoiceSoundDone(over, over, true, 0));
	CHECK(!LuxVoiceSoundDone(event, over, true, 0.5f));	// Stand-in for a missing voice: no length either
	CHECK(!LuxVoiceSoundDone(early, over, false, 0.5f));
	CHECK(LuxVoiceSoundDone(late, over, false, 0.5f));	// Positive end padding ends it early
	CHECK(!LuxVoiceSoundDone(late, over, false, -0.5f));
	CHECK(!LuxVoiceSoundDone(late, event, true, 0.5f));

	std::printf("voice filter, soundscape layers and voice timing: PASS\n");
	return 0;
}
