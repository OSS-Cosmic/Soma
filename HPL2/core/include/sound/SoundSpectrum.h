#ifndef HPL_SOUND_SPECTRUM_H
#define HPL_SOUND_SPECTRUM_H

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace hpl {

	/**
	 * What FMOD Ex' Channel::getSpectrum gives (rectangle window) for 16 bit interleaved sound,
	 * averaged over the channels as retail's cFmodSoundChannel::GetAverageSpectrum. Scripts scale
	 * their bars for these values. Volume has no part in it: FMOD measures before it is applied.
	 */
	class cSoundSpectrum
	{
	public:
		/** Rate of the mix that is measured: band i is around i * kMixRate / (2 * number of bands) Hz. */
		static constexpr int kMixRate = 48000;

		/** FMOD's own limits. */
		static bool IsValidSize(int alBands) { return alBands >= 64 && alBands <= 8192 && (alBands & (alBands-1)) == 0; }

		/** Sound needed before the position that is measured. afStep is file frames per mixed frame. */
		static int GetNeededFrames(int alBands, float afStep) { return (int)std::ceil(2*alBands * afStep) + 2; }

		/** apData ends at the position that is measured. avOut gets alBands values from 0 to 1. */
		static void Calc(const int16_t *apData, int alFrames, int alChannels, float afStep, int alBands, std::vector<float>& avOut)
		{
			avOut.assign(std::max(alBands, 0), 0.0f);
			if(IsValidSize(alBands)==false || alFrames < 1 || alChannels < 1 || afStep <= 0) return;

			const int lSize = 2*alBands;
			std::vector<std::complex<float>> vBuffer(lSize);
			for(int c=0; c<alChannels; ++c)
			{
				for(int i=0; i<lSize; ++i)
				{
					const float fPos = (alFrames-1) - (lSize-1-i)*afStep;
					const int lPos = (int)std::floor(fPos);
					auto get = [&](int alFrame){ return alFrame < 0 ? 0.0f : apData[std::min(alFrame, alFrames-1)*alChannels + c] / 32768.0f; };
					const float t = fPos - lPos;
					vBuffer[i] = get(lPos)*(1-t) + get(lPos+1)*t;
				}
				FFT(vBuffer);
				for(int i=0; i<alBands; ++i)
					avOut[i] += std::min(std::abs(vBuffer[i]) * 2.5f / lSize, 1.0f) / alChannels;
			}
		}

	private:
		static void FFT(std::vector<std::complex<float>>& avX)
		{
			const size_t n = avX.size();
			for(size_t i=1, j=0; i<n; ++i)
			{
				size_t bit = n >> 1;
				for(; j & bit; bit >>= 1) j ^= bit;
				j ^= bit;
				if(i < j) std::swap(avX[i], avX[j]);
			}
			for(size_t len=2; len<=n; len<<=1)
				for(size_t k=0; k<len/2; ++k)
				{
					const std::complex<float> w = std::polar(1.0f, -2*3.14159265f*k/len);
					for(size_t i=k; i<n; i+=len)
					{
						const std::complex<float> a = avX[i], b = avX[i + len/2]*w;
						avX[i] = a + b;
						avX[i + len/2] = a - b;
					}
				}
		}
	};
}

#endif // HPL_SOUND_SPECTRUM_H
