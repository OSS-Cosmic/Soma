// HPL3 script API: prop globals (Prop_, Lamp_, Lever_, SwingDoor_, Button_, ...).
//
// Most run the prop script's _Global_ handler through
// cScript::RunGlobalFunc(name, class, func), like retail (args and handler
// names are from the retail binary).

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptHelpers.h"
#include "engine/Engine.h"
#include "impl/ScriptBind.h"
#include "system/Trace.h"

#include <string>
#include <vector>

#include "LuxProp.h"
#include "LuxScriptObject.h"

using namespace hpl;

namespace hpl3script {

bool RunPropGlobal(const std::string &asName, const char *asClass, const char *asFunc, const char *asCaller) {
  if (cLuxScriptObject::RunGlobalFunc(asName, asClass, asFunc)) return true;
  HPL_Error("Game", false, "Could not find prop with name '%s' for %s", asName.c_str(), asCaller);
  return false;
}

// Prop actions (Lamp_SetLit, Lever_SetStuckState, ...): retail sets the global
// args, then runs the prop script's _Global_ function on every match.
// Call after setting the args (cScript_SetGlobalArg*).
bool RunPropGlobalAll(const std::string &asName, const char *asClass, const char *asFunc, const char *asCaller) {
  bool bAny = false;
  for (iLuxEntity *e : Entities(asName, asCaller))
    if (cLuxScriptObject::RunGlobalFunc(e->GetName(), asClass, asFunc)) bAny = true;
  if (!bAny) HPL_Error("Game", false, "Could not find prop with name '%s' for %s", asName.c_str(), asCaller);
  return bAny;
}

namespace {

bool MovingButtonIsSwitchedOn(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropMovingButton", "_Global_IsSwitchedOn", "MovingButton_IsSwitchedOn") &&
         GetGlobalReturnBool();
}
float MovingButtonGetStateAmount(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropMovingButton", "_Global_GetStateAmount", "MovingButton_GetStateAmount")
             ? GetGlobalReturnFloat()
             : 0.0f;
}
bool LampGetLit(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropLamp", "_Global_GetLit", "Lamp_GetLit") && GetGlobalReturnBool();
}

void LampSetLit(const std::string &asName, bool abLit, bool abEffects) {
  SetGlobalFuncArgBool(0, abLit);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropLamp", "_Global_SetLit", "Lamp_SetLit");
}
void LampSetFlickerActive(const std::string &asName, bool abActive) {
  SetGlobalFuncArgBool(0, abActive);
  RunPropGlobalAll(asName, "cScrPropLamp", "_Global_SetFlickerActive", "Lamp_SetFlickerActive");
}
void LampSetupFlicker(const std::string &asName, float afMinOnTime, float afMaxOnTime, float afMinOffTime,
                      float afMaxOffTime, bool abFade, const std::string &asOnSound, const std::string &asOffSound,
                      const std::string &asOnPS, const std::string &asOffPS) {
  SetGlobalFuncArgFloat(0, afMinOnTime);
  SetGlobalFuncArgFloat(1, afMaxOnTime);
  SetGlobalFuncArgFloat(2, afMinOffTime);
  SetGlobalFuncArgFloat(3, afMaxOffTime);
  SetGlobalFuncArgBool(4, abFade);
  SetGlobalFuncArgString(5, asOnSound);
  SetGlobalFuncArgString(6, asOffSound);
  SetGlobalFuncArgString(7, asOnPS);
  SetGlobalFuncArgString(8, asOffPS);
  RunPropGlobalAll(asName, "cScrPropLamp", "_Global_SetupFlicker", "Lamp_SetupFlicker");
}

int LeverGetState(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropLever", "_Global_GetState", "Lever_GetState") ? GetGlobalReturnInt() : 0;
}
void LeverSetStuckState(const std::string &asName, int alState, bool abEffects) {
  SetGlobalFuncArgInt(0, alState);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropLever", "_Global_SetStuckState", "Lever_SetStuckState");
}
void LeverSetInteractionDisablesStuck(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropLever", "_Global_SetInteractionDisablesStuck", "Lever_SetInteractionDisablesStuck");
}
void LeverSetAutoMoveEnabled(const std::string &asName, bool abAutoMove) {
  SetGlobalFuncArgBool(0, abAutoMove);
  RunPropGlobalAll(asName, "cScrPropLever", "_Global_SetAutoMoveEnabled", "Lever_SetAutoMoveEnabled");
}
void LeverSetAutoMoveTarget(const std::string &asName, int alTarget) {
  SetGlobalFuncArgInt(0, alTarget);
  RunPropGlobalAll(asName, "cScrPropLever", "_Global_SetAutoMoveTarget", "Lever_SetAutoMoveTarget");
}

void ToolPickUp(const std::string &asName, bool abEquipTool, bool abCallback) {
  SetGlobalFuncArgBool(0, abEquipTool);
  SetGlobalFuncArgBool(1, abCallback);
  RunPropGlobal(asName, "cScrPropTool", "_Global_PickUp", "Tool_PickUp");
}
void ToolSetAutoHideAfterPickup(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropTool", "_Global_SetAutoHide", "Tool_SetAutoHideAfterPickup");
}
void ToolSetHighlightActive(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropTool", "_Global_SetHighlightActive", "Tool_SetHighlightActive");
}
std::string ToolGetHandAnimationSuffix(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropTool", "_Global_GetHandAnimationSuffix", "Tool_GetHandAnimationSuffix")
             ? GetGlobalReturnString()
             : std::string();
}

void PropSetStaticPhysics(const std::string &asName, bool abX) {
  for (iLuxProp *p : Props(asName, "Prop_SetStaticPhysics")) {
    p->SetStaticPhysics(abX);
    if (!abX)
      for (int i = 0; i < p->GetBodyNum(); ++i) p->GetBody(i)->Enable();
  }
}

void PropSetHealth(const std::string &asName, float afHealth) {
  for (iLuxProp *p : Props(asName, "Prop_SetHealth")) p->SetHealth(afHealth);
}

void PropAlignRotation(const std::string &asName, const std::string &asTarget, float afAcc, float afMaxSpeed,
                       float afSlowDownDist, bool abResetSpeed, const std::string &asCallback) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *pTarget = m ? m->GetEntityByName(asTarget) : nullptr;
  if (!pTarget || !pTarget->GetAttachEntity()) {
    HPL_Error("Game", false, "Could not find target entity '%s' for Prop_AlignRotation", asTarget.c_str());
    return;
  }
  const cMatrixf mtxRot = pTarget->GetAttachEntity()->GetWorldMatrix().GetRotation();
  for (iLuxProp *p : Props(asName, "Prop_AlignRotation")) {
    iEntity3D *pEnt = p->GetAttachEntity();
    if (!pEnt) continue;
    cMatrixf mtx = mtxRot;
    mtx.SetTranslation(pEnt->GetWorldPosition());
    if (p->GetMainBody())
      p->MoveAngularTo(mtx, afAcc, afMaxSpeed, afSlowDownDist, abResetSpeed, false, 0, 0, asCallback);
    else pEnt->SetMatrix(mtx);
  }
}

void PropSetActiveAndFade(const std::string &asName, bool abActive, float afFadeTime) {
  for (iLuxProp *p : Props(asName, "Prop_SetActiveAndFade")) {
    p->SetActive(abActive);
    if (abActive) p->FadeInMeshEntity(afFadeTime);
    else if (p->GetMeshEntity() && afFadeTime > 0) CurrentMap()->AddDissolveEntity(p->GetMeshEntity(), afFadeTime);
  }
}

void PropMoveLinearTo(const std::string &asName, const std::string &asTarget, float afAcc, float afMaxSpeed,
                      float afSlowDownDist, bool abResetSpeed, const std::string &asCallback) {
  cLuxMap *m = CurrentMap();
  iLuxEntity *pTarget = m ? m->GetEntityByName(asTarget) : nullptr;
  if (!pTarget || !pTarget->GetAttachEntity()) {
    HPL_Error("Game", false, "Could not find target entity '%s' for Prop_MoveLinearTo", asTarget.c_str());
    return;
  }
  const cVector3f vGoal = pTarget->GetAttachEntity()->GetWorldPosition();
  for (iLuxProp *p : Props(asName, "Prop_MoveLinearTo")) p->MoveLinearTo(vGoal, afAcc, afMaxSpeed, afSlowDownDist, abResetSpeed, asCallback);
}

// Rotate about avAxis until told otherwise, through the origin of asOffsetEntity if there is one.
void RotateProps(const std::string &asName, float afAcc, float afGoalSpeed, const cVector3f *apAxis, bool abResetSpeed,
                 const std::string &asOffsetEntity) {
  iLuxEntity *pOffset = asOffsetEntity.empty() ? nullptr : FindEntity(asOffsetEntity, "Prop_RotateToSpeed");
  for (iLuxProp *p : Props(asName, "Prop_RotateToSpeed")) {
    if (p->GetBodyNum() <= 0) {
      HPL_Error("Game", false, "Prop '%s' has no body to rotate", p->GetName().c_str());
      continue;
    }
    const cMatrixf mtxInv = cMath::MatrixInverse(p->GetMainBody()->GetWorldMatrix());
    // No axis given: the local y axis of the offset entity, or of the prop itself.
    const cVector3f vAxis = apAxis ? *apAxis : (pOffset ? cMath::MatrixInverse(EntityMatrix(pOffset)) : mtxInv).GetUp();
    const cVector3f vWorld = pOffset ? EntityPosition(pOffset) : cVector3f(0);
    p->RotateAtSpeed(afAcc, afGoalSpeed, vAxis, abResetSpeed, pOffset != nullptr, vWorld,
                     pOffset ? cMath::MatrixMul(mtxInv, vWorld) : cVector3f(0));
  }
}
void PropRotateToSpeed(const std::string &asName, float afAcc, float afGoalSpeed, const cVector3f &avAxis,
                       bool abResetSpeed, const std::string &asOffsetEntity) {
  RotateProps(asName, afAcc, afGoalSpeed, &avAxis, abResetSpeed, asOffsetEntity);
}
void PropRotateToSpeedNoAxis(const std::string &asName, float afAcc, float afGoalSpeed, bool abResetSpeed,
                             const std::string &asOffsetEntity) {
  RotateProps(asName, afAcc, afGoalSpeed, nullptr, abResetSpeed, asOffsetEntity);
}

void PropStopMovement(const std::string &asName) {
  for (iLuxProp *p : Props(asName, "Prop_StopMovement")) p->StopMove();
}

void PropDisableCollisionUntilOutsidePlayer(const std::string &asName) {
  for (iLuxProp *p : Props(asName, "Prop_DisableCollisionUntilOutsidePlayer")) p->SetDisableCollisionUntilOutSidePlayer(true);
}

void ReadableSetCloseCallback(const std::string &asName, const std::string &asCallback) {
  SetGlobalFuncArgString(0, asCallback);
  RunPropGlobalAll(asName, "cScrPropReadable", "_Global_SetCloseCallback", "Readable_SetCloseCallback");
}

// Each runs the prop script's _Global_ handler (args/handler names from the
// retail binary), or works on the prop GUI directly for the Terminal natives.

void SwingDoorSetOpenAmount(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_SetOpenAmount", "SwingDoor_SetOpenAmount");
}
void SwingDoorSetLocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_SetLocked", "SwingDoor_SetLocked");
}
void SwingDoorSetBlocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_SetBlocked", "SwingDoor_SetBlocked");
}
void SwingDoorSetClosed(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_SetClosed", "SwingDoor_SetClosed");
}
void SwingDoorSetDisableAutoClose(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_SetDisableAutoClose", "SwingDoor_SetDisableAutoClose");
}
bool SwingDoorGetLocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSwingDoor", "_Global_GetLocked", "SwingDoor_GetLocked") ? GetGlobalReturnBool() : false;
}
bool SwingDoorGetBlocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSwingDoor", "_Global_GetBlocked", "SwingDoor_GetBlocked") ? GetGlobalReturnBool() : false;
}
bool SwingDoorGetClosed(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSwingDoor", "_Global_GetClosed", "SwingDoor_GetClosed") ? GetGlobalReturnBool() : false;
}
int SwingDoorGetState(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSwingDoor", "_Global_GetDoorState", "SwingDoor_GetState") ? GetGlobalReturnInt() : 0;
}
float SwingDoorGetOpenAmount(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSwingDoor", "_Global_GetOpenAmount", "SwingDoor_GetOpenAmount") ? GetGlobalReturnFloat() : 0.0f;
}
void SwingDoorAddDoorBodyImpulse(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropSwingDoor", "_Global_AddDoorBodyImpulse", "SwingDoor_AddDoorBodyImpulse");
}
bool PhysicsSlideDoorGetClosed(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropPhysicsSlideDoor", "_Global_GetClosed", "PhysicsSlideDoor_GetClosed") ? GetGlobalReturnBool() : false;
}
float PhysicsSlideDoorGetOpenAmount(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropPhysicsSlideDoor", "_Global_GetSlideAmount", "PhysicsSlideDoor_GetOpenAmount") ? GetGlobalReturnFloat() : 0.0f;
}
void PhysicsSlideDoorAutoMoveToState(const std::string &asName, int alState) {
  SetGlobalFuncArgInt(0, alState);
  RunPropGlobalAll(asName, "cScrPropPhysicsSlideDoor", "_Global_AutoMoveToState", "PhysicsSlideDoor_AutoMoveToState");
}
void PhysicsSlideDoorSetLocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropPhysicsSlideDoor", "_Global_SetLocked", "PhysicsSlideDoor_SetLocked");
}
void SlideDoorSetOpenAmount(const std::string &asName, float afX, bool abInstant) {
  SetGlobalFuncArgFloat(0, afX);
  SetGlobalFuncArgBool(1, abInstant);
  RunPropGlobalAll(asName, "cScrPropSlideDoor", "_Global_SetOpenAmount", "SlideDoor_SetOpenAmount");
}
// Retail SlideDoor_SetClosed ignores abInstant.
void SlideDoorSetClosed(const std::string &asName, bool abClosed, bool) {
  SlideDoorSetOpenAmount(asName, abClosed ? 0.0f : 1.0f, false);
}
float SlideDoorGetOpenAmount(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSlideDoor", "_Global_GetOpenAmount", "SlideDoor_GetOpenAmount") ? GetGlobalReturnFloat() : 0.0f;
}
void SlideDoorSetOpenableByAgent(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropSlideDoor", "_Global_SetOpenableByAgent", "SlideDoor_SetOpenableByAgent");
}
void SlideSetSlideAmount(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropSlide", "_Global_SetSlideAmount", "Slide_SetSlideAmount");
}
float SlideGetSlideAmount(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSlide", "_Global_GetSlideAmount", "Slide_GetSlideAmount") ? GetGlobalReturnFloat() : 0.0f;
}
cVector3f SlideGetSlideVel(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSlide", "_Global_GetSlideVel", "Slide_GetSlideVel") ? GetGlobalReturnVector3f() : cVector3f(0);
}
void SlideAutoMoveTo(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropSlide", "_Global_AutoMoveTo", "Slide_AutoMoveTo");
}
void SlideSetLocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropSlide", "_Global_SetLocked", "Slide_SetLocked");
}
bool SlideGetLocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropSlide", "_Global_GetLocked", "Slide_GetLocked") ? GetGlobalReturnBool() : false;
}
int WheelGetState(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropWheel", "_Global_GetState", "Wheel_GetState") ? GetGlobalReturnInt() : 0;
}
void WheelSetAngle(const std::string &asName, float afAngle, bool abAutoMove) {
  SetGlobalFuncArgFloat(0, afAngle);
  SetGlobalFuncArgBool(1, abAutoMove);
  RunPropGlobalAll(asName, "cScrPropWheel", "_Global_SetAngle", "Wheel_SetAngle");
}
float WheelGetCurrentAngle(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropWheel", "_Global_GetCurrentAngle", "Wheel_GetCurrentAngle") ? cMath::ToDeg(GetGlobalReturnFloat()) : 0.0f;
}
void WheelSetStuckState(const std::string &asName, int alState, bool abEffects) {
  SetGlobalFuncArgInt(0, alState);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropWheel", "_Global_SetStuckState", "Wheel_SetStuckState");
}
void WheelSetInteractionDisablesStuck(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropWheel", "_Global_SetInteractionDisablesStuck", "Wheel_SetInteractionDisablesStuck");
}
void ButtonSetSwitchedOn(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "", "_Global_SetSwitchedOn", "Button_SetSwitchedOn");
}
bool ButtonIsSwitchedOn(const std::string &asName) {
  return RunPropGlobal(asName, "", "_Global_IsSwitchedOn", "Button_IsSwitchedOn") ? GetGlobalReturnBool() : false;
}
void ButtonSetCanBeSwitchedOn(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropButton", "_Global_SetCanBeSwitchedOn", "Button_SetCanBeSwitchedOn");
}
void ButtonSetCanBeSwitchedOff(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropButton", "_Global_SetCanBeSwitchedOff", "Button_SetCanBeSwitchedOff");
}
void ButtonSetLocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropButton", "_Global_SetLocked", "Button_SetLocked");
}
void ButtonSetDisabled(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropButton", "_Global_SetDisabled", "Button_SetDisabled");
}
bool ButtonIsLocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropButton", "_Global_GetLocked", "Button_IsLocked") ? GetGlobalReturnBool() : false;
}
bool ButtonIsDisabled(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropButton", "_Global_GetDisabled", "Button_IsDisabled") ? GetGlobalReturnBool() : false;
}
void ButtonBlink(const std::string &asName) {
  RunPropGlobalAll(asName, "cScrPropButton", "_Global_Blink", "Button_Blink");
}
void MovingButtonSetSwitchedOn(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetSwitchedOn", "MovingButton_SetSwitchedOn");
}
void MovingButtonSetCanBeSwitchedOn(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetCanBeSwitchedOn", "MovingButton_SetCanBeSwitchedOn");
}
void MovingButtonSetCanBeSwitchedOff(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetCanBeSwitchedOff", "MovingButton_SetCanBeSwitchedOff");
}
void MovingButtonSetLocked(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetLocked", "MovingButton_SetLocked");
}
void MovingButtonSetDisabled(const std::string &asName, bool abX, bool abEffects) {
  SetGlobalFuncArgBool(0, abX);
  SetGlobalFuncArgBool(1, abEffects);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetDisabled", "MovingButton_SetDisabled");
}
bool MovingButtonIsLocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropMovingButton", "_Global_GetLocked", "MovingButton_IsLocked") ? GetGlobalReturnBool() : false;
}
bool MovingButtonIsDisabled(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropMovingButton", "_Global_GetDisabled", "MovingButton_IsDisabled") ? GetGlobalReturnBool() : false;
}
void MovingButtonBlink(const std::string &asName) {
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_Blink", "MovingButton_Blink");
}
void MovingButtonSetReturnToOffTime(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropMovingButton", "_Global_SetReturnToOffTime", "MovingButton_SetReturnToOffTime");
}
void LevelDoorSetLocked(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropLevelDoor", "_Global_SetLocked", "LevelDoor_SetLocked");
}
bool LevelDoorGetLocked(const std::string &asName) {
  return RunPropGlobal(asName, "cScrPropLevelDoor", "_Global_GetLocked", "LevelDoor_GetLocked") ? GetGlobalReturnBool() : false;
}
void MoveObjectSetState(const std::string &asName, float afState) {
  SetGlobalFuncArgFloat(0, afState);
  RunPropGlobalAll(asName, "cScrPropMoveObject", "_Global_MoveToState", "MoveObject_SetState");
}
void MoveObjectSetStateExt(const std::string &asName, float afState, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed) {
  SetGlobalFuncArgFloat(0, afState);
  SetGlobalFuncArgFloat(1, afAcc);
  SetGlobalFuncArgFloat(2, afMaxSpeed);
  SetGlobalFuncArgFloat(3, afSlowdownDist);
  SetGlobalFuncArgBool(4, abResetSpeed);
  RunPropGlobalAll(asName, "cScrPropMoveObject", "_Global_MoveToStateExt", "MoveObject_SetStateExt");
}
void MeterSetState(const std::string &asName, float afState, bool abFade) {
  SetGlobalFuncArgFloat(0, afState);
  SetGlobalFuncArgBool(1, abFade);
  RunPropGlobalAll(asName, "cScrPropMeter", "_Global_SetState", "Meter_SetState");
}
void MeterSetShakeMul(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropMeter", "_Global_SetShakeMul", "Meter_SetShakeMul");
}
void MeterSetSpeedMul(const std::string &asName, float afX) {
  SetGlobalFuncArgFloat(0, afX);
  RunPropGlobalAll(asName, "cScrPropMeter", "_Global_SetSpeedMul", "Meter_SetSpeedMul");
}
void PropSetAllowMapTransfer(const std::string &asName, bool abX) {
  for (iLuxEntity *e : Entities(asName, "Prop_SetAllowMapTransfer"))
    if (e->GetEntityType() == eLuxEntityType_Prop) static_cast<iLuxProp *>(e)->SetAllowMapTransfer(abX);
}

} // namespace

void RegisterPropFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("bool MovingButton_IsSwitchedOn(const tString& in asName)", &Gen<&MovingButtonIsSwitchedOn>);
  reflection.RegFunc("float MovingButton_GetStateAmount(const tString& in asName)", &Gen<&MovingButtonGetStateAmount>);
  reflection.RegFunc("bool Lamp_GetLit(const tString& in asName)", &Gen<&LampGetLit>);
  reflection.RegFunc("void Lamp_SetLit(const tString& in asName, bool abLit, bool abEffects)", &Gen<&LampSetLit>);
  reflection.RegFunc("void Lamp_SetFlickerActive(const tString& in asName, bool abActive)", &Gen<&LampSetFlickerActive>);
  reflection.RegFunc("void Lamp_SetupFlicker(const tString& in asName, float afMinOnTime, float afMaxOnTime, float afMinOffTime, "
          "float afMaxOffTime, bool abFade = false, const tString &in asOnSound = \"\", const tString &in asOffSound = \"\", "
          "const tString &in asOnPS = \"\", const tString &in asOffPS = \"\")",
          &Gen<&LampSetupFlicker>);
  reflection.RegFunc("int Lever_GetState(const tString& in asName)", &Gen<&LeverGetState>);
  reflection.RegFunc("void Lever_SetInteractionDisablesStuck(const tString& in asName, bool abX)", &Gen<&LeverSetInteractionDisablesStuck>);
  reflection.RegFunc("void Lever_SetStuckState(const tString& in asName, int alState, bool abEffects)", &Gen<&LeverSetStuckState>);
  reflection.RegFunc("void Lever_SetAutoMoveEnabled(const tString& in asName, bool abAutoMove)", &Gen<&LeverSetAutoMoveEnabled>);
  reflection.RegFunc("void Lever_SetAutoMoveTarget(const tString& in asName, int alTarget)", &Gen<&LeverSetAutoMoveTarget>);
  reflection.RegFunc("void Tool_PickUp(const tString &in asName, bool abEquipTool, bool abCallback)", &Gen<&ToolPickUp>);
  reflection.RegFunc("void Tool_SetAutoHideAfterPickup(const tString &in asName, bool abX)", &Gen<&ToolSetAutoHideAfterPickup>);
  reflection.RegFunc("void Tool_SetHighlightActive(const tString &in asName, bool abX)", &Gen<&ToolSetHighlightActive>);
  reflection.RegFunc("tString Tool_GetHandAnimationSuffix(const tString &in asName)", &Gen<&ToolGetHandAnimationSuffix>);
  reflection.RegFunc("void Prop_SetActiveAndFade(const tString &in asPropName, bool abActive, float afFadeTime)", &Gen<&PropSetActiveAndFade>);
  reflection.RegFunc("void Prop_MoveLinearTo(const tString &in asName, const tString &in asTargetEntity, float afAcceleration, "
          "float afMaxSpeed, float afSlowDownDist, bool abResetSpeed, const tString&in asCallback=\"\")",
          &Gen<&PropMoveLinearTo>);
  reflection.RegFunc("void Prop_SetStaticPhysics(const tString &in asPropName, bool abX)", &Gen<&PropSetStaticPhysics>);
  reflection.RegFunc("void Prop_SetHealth(const tString &in asPropName, float afHealth)", &Gen<&PropSetHealth>);
  reflection.RegFunc("void Prop_AlignRotation(const tString &in asName, const tString &in asTargetEntity, float afAcceleration, "
          "float afMaxSpeed, float afSlowDownDist, bool abResetSpeed, const tString&in asCallback=\"\")",
          &Gen<&PropAlignRotation>);
  reflection.RegFunc("void Prop_SetAllowMapTransfer(const tString &in asPropName, bool abX)", &Gen<&PropSetAllowMapTransfer>);
  reflection.RegFunc("void SwingDoor_SetOpenAmount(const tString& in asName, float afOpenAmount)", &Gen<&SwingDoorSetOpenAmount>);
  reflection.RegFunc("void SwingDoor_SetLocked(const tString& in asName, bool abLocked, bool abEffects)", &Gen<&SwingDoorSetLocked>);
  reflection.RegFunc("void SwingDoor_SetBlocked(const tString& in asName, bool abBlocked, bool abEffects)", &Gen<&SwingDoorSetBlocked>);
  reflection.RegFunc("void SwingDoor_SetClosed(const tString& in asName, bool abClosed, bool abEffects)", &Gen<&SwingDoorSetClosed>);
  reflection.RegFunc("void SwingDoor_SetDisableAutoClose(const tString& in asName, bool abDisableAutoClose)", &Gen<&SwingDoorSetDisableAutoClose>);
  reflection.RegFunc("bool SwingDoor_GetLocked(const tString& in asName)", &Gen<&SwingDoorGetLocked>);
  reflection.RegFunc("bool SwingDoor_GetBlocked(const tString& in asName)", &Gen<&SwingDoorGetBlocked>);
  reflection.RegFunc("bool SwingDoor_GetClosed(const tString& in asName)", &Gen<&SwingDoorGetClosed>);
  reflection.RegFunc("int SwingDoor_GetState(const tString& in asName)", &Gen<&SwingDoorGetState>);
  reflection.RegFunc("float SwingDoor_GetOpenAmount(const tString& in asName)", &Gen<&SwingDoorGetOpenAmount>);
  reflection.RegFunc("void SwingDoor_AddDoorBodyImpulse(const tString& in asName, float afImpulseAmount)", &Gen<&SwingDoorAddDoorBodyImpulse>);
  reflection.RegFunc("bool PhysicsSlideDoor_GetClosed(const tString& in asName)", &Gen<&PhysicsSlideDoorGetClosed>);
  reflection.RegFunc("float PhysicsSlideDoor_GetOpenAmount(const tString& in asName)", &Gen<&PhysicsSlideDoorGetOpenAmount>);
  reflection.RegFunc("void PhysicsSlideDoor_AutoMoveToState(const tString& in asName, int alState)", &Gen<&PhysicsSlideDoorAutoMoveToState>);
  reflection.RegFunc("void PhysicsSlideDoor_SetLocked(const tString& in asName, bool abLocked, bool abEffects)", &Gen<&PhysicsSlideDoorSetLocked>);
  reflection.RegFunc("void SlideDoor_SetOpenAmount(const tString& in asName, float afOpenAmount, bool abInstant = false)", &Gen<&SlideDoorSetOpenAmount>);
  reflection.RegFunc("void SlideDoor_SetClosed(const tString& in asName, bool abClosed, bool abInstant = false)", &Gen<&SlideDoorSetClosed>);
  reflection.RegFunc("float SlideDoor_GetOpenAmount(const tString& in asName)", &Gen<&SlideDoorGetOpenAmount>);
  reflection.RegFunc("void SlideDoor_SetOpenableByAgent(const tString& in asName, bool abX)", &Gen<&SlideDoorSetOpenableByAgent>);
  reflection.RegFunc("void Slide_SetSlideAmount(const tString& in asName, float afAmount)", &Gen<&SlideSetSlideAmount>);
  reflection.RegFunc("float Slide_GetSlideAmount(const tString& in asName)", &Gen<&SlideGetSlideAmount>);
  reflection.RegFunc("cVector3f Slide_GetSlideVel(const tString& in asName)", &Gen<&SlideGetSlideVel>);
  reflection.RegFunc("void Slide_AutoMoveTo(const tString& in asName, float afAmount)", &Gen<&SlideAutoMoveTo>);
  reflection.RegFunc("void Slide_SetLocked(const tString& in asName, bool abLocked, bool abEffects)", &Gen<&SlideSetLocked>);
  reflection.RegFunc("bool Slide_GetLocked(const tString& in asName)", &Gen<&SlideGetLocked>);
  reflection.RegFunc("int Wheel_GetState(const tString& in asName)", &Gen<&WheelGetState>);
  reflection.RegFunc("void Wheel_SetAngle(const tString& in asName, float afAngle, bool abAutoMove)", &Gen<&WheelSetAngle>);
  reflection.RegFunc("float Wheel_GetCurrentAngle(const tString& in asName)", &Gen<&WheelGetCurrentAngle>);
  reflection.RegFunc("void Wheel_SetStuckState(const tString& in asName, int alState, bool abEffects)", &Gen<&WheelSetStuckState>);
  reflection.RegFunc("void Wheel_SetInteractionDisablesStuck(const tString& in asName, bool abX)", &Gen<&WheelSetInteractionDisablesStuck>);
  reflection.RegFunc("void Button_SetSwitchedOn(const tString& in asName, bool abState, bool abEffects)", &Gen<&ButtonSetSwitchedOn>);
  reflection.RegFunc("bool Button_IsSwitchedOn(const tString& in asName)", &Gen<&ButtonIsSwitchedOn>);
  reflection.RegFunc("void Button_SetCanBeSwitchedOn(const tString& in asName, bool abState)", &Gen<&ButtonSetCanBeSwitchedOn>);
  reflection.RegFunc("void Button_SetCanBeSwitchedOff(const tString& in asName, bool abState)", &Gen<&ButtonSetCanBeSwitchedOff>);
  reflection.RegFunc("void Button_SetLocked(const tString& in asName, bool abState, bool abUseEffects = true)", &Gen<&ButtonSetLocked>);
  reflection.RegFunc("void Button_SetDisabled(const tString& in asName, bool abState, bool abUseEffects = true)", &Gen<&ButtonSetDisabled>);
  reflection.RegFunc("bool Button_IsLocked(const tString& in asName)", &Gen<&ButtonIsLocked>);
  reflection.RegFunc("bool Button_IsDisabled(const tString& in asName)", &Gen<&ButtonIsDisabled>);
  reflection.RegFunc("void Button_Blink(const tString& in asName)", &Gen<&ButtonBlink>);
  reflection.RegFunc("void MovingButton_SetSwitchedOn(const tString& in asName, bool abState, bool abEffects)", &Gen<&MovingButtonSetSwitchedOn>);
  reflection.RegFunc("void MovingButton_SetCanBeSwitchedOn(const tString& in asName, bool abState)", &Gen<&MovingButtonSetCanBeSwitchedOn>);
  reflection.RegFunc("void MovingButton_SetCanBeSwitchedOff(const tString& in asName, bool abState)", &Gen<&MovingButtonSetCanBeSwitchedOff>);
  reflection.RegFunc("void MovingButton_SetLocked(const tString& in asName, bool abState, bool abUseEffects = true)", &Gen<&MovingButtonSetLocked>);
  reflection.RegFunc("void MovingButton_SetDisabled(const tString& in asName, bool abState, bool abUseEffects = true)", &Gen<&MovingButtonSetDisabled>);
  reflection.RegFunc("bool MovingButton_IsLocked(const tString& in asName)", &Gen<&MovingButtonIsLocked>);
  reflection.RegFunc("bool MovingButton_IsDisabled(const tString& in asName)", &Gen<&MovingButtonIsDisabled>);
  reflection.RegFunc("void MovingButton_Blink(const tString& in asName)", &Gen<&MovingButtonBlink>);
  reflection.RegFunc("void MovingButton_SetReturnToOffTime(const tString& in asName, float afTime)", &Gen<&MovingButtonSetReturnToOffTime>);
  reflection.RegFunc("void LevelDoor_SetLocked(const tString& in asName, bool abState)", &Gen<&LevelDoorSetLocked>);
  reflection.RegFunc("bool LevelDoor_GetLocked(const tString& in asName)", &Gen<&LevelDoorGetLocked>);
  reflection.RegFunc("void MoveObject_SetState(const tString& in asName, float afState)", &Gen<&MoveObjectSetState>);
  reflection.RegFunc("void MoveObject_SetStateExt(const tString& in asName, float afState, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed)", &Gen<&MoveObjectSetStateExt>);
  reflection.RegFunc("void Meter_SetState(const tString& in asName, float afState, bool abFadeToState = true)", &Gen<&MeterSetState>);
  reflection.RegFunc("void Meter_SetShakeMul(const tString& in asName, float afShakeMul)", &Gen<&MeterSetShakeMul>);
  reflection.RegFunc("void Meter_SetSpeedMul(const tString& in asName, float afSpeedMul)", &Gen<&MeterSetSpeedMul>);
  reflection.RegFunc("void Prop_RotateToSpeed(const tString &in asPropName, float afAcc, float afGoalSpeed, const cVector3f &in avAxis, "
          "bool abResetSpeed, const tString &in asOffsetEntity)",
          &Gen<&PropRotateToSpeed>);
  reflection.RegFunc("void Prop_RotateToSpeed(const tString &in asPropName, float afAcc, float afGoalSpeed, bool abResetSpeed, "
          "const tString &in asOffsetEntity)",
          &Gen<&PropRotateToSpeedNoAxis>);
  reflection.RegFunc("void Prop_StopMovement(const tString &in asPropName)", &Gen<&PropStopMovement>);
  reflection.RegFunc("void Prop_DisableCollisionUntilOutsidePlayer(const tString &in asPropName)",
          &Gen<&PropDisableCollisionUntilOutsidePlayer>);
  reflection.RegFunc("void Readable_SetCloseCallback(const tString &in asName, const tString &in asCallback)",
          &Gen<&ReadableSetCloseCallback>);
}

} // namespace hpl3script
