#include "sound/CutoffFilter.h"
#include "LuxSoundscapeLayers.h"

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
	// Cutoffs: -3 dB at the corner, 12 dB per octave beyond it, flat on the other side.
	CHECK(Near(ToneGain(2000, 0, 2000, 1, 512), -3, 0.3f));
	CHECK(Near(ToneGain(2000, 0, 200, 1, 512), 0, 0.1f));
	CHECK(Near(ToneGain(2000, 0, 8000, 1, 512), -24.5f, 1.5f));
	CHECK(Near(ToneGain(0, 1000, 1000, 2, 333), -3, 0.3f));
	CHECK(Near(ToneGain(0, 1000, 250, 2, 333), -24, 1));
	CHECK(Near(ToneGain(0, 1000, 8000, 2, 333), 0, 0.2f));
	CHECK(Near(ToneGain(0, 0, 500, 2, 333), 0, 0.01f));
	CHECK(ToneGain(4000, 1000, 100, 2, 333) < -35);
	CHECK(ToneGain(4000, 1000, 16000, 2, 333) < -22);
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

	std::printf("voice filter and soundscape layers: PASS\n");
	return 0;
}
