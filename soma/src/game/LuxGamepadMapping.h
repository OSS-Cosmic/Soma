#ifndef LUX_GAMEPAD_MAPPING_H
#define LUX_GAMEPAD_MAPPING_H

// Retail's gamepad layout (script/base/InputHandler.hps, CreateInputProfiles), for
// the labels of the controller page. The bindings themselves are gvLuxInputs and
// UpdateScriptPlayerInput. Standard library only: unit tested without the engine.

#include <cstdlib>
#include <string>

namespace luxpad {

struct cBind { const char* msAction; const char* msControl; const char* msLeftHanded; };

inline const char* const kLeftStick = "Gamepad.0.Axis.0.Positive.Axis.1.Negative";
inline const char* const kRightStick = "Gamepad.0.Axis.2.Positive.Axis.3.Negative";

// In retail's order. msLeftHanded: the control in the "Left" preset, if it differs.
inline const cBind gvBinds[] = {
	{"GamepadMove", kLeftStick, kRightStick},
	{"GamepadLook", kRightStick, kLeftStick},
	{"Jump", "Gamepad.0.Button.0", nullptr},
	{"Crouch", "Gamepad.0.Button.1", nullptr},
	{"Run", "Gamepad.0.Axis.4.Positive", nullptr},
	{"OpenInventory", "Gamepad.0.Button.4", nullptr},
	{"Interact", "Gamepad.0.Axis.5.Positive", nullptr},
	{"Flashlight", "Gamepad.0.Button.3", nullptr},
	{"InteractCancel", "Gamepad.0.Button.1", nullptr},
	{"Throw", "Gamepad.0.Button.9", nullptr},
	{"AnalogLean", "Gamepad.0.Button.10", nullptr},
	{"GamepadRotateUp", "Gamepad.0.Button.11", nullptr},
	{"GamepadRotateDown", "Gamepad.0.Button.12", nullptr},
	{"GamepadRotateLeft", "Gamepad.0.Button.13", nullptr},
	{"GamepadRotateRight", "Gamepad.0.Button.14", nullptr},
	{"MenuConfirm", "Gamepad.0.Button.0", nullptr},
	{"MenuCancel", "Gamepad.0.Button.1", nullptr},
	{"MenuUp", "Gamepad.0.Button.11", nullptr},
	{"MenuDown", "Gamepad.0.Button.12", nullptr},
	{"MenuLeft", "Gamepad.0.Button.13", nullptr},
	{"MenuRight", "Gamepad.0.Button.14", nullptr},
	{"MenuConfirm", "Gamepad.0.Axis.5.Positive", nullptr},
	{"OpenMenu", "Gamepad.0.Button.6", nullptr},
	{"GamepadBack", "Gamepad.0.Button.4", nullptr},
};

// Names of the actions on a control, "Jump/MenuConfirm"; empty if it has none.
inline std::string GetActions(const std::string& asPreset, const std::string& asControl)
{
	std::string sOut;
	for(const cBind& bind : gvBinds)
	{
		const char* sControl = asPreset == "Left" && bind.msLeftHanded ? bind.msLeftHanded : bind.msControl;
		if(asControl != sControl) continue;
		if(!sOut.empty()) sOut += '/';
		sOut += bind.msAction;
	}
	return sOut;
}

// Pictures of a control, bottom one first: "dpad_base,dpad_up". Empty if unknown.
inline std::string GetLayout(const std::string& asControl)
{
	static const char* const vButtons[] = {
		"but_a", "but_b", "but_x", "but_y", "but_back", "but_xbox", "but_start", "stick_l", "stick_r", "but_lb",
		"but_rb", "dpad_base,dpad_up", "dpad_base,dpad_down", "dpad_base,dpad_left", "dpad_base,dpad_right"};
	static const char* const vAxes[] = {"stick_l", "stick_l", "stick_r", "stick_r", "but_lt", "but_rt"};

	const std::string sButton = "Gamepad.0.Button.", sAxis = "Gamepad.0.Axis.";
	const bool bButton = asControl.compare(0, sButton.size(), sButton) == 0;
	if(!bButton && asControl.compare(0, sAxis.size(), sAxis) != 0) return "";
	const char* sNumber = asControl.c_str() + (bButton ? sButton.size() : sAxis.size());
	if(*sNumber < '0' || *sNumber > '9') return "";
	const int lId = std::atoi(sNumber);
	if(bButton) return lId < 15 ? vButtons[lId] : "";
	return lId < 6 ? vAxes[lId] : "";
}

// The control an action is on, or nullptr. The first one if it has several.
inline const char* GetControl(const std::string& asPreset, const std::string& asAction)
{
	for(const cBind& bind : gvBinds)
		if(asAction == bind.msAction) return asPreset == "Left" && bind.msLeftHanded ? bind.msLeftHanded : bind.msControl;
	return nullptr;
}

// What a control is called in a hint: "RT". Empty if unknown.
inline std::string GetControlName(const std::string& asControl)
{
	static const struct { const char* msLayout; const char* msName; } vNames[] = {
		{"but_a", "A"}, {"but_b", "B"}, {"but_x", "X"}, {"but_y", "Y"}, {"but_back", "Back"}, {"but_xbox", "Guide"},
		{"but_start", "Start"}, {"but_lb", "LB"}, {"but_rb", "RB"}, {"but_lt", "LT"}, {"but_rt", "RT"},
		{"dpad_base,dpad_up", "D-Pad Up"}, {"dpad_base,dpad_down", "D-Pad Down"},
		{"dpad_base,dpad_left", "D-Pad Left"}, {"dpad_base,dpad_right", "D-Pad Right"},
		{"stick_l", "Left Stick"}, {"stick_r", "Right Stick"}};
	const std::string sLayout = GetLayout(asControl);
	for(const auto& name : vNames) if(sLayout == name.msLayout) return name.msName;
	return "";
}

} // namespace luxpad

#endif // LUX_GAMEPAD_MAPPING_H
