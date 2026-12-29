#ifndef LUX_ENTITY_COMPONENT_H
#define LUX_ENTITY_COMPONENT_H

namespace hpl { class IReflection; }

#include "LuxBase.h"
#include "physics/CharacterBody.h"
#include <vector>
#include <map>
#include "LuxStateArchive.h"
class iLuxEntity;
struct cLuxEntityMessage;
/** The script's H64() of a name: what a named timer hands its callback. */
uint64_t LuxTimerId(const tString& name);
class iLuxEntityComponent {
public:
  static void Reflect(hpl::IReflection& context);
 explicit iLuxEntityComponent(iLuxEntity* entity, int type): mpEntity(entity), mlType(type) {}
 virtual ~iLuxEntityComponent() {}
 iLuxEntity* GetEntity() const { return mpEntity; }
 int GetType() const { return mlType; }
 virtual void Update(float) {}
 virtual void PostUpdate(float) {}
 /** A message sent to the entity, after its script has seen it. */
 virtual void OnRecieveMessage(const cLuxEntityMessage &) {}
 /** The entity was switched on or off, after the entity and its script were told. */
 virtual void OnSetActive(bool) {}
 /** What changed since the entity was set up, for save files (LuxScriptState.cpp). */
 virtual void SerializeState(cLuxStateArchive &) {}
protected:
 iLuxEntity* mpEntity;
 int mlType;
};
// Script iterator over a list of components; use it at once, it does not own them.
class cLuxEntityComponentIterator {
public:
  static void Reflect(hpl::IReflection& context);
 explicit cLuxEntityComponentIterator(std::vector<iLuxEntityComponent*> items): mvItems(std::move(items)) {}
 void AddRef() { ++mlRefs; }
 void Release() { if(--mlRefs==0) hplDelete(this); }
 bool HasNext() const { return mlIndex<mvItems.size(); }
 iLuxEntityComponent* PeekNext() const { return HasNext()?mvItems[mlIndex]:nullptr; }
 iLuxEntityComponent* Next() { auto* c=PeekNext(); if(c) ++mlIndex; return c; }
private:
 std::vector<iLuxEntityComponent*> mvItems;
 size_t mlIndex=0;
 int mlRefs=1;
};
struct cLuxTrackNode;

// HPL3 eLuxCharMoveDirection: which way the character walks relative to its facing.
enum eLuxCharMoveDirection {
  eLuxCharMoveDirection_Forward = 0,
  eLuxCharMoveDirection_Backward = 1,
  eLuxCharMoveDirection_Right = 2,
  eLuxCharMoveDirection_Left = 3,
};

// Turns and moves an agent's character body, and picks idle/walk/run animations
// from its measured speed (LuxCharMover.cpp).
class cLuxCharMover : public iLuxEntityComponent {
public:
  static void Reflect(hpl::IReflection &context);
  explicit cLuxCharMover(iLuxEntity *e) : iLuxEntityComponent(e, 2) {}

  void SetCharacterBody(iCharacterBody *apBody) { mpCharBody = apBody; }
  iCharacterBody *GetCharBody();
  void LoadFromVariables(cResourceVarsObject *apVars);
  void Update(float dt) override;
  void SerializeState(cLuxStateArchive &ar) override;

  ///////////////////////////
  // Moving. MoveToPos moves for one update: call it every update until there.
  void MoveToPos(const cVector3f &avPos, bool abSlowDown = false);
  void SetDirection(int alDir) { mlDirection = alDir; }
  float GetMoveSpeed();
  float GetWantedSpeedAmount();
  float CalculateSpeedMul(float dt);
  void SetMaxForwardSpeed(float afX) { mfMaxForwardSpeed = afX; }
  void SetMaxBackwardSpeed(float afX) { mfMaxBackwardSpeed = afX; }
  void SetUse3DMovement(bool abX) { mbUse3D = abX; }

