#ifndef LUX_SCRIPT_INPUT_H
#define LUX_SCRIPT_INPUT_H

// Mapping between the Amnesia input actions (eLuxAction) and SOMA's script
// enums eAction / eAnalogType (script/base/InputHandler_Types.hps). The script
// enums are plain declaration order, so the values are fixed here.

namespace hpl3input {

enum eAction
{
	eAction_Forward = 0,
	eAction_Backward = 1,
	eAction_Left = 2,
	eAction_Right = 3,
	eAction_Jump = 4,
	eAction_Crouch = 5,
	eAction_Run = 6,
	eAction_LeanRight = 7,
	eAction_LeanLeft = 8,
	eAction_AnalogLean = 9,
	eAction_Flashlight = 10,
	eAction_OpenMenu = 11,
	eAction_OpenInventory = 12,
	eAction_Examine = 13,
	eAction_Interact = 14,
	eAction_InteractCancel = 15,
	eAction_Throw = 16,
	eAction_InteractRotate = 26,
	eAction_ScrollUp = 27,
	eAction_ScrollDown = 28,
};

enum eAnalogType
{
	eAnalogType_Look = 0,
	eAnalogType_Move = 1,
	eAnalogType_Scroll = 2,
	eAnalogType_GamepadMove = 3,
	eAnalogType_Lean = 4,
	eAnalogType_GamepadRotate = 5,
};

/** eLuxAction -> SOMA eAction, -1 if none. */
int LuxActionToScriptAction(int alLuxAction);
/** SOMA eAction -> eLuxAction, -1 if none. */
int ScriptActionToLuxAction(int alScriptAction);
/** Every script action a Lux action drives (one key can raise several), in dispatch order. */
int LuxActionToScriptActions(int alLuxAction, int* apOut, int alMax);

/** Amount sent as eAnalogType_Lean: right is positive, both keys cancel out. */
inline float LeanAmount(bool abLeft, bool abRight) { return (abRight ? 1.0f : 0.0f) - (abLeft ? 1.0f : 0.0f); }

} // namespace hpl3input

#endif // LUX_SCRIPT_INPUT_H
