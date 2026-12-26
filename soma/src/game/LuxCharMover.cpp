#include "LuxComponentMath.h"
#include "LuxEntity.h"
#include "LuxEntityComponent.h"
#include "LuxMap.h"
#include "LuxPathfinder.h"
#include "LuxProp_Script.h"
#include "graphics/BoneState.h"
#include "impl/Reflection.h"
#include "math/Math.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsWorld.h"
#include "scene/MeshEntity.h"
#include "system/Trace.h"
#include <cmath>

using luxcomponent::Pi;

iCharacterBody *cLuxCharMover::GetCharBody() {
  if (mpCharBody) return mpCharBody;
  auto *agent = dynamic_cast<cLuxProp_Script *>(mpEntity);
  return agent ? agent->GetAgentCharBody() : nullptr;
}

void cLuxCharMover::LoadFromVariables(cResourceVarsObject *apVars) {
  if (!apVars) return;
  mvAnimNames[eMoveState_Backward] = apVars->GetVarString("CharMover_BackwardAnim", "");
  mvAnimNames[eMoveState_Idle] = apVars->GetVarString("CharMover_IdleAnim", "");
  mvAnimNames[eMoveState_Walk] = apVars->GetVarString("CharMover_WalkAnim", "");
  mvAnimNames[eMoveState_Run] = apVars->GetVarString("CharMover_RunAnim", "");
  SetupIdleExtra(apVars->GetVarString("CharMover_IdleExtraAnim", ""),
                 apVars->GetVarFloat("CharMover_IdleExtraMinWait", 0),
                 apVars->GetVarFloat("CharMover_IdleExtraMaxWait", 0),
                 apVars->GetVarBool("CharMover_IdleExtraPauseProcedural", false));
  mlMoveState = eMoveState_None;
}

// Order as retail cLuxCharMover::OnUpdate.
void cLuxCharMover::Update(float dt) {
  auto *body = GetCharBody();
  if (!body || dt <= 0 || !std::isfinite(dt)) return;
  mfTimeStep = dt;

  UpdateAvoidance(body, dt);
  const float mul = CalculateSpeedMul(dt);
  body->SetMaxPositiveMoveSpeed(eCharDir_Forward, mfMaxForwardSpeed * mul);
  body->SetMaxNegativeMoveSpeed(eCharDir_Forward, -mfMaxBackwardSpeed * mul);
  UpdateStuckCounter(body, dt);
  UpdateTurning(body, dt);
  UpdateRoll(body, dt);
  UpdateMoveAnimation(body, dt);
  UpdateIdleExtra(dt);
}

//////////////////////////////////////////////////////////////////////////
// MOVING
//////////////////////////////////////////////////////////////////////////

void cLuxCharMover::MoveToPos(const cVector3f &avPos, bool abSlowDown) {
  auto *body = GetCharBody();
  if (!body) return;
  if (auto *agent = dynamic_cast<cLuxProp_Script *>(mpEntity)) agent->EnableNavigation();

  mvMoveGoal = avPos;
  cVector3f delta = avPos - body->GetPosition();
  if (!mbUse3D) delta.y = 0;
  const float distance = delta.Length();

  // Steer around obstacles, but not past a goal that is already close.
  cVector3f target = avPos + mvAvoidance * std::min(1.0f, distance / (2 * body->GetSize().x + 2));
  const bool wasTurning = mbTurning;
  const cVector2f angles = AnglesToPos(body, target);
  mfGoalPitch = angles.x;
  mfGoalYaw = angles.y;
  mbTurning = wasTurning || GoalAngleDistance(body).Length() > 0.001f;

  const eCharDir axis = MoveAxis();
  const float sign = MoveSign();
  if (abSlowDown) {
    const float maxSpeed = std::fabs(sign > 0 ? body->GetMaxPositiveMoveSpeed(axis) : body->GetMaxNegativeMoveSpeed(axis));
    const float brakeDistance = 0.5f * maxSpeed * maxSpeed / std::max(body->GetMoveDeacc(axis), 0.0001f);
    if (distance < brakeDistance) {
      const float part = distance / brakeDistance;
      body->Move(axis, sign * (maxSpeed * part * part - std::fabs(body->GetMoveSpeed(axis))));
      return;
    }
  }
  body->Move(axis, sign);
}

float cLuxCharMover::GetMoveSpeed() {
  auto *body = GetCharBody();
  return body ? body->GetVelocity(mfTimeStep).Length() : 0;
}

float cLuxCharMover::GetWantedSpeedAmount() {
  auto *body = GetCharBody();
  if (!body) return 1;
  const float wanted = std::fabs(body->GetMoveSpeed(MoveAxis()));
  return wanted < 0.001f ? 1 : GetMoveSpeed() / wanted;
}

