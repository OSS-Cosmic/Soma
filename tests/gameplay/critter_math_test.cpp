// Regression tests for the engine-free critter / backbone tail math.
#include "LuxCritterMath.h"

#include <cassert>
#include <cmath>

using namespace luxcritter;

static bool Near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) < eps; }

int main() {
  // Max speed approaches the goal linearly and never overshoots.
  assert(Near(ChangeMaxSpeed(1.0f, 4.5f, 2.0f, 0.5f), 2.0f));
  assert(Near(ChangeMaxSpeed(4.0f, 4.5f, 2.0f, 0.5f), 4.5f));
  assert(Near(ChangeMaxSpeed(5.0f, 4.5f, 2.0f, 0.1f), 4.8f));
  assert(Near(ChangeMaxSpeed(4.6f, 4.5f, 2.0f, 0.5f), 4.5f));
  float speed = 0;
  for (int i = 0; i < 100; ++i) speed = ChangeMaxSpeed(speed, 3.0f, 1.0f, 0.1f);
  assert(Near(speed, 3.0f));

  // Angles and forward are inverse of each other.
  const float dirs[][3] = {{0, 0, 1}, {1, 0, 0}, {0, 0, -1}, {0.6f, 0.0f, 0.8f}, {0.36f, 0.8f, 0.48f}, {-0.48f, -0.6f, 0.64f}};
  for (const float *d : dirs) {
    float pitch, yaw, forward[3];
    AnglesFromDir(d[0], d[1], d[2], pitch, yaw);
    ForwardFromAngles(pitch, yaw, forward);
    for (int i = 0; i < 3; ++i) assert(Near(forward[i], d[i]));
  }

  // Velocity clamp keeps direction and leaves slow vectors alone.
  float fast[3] = {6, 0, 8};
  ClampLength(fast, 5);
  assert(Near(fast[0], 3, 1e-3f) && Near(fast[2], 4, 1e-3f));
  float slow[3] = {0.3f, 0, 0.4f};
  ClampLength(slow, 5);
  assert(Near(slow[0], 0.3f) && Near(slow[2], 0.4f));

  // Pushed by a wall: only the part into it is lost.
  float wanted[3] = {3, 0, 4};
  const float wallPush[3] = {-0.2f, 0, 0}, noPush[3] = {0, 0, 0};
  RemovePushDir(wanted, wallPush);
  assert(Near(wanted[0], 0) && Near(wanted[2], 4));
  RemovePushDir(wanted, noPush);
  assert(Near(wanted[2], 4));

  // Gravity: rests on a small push, loses the pushed direction on a big one.
  const float up[3] = {0, 1, 0};
  float gravity[3] = {0, -2, 0};
  const float restPush[3] = {0, 0.05f, 0}, floorPush[3] = {0, 0.5f, 0}, sidePush[3] = {0.5f, 0, 0};
  GravityPushResponse(gravity, sidePush, up);
  assert(Near(gravity[0], 0) && Near(gravity[1], -2));
  GravityPushResponse(gravity, floorPush, up);
  assert(Near(gravity[1], 0));
  gravity[1] = -2;
  GravityPushResponse(gravity, restPush, up);
  assert(gravity[1] == 0);

  // Separation pushes away from the neighbour, harder when closer.
  float nearPush[3], farPush[3];
  const float nearDelta[3] = {0.5f, 0, 0}, farDelta[3] = {2, 0, 0};
  SeparationTerm(nearDelta, 1, nearPush);
  SeparationTerm(farDelta, 1, farPush);
  assert(nearPush[0] > farPush[0] && farPush[0] > 0);
  const float zero[3] = {0, 0, 0};
  SeparationTerm(zero, 1, nearPush);
  assert(std::isfinite(nearPush[0]));

  // Trail lookup: newest first, distances growing.
  const float trail[] = {0.0f, 0.2f, 0.6f};
  float blend = -1;
  assert(TrailSample(trail, 0, 0.1f, blend) == -1 && blend == 0);
  assert(TrailSample(trail, 3, 0.0f, blend) == -1 && blend == 0);    // head: current orientation
  assert(TrailSample(trail, 3, 0.1f, blend) == 0 && Near(blend, 0.5f));
  assert(TrailSample(trail, 3, 0.5f, blend) == 1 && Near(blend, 0.75f));
  assert(TrailSample(trail, 3, 0.6f, blend) == 1 && Near(blend, 1.0f));
  assert(TrailSample(trail, 3, 5.0f, blend) == 2 && blend == 0);     // past the end: oldest
  const float fresh[] = {0.3f};
  assert(TrailSample(fresh, 1, 0.15f, blend) == -1 && Near(blend, 0.5f)); // between now and the entry
  return 0;
}
