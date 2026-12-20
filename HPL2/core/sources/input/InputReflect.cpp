#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"
#include "input/Action.h"
#include "input/Gamepad.h"
#include "input/Keyboard.h"
#include "input/Mouse.h"

namespace hpl {

void cAction::Reflect(ReflectContext& context) {
  auto binding = context.Class<cAction>("cAction");
  binding.Method<&cAction::AddSubAction>("void AddSubAction(iSubAction @apSubAction)");
  binding.Method<&cAction::ClearSubActions>("void ClearSubActions()");
  binding.Method<&cAction::ResetToCurrentState>("void ResetToCurrentState()");
  binding.Adapter<[](cAction* self, int a0) -> iSubAction* { return self->GetSubAction(a0); }>("iSubAction@ GetSubAction(int alIdx)");
  binding.Adapter<[](cAction* self) -> int { return self->GetSubActionNum(); }>("int GetSubActionNum()");
  binding.Method<&cAction::GetName>("const tString& GetName()");
  binding.Method<&cAction::GetId>("int GetId()");
}

void iGamepad::Reflect(ReflectContext& context) {
  auto binding = context.Class<iGamepad>("iGamepad");
  binding.Method<&iGamepad::SetRumble>("void SetRumble(float afValue, int alMillisec)");
  binding.Method<&iGamepad::GetGamepadName>("tString GetGamepadName()");
  binding.Method<&iGamepad::GetNumButtons>("int GetNumButtons()");
  binding.Method<&iGamepad::GetNumAxes>("int GetNumAxes()");
  binding.Method<&iGamepad::GetNumHats>("int GetNumHats()");
  binding.Method<&iGamepad::GetNumBalls>("int GetNumBalls()");
  binding.Method<&iGamepad::HasInputUpdates>("bool HasInputUpdates()");
  binding.Method<&iGamepad::ButtonIsPressed>("bool ButtonIsPressed()");
  binding.Method<&iGamepad::ButtonIsReleased>("bool ButtonIsReleased()");
  binding.Method<&iGamepad::GetAxisDeadZoneRadiusValue>("float GetAxisDeadZoneRadiusValue()");
  binding.Method<&iGamepad::SetAxisDeadZoneRadiusValue>("void SetAxisDeadZoneRadiusValue(float afValue)");
  binding.Method<&iGamepad::AxesUpdated>("bool AxesUpdated()");
  binding.Method<&iGamepad::HatsChanged>("bool HatsChanged()");
}

void iKeyboard::Reflect(ReflectContext& context) {
  auto binding = context.Class<iKeyboard>("iKeyboard");
  binding.Method<&iKeyboard::KeyIsPressed>("bool KeyIsPressed()");
  binding.Method<&iKeyboard::GetModifier>("int GetModifier()");
  binding.Method<&iKeyboard::KeyIsReleased>("bool KeyIsReleased()");
}

void iMouse::Reflect(ReflectContext& context) {
  auto binding = context.Class<iMouse>("iMouse");
  binding.Method<&iMouse::Update>("void Update()");
  binding.Method<&iMouse::GetAbsPosition>("cVector2l GetAbsPosition()");
  binding.Method<&iMouse::GetRelPosition>("cVector2l GetRelPosition()");
}

void iSubAction::Reflect(ReflectContext& context) {
  auto binding = context.Class<iSubAction>("iSubAction");
  binding.Method<&iSubAction::GetValue>("float GetValue()");
  binding.Method<&iSubAction::GetInputName>("tString GetInputName()");
  binding.Method<&iSubAction::GetInputType>("tString GetInputType()");
}

void ReflectInput(ReflectContext& context) {
  cAction::Reflect(context);
  iGamepad::Reflect(context);
  iKeyboard::Reflect(context);
  iMouse::Reflect(context);
  iSubAction::Reflect(context);
}

} // namespace hpl