// Slow down while turning a lot, so sharp corners are not orbited.
float cLuxCharMover::CalculateSpeedMul(float) {
  auto *body = GetCharBody();
  if (!body || !mbTurning) return 1;
  const float angle = GoalAngleDistance(body).Length();
  if (angle < mfTurnMinBreakAngle || body->GetMoveSpeed(eCharDir_Forward) <= 0.15f) return 1;
  return std::max(0.0f, 1.0f - angle * mfTurnBreakMul);
}

void cLuxCharMover::AddSpeedState(int alId) {
  mlSetupSpeedState = alId;
  auto *body = GetCharBody();
  cSpeedState &state = m_mapSpeedStates[alId];
  state = {mfMaxForwardSpeed, mfMaxBackwardSpeed, 0, mfTurnBreakMul, mfTurnSpeedMul, mfTurnMaxSpeed, 0, 0, 0, 0};
  if (!body) return;
  state.mfSideways = body->GetMaxPositiveMoveSpeed(eCharDir_Right);
  state.mfForwardAcc = body->GetMoveAcc(eCharDir_Forward);
  state.mfForwardDeacc = body->GetMoveDeacc(eCharDir_Forward);
  state.mfSidewayAcc = body->GetMoveAcc(eCharDir_Right);
  state.mfSidewayDeacc = body->GetMoveDeacc(eCharDir_Right);
}

void cLuxCharMover::SetSpeedState(int alId) {
  auto it = m_mapSpeedStates.find(alId);
  if (it == m_mapSpeedStates.end()) {
    HPL_Error("Game", false, "Speed state %d does not exist in entity '%s'", alId, mpEntity->GetName().c_str());
    return;
  }
  const cSpeedState &state = it->second;
  mfMaxForwardSpeed = state.mfForward;
  mfMaxBackwardSpeed = state.mfBackward;
  mfTurnBreakMul = state.mfTurnBreakMul;
  mfTurnSpeedMul = state.mfTurnSpeedMul;
  mfTurnMaxSpeed = state.mfTurnMaxSpeed;
  auto *body = GetCharBody();
  if (!body) return;
  body->SetMaxPositiveMoveSpeed(eCharDir_Forward, state.mfForward);
  body->SetMaxNegativeMoveSpeed(eCharDir_Forward, -state.mfBackward);
  body->SetMaxPositiveMoveSpeed(eCharDir_Right, state.mfSideways);
  body->SetMaxNegativeMoveSpeed(eCharDir_Right, -state.mfSideways);
  body->SetMoveAcc(eCharDir_Forward, state.mfForwardAcc);
  body->SetMoveDeacc(eCharDir_Forward, state.mfForwardDeacc);
  body->SetMoveAcc(eCharDir_Right, state.mfSidewayAcc);
  body->SetMoveDeacc(eCharDir_Right, state.mfSidewayDeacc);
}

void cLuxCharMover::UpdateStuckCounter(iCharacterBody *body, float dt) {
  constexpr size_t kDeltaNum = 30;
  if (mvMoveDeltas.empty()) mvMoveDeltas.resize(kDeltaNum, cVector3f(0));

  const cVector3f pos = body->GetPosition();
  const cVector3f delta = mbHasLastStuckPos ? pos - mvLastStuckPos : cVector3f(0);
  mvLastStuckPos = pos;
  mbHasLastStuckPos = true;
  mvMoveDeltas[mlMoveDeltaIdx] = delta;
  mlMoveDeltaIdx = (mlMoveDeltaIdx + 1) % kDeltaNum;

  const float speed = std::fabs(body->GetMoveSpeed(eCharDir_Forward));
  if (speed < 1e-5f) {
    mfStuckCounter = 0;
    return;
  }

  cVector3f sum = 0;
  for (const cVector3f &d : mvMoveDeltas) sum += d;
  bool stuck = sum.Length() < 0.1f * speed || GetWantedSpeedAmount() < 0.3f;
  if (!stuck && speed > 0.001f && delta.Length() > 0) {
    // Sliding sideways along something.
    cVector3f forward = body->GetForward(), move = delta;
    if (!mbUse3D) forward.y = move.y = 0;
    if (move.Length() > 0) {
      forward.Normalize();
      move.Normalize();
      stuck = std::fabs(cMath::Vector3Dot(forward, move)) < 0.3f;
    }
  }

  if (!stuck) {
    mfStuckCounter = std::max(0.0f, mfStuckCounter - 0.8f * dt);
    return;
  }
  mfStuckCounter += dt;
  if (mfStuckCounter < mfMaxStuckCounter) return;
  mfStuckCounter = 0;
  mpEntity->BroadcastMessage(cLuxEntityMessage(eLuxEntityMessage_StuckCounterIsAtMax));
}

//////////////////////////////////////////////////////////////////////////
// TURNING
//////////////////////////////////////////////////////////////////////////

