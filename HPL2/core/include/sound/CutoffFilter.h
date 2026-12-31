#ifndef HPL_CUTOFF_FILTER_H
#define HPL_CUTOFF_FILTER_H

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace hpl {

	/**
	 * Low and high pass over 16 bit interleaved sound, with the response of the FMOD filters
	 * retail puts on voices (resonance 1): the low pass falls 24 dB per octave and is 3 dB down
	 * at the cutoff, the high pass falls 12 dB per octave and is 0 dB there, 1.2 dB up just above.
	 * OpenAL's own filters have a fixed corner frequency, so streams are filtered as they are decoded.
	 * The cutoffs may be set from another thread than the one that decodes.
	 */
	class cCutoffFilter
	{
	public:
		/** In Hz, 0 turns that side off. */
		void SetCutoffs(float afLowPass, float afHighPass)
		{
			mfLowPass = afLowPass;
			mfHighPass = afHighPass;
		}
		bool IsActive() const { return mfLowPass > 0 || mfHighPass > 0; }

		void Reset(){ for(auto& stage : mvState) for(cState& s : stage) s = cState(); }

		void Process(int16_t *apData, int alFrames, int alChannels, int alRate)
		{
			if(alChannels < 1 || alChannels > kMaxChannels || alRate <= 0) return;
			const float fLowPass = mfLowPass, fHighPass = mfHighPass;
			const cCoeffs vCoeffs[kStages] = {
				Calc(fLowPass, alRate, false, 0.54119610f), Calc(fLowPass, alRate, false, 1.30656296f), // 4th order Butterworth
				Calc(fHighPass, alRate, true, 1.0f)
			};
			bool bActive = false;
			for(int stage=0; stage<kStages; ++stage)
			{
				if(vCoeffs[stage].mbActive) bActive = true;
				else for(cState& s : mvState[stage]) s = cState();
			}
			if(bActive==false) return;

			for(int i=0; i<alFrames; ++i)
				for(int c=0; c<alChannels; ++c)
				{
					int16_t& lSample = apData[i*alChannels + c];
					float x = lSample;
					for(int stage=0; stage<kStages; ++stage)
						if(vCoeffs[stage].mbActive) x = mvState[stage][c].Step(vCoeffs[stage], x);
					lSample = (int16_t)std::lround(std::clamp(x, -32768.0f, 32767.0f));
				}
		}

	private:
		static constexpr int kMaxChannels = 2;
		static constexpr int kStages = 3;

		struct cCoeffs { bool mbActive=false; float b0=1, b1=0, b2=0, a1=0, a2=0; };
		struct cState
		{
			float z1=0, z2=0;
			float Step(const cCoeffs& c, float x)
			{
				const float y = c.b0*x + z1;
				z1 = c.b1*x - c.a1*y + z2;
				z2 = c.b2*x - c.a2*y;
				return y;
			}
		};

		static cCoeffs Calc(float afCutoff, int alRate, bool abHighPass, float afQ)
		{
			cCoeffs c;
			if(afCutoff <= 0) return c;
			if(abHighPass==false && afCutoff >= alRate*0.49f) return c; // Lets everything through
			const float w = 2*3.14159265f * std::clamp(afCutoff, 10.0f, alRate*0.49f) / alRate;
			const float cw = std::cos(w), alpha = std::sin(w) / (2*afQ);
			const float a0 = 1 + alpha;
			const float edge = (abHighPass ? 1 + cw : 1 - cw) / a0;
			c.mbActive = true;
			c.b0 = c.b2 = edge*0.5f;
			c.b1 = abHighPass ? -edge : edge;
			c.a1 = -2*cw / a0;
			c.a2 = (1 - alpha) / a0;
			return c;
		}

		std::atomic<float> mfLowPass{0}, mfHighPass{0};
		cState mvState[kStages][kMaxChannels];
	};
}

#endif // HPL_CUTOFF_FILTER_H
