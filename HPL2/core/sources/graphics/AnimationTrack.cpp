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

#include "graphics/AnimationTrack.h"

#include "graphics/Animation.h"
#include "math/Math.h"
#include "scene/Node3D.h"

#include <algorithm>

namespace hpl {

//-----------------------------------------------------------------------

cAnimationTrack::cAnimationTrack(const tString &asName,
                                 tAnimTransformFlag aTransformFlags,
                                 cAnimation *apParent)
    : msName(asName), mlNodeIdx(-1), mTransformFlags(aTransformFlags),
      mpParent(apParent) {}

//-----------------------------------------------------------------------

void cAnimationTrack::ReserveKeyFrames(size_t alNum) {
  mvKeyFrames.reserve(alNum);
}

//-----------------------------------------------------------------------

cKeyFrame *cAnimationTrack::CreateKeyFrame(float afTime) {
  cKeyFrame frame;
  frame.time = afTime;

  // Keep the frames sorted. Usually this is the end.
  auto it = std::upper_bound(
      mvKeyFrames.begin(), mvKeyFrames.end(), afTime,
      [](float afT, const cKeyFrame &aFrame) { return afT < aFrame.time; });
  return &*mvKeyFrames.insert(it, frame);
}

//-----------------------------------------------------------------------

void cAnimationTrack::ClearKeyFrames() { mvKeyFrames.clear(); }

//-----------------------------------------------------------------------

void cAnimationTrack::ApplyToNode(cNode3D *apNode, float afTime,
                                  float afWeight) const {
  if (mvKeyFrames.empty())
    return;

  const cKeyFrame frame = GetInterpolatedKeyFrame(afTime);

  apNode->AddWeightedRotation(frame.rotation, afWeight);
  apNode->AddTranslation(frame.trans * afWeight);
}

//-----------------------------------------------------------------------

// Retail 0x10023e380: rotation = offset * frame, translation = (frame + offset)
// * weight.
void cAnimationTrack::ApplyToNodeWithOffset(
    cNode3D *apNode, float afTime, float afWeight, const cVector3f &avOffsetPos,
    const cQuaternion &aqOffsetRot) const {
  if (mvKeyFrames.empty())
    return;

  const cKeyFrame frame = GetInterpolatedKeyFrame(afTime);

  apNode->AddWeightedRotation(cMath::QuaternionMul(aqOffsetRot, frame.rotation),
                              afWeight);
  apNode->AddTranslation((frame.trans + avOffsetPos) * afWeight);
}

//-----------------------------------------------------------------------

cKeyFrame cAnimationTrack::GetInterpolatedKeyFrame(float afTime) const {
  cKeyFrame result;
  result.time = afTime;

  if (mvKeyFrames.empty()) {
    result.rotation = cQuaternion(1, 0, 0, 0);
    result.trans = 0;
    return result;
  }

  const float fTime = cMath::Clamp(afTime, 0, mpParent->GetLength());

  // The first frame that is not before the time.
  auto itB = std::lower_bound(
      mvKeyFrames.begin(), mvKeyFrames.end(), fTime,
      [](const cKeyFrame &aFrame, float afT) { return aFrame.time < afT; });

  // Outside of the frames the closest one is held. (Retail 0x10023e110 goes to
  // the first frame between the last one and the end of the animation.)
  const cKeyFrame *pHeld = nullptr;
  if (fTime >= mvKeyFrames.back().time)
    pHeld = &mvKeyFrames.back();
  else if (itB == mvKeyFrames.begin())
    pHeld = &mvKeyFrames.front();

  if (pHeld) {
    result.rotation = pHeld->rotation;
    result.trans = pHeld->trans;
    return result;
  }

  const cKeyFrame &frameA = *(itB - 1);
  const cKeyFrame &frameB = *itB;
  const float fT = (fTime - frameA.time) / (frameB.time - frameA.time);

  cQuaternion rotA = frameA.rotation;
  cQuaternion rotB = frameB.rotation;
  rotA.Normalize();
  rotB.Normalize();
  if (rotA.w < 0)
    rotA = rotA * -1.0f;
  if (rotB.w < 0)
    rotB = rotB * -1.0f;

  result.rotation = cMath::QuaternionSlerp(fT, rotA, rotB, true);
  result.trans = frameA.trans * (1 - fT) + frameB.trans * fT;
  return result;
}

} // namespace hpl