cVector2f cLuxCharMover::AnglesToPos(iCharacterBody *body, const cVector3f &avPos) const {
  const cVector3f d = avPos - body->GetPosition();
  const float planar = std::sqrt(d.x * d.x + d.z * d.z);
  // Straight above or below: keep the heading.
  const float yaw = planar > 0.0001f ? std::atan2(-d.x, -d.z) : body->GetYaw();
  return cVector2f(mbUse3D ? std::atan2(d.y, planar) : 0.0f, yaw);
}

cVector2f cLuxCharMover::GoalAngleDistance(iCharacterBody *body) const {
  float yaw = mfGoalYaw, pitch = mfGoalPitch;
  if (mlDirection == eLuxCharMoveDirection_Right) yaw += Pi / 2;
  else if (mlDirection == eLuxCharMoveDirection_Left) yaw -= Pi / 2;
  else if (mlDirection == eLuxCharMoveDirection_Backward) {
    yaw += Pi;
    pitch = -pitch;
  }
  return cVector2f(mbUse3D ? luxcomponent::AngleDistance(body->GetPitch(), pitch) : 0.0f,
                   luxcomponent::AngleDistance(body->GetYaw(), yaw));
}

void cLuxCharMover::TurnToAngles(float afYaw, float afPitch) {
  mbTurning = true;
  mfGoalYaw = afYaw;
  mfGoalPitch = afPitch;
}

void cLuxCharMover::TurnToPos(const cVector3f &avPos) {
  auto *body = GetCharBody();
  if (!body) return;
  const cVector2f angles = AnglesToPos(body, avPos);
  TurnToAngles(angles.y, angles.x);
}

void cLuxCharMover::TurnInstantlyToAngle(float afYaw) {
  if (auto *body = GetCharBody()) body->SetYaw(afYaw);
}

void cLuxCharMover::TurnInstantlyToAngles(float afYaw, float afPitch) {
  auto *body = GetCharBody();
  if (!body) return;
  body->SetYaw(afYaw);
  body->SetPitch(afPitch);
}

void cLuxCharMover::TurnInstantlyToPos(const cVector3f &avPos) {
  auto *body = GetCharBody();
  if (!body) return;
  const cVector2f angles = AnglesToPos(body, avPos);
  body->SetYaw(angles.y);
  if (mbUse3D) body->SetPitch(angles.x);
}

void cLuxCharMover::StopTurning() {
  mbTurning = false;
  mfTurnGoalSpeed = 0;
}

void cLuxCharMover::UpdateTurning(iCharacterBody *body, float dt) {
  if (!mbTurning) {
    mfTurnSpeed = std::max(0.0f, mfTurnSpeed - 4 * dt);
    return;
  }

  if (mfTurnSpeed < mfTurnGoalSpeed) mfTurnSpeed = std::min(mfTurnGoalSpeed, mfTurnSpeed + 3 * dt);
  else mfTurnSpeed = std::max(mfTurnGoalSpeed, mfTurnSpeed - 3 * dt);

  const cVector2f distance = GoalAngleDistance(body);
  const float length = distance.Length();
  const float step = std::min(length, mfTurnSpeed * dt);
  if (length > 0) {
    body->AddYaw(distance.y / length * step);
    if (mbUse3D) body->AddPitch(distance.x / length * step);
  }
  mfTurnSign = distance.y < 0 ? -1.0f : 1.0f;

  const float remaining = length - step;
  if (remaining >= 0.001f) {
    mfTurnGoalSpeed = std::min(remaining * mfTurnSpeedMul, mfTurnMaxSpeed);
    return;
  }

  StopTurning();
  mpEntity->BroadcastMessage(cLuxEntityMessage(eLuxEntityMessage_TurningDone));
  if (msTurnedCallback != "") {
    tString callback;
    callback.swap(msTurnedCallback); // it may set a new one
    mpEntity->GetMap()->RunTimer(callback, mpEntity->GetName());
  }
}

// Retail 0x100057ff0 scales by the max speed; BankingSpeedMul is not read.
void cLuxCharMover::UpdateRoll(iCharacterBody *body, float dt) {
  if (!mbBankingActive) return;
  const float goal = cMath::Clamp(mfTurnSign * mfTurnSpeed * mfBankingAngleMul, -mfBankingMaxAngle, mfBankingMaxAngle);
  body->AddRoll(cMath::Clamp((goal - body->GetRoll()) * mfBankingMaxSpeed, -mfBankingMaxSpeed, mfBankingMaxSpeed) * dt);
}

//////////////////////////////////////////////////////////////////////////
// OBSTACLES
//////////////////////////////////////////////////////////////////////////

void cLuxCharMover::SetupWallAvoidance(float afRadius, float afSteer, int alSamples) {
  mfWallRadius = afRadius;
  mfWallSteer = afSteer;
  mlWallSamples = std::max(1, std::min(64, alSamples));
}

void cLuxCharMover::SetupDynamicObjectAvoidance(float afDistance, float afMinMass, float afSteer) {
  mfDynamicDistance = afDistance;
  mfDynamicMinMass = afMinMass;
  mfDynamicSteer = afSteer;
}