  ///////////////////////////
  // Speed states: named sets of speeds. The setters change the state added last.
  struct cSpeedState {
    float mfForward, mfBackward, mfSideways;
    float mfTurnBreakMul, mfTurnSpeedMul, mfTurnMaxSpeed;
    float mfForwardAcc, mfForwardDeacc, mfSidewayAcc, mfSidewayDeacc;
    void SerializeState(cLuxStateArchive &ar);
  };
  void AddSpeedState(int alId);
  void SetSpeedState(int alId);
  template <float cSpeedState::*Field> void SetSpeedStateValue(float afX) {
    auto it = m_mapSpeedStates.find(mlSetupSpeedState);
    if (it != m_mapSpeedStates.end()) it->second.*Field = afX;
  }

  ///////////////////////////
  // Turning
  void TurnToAngles(float afYaw, float afPitch);
  void TurnToAngle(float afYaw) { TurnToAngles(afYaw, mfGoalPitch); }
  void TurnToPos(const cVector3f &avPos);
  void TurnInstantlyToAngles(float afYaw, float afPitch);
  void TurnInstantlyToAngle(float afYaw);
  void TurnInstantlyToPos(const cVector3f &avPos);
  void StopTurning();
  void SetTurnedToGoalCallbackFunc(const tString &asFunc) { msTurnedCallback = asFunc; }

  ///////////////////////////
  // Obstacles
  void SetupWallAvoidance(float afRadius, float afSteer, int alSamples);
  void SetupDynamicObjectAvoidance(float afDistance, float afMinMass, float afSteer);
  void SetWallAvoidanceActive(bool abX) { mbWallAvoidance = abX; }
  void SetDynamicObjectAvoidanceActive(bool abX) { mbDynamicAvoidance = abX; }
  float GetStuckCounter() const { return mfStuckCounter; }
  float GetMaxStuckCounter() const { return mfMaxStuckCounter; }
  void ResetStuckCounter() { mfStuckCounter = 0; }

  ///////////////////////////
  // Animation
  int PlayAnimation(const tString &asName, float afFade, bool abLoop, bool abTransition, const tString &asCallback);
  int PlayTrackAnimation(cLuxTrackNode *apNode);
  void SetUseMoveStateAnimations(bool abX);
  bool GetUseMoveStateAnimations() const { return mbUseMoveStateAnimations; }
  void SetupIdleExtra(const tString &asName, float afMinWait, float afMaxWait, bool abPauseProcAnims);
  void SetIdleExtraAnimActive(bool abX) { mbIdleExtraActive = abX; }
  bool GetIdleExtraAnimActive() const { return mbIdleExtraActive; }

  // Plain settings, all exposed to scripts.
  float mfTurnMinBreakAngle = 0.69813170f, mfTurnBreakMul = 1, mfTurnSpeedMul = 3, mfTurnMaxSpeed = 4;
  // Move-state animation thresholds (m/s, turning in rad/s).
  float mfStoppedToWalkSpeed = 0.05f, mfWalkToRunSpeed = 1, mfWalkToStoppedSpeed = 0.1f, mfRunToWalkSpeed = 0.9f;
  float mfTurnStoppedToWalkSpeed = 0.07f, mfTurnWalkToStoppedSpeed = 0.03f;
  float mfMoveSpeedAnimMul = 1, mfVerticalMoveSpeedExtraAnimMul = 0;
  // Leaning into turns.
  bool mbBankingActive = false;
  float mfBankingAngleMul = 1, mfBankingMaxAngle = 0.78539816f, mfBankingSpeedMul = 1, mfBankingMaxSpeed = 1;

  // In the order of the move states below.
  tString mvAnimNames[4] = {"Backward", "Idle", "Walk", "Run"};
  tString msIdleExtraAnim;

private:
  enum { eMoveState_Backward, eMoveState_Idle, eMoveState_Walk, eMoveState_Run, eMoveState_None };

