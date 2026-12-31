// The bars on screens are scaled for what FMOD Ex' Channel::getSpectrum gives. The expected
// values were measured with the original game's FMOD 4.44.62 (48 kHz mix, 64 bands, rectangle window).
#include "sound/SoundSpectrum.h"

#include <cstdio>
#include <cstdlib>

using hpl::cSoundSpectrum;

static std::vector<int16_t> Tone(int alFrames, int alRate, std::vector<std::pair<float, float>> avChannels)
{
	std::vector<int16_t> v;
	for(int i=0; i<alFrames; ++i)
		for(auto [freq, amp] : avChannels)
			v.push_back((int16_t)std::lround(32767 * amp * (freq > 0 ? std::sin(2*3.14159265358979*freq*i/alRate) : 1.0)));
	return v;
}

static void Expect(const char *asName, float afValue, float afWanted, float afTolerance)
{
	if(std::abs(afValue - afWanted) <= afTolerance) return;
	std::fprintf(stderr, "%s: %f instead of %f\n", asName, afValue, afWanted);
	std::exit(1);
}

int main()
{
	std::vector<float> v;
	auto Calc = [&](const std::vector<int16_t>& avPCM, int alChannels, float afStep){
		cSoundSpectrum::Calc(avPCM.data(), (int)avPCM.size()/alChannels, alChannels, afStep, 64, v);
		if(v.size() != 64) std::exit(1);
	};

	Calc(Tone(1000, 48000, {{1500, 0.5f}}), 1, 1);
	Expect("1500 Hz", v[4], 0.6249f, 0.001f);
	Expect("1500 Hz, next band", v[5], 0, 0.001f);

	Calc(Tone(1000, 44100, {{1500, 0.5f}}), 1, 44100/48000.0f);
	Expect("44.1 kHz file", v[4], 0.6225f, 0.003f);

	Calc(Tone(1000, 48000, {{0, 0.5f}}), 1, 1);
	Expect("limited to 1", v[0], 1, 0.0001f);

	Calc(Tone(1000, 48000, {{1500, 0.5f}, {3000, 0.25f}}), 2, 1);
	Expect("left, averaged", v[4], 0.6249f/2, 0.001f);
	Expect("right, averaged", v[8], 0.3124f/2, 0.001f);

	Calc(Tone(1000, 48000, {{1500, 0.5f}}), 1, 0.5f);
	Expect("half speed is an octave down", v[2], 0.6249f, 0.003f);

	Calc(Tone(3, 48000, {{0, 0.5f}}), 1, 1); // Silence before the start of the sound
	Expect("start of a sound", v[0], 0.5f*3*2.5f/128, 0.001f);

	Calc({}, 1, 1);
	Expect("no sound", v[0], 0, 0);
	cSoundSpectrum::Calc(nullptr, 0, 1, 1, 50, v);
	if(v.size() != 50) return 1;
}