void cLuxCharMover::UpdateAvoidance(iCharacterBody *body, float dt) {
  const bool moving = std::fabs(body->GetMoveSpeed(eCharDir_Forward)) > 0.001f ||
                      std::fabs(body->GetMoveSpeed(eCharDir_Right)) > 0.001f;
  if (!moving || (!mbWallAvoidance && !mbDynamicAvoidance)) {
    mvAvoidance = mvAvoidanceGoal = 0;
    return;
  }
  mfAvoidanceCount -= dt;
  if (mfAvoidanceCount <= 0) {
    mfAvoidanceCount = 0.1f;
    mvAvoidanceGoal = 0;
    if (mbWallAvoidance) mvAvoidanceGoal += WallAvoidance(body);
    if (mbDynamicAvoidance) mvAvoidanceGoal += DynamicAvoidance(body);
    if (!mbUse3D) mvAvoidanceGoal.y = 0;
  }
  mvAvoidance += (mvAvoidanceGoal - mvAvoidance) * std::min(1.0f, dt * 5.0f);
}

namespace {
struct cWallRay : iPhysicsRayCallback {
  iPhysicsBody *mpSelf;
  float mfDistance;
  cWallRay(iPhysicsBody *apSelf, float afLength) : mpSelf(apSelf), mfDistance(afLength) {}
  bool BeforeIntersect(iPhysicsBody *b) override {
    return b != mpSelf && !b->IsCharacter() && b->GetCollideCharacter() && b->GetCollide();
  }
  bool OnIntersect(iPhysicsBody *b, cPhysicsRayParams *hit) override {
    if (BeforeIntersect(b)) mfDistance = std::min(mfDistance, hit->mfDist);
    return true;
  }
};
} // namespace

// Pushes away from walls hit by a fan of rays around the move direction.
cVector3f cLuxCharMover::WallAvoidance(iCharacterBody *body) const {
  iPhysicsBody *self = body->GetCurrentBody();
  if (!self || mfWallRadius <= 0) return 0;
  const cMatrixf rot = cMath::MatrixRotate(cVector3f(mbUse3D ? body->GetPitch() : 0.0f, body->GetYaw(), 0), eEulerRotationOrder_ZXY);
  const cVector3f origin = body->GetPosition();
  cVector3f base(0, 0, -1);
  if (mlDirection == eLuxCharMoveDirection_Backward) base = cVector3f(0, 0, 1);
  else if (mlDirection == eLuxCharMoveDirection_Right) base = cVector3f(1, 0, 0);
  else if (mlDirection == eLuxCharMoveDirection_Left) base = cVector3f(-1, 0, 0);

  cVector3f result = 0;
  const auto cast = [&](const cVector3f &local) {
    const cVector3f dir = cMath::MatrixMul3x3(rot, local);
    cWallRay hit(self, mfWallRadius);
    self->GetWorld()->CastRay(&hit, origin, origin + dir * mfWallRadius, true, false, false, true);
    result += dir * -luxcomponent::AvoidanceWeight(hit.mfDistance, mfWallRadius);
  };
  for (int i = 0; i < mlWallSamples; ++i) {
    const float angle = mlWallSamples == 1 ? 0 : (float(i) / (mlWallSamples - 1) - 0.5f) * Pi;
    cast(cMath::MatrixMul3x3(cMath::MatrixRotateY(angle), base));
  }
  if (mbUse3D) {
    cast(cMath::Vector3Normalize(base + cVector3f(0, 1, 0)));
    cast(cMath::Vector3Normalize(base - cVector3f(0, 1, 0)));
  }
  if (result.Length() > 1) result.Normalize();
  return result * mfWallSteer;
}

