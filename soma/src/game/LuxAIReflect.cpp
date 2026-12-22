// Queries retail keeps in iLuxAIBase: agents and critters both have them.
#include "Hpl3ScriptHelpers.h"
#include "LuxAIComponents.h"
#include "LuxComponentMath.h"
#include "LuxCritter.h"
#include "LuxEntity.h"
#include "LuxEntityScript.h"
#include "LuxMapHelper.h"
#include "LuxPlayer.h"
#include "LuxProp_Script.h"
#include "impl/Reflection.h"
#include "physics/CharacterBody.h"
#include <cmath>

namespace {
constexpr float kPi = luxcomponent::Pi;

iCharacterBody *PlayerBody() {
  auto *player = Interface<cLuxBase>::Get()->mpPlayer;
  return player ? player->GetCharacterBody() : nullptr;
}

const cVector3f &PlayerPos(iLuxEntity *) {
  static const cVector3f zero(0);
  auto *body = PlayerBody();
  return body ? body->GetPosition() : zero;
}
cVector3f PlayerFeetPos(iLuxEntity *) { return PlayerBody() ? PlayerBody()->GetFeetPosition() : cVector3f(0); }
cVector3f PlayerHeadPos(iLuxEntity *) {
  auto *body = PlayerBody();
  if (!body) return 0;
  return body->GetPosition() +
         cVector3f(0, body->GetSize().y * 0.5f + Interface<cLuxBase>::Get()->mpPlayer->GetCameraPosAddSum().y, 0);
}

iCharacterBody *AgentBody(iLuxEntity *e) {
  auto *agent = hpl3script::ScriptAgent(e);
  return agent ? agent->GetAgentCharBody() : nullptr;
}
cVector3f Position(iLuxEntity *e) { return AgentBody(e) ? AgentBody(e)->GetPosition() : hpl3script::EntityPosition(e); }
cVector3f Forward(iLuxEntity *e) {
  float pitch = 0, yaw = 0;
  if (auto *body = AgentBody(e)) {
    pitch = body->GetPitch();
    yaw = body->GetYaw();
  } else if (auto *critter = LuxToCritter(e)) {
    const cVector3f angles = critter->GetOrientationAngles();
    pitch = angles.x;
    yaw = angles.y;
  }
  return cMath::MatrixMul3x3(cMath::MatrixRotate(cVector3f(pitch, yaw, 0), eEulerRotationOrder_ZXY), cVector3f(0, 0, -1));
}
float HalfHeight(iLuxEntity *e) {
  if (auto *body = AgentBody(e)) return body->GetSize().y * 0.5f;
  auto *prop = dynamic_cast<iLuxProp *>(e);
  return prop && prop->GetMainBody() ? prop->GetMainBody()->GetBoundingVolume()->GetSize().y * 0.5f : 0.0f;
}

///////////////////////////////////////
// Angles and distances

float AngleToPos(iLuxEntity *e, const cVector3f &avPos, bool ab2D) {
  cVector3f forward = Forward(e), dir = avPos - Position(e);
  if (ab2D) forward.y = dir.y = 0;
  if (forward.Length() < 0.0001f || dir.Length() < 0.0001f) return 0;
  return cMath::Vector3Angle(cMath::Vector3Normalize(forward), cMath::Vector3Normalize(dir));
}
float AngleToPos2D(iLuxEntity *e, const cVector3f &avPos) { return AngleToPos(e, avPos, true); }
float AngleToPos3D(iLuxEntity *e, const cVector3f &avPos) { return AngleToPos(e, avPos, false); }
float AngleToPlayer2D(iLuxEntity *e) { return AngleToPos(e, PlayerPos(e), true); }
float AngleToPlayer3D(iLuxEntity *e) { return AngleToPos(e, PlayerPos(e), false); }

float DistanceToPos2D(iLuxEntity *e, const cVector3f &avPos) {
  cVector3f delta = avPos - Position(e);
  delta.y = 0;
  return delta.Length();
}

// 1 when the player moves straight at the entity, -1 straight away from it.
float PlayerMovementTowardEntity(iLuxEntity *e) {
  auto *body = PlayerBody();
  if (!body) return 0;
  cVector3f move = body->GetPosition() - body->GetLastPosition(), dir = Position(e) - body->GetPosition();
  move.y = dir.y = 0;
  if (move.Length() < 0.0001f || dir.Length() < 0.0001f) return -1;
  return cMath::Vector3Dot(cMath::Vector3Normalize(move), cMath::Vector3Normalize(dir));
}

float DistanceToGround(iLuxEntity *e, float afMax, bool abDynamic, int alRays, float afRadius, bool abShortest) {
  const cVector3f center = Position(e) - cVector3f(0, HalfHeight(e) - 0.01f, 0);
  float result = abShortest ? afMax : 0;
  bool anyHit = false;
  for (int i = 0; i < std::min(alRays, 129); ++i) {
    cVector3f start = center;
    if (i > 0) {
      // Even spread over the disc (golden angle).
      const float r = afRadius * std::sqrt(float(i) / float(std::max(1, alRays - 1))), a = i * 2.3999632f;
      start.x += r * std::cos(a);
      start.z += r * std::sin(a);
    }
    float distance = 0;
    if (!hpl3script::GroundRay(start, afMax, abDynamic, distance)) continue;
    anyHit = true;
    result = abShortest ? std::min(result, distance) : std::max(result, distance);
  }
  return anyHit ? result : afMax;
}

///////////////////////////////////////
// Sight. Critters have no sight settings of their own: retail defaults.

constexpr float kCritterFOV = 80.0f * kPi / 180.0f, kCritterEyeHeight = 0.9f;
cVector3f CritterEye(iLuxEntity *e) {
  return Position(e) + cVector3f(0, HalfHeight(e) * 2 * (kCritterEyeHeight - 0.5f), 0);
}
bool CritterPointInFOV(iLuxEntity *e, const cVector3f &avPoint, float afFOV, const cVector3f &avForward) {
  const cVector3f dir = avPoint - CritterEye(e);
  if (dir.Length() < 0.0001f || avForward.Length() < 0.0001f) return true;
  return cMath::Vector3Dot(cMath::Vector3Normalize(dir), cMath::Vector3Normalize(avForward)) >=
         std::cos(cMath::Clamp(afFOV * 0.5f, 0.0f, kPi));
}
bool CritterPlayerInFOV(iLuxEntity *e, float afFOV, const cVector3f &avForward) {
  return CritterPointInFOV(e, PlayerPos(e), afFOV, avForward);
}
bool CritterInPlayerFOV(iLuxEntity *e) {
  auto *camera = Interface<cLuxBase>::Get()->mpPlayer->GetCamera();
  return camera && camera->GetFrustum()->CollidePoint(CritterEye(e));
}
bool CritterLineToPlayer(iLuxEntity *e) {
  auto *camera = Interface<cLuxBase>::Get()->mpPlayer->GetCamera();
  return camera && Interface<cLuxBase>::Get()->mpMapHelper->CheckLineOfSight(CritterEye(e), camera->GetPosition(), false, false, e);
}

bool PlayerInLOS(iLuxEntity *e, float afFOV, const cVector3f &avForward, bool abCheckFOV) {
  if (auto *agent = hpl3script::ScriptAgent(e)) return agent->HasSight(afFOV, avForward, abCheckFOV);
  return (!abCheckFOV || CritterPlayerInFOV(e, afFOV, avForward)) && CritterLineToPlayer(e);
}
bool PlayerInLOSDefault(iLuxEntity *e) {
  if (auto *agent = hpl3script::ScriptAgent(e)) return agent->HasPlayerSight();
  return PlayerInLOS(e, kCritterFOV, Forward(e), true);
}
bool InPlayerLOS(iLuxEntity *e, bool abCheckFOV) {
  if (auto *agent = hpl3script::ScriptAgent(e)) return (!abCheckFOV || agent->InPlayerView()) && agent->HasSight(0, 0, false);
  return (!abCheckFOV || CritterInPlayerFOV(e)) && CritterLineToPlayer(e);
}

///////////////////////////////////////
// Variants that answer through "void <callback>(bool)" / "(float)" on the script

void Answer(iLuxEntity *e, const tString &asCallback, const char *asType, cLuxScriptObject::cArg aArg) {
  const tString decl = "void " + asCallback + "(" + asType + ")";
  e->QueueScriptCall([decl, aArg](cLuxEntityScript &script) { script.GetObject()->CallArgs(decl.c_str(), &aArg, 1); });
}
void InPlayerLOSCallback(iLuxEntity *e, const tString &asCallback, bool abCheckFOV) {
  Answer(e, asCallback, "bool", cLuxScriptObject::cArg::B(InPlayerLOS(e, abCheckFOV)));
}
void PlayerInLOSDefaultCallback(iLuxEntity *e, const tString &asCallback) {
  Answer(e, asCallback, "bool", cLuxScriptObject::cArg::B(PlayerInLOSDefault(e)));
}
void PlayerInLOSCallback(iLuxEntity *e, const tString &asCallback, float afFOV, const cVector3f &avForward, bool abCheckFOV) {
  Answer(e, asCallback, "bool", cLuxScriptObject::cArg::B(PlayerInLOS(e, afFOV, avForward, abCheckFOV)));
}
void DistanceToGroundCallback(iLuxEntity *e, const tString &asCallback, float afMax, bool abDynamic, int alRays, float afRadius,
                              bool abShortest) {
  Answer(e, asCallback, "float", cLuxScriptObject::cArg::F(DistanceToGround(e, afMax, abDynamic, alRays, afRadius, abShortest)));
}
} // namespace

