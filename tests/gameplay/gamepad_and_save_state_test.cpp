// The controller page's labels (LuxGamepadMapping.h), and what a save keeps of the
// tone mapping and of old saves that lack it (LuxStateArchive.h).
#include "LuxGamepadMapping.h"
#include "LuxStateArchive.h"
#include "scene/ToneMappingState.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

static void Check(bool abX, const char *asWhat) {
  if (abX) return;
  std::fprintf(stderr, "FAILED: %s\n", asWhat);
  std::exit(1);
}
#define CHECK(x) Check((x), #x)

static bool Close(float a, float b) { return std::fabs(a - b) < 1e-4f; }

static void TestGamepad() {
  using namespace luxpad;
  CHECK(GetActions("Default", "Gamepad.0.Button.0") == "Jump/MenuConfirm");
  CHECK(GetActions("Default", "Gamepad.0.Button.1") == "Crouch/InteractCancel/MenuCancel");
  CHECK(GetActions("Default", "Gamepad.0.Axis.5.Positive") == "Interact/MenuConfirm");
  CHECK(GetActions("Default", "Gamepad.0.Button.2").empty());
  CHECK(GetActions("Default", kLeftStick) == "GamepadMove");
  CHECK(GetActions("Left", kLeftStick) == "GamepadLook");
  CHECK(GetActions("Left", kRightStick) == "GamepadMove");
  CHECK(GetActions("Left", "Gamepad.0.Button.0") == "Jump/MenuConfirm");

  CHECK(GetLayout("Gamepad.0.Button.11") == "dpad_base,dpad_up");
  CHECK(GetLayout(kRightStick) == "stick_r");
  CHECK(GetLayout("Gamepad.0.Axis.5.Positive") == "but_rt");
  CHECK(GetLayout("Gamepad.0.Button.15").empty());
  CHECK(GetLayout("Gamepad.0.Button.").empty());
  CHECK(GetLayout("Keyboard.A").empty());
  // Every bound control has a picture.
  for (const cBind &bind : gvBinds) CHECK(!GetLayout(bind.msControl).empty());
}

static void TestToneMappingSave() {
  using hpl::cVector3f;
  hpl::cToneMappingState state;
  hpl::cMapToneMapping map;
  map.mfExposure = 1;
  map.msColorGradingTexture = "start.dds";
  state.SetMapSettings(map);
  state.Update(cVector3f(0), 0.1f);
  state.SetKey(0.7f);
  state.FadeExposure(3, 2);
  state.FadeGrading("goal.dds", 4);
  state.Update(cVector3f(0), 1);

  cLuxStateArchive save;
  save.Var("ToneMapping", state);
  cLuxStateArchive load(save.ToString());
  hpl::cToneMappingState loaded;
  loaded.SetMapSettings(hpl::cMapToneMapping());
  load.Var("ToneMapping", loaded);
  CHECK(load.GetUnusedNames().empty());
  // The same now, and the running fades go on alike to their ends.
  for (int i = 0; i < 6; ++i) {
    const hpl::cToneMapFrame a = state.GetFrame(), b = loaded.GetFrame();
    CHECK(Close(a.mfExposure, b.mfExposure) && Close(a.mfKey, b.mfKey) && Close(a.mfWhiteCut, b.mfWhiteCut));
    CHECK(a.msGrading == b.msGrading && a.msTargetGrading == b.msTargetGrading);
    CHECK(Close(a.mfGradingBlend, b.mfGradingBlend));
    state.Update(cVector3f(0), 0.7f);
    loaded.Update(cVector3f(0), 0.7f);
  }
  CHECK(Close(loaded.GetExposure(), 3));
  CHECK(loaded.GetFrame().msGrading == "goal.dds");

  // A save from before: the map's own settings stay.
  cLuxStateArchive old(cLuxStateArchive().ToString());
  old.Var("ToneMapping", loaded);
  CHECK(Close(loaded.GetExposure(), 3) && Close(loaded.GetKey(), 0.7f));
}

int main() {
  TestGamepad();
  TestToneMappingSave();
  return 0;
}