// Retail cLuxCharMover::DynamicObjectAvoidanceCallback (0x10004b4a0): pushes away from
// the surface of nearby objects, and around the ones that are dead ahead.
cVector3f cLuxCharMover::DynamicAvoidance(iCharacterBody *body) const {
  iPhysicsBody *self = body->GetCurrentBody();
  if (!self || mfDynamicDistance <= 0) return 0;
  cVector3f velocity = body->GetVelocity(mfTimeStep);
  if (velocity.Length() < 0.0001f) return 0;

  const cVector3f origin = body->GetPosition();
  const auto flat = [&](cVector3f v) {
    if (!mbUse3D) v.y = 0;
    return v;
  };
  std::vector<luxcomponent::Sphere> objects, characters;
  for (iPhysicsBody *other : self->GetWorld()->GetBodies()) {
    if (other == self || !other->IsActive() || !other->GetCollideCharacter()) continue;
    const float mass = other->GetMass();
    if (mass == 0 ? !other->IsCharacter() : mass < mfDynamicMinMass) continue;
    cBoundingVolume *bv = other->GetBoundingVolume();
    const cVector3f center = bv->GetWorldCenter();
    const float radius = bv->GetRadius() * 0.71f;
    if ((center - origin).Length() > mfDynamicDistance + radius) continue;
    if ((mvMoveGoal - center).Length() < radius) continue; // it is what we are going to
    if (flat(origin - center).Length() - radius > mfDynamicDistance) continue;
    (other->IsCharacter() ? characters : objects).push_back({{center.x, center.y, center.z}, radius});
  }
  luxcomponent::MergeSpheres(objects); // a heap of objects is one obstacle
  objects.insert(objects.end(), characters.begin(), characters.end());

  const cVector3f toGoal = cMath::Vector3Normalize(flat(mvMoveGoal - origin));
  cVector3f result = 0;
  for (const auto &object : objects) {
    cVector3f away = flat(origin - cVector3f(object.center[0], object.center[1], object.center[2]));
    float distance = std::max(0.0001f, away.Length() - object.radius);
    away.Normalize();
    const float angle = cMath::Vector3Angle(away * -1.0f, toGoal);
    if (angle < cMath::ToRad(20.0f)) distance *= 0.5f;
    const float weight = luxcomponent::AvoidanceWeight(distance, mfDynamicDistance);
    if (angle < cMath::ToRad(30.0f)) {
      cVector3f side = cMath::Vector3Normalize(cVector3f(velocity.z, 0, -velocity.x));
      if (cMath::Vector3Dot(side, away) < 0) side = side * -1.0f;
      away += side;
    }
    result += away * (weight * weight);
  }
  return result * mfDynamicSteer;
}

//////////////////////////////////////////////////////////////////////////
// ANIMATION
//////////////////////////////////////////////////////////////////////////

void cLuxCharMover::SetUseMoveStateAnimations(bool abX) {
  if (mbUseMoveStateAnimations == abX) return;
  mbUseMoveStateAnimations = abX;
  mlMoveState = eMoveState_None;
}

int cLuxCharMover::PlayAnimation(const tString &asName, float afFade, bool abLoop, bool abTransition,
                                 const tString &asCallback) {
  auto *prop = dynamic_cast<iLuxProp *>(mpEntity);
  if (!prop) return -1;
  // The prop owns transitions, animation events and the map callback.
  const int index = prop->PlayAnimation(asName, afFade, abLoop, abTransition, asCallback);
  if (index >= 0) {
    mlScriptLoop = abLoop ? index : -1;
    mlMoveState = eMoveState_None;
    mfIdleExtraPlayTime = 0;
  }
  return index;
}

int cLuxCharMover::PlayTrackAnimation(cLuxTrackNode *apNode) {
  // Retail 0x100051df0: only for nodes with a wait, which then lasts as long as the animation.
  if (!apNode || hpl::script::IsNullObject(apNode) || apNode->minWait <= 0 || apNode->animation == "") return -1;
  const int index = PlayAnimation(apNode->animation, 0.3f, apNode->loop, true, "");
  auto *mesh = mpEntity->GetMeshEntity();
  cAnimationState *anim = index >= 0 && mesh ? mesh->GetAnimationState(index) : nullptr;
  if (!anim || anim->GetSpeed() == 0) return index;
  for (auto *component : mpEntity->GetComponents())
    if (auto *pathfinder = dynamic_cast<cLuxPathfinder *>(component))
      pathfinder->SetCurrentTrackWaitTime(anim->GetLength() / anim->GetSpeed());
  return index;
}

