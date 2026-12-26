#ifndef HPL_CUTOFF_FILTER_H
#define HPL_CUTOFF_FILTER_H

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace hpl {

	/**
	 * Low and high pass (12 dB per octave each) over 16 bit interleaved sound. OpenAL's own
	 * filters have a fixed corner frequency, so streams are filtered as they are decoded.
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

		void Reset(){ for(auto& side : mvState) for(cState& s : side) s = cState(); }

		void Process(int16_t *apData, int alFrames, int alChannels, int alRate)
		{
			if(alChannels < 1 || alChannels > kMaxChannels || alRate <= 0) return;
			const cCoeffs vCoeffs[2] = { Calc(mfLowPass, alRate, false), Calc(mfHighPass, alRate, true) };
			for(int side=0; side<2; ++side)
				if(vCoeffs[side].mbActive==false) for(cState& s : mvState[side]) s = cState();
			if(vCoeffs[0].mbActive==false && vCoeffs[1].mbActive==false) return;

			for(int i=0; i<alFrames; ++i)
				for(int c=0; c<alChannels; ++c)
				{
					int16_t& lSample = apData[i*alChannels + c];
					float x = lSample;
					for(int side=0; side<2; ++side)
						if(vCoeffs[side].mbActive) x = mvState[side][c].Step(vCoeffs[side], x);
					lSample = (int16_t)std::lround(std::clamp(x, -32768.0f, 32767.0f));
				}
		}

	private:
		static constexpr int kMaxChannels = 2;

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

		static cCoeffs Calc(float afCutoff, int alRate, bool abHighPass)
		{
			cCoeffs c;
			if(afCutoff <= 0) return c;
			if(abHighPass==false && afCutoff >= alRate*0.49f) return c; // Lets everything through
			const float w = 2*3.14159265f * std::clamp(afCutoff, 10.0f, alRate*0.49f) / alRate;
			const float cw = std::cos(w), alpha = std::sin(w) * 0.70710678f; // Q = 1/sqrt(2)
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
		cState mvState[2][kMaxChannels];
	};
}

#endif // HPL_CUTOFF_FILTER_H