void ReflectLuxAI(hpl::IReflection &context) {
  for (const char *type : {"cLuxAgent", "cLuxCritter"}) {
    auto b = context.Existing<iLuxEntity>(type);
    b.Adapter<&PlayerHeadPos>("cVector3f GetPlayerHeadPos()");
    b.Adapter<&AngleToPos2D>("float GetAngleToPos2D(const cVector3f&in avPos)");
    b.Adapter<&AngleToPos3D>("float GetAngleToPos3D(const cVector3f&in avPos)");
    b.Adapter<&AngleToPlayer3D>("float GetAngleToPlayer3D()");
    b.Adapter<&PlayerMovementTowardEntity>("float GetPlayerMovementTowardEntity()");
    b.Adapter<&DistanceToGround>("float GetDistanceToGround(float afMaxTestDistance, bool abCheckDynamic, int alNumOfRays=1, float afRadius=0.25, bool abGetShortest=true)");
    b.Adapter<&DistanceToGroundCallback>("void GetDistanceToGround(const tString&in asCallbackFunc, float afMaxTestDistance, bool abCheckDynamic, int alNumOfRays=1, float afRadius=0.25, bool abGetClosest=true)");
    b.Adapter<&InPlayerLOSCallback>("void GetEntityIsInPlayerLineOfSight(const tString&in asCallbackFunc, bool abCheckFOV)");
    b.Adapter<&PlayerInLOSDefaultCallback>("void GetPlayerIsInLineOfSight(const tString&in asCallbackFunc)");
    b.Adapter<&PlayerInLOSCallback>("void GetPlayerIsInLineOfSight(const tString&in asCallbackFunc, float afFOV, const cVector3f &in avForward, bool abCheckFOV)");
  }
  context.Existing<iLuxEntity>("cLuxAgent").Adapter<&DistanceToPos2D>("float GetDistanceToPos2D(const cVector3f&in avPos)");

  // The agent versions of these are in cLuxProp_Script::ReflectAgent.
  auto critter = context.Existing<iLuxEntity>("cLuxCritter");
  critter.Adapter<&PlayerPos>("const cVector3f& GetPlayerPos()");
  critter.Adapter<&PlayerFeetPos>("cVector3f GetPlayerFeetPos()");
  critter.Adapter<&AngleToPlayer2D>("float GetAngleToPlayer2D()");
  critter.Adapter<&CritterPointInFOV>("bool GetPointIsInFOV(const cVector3f&in avPoint, float afFOV, const cVector3f &in avForward)");
  critter.Adapter<&CritterPlayerInFOV>("bool GetPlayerIsInFOV(float afFOV, const cVector3f &in avForward)");
  critter.Adapter<&CritterInPlayerFOV>("bool GetEntityIsInPlayerFOV()");
  critter.Adapter<&InPlayerLOS>("bool GetEntityIsInPlayerLineOfSight(bool abCheckFOV)");
  critter.Adapter<&PlayerInLOSDefault>("bool GetPlayerIsInLineOfSight()");
  critter.Adapter<&PlayerInLOS>("bool GetPlayerIsInLineOfSight(float afFOV, const cVector3f &in avForward, bool abCheckFOV)");
}