void cLuxCharMover::UpdateMoveAnimation(iCharacterBody *body, float dt) {
  if (!mbUseMoveStateAnimations) return;
  auto *prop = dynamic_cast<iLuxProp *>(mpEntity);
  auto *mesh = mpEntity->GetMeshEntity();
  if (!prop || !mesh) return;
  // A script animation (or a transition) owns the mesh until it ends. Idle
  // extras are the mover's own and give way to movement.
  if (mfIdleExtraPlayTime <= 0) {
    if (prop->HasPendingAnimation()) return;
    if (mlScriptLoop >= 0 && prop->GetCurrentAnimIndex() == mlScriptLoop) return;
    mlScriptLoop = -1;
  }

  cVector3f vel = body->GetVelocity(dt);
  if (mlMoveState == eMoveState_None || mlMoveState == eMoveState_Idle) mfGaitVerticalSpeed = 0;
  mfGaitVerticalSpeed = luxcomponent::FilterGaitVerticalSpeed(mfGaitVerticalSpeed, vel.y, dt);
  if (!mbUse3D) vel.y = mfGaitVerticalSpeed;
  float speed = vel.Length();
  if (body->GetMoveSpeed(eCharDir_Forward) < 0) speed = -speed;
  const float turn = mfTurnSpeed;

  int newState = mlMoveState;
  switch (mlMoveState) {
  case eMoveState_Backward:
    if (speed >= mfStoppedToWalkSpeed) newState = eMoveState_Walk;
    else if (speed >= 0) newState = eMoveState_Idle;
    break;
  case eMoveState_Idle:
    if (speed < -0.05f) newState = eMoveState_Backward;
    else if (speed >= mfStoppedToWalkSpeed || turn > mfTurnStoppedToWalkSpeed) newState = eMoveState_Walk;
    break;
  case eMoveState_Walk:
    if (speed >= mfWalkToRunSpeed) newState = eMoveState_Run;
    else if (speed <= mfWalkToStoppedSpeed && turn < mfTurnWalkToStoppedSpeed) newState = eMoveState_Idle;
    break;
  case eMoveState_Run:
    if (speed <= mfRunToWalkSpeed) newState = eMoveState_Walk;
    break;
  default:
    newState = eMoveState_Idle;
    break;
  }

  if (newState != mlMoveState) {
    mlMoveState = newState;
    if (mfIdleExtraPlayTime > 0) {
      mfIdleExtraPlayTime = 0;
      if (mbIdleExtraPausesProcAnims) mpEntity->BroadcastMessage(cLuxEntityMessage(eLuxEntityMessage_ProceduralAnimPause, 0));
    }
    static const float kFade[] = {0.4f, 0.7f, 0.5f, 0.5f};
    const tString &name = mvAnimNames[newState];
    if (!name.empty() && mesh->GetAnimationStateFromName(name)) prop->PlayAnimation(name, kFade[newState], true, true, "");
    // PlayAnimation may have started a (non-looping) transition; its speed stays as authored.
    if (prop->HasPendingAnimation()) return;
  }

  // Playback speed follows the measured move speed (turning in place counts too).
  if (mlMoveState == eMoveState_Idle) return;
  const int index = prop->GetCurrentAnimIndex();
  cAnimationState *anim = index >= 0 ? mesh->GetAnimationState(index) : nullptr;
  if (!anim || !anim->IsActive()) return;
  float animSpeed;
  if (std::fabs(speed) > 0.05f) {
    animSpeed = std::max(std::fabs(speed), 0.1f) * mfMoveSpeedAnimMul;
    if (mfVerticalMoveSpeedExtraAnimMul > 0) animSpeed += std::fabs(vel.y) * mfVerticalMoveSpeedExtraAnimMul;
  } else {
    animSpeed = std::max(turn * 0.1f, 0.1f) * mfMoveSpeedAnimMul * 2.0f;
  }
  anim->SetSpeed(animSpeed);
}

static tString IdleExtraName(const tString &asBase, int alNum) {
  return asBase + (alNum < 10 ? "0" : "") + cString::ToString(alNum);
}

void cLuxCharMover::SetupIdleExtra(const tString &asName, float afMinWait, float afMaxWait, bool abPauseProcAnims) {
  msIdleExtraAnim = asName;
  mfIdleExtraMinWait = afMinWait;
  mfIdleExtraMaxWait = afMaxWait;
  mbIdleExtraPausesProcAnims = abPauseProcAnims;
  mfIdleExtraWait = cMath::RandRectf(afMinWait, afMaxWait);
  mlIdleExtraNum = 0;
  auto *mesh = mpEntity->GetMeshEntity();
  while (mesh && asName != "" && mesh->GetAnimationStateFromName(IdleExtraName(asName, mlIdleExtraNum + 1))) ++mlIdleExtraNum;
}

// Now and then a random variation of the idle animation.
void cLuxCharMover::UpdateIdleExtra(float dt) {
  auto *prop = dynamic_cast<iLuxProp *>(mpEntity);
  auto *mesh = mpEntity->GetMeshEntity();
  if (!prop || !mesh || mlIdleExtraNum <= 0 || mlMoveState != eMoveState_Idle || mlScriptLoop >= 0) return;

  if (mfIdleExtraPlayTime > 0 && (mfIdleExtraPlayTime -= dt) <= 0) {
    mfIdleExtraPlayTime = 0;
    prop->PlayAnimation(mvAnimNames[eMoveState_Idle], 0.3f, true, true, "");
    const int index = prop->GetCurrentAnimIndex();
    if (cAnimationState *anim = index >= 0 ? mesh->GetAnimationState(index) : nullptr)
      anim->SetRelativeTimePosition(cMath::RandRectf(0, 1));
    if (mbIdleExtraPausesProcAnims) mpEntity->BroadcastMessage(cLuxEntityMessage(eLuxEntityMessage_ProceduralAnimPause, 0));
  }
  if (!mbIdleExtraActive || (mfIdleExtraWait -= dt) > 0) return;

  const tString name = IdleExtraName(msIdleExtraAnim, cMath::RandRectl(1, mlIdleExtraNum));
  cAnimationState *anim = mesh->GetAnimationStateFromName(name);
  if (!anim) return;
  // Start blending back a little before the animation ends.
  mfIdleExtraPlayTime = std::max(0.01f, anim->GetLength() - 0.3f);
  mfIdleExtraWait = mfIdleExtraPlayTime + cMath::RandRectf(mfIdleExtraMinWait, mfIdleExtraMaxWait);
  prop->PlayAnimation(name, 0.3f, false, true, "");
  if (mbIdleExtraPausesProcAnims) mpEntity->BroadcastMessage(cLuxEntityMessage(eLuxEntityMessage_ProceduralAnimPause, 1));
}

