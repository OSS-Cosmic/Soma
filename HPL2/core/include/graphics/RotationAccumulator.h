#ifndef HPL_ROTATION_ACCUMULATOR_H
#define HPL_ROTATION_ACCUMULATOR_H

#include "math/Quaternion.h"

#include <cmath>

namespace hpl {

	/**
	 * Weighted sum of the rotations that blended animations give one node (retail SOMA
	 * cNode3D::AddRotation / NormalizeRotation).
	 *
	 * Composing slerp(identity, q, weight) per animation instead is order dependent, and
	 * swings the wrong way when the rotations are large (global space root bones).
	 */
	class cRotationAccumulator
	{
	public:
		void Add(const cQuaternion& aqRot, float afWeight)
		{
			// q and -q are the same rotation: add the one on the side of the sum.
			const float fDot = mfW*aqRot.w + mfX*aqRot.v.x + mfY*aqRot.v.y + mfZ*aqRot.v.z;
			const float fMul = fDot < 0 ? -afWeight : afWeight;
			mfW += aqRot.w * fMul;
			mfX += aqRot.v.x * fMul;
			mfY += aqRot.v.y * fMul;
			mfZ += aqRot.v.z * fMul;
			mfWeight += afWeight;
		}

		bool IsEmpty() const { return mfWeight <= 0; }

		/** Returns the blended rotation and clears the sum. Weight missing up to 1 counts as no rotation. */
		cQuaternion Resolve()
		{
			if(mfWeight < 1.0f) mfW += mfW < 0 ? mfWeight - 1.0f : 1.0f - mfWeight;

			const float fLength = std::sqrt(mfW*mfW + mfX*mfX + mfY*mfY + mfZ*mfZ);
			const cQuaternion qRot = fLength > 1e-6f ?
				cQuaternion(mfW/fLength, mfX/fLength, mfY/fLength, mfZ/fLength) : cQuaternion(1,0,0,0);

			*this = cRotationAccumulator();
			return qRot;
		}

	private:
		float mfW = 0, mfX = 0, mfY = 0, mfZ = 0;
		float mfWeight = 0;
	};

};
#endif // HPL_ROTATION_ACCUMULATOR_H
