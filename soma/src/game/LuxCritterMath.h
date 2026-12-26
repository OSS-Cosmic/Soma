#ifndef LUX_CRITTER_MATH_H
#define LUX_CRITTER_MATH_H

// Engine-free pieces of retail SOMA's cLuxCritter / cLuxBackboneTail, kept
// apart so tests/gameplay can check them without the engine.

#include <cmath>
#include <cstddef>

namespace luxcritter {

// cLuxCritter::Move_ChangeMaxSpeed (0xa0e2d0): linear approach, no overshoot.
inline float ChangeMaxSpeed(float current, float goal, float acc, float dt) {
  if (current == goal) return current;
  const float step = acc * dt;
  if (current > goal) {
    current -= step;
    return goal > current ? goal : current;
  }
  current += step;
  return current > goal ? goal : current;
}

// Euler angles (cMath::MatrixRotate, XYZ order) whose +Z axis is the direction.
inline void AnglesFromDir(float x, float y, float z, float &pitch, float &yaw) {
  yaw = std::atan2(x, z);
  pitch = std::atan2(-y, std::sqrt(x * x + z * z));
}

// MatrixRotate((pitch, yaw, 0), XYZ) * (0,0,1).
inline void ForwardFromAngles(float pitch, float yaw, float out[3]) {
  out[0] = std::sin(yaw) * std::cos(pitch);
  out[1] = -std::sin(pitch);
  out[2] = std::cos(yaw) * std::cos(pitch);
}

// Scale a vector down to maxLength (cLuxCritter::UpdateMovement velocity clamp).
inline void ClampLength(float v[3], float maxLength) {
  const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + 0.0001f;
  if (length <= maxLength) return;
  for (int i = 0; i < 3; ++i) v[i] = v[i] / length * maxLength;
}

// Removes the part of v along push (cLuxCritterShapeCallback, both steps).
inline void RemovePushDir(float v[3], const float push[3]) {
  const float length = std::sqrt(push[0] * push[0] + push[1] * push[1] + push[2] * push[2]);
  if (length <= 1e-8f) return;
  const float n[3] = {push[0] / length, push[1] / length, push[2] / length};
  const float along = n[0] * v[0] + n[1] * v[1] + n[2] * v[2];
  for (int i = 0; i < 3; ++i) v[i] -= n[i] * along;
}

// Gravity velocity after the shape was pushed out of the ground: a small push
// means it rests, a larger one leaves the part along the ground normal.
inline void GravityPushResponse(float gravity[3], const float push[3], const float groundNormal[3]) {
  if (push[0] * push[0] + push[1] * push[1] + push[2] * push[2] < 0.01f) {
    gravity[0] = gravity[1] = gravity[2] = 0;
    return;
  }
  RemovePushDir(gravity, push);
  const float along = gravity[0] * groundNormal[0] + gravity[1] * groundNormal[1] + gravity[2] * groundNormal[2];
  for (int i = 0; i < 3; ++i) gravity[i] = groundNormal[i] * along;
}

// Flocking separation from one neighbour: away from it, falling off with distance.
inline void SeparationTerm(const float delta[3], float mul, float out[3]) {
  float length = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]) + 0.0001f;
  length *= length;
  for (int i = 0; i < 3; ++i) out[i] = delta[i] / length * mul;
}

// Backbone trail lookup. Distances run newest (index 0) to oldest and grow.
// Returns the newer entry of the pair around boneDistance (-1: the current
// orientation) and the blend towards the older one.
inline int TrailSample(const float *distances, size_t count, float boneDistance, float &blend) {
  blend = 0;
  if (count == 0) return -1;
  size_t older = count;
  for (size_t i = 0; i < count; ++i)
    if (distances[i] >= boneDistance) { older = i; break; }
  if (older == count) return (int)count - 1; // older than the whole trail
  const float newerDistance = older == 0 ? 0.0f : distances[older - 1];
  const float span = distances[older] - newerDistance;
  if (span >= 0.00001f) blend = (boneDistance - newerDistance) / span;
  return (int)older - 1;
}

} // namespace luxcritter

#endif // LUX_CRITTER_MATH_H