//////////////////////////////////////////////////////////////////////////
// SCRIPT
//////////////////////////////////////////////////////////////////////////

void cLuxCharMover::Reflect(hpl::IReflection &context) {
  using M = cLuxCharMover;
  using S = cSpeedState;
  auto b = context.Class<M>("cLuxCharMover");
  b.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  context.Function<[](iLuxEntity *e, iCharacterBody *body) -> M * {
    if (!e) return nullptr;
    auto *mover = e->GetOrCreateComponent<M>();
    mover->SetCharacterBody(body);
    return mover;
  }>("cLuxCharMover@ cLux_CreateEntityComponent_CharMover(iLuxEntity@ apEntity, iCharacterBody@ apCharBody)");
  b.Method<&M::GetEntity>("iLuxEntity@ GetEntity()");
  b.Method<&M::GetType>("eLuxEntityComponentType GetType()");
  b.Method<&M::GetCharBody>("iCharacterBody@ GetCharBody()");
  b.Method<&M::LoadFromVariables>("void LoadFromVariables(cResourceVarsObject@ v)");

  b.Method<&M::MoveToPos>("void MoveToPos(const cVector3f&in p, bool slow=false)");
  b.Method<&M::SetDirection>("void SetDirection(eLuxCharMoveDirection aDir)");
  b.Method<&M::GetMoveSpeed>("float GetMoveSpeed()");
  b.Method<&M::GetWantedSpeedAmount>("float GetWantedSpeedAmount()");
  b.Method<&M::CalculateSpeedMul>("float CalculateSpeedMul(float afTimeStep)");
  b.Method<&M::SetMaxForwardSpeed>("void SetMaxForwardSpeed(float x)");
  b.Method<&M::SetMaxBackwardSpeed>("void SetMaxBackwardSpeed(float afX)");
  b.Method<&M::SetUse3DMovement>("void SetUse3DMovement(bool abX)");

  b.Method<&M::AddSpeedState>("void AddSpeedState(int alId)");
  b.Method<&M::SetSpeedState>("void SetSpeedState(int alId)");
  b.Method<&M::SetSpeedStateValue<&S::mfForward>>("void SetSpeedState_Forward(float afX)");
  b.Method<&M::SetSpeedStateValue<&S::mfBackward>>("void SetSpeedState_Backward(float afX)");
  b.Method<&M::SetSpeedStateValue<&S::mfSideways>>("void SetSpeedState_Sideways(float afX)");
  b.Method<&M::SetSpeedStateValue<&S::mfTurnBreakMul>>("void SetSpeedState_TurnBreakMul(float afX)");
  b.Method<&M::SetSpeedStateValue<&S::mfTurnSpeedMul>>("void SetSpeedState_TurnSpeedMul(float afX)");
  b.Method<&M::SetSpeedStateValue<&S::mfTurnMaxSpeed>>("void SetSpeedState_TurnMaxSpeed(float afX)");
  b.Method<&M::SetSpeedStateValue<&S::mfForwardAcc>>("void SetSpeedState_ForwardAcc(float afX)");
  b.Method<&M::SetSpeedStateValue<&S::mfForwardDeacc>>("void SetSpeedState_ForwardDeacc(float afX)");
  b.Method<&M::SetSpeedStateValue<&S::mfSidewayAcc>>("void SetSpeedState_SidewayAcc(float afX)");
  b.Method<&M::SetSpeedStateValue<&S::mfSidewayDeacc>>("void SetSpeedState_SidewayDeacc(float afX)");

  b.Method<&M::TurnToPos>("void TurnToPos(const cVector3f&in avFeetPos)");
  b.Method<&M::TurnToAngle>("void TurnToAngle(float x)");
  b.Method<&M::TurnToAngles>("void TurnToAngles(float afYaw, float afPitch)");
  b.Method<&M::TurnInstantlyToAngle>("void TurnInstantlyToAngle(float afAngle)");
  b.Method<&M::TurnInstantlyToAngles>("void TurnInstantlyToAngle(float afYaw, float afPitch)");
  b.Method<&M::TurnInstantlyToPos>("void TurnInstantlyToPos(const cVector3f&in avGoalPos)");
  b.Method<&M::StopTurning>("void StopTurning()");
  b.Method<&M::SetTurnedToGoalCallbackFunc>("void SetTurnedToGoalCallbackFunc(const tString &in asFunc)");
  b.Adapter<[](M *m, float x) { m->mfTurnMinBreakAngle = x; }>("void SetTurnMinBreakAngle(float afX)");
  b.Adapter<[](M *m, float x) { m->mfTurnBreakMul = x; }>("void SetTurnBreakMul(float afX)");
  b.Adapter<[](M *m, float x) { m->mfTurnSpeedMul = x; }>("void SetTurnSpeedMul(float x)");
  b.Adapter<[](M *m, float x) { m->mfTurnMaxSpeed = x; }>("void SetTurnMaxSpeed(float x)");
  b.Adapter<[](M *m, bool x) { m->mbBankingActive = x; }>("void SetBankingActive(bool abX)");
  b.Adapter<[](M *m, float x) { m->mfBankingAngleMul = x; }>("void SetBankingAngleMul(float afX)");
  b.Adapter<[](M *m, float x) { m->mfBankingMaxAngle = x; }>("void SetBankingMaxAngle(float afX)");
  b.Adapter<[](M *m, float x) { m->mfBankingSpeedMul = x; }>("void SetBankingSpeedMul(float afX)");
  b.Adapter<[](M *m, float x) { m->mfBankingMaxSpeed = x; }>("void SetBankingMaxSpeed(float afX)");

  b.Method<&M::SetupWallAvoidance>("void SetupWallAvoidance(float radius, float steer, int samples)");
  b.Method<&M::SetupDynamicObjectAvoidance>("void SetupDynamicObjectAvoidance(float distance, float mass, float steer)");
  b.Method<&M::SetWallAvoidanceActive>("void SetWallAvoidanceActive(bool x)");
  b.Method<&M::SetDynamicObjectAvoidanceActive>("void SetDynamicObjectAvoidanceActive(bool x)");
  b.Method<&M::GetStuckCounter>("float GetStuckCounter()");
  b.Method<&M::GetMaxStuckCounter>("float GetMaxStuckCounter()");
  b.Method<&M::ResetStuckCounter>("void ResetStuckCounter()");

  b.Method<&M::PlayAnimation>("int PlayAnimation(const tString&in asName, float afFadeTime=0.3f, bool abLoop=false, bool abPlayTransition=true, const tString&in asCallback=\"\")");
  b.Method<&M::PlayTrackAnimation>("int PlayTrackAnimation(cLuxTrackNode@ apNode)");
  b.Method<&M::SetUseMoveStateAnimations>("void SetUseMoveStateAnimations(bool abX)");
  b.Method<&M::GetUseMoveStateAnimations>("bool GetUseMoveStateAnimations()");
  b.Method<&M::SetupIdleExtra>("void SetupIdleExtra(const tString&in asAnimName, float afMinWait, float afMaxWait, bool abPauseProceduralAnims)");
  b.Method<&M::SetIdleExtraAnimActive>("void SetIdleExtraAnimActive(bool abX)");
  b.Method<&M::GetIdleExtraAnimActive>("bool GetIdleExtraAnimActive()");
  b.Adapter<[](M *m, const tString &x) { m->msIdleExtraAnim = x; }>("void SetIdleExtraAnimName(const tString&in asName)");
  // A changed name takes effect when the state is entered next, as retail.
  b.Adapter<[](M *m, const tString &x) { m->mvAnimNames[eMoveState_Backward] = x; }>("void SetBackwardAnimName(const tString&in asName)");
  b.Adapter<[](M *m, const tString &x) { m->mvAnimNames[eMoveState_Idle] = x; }>("void SetIdleAnimName(const tString&in asName)");
  b.Adapter<[](M *m, const tString &x) { m->mvAnimNames[eMoveState_Walk] = x; }>("void SetWalkAnimName(const tString&in asName)");
  b.Adapter<[](M *m, const tString &x) { m->mvAnimNames[eMoveState_Run] = x; }>("void SetRunAnimName(const tString&in asName)");
  b.Adapter<[](M *m, float x) { m->mfStoppedToWalkSpeed = x; }>("void SetStoppedToWalkSpeed(float afX)");
  b.Adapter<[](M *m, float x) { m->mfWalkToRunSpeed = x; }>("void SetWalkToRunSpeed(float afX)");
  b.Adapter<[](M *m, float x) { m->mfWalkToStoppedSpeed = x; }>("void SetWalkToStoppedSpeed(float afX)");
  b.Adapter<[](M *m, float x) { m->mfRunToWalkSpeed = x; }>("void SetRunToWalkSpeed(float afX)");
  b.Adapter<[](M *m, float x) { m->mfTurnStoppedToWalkSpeed = x; }>("void SetTurnStoppedToWalkSpeed(float afX)");
  b.Adapter<[](M *m, float x) { m->mfTurnWalkToStoppedSpeed = x; }>("void SetTurnWalkToStoppedSpeed(float afX)");
  b.Adapter<[](M *m, float x) { m->mfMoveSpeedAnimMul = x; }>("void SetMoveSpeedAnimMul(float afX)");
  b.Adapter<[](M *m, float x) { m->mfVerticalMoveSpeedExtraAnimMul = x; }>("void SetVerticalMoveSpeedExtraAnimMul(float afX)");
}