  eCharDir MoveAxis() const { return mlDirection >= eLuxCharMoveDirection_Right ? eCharDir_Right : eCharDir_Forward; }
  float MoveSign() const { return mlDirection == eLuxCharMoveDirection_Backward || mlDirection == eLuxCharMoveDirection_Left ? -1.0f : 1.0f; }
  /** Body angles (pitch, yaw) that make the move direction point at the turn goal. */
  cVector2f GoalAngleDistance(iCharacterBody *apBody) const;
  cVector2f AnglesToPos(iCharacterBody *apBody, const cVector3f &avPos) const;
  void UpdateAvoidance(iCharacterBody *apBody, float dt);
  cVector3f WallAvoidance(iCharacterBody *apBody) const;
  cVector3f DynamicAvoidance(iCharacterBody *apBody) const;
  void UpdateStuckCounter(iCharacterBody *apBody, float dt);
  void UpdateTurning(iCharacterBody *apBody, float dt);
  void UpdateRoll(iCharacterBody *apBody, float dt);
  void UpdateMoveAnimation(iCharacterBody *apBody, float dt);
  void UpdateIdleExtra(float dt);

  iCharacterBody *mpCharBody = nullptr;
  float mfTimeStep = 1.0f / 60.0f;

  int mlDirection = eLuxCharMoveDirection_Forward;
  float mfMaxForwardSpeed = 2, mfMaxBackwardSpeed = 1;
  bool mbUse3D = false;
  std::map<int, cSpeedState> m_mapSpeedStates;
  int mlSetupSpeedState = -1;

  bool mbTurning = false;
  float mfGoalYaw = 0, mfGoalPitch = 0;
  float mfTurnSpeed = 0, mfTurnGoalSpeed = 0, mfTurnSign = 0;
  tString msTurnedCallback;

  bool mbWallAvoidance = false, mbDynamicAvoidance = false;
  float mfWallRadius = 0, mfWallSteer = 0, mfDynamicDistance = 2, mfDynamicMinMass = 4, mfDynamicSteer = 1;
  int mlWallSamples = 0;
  float mfAvoidanceCount = 0;
  cVector3f mvAvoidance = 0, mvAvoidanceGoal = 0;
  cVector3f mvMoveGoal = 0; // of the last MoveToPos

  float mfStuckCounter = 0, mfMaxStuckCounter = 2;
  std::vector<cVector3f> mvMoveDeltas; // ring buffer of the last moves
  size_t mlMoveDeltaIdx = 0;
  cVector3f mvLastStuckPos = 0;
  bool mbHasLastStuckPos = false;

  // The state follows the measured speed with hysteresis, so re-paths and
  // waypoint switches do not flip idle/walk.
  bool mbUseMoveStateAnimations = true;
  int mlMoveState = eMoveState_None;
  int mlScriptLoop = -1;
  float mfGaitVerticalSpeed = 0;
  int mlIdleExtraNum = 0;
  float mfIdleExtraMinWait = 0, mfIdleExtraMaxWait = 0;
  float mfIdleExtraWait = 0, mfIdleExtraPlayTime = 0;
  bool mbIdleExtraActive = true, mbIdleExtraPausesProcAnims = false;
};
class cLuxHeadTracker: public iLuxEntityComponent {
public:
  static void Reflect(hpl::IReflection& context);
 explicit cLuxHeadTracker(iLuxEntity* e): iLuxEntityComponent(e,5) {}
 void SetActive(bool x) { mbActive=x; }
 bool IsActive() const { return mbActive; }
 void SetMaxAngle(float x) { mfMaxAngle=x; }
 float GetMaxAngle() const { return mfMaxAngle; }
 void SetMoveSpeedMul(float x) { mfSpeedMul=x; }
 void SetMoveMaxSpeed(float x) { mfMaxSpeed=x; }
 void SetAngleOffset(float x) { mfOffset=x; }
 void Setup(const std::vector<tString>& names,const std::vector<float>& muls);
 void SetTrackEntity(iLuxEntity* x);
 void Update(float dt);
 void OnRecieveMessage(const cLuxEntityMessage &message) override;
 void SerializeState(cLuxStateArchive &ar) override;
 void LoadFromVariables(cResourceVarsObject* vars);
private:
 bool mbActive=true, mbPaused=false; // paused while an animation moves the head itself
 float mfMaxAngle=1.57f, mfSpeedMul=1, mfMaxSpeed=3, mfOffset=0;
 int mlTargetID=-1;
 struct Bone { tString name; float mul; cVector3f axis; };
 tString msChestBone;
 std::vector<Bone> mvBones;
 float mfAngle=0;
};
#endif
