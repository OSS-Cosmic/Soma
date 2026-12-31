#ifndef HPL_SPEED_LIMIT_H
#define HPL_SPEED_LIMIT_H

#include <cmath>

namespace hpl {

	// Factor that brings the velocity (x, y, z) down to afMaxSpeed. 1 when it is
	// already within the limit, or when there is no limit (0).
	inline float SpeedLimitScale(float x, float y, float z, float afMaxSpeed)
	{
		if (afMaxSpeed <= 0) return 1;
		const float fSqrSpeed = x*x + y*y + z*z;
		if (fSqrSpeed <= afMaxSpeed * afMaxSpeed) return 1;
		return afMaxSpeed / std::sqrt(fSqrSpeed);
	}

}
#endif
