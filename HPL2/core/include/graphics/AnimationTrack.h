/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef HPL_ANIMATION_TRACK_H
#define HPL_ANIMATION_TRACK_H

#include "math/MathTypes.h"
#include "graphics/GraphicsTypes.h"
#include "system/SystemTypes.h"

#include <vector>

namespace hpl {

	class cAnimation;
	class cNode3D;

	class cAnimationTrack
	{
	public:
		cAnimationTrack(const tString &asName, tAnimTransformFlag aTransformFlags, cAnimation *apParent);

		void ReserveKeyFrames(size_t alNum);

		/**
		 * Creates a new key frame. These should be added in sequential order.
		 * \param afTime the time for the key frame.
		 * \return The frame, valid until the next one is created.
		 */
		cKeyFrame* CreateKeyFrame(float afTime);
		void ClearKeyFrames();
		
		inline cKeyFrame* GetKeyFrame(int alIndex){ return &mvKeyFrames[alIndex];}
		inline int GetKeyFrameNum() const { return (int) mvKeyFrames.size();}

		inline tAnimTransformFlag GetTransformFlags() const { return mTransformFlags;}
		
		/**
		 * Apply the animation to a node. The method uses Node->AddXXX() so Update matrix must be called
		 * for the transformation to be applied.
		 * \param apNode The node with it's base pose
		 * \param afTime The time at which to apply the animation
		 * \param afWeight The weight of the animation, a value from 0 to 1.
		 */
		void ApplyToNode(cNode3D* apNode, float afTime, float afWeight) const;
		/** ApplyToNode with the key frame first moved by a world offset (retail ApplyToNodeWithOffset). */
		void ApplyToNodeWithOffset(cNode3D* apNode, float afTime, float afWeight, const cVector3f& avOffsetPos, const cQuaternion& aqOffsetRot) const;

		/**
		 * Get a KeyFrame that contains an interpolated value.
		 * \param afTime The time from which to create the key frame.
		 */
		cKeyFrame GetInterpolatedKeyFrame(float afTime) const;

		const tString& GetName() const { return msName;}
		
		void SetNodeIndex(int alIndex){ mlNodeIdx = alIndex;}
		int GetNodeIndex() const { return mlNodeIdx;}

	private:
		tString msName;

		int mlNodeIdx;

		std::vector<cKeyFrame> mvKeyFrames; // Sorted by time
		tAnimTransformFlag mTransformFlags;

		cAnimation* mpParent;
	};

};
#endif // HPL_ANIMATION_TRACK_H
