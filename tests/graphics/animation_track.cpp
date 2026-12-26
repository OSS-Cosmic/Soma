// cAnimationTrack: key frames stay sorted by time, and a time outside of them
// holds the closest one.

#include "graphics/Animation.h"
#include "graphics/AnimationTrack.h"

#include <cmath>

#include "utest.h"

UTEST_MAIN()

using namespace hpl;

namespace {
struct TrackFixture {
  cAnimation animation{"test", _W("test"), "test"};
  cAnimationTrack *track;

  TrackFixture() {
    animation.SetLength(4);
    track = animation.CreateTrack("bone", 0);
  }
  // The translation tells the frames apart.
  void Add(float afTime, float afX, const cQuaternion &aqRot = cQuaternion(1, 0, 0, 0)) {
    cKeyFrame *pFrame = track->CreateKeyFrame(afTime);
    pFrame->trans = cVector3f(afX, 0, 0);
    pFrame->rotation = aqRot;
  }
  float X(float afTime) { return track->GetInterpolatedKeyFrame(afTime).trans.x; }
};
} // namespace

UTEST(AnimationTrack, FramesAreSortedAndEqualTimesKeepTheirOrder) {
  TrackFixture f;
  f.Add(2, 20);
  f.Add(1, 10);
  f.Add(3, 30);
  f.Add(2, 21);
  f.Add(-1, -10);
  f.Add(3, 31);

  const float vX[] = {-10, 10, 20, 21, 30, 31};
  ASSERT_EQ(6, f.track->GetKeyFrameNum());
  for (int i = 0; i < 6; ++i)
    EXPECT_EQ(vX[i], f.track->GetKeyFrame(i)->trans.x);
}

UTEST(AnimationTrack, NoFramesGiveNoTransform) {
  TrackFixture f;
  const cKeyFrame frame = f.track->GetInterpolatedKeyFrame(1);
  EXPECT_EQ(0.0f, frame.trans.x);
  EXPECT_EQ(1.0f, frame.rotation.w);
}

UTEST(AnimationTrack, OneFrameIsAlwaysHeld) {
  TrackFixture f;
  f.Add(1, 10);
  for (float fTime : {0.0f, 1.0f, 2.0f, 4.0f})
    EXPECT_EQ(10.0f, f.X(fTime));
}

UTEST(AnimationTrack, TimesInsideAndOutsideOfTheFrames) {
  TrackFixture f;
  f.Add(1, 10);
  f.Add(2, 20);
  f.Add(3, 40);

  EXPECT_EQ(10.0f, f.X(-1));
  EXPECT_EQ(10.0f, f.X(0.5f)); // before the first
  EXPECT_EQ(10.0f, f.X(1));
  EXPECT_EQ(15.0f, f.X(1.5f));
  EXPECT_EQ(20.0f, f.X(2));
  EXPECT_EQ(30.0f, f.X(2.5f));
  EXPECT_EQ(40.0f, f.X(3));
  EXPECT_EQ(40.0f, f.X(3.5f)); // after the last, before the end
  EXPECT_EQ(40.0f, f.X(9));
}

UTEST(AnimationTrack, FramesAfterTheEndAreNotReached) {
  TrackFixture f;
  f.Add(0, 0);
  f.Add(8, 80); // the animation is 4 long
  EXPECT_EQ(40.0f, f.X(8));
}

UTEST(AnimationTrack, RotationTakesTheShortWay) {
  TrackFixture f;
  const float fHalf = std::sqrt(0.5f);
  f.Add(0, 0);
  f.Add(2, 0, cQuaternion(-fHalf, -fHalf, 0, 0)); // 90 degrees, negated
  const cQuaternion qRot = f.track->GetInterpolatedKeyFrame(1).rotation;
  EXPECT_NEAR(std::cos(0.3926991f), qRot.w, 1e-5f); // 45 degrees
  EXPECT_NEAR(std::sin(0.3926991f), qRot.v.x, 1e-5f);
}
