#ifndef HPL_SPOT_CLIP_RANGE_H
#define HPL_SPOT_CLIP_RANGE_H

namespace hpl {

	struct cSpotClipRange {
		float mfNear;
		float mfFar;
	};

	// Near/far planes a spot light's projection can be built from. Maps author
	// lights with no brightness (reach 0) and with NearClipPlane 0. Either one
	// zeroes the projection's depth row, so the near plane normalizes 0/0 and the
	// frustum's bounds become NaN.
	inline cSpotClipRange GetSpotClipRange(float afNear, float afReach) {
		constexpr float kMinFar = 0.01f;
		constexpr float kMinNear = 0.001f;
		cSpotClipRange range;
		range.mfFar = afReach > kMinFar ? afReach : kMinFar;
		range.mfNear = afNear > kMinNear ? afNear : kMinNear;
		if (range.mfNear >= range.mfFar) range.mfNear = range.mfFar * 0.5f;
		return range;
	}

}
#endif // HPL_SPOT_CLIP_RANGE_H
