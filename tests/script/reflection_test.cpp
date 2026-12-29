// Exercise the same probe and real-engine passes as cLuxScriptHandler.
#include "Hpl3ScriptApi.h"
#include "LuxScriptSerializer.h"
#include "LuxStateMachine.h"
#include "LuxPathfinder.h"
#include "LuxVoiceHandler.h"
#include "impl/GamepadSDL2.h"
#include "impl/PhysicsWorldNewton.h"
#include "impl/Reflection.h"
#include "impl/ScriptTString.h"
#include "impl/scriptbuilder.h"

#include <cstdio>


namespace {
using namespace hpl;

void Message(const asSMessageInfo *message, void *) {
  std::fprintf(stderr, "%s(%d): %s\n", message->section, message->row, message->message);
}

// Check explicit overload selection, const dispatch and references to types
// declared later in the same pass.
struct Settings {
  int value = 2;
  int Add(int n) const { return value + n; }
  float Add(float n) const { return value + n; }
  static void Reflect(IReflection &ctx) {
    ctx.Class<Settings>("Settings")
        .Property("int value", offsetof(Settings, value))
        .Method<static_cast<int (Settings::*)(int) const>(&Settings::Add)>("int Add(int n = 1) const")
        .Method<static_cast<float (Settings::*)(float) const>(&Settings::Add)>("float Add(float n) const");
  }
};
int Read(Settings *s) { return s->value; }
void RegisterTestTypes(IReflection &ctx) {
  for (auto pass : {IReflection::Pass::Declare, IReflection::Pass::Bind}) {
    ctx.SetPass(pass);
    ctx.Function<&Read>("int Read(Settings@)");
    Settings::Reflect(ctx);
    ctx.Enum("TestMode").Value("ModeActive", 4);
  }
}

// Exercise the actual SDL backend without touching a physical controller.
bool CheckRumble() {
  if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return false;
  SDL_VirtualJoystickDesc desc;
  SDL_INIT_INTERFACE(&desc);
  desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
  desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
  desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
  Uint16 motors[2]{};
  desc.userdata = motors;
  desc.Rumble = [](void *user, Uint16 low, Uint16 high) {
    auto *values = static_cast<Uint16 *>(user);
    values[0] = low;
    values[1] = high;
    return true;
  };
  const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
  if (id == 0) return false;
  // cGamepadSDL2 takes the engine's gamepad index: the virtual pad's position
  // in SDL's gamepad list.
  int index = -1, count = 0;
  SDL_JoystickID *ids = SDL_GetGamepads(&count);
  for (int i = 0; ids && i < count; ++i)
    if (ids[i] == id) index = i;
  SDL_free(ids);
  if (index < 0) { SDL_DetachVirtualJoystick(id); return false; }
  bool ok;
  {
    cGamepadSDL2 pad(nullptr, index);
    pad.SetRumble(2.f, 100);
    ok = motors[0] == 65535 && motors[1] == 65535;
    pad.SetRumble(0, 0);
    ok = ok && !motors[0] && !motors[1];
    SDL_DetachVirtualJoystick(id);
    pad.SetRumble(0.5f, 100);
  }
  SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
  return ok;
}

// Maps ask for the same state again and again (02_06_theta_tunnels: Hunt every 0.25 s).
bool CheckStateMachineStates() {
  cLuxStateMachine::State state;
  state.Reset(0);
  if (state.next != -1 || state.IsChange()) return false;
  state.Add("Idle", 0);
  state.Add("Hunt", 8);
  if (state.next != 0 || !state.IsChange()) return false;
  state.current = 8;
  state.next = 8;
  if (state.IsChange()) return false;
  state.next = 0;
  if (!state.IsChange()) return false;
  state.next = 5;
  if (state.IsChange()) return false;
  state.Reset(0);
  return state.current == -1 && state.previous == -1 && state.next == 0 && state.IsChange();
}

bool Check(asIScriptEngine *engine) {
  if (!CheckStateMachineStates()) return false;
  cLuxStateMachine machine(nullptr);
  auto *state = &machine;
  cLuxPathfinder pathfinder(nullptr);
  iLuxEntityComponent *component = &pathfinder;
  cLuxCharMover mover(nullptr);
  auto *movement = &mover;
  Settings settings;
  Settings *handle = &settings;
  cPhysicsWorldNewton world;
  world.CreateBody("probe", world.CreateBoxShape(cVector3f(1, 1, 1), nullptr));
  iPhysicsWorld *physics = &world;
  if (cReflection(engine).Register(RegisterTestTypes, "reflection test") ||
      engine->RegisterGlobalProperty("iLuxEntityComponent@ component", &component) < 0 ||
      engine->RegisterGlobalProperty("cLuxCharMover@ mover", &movement) < 0 ||
      engine->RegisterGlobalProperty("cLuxStateMachine@ machine", &state) < 0 ||
      engine->RegisterGlobalProperty("Settings@ settings", &handle) < 0 ||
      engine->RegisterGlobalProperty("iPhysicsWorld@ physics", &physics) < 0)
    return false;

  constexpr const char *source = R"(
    bool Check() {
      cLuxPathfinder@ path = cast<cLuxPathfinder@>(component);
      if (path is null || path.GetType() != eLuxEntityComponentType_Pathfinder) return false;
      path.AddTrackNode("A", 1, 4, "", false);
      path.AddTrackNode("B", 0, 0, "", false);
      path.StartTrack(true, 0.5f, "");
      if (!path.GetTrackActive() || path.GetTrackNodeNum() != 2) return false;
      if (path.GetCurrentTrackNodeData().GetNodeName() != "A") return false;
      if (path.GetTrackNode(0).GetMaxWaitTime() != 4 || path.GetTrackNode(-1) !is null) return false;
      path.SetTrackPaused(true);
      if (!path.GetTrackPaused()) return false;
      path.SetTrackPaused(false);
      path.GoToNextTrackNode();
      if (path.GetCurrentTrackNodeData().GetNodeName() != "B") return false;
      path.GoToNextTrackNode();
      if (path.GetCurrentTrackNode() != 0 || !path.GetTrackActive()) return false;
      path.ClearTrackNodes();
      if (path.GetTrackActive() || path.GetCurrentTrackNodeData() !is null) return false;
      if (!mover.GetUseMoveStateAnimations()) return false;
      mover.SetUseMoveStateAnimations(false);
      if (mover.GetUseMoveStateAnimations()) return false;
      mover.SetUseMoveStateAnimations(true);
      if (!mover.GetUseMoveStateAnimations()) return false;
      machine.AddTimer("ActionCheck", 0.1f);
      machine.AddTimer(uint64(0), 0.2f);
      if (!machine.TimerExists(H64("ActionCheck")) || machine.TimerExists("GoHunting")) return false;
      machine.StopTimer(H64("ActionCheck"));
      if (machine.TimerExists("ActionCheck") || !machine.TimerExists(uint64(0))) return false;
      settings.value = int(ModeActive);
      if (Read(settings) != 4 || settings.Add() != 5 || settings.Add(0.5f) != 4.5f) return false;
      physics.SetGravity(cVector3f(1, -2, 3));
      cVector3f g = physics.GetGravity();
      if (g.x != 1 || g.y != -2 || g.z != 3) return false;
      physics.SetNumberOfThreads(1);
      if (physics.GetNumberOfThreads() != 1) return false;
      if (cString_GetLastCharPos("1.2.3", '.') != 3 || cString_GetFirstCharPos("1.2.3", '.') != 1) return false;
      if (cString_GetLastCharPos("123", '.') != -1 || cString_GetFirstCharPos("", '.') != -1) return false;
      if (cString_ReplaceStringToW(tWString("%f m, %f"), tWString("%f"), tWString("12")) != tWString("12 m, 12")) return false;
      if (cString_ReplaceStringToW(tWString("abc"), tWString("%f"), tWString("1")) != tWString("abc")) return false;
      cVector3f r(0.3f, 1.1f, -0.4f);
      cVector3f e = cMath_MatrixToEulerAngles(cMath_MatrixRotateXYZ(r));
      if (cMath_Abs(e.x - r.x) > 1e-4f || cMath_Abs(e.y - r.y) > 1e-4f || cMath_Abs(e.z - r.z) > 1e-4f) return false;
      cMatrixf m;
      iCollideShape@ shape = physics.CreateSphereShape(cVector3f(1, 1, 1), m);
      if (shape is null) return false;
      physics.DestroyShape(shape);
      iCollideShape@ cylinder = physics.CreateCylinderShape(1, 2, m);
      if (cylinder is null) return false;
      physics.DestroyShape(cylinder);
      array<iPhysicsBody@> bodies;
      physics.GetBodiesInAABB(cVector3f(-5,-5,-5), cVector3f(5,5,5), bodies);
      if (bodies.length() != 1 || bodies[0] is null) return false;
      // The volume lives inside the body: holding it across a move must not touch the body's flags.
      { cBoundingVolume@ held = bodies[0].GetBoundingVolume(); bodies[0].SetPosition(cVector3f(10, 0, 0)); }
      { cBoundingVolume@ held = bodies[0].GetBoundingVolume(); bodies[0].SetPosition(cVector3f(20, 0, 0)); }
      if (cMath_Abs(bodies[0].GetBoundingVolume().GetMin().x - 19.5f) > 0.1f) return false;
      iEntity3D@ entity = bodies[0];
      return cast<iPhysicsBody>(entity) is bodies[0];
    }
  )";
  auto *module = engine->GetModule("reflection", asGM_ALWAYS_CREATE);
  if (module->AddScriptSection("reflection", source) < 0 || module->Build() < 0) return false;
  auto *context = engine->CreateContext();
  const bool ok = context->Prepare(module->GetFunctionByDecl("bool Check()")) >= 0 &&
                  context->Execute() == asEXECUTION_FINISHED && context->GetReturnByte() &&
                  settings.value == 4 && world.GetGravity().y == -2;
  if (context->GetState() == asEXECUTION_EXCEPTION)
    std::fprintf(stderr, "%s\n", context->GetExceptionString());
  context->Release();
  return ok;
}

// Ids and entity handles mean nothing without a map, so they are only named here.
struct TestLinks : iLuxScriptLinks {
  std::string DescribeID(hpl::script::tID id) override { return "id"; }
  hpl::script::tID ResolveID(const std::string &) override { return {}; }
  bool IsEntityType(const char *type) override { return std::string(type) == "iLuxEntity"; }
  std::string DescribeEntity(void *) override { return ""; }
  void *ResolveEntity(const std::string &, const char *) override { return nullptr; }
};

bool RunBool(asIScriptModule *module, const char *decl) {
  auto *context = module->GetEngine()->CreateContext();
  const bool ok = context->Prepare(module->GetFunctionByDecl(decl)) >= 0 &&
                  context->Execute() == asEXECUTION_FINISHED && context->GetReturnByte();
  if (context->GetState() == asEXECUTION_EXCEPTION)
    std::fprintf(stderr, "%s\n", context->GetExceptionString());
  context->Release();
  return ok;
}

// What a script class holds must come back from a save, except [nosave] members.
bool CheckSerializer(asIScriptEngine *engine) {
  constexpr const char *source = R"(
    enum eTestMode { eTestMode_A, eTestMode_B = 7 }
    class cInner {
      int mlDepth = 1;
      cVector3f mvPos;
    }
    class cSaved {
      bool mbOn = false;
      int mlCount = 1;
      uint64 mlBig = 0;
      float mfTime = 0;
      eTestMode mMode = eTestMode_A;
      tString msText;
      tWString mwsText;
      cVector2f mvSize;
      cVector3f mvPos;
      cColor mColor;
      cMatrixf m_mtx;
      cInner mInner;
      cInner@ mpHandle;
      cInner@ mpNull = cInner();
      array<int> mvNumbers;
      array<tString> mvNames;
      array<cVector3f> mvPoints;
      array<cInner@> mvInner;
      [nosave] int mlTemp = 5;
      [volatile] float mfTemp = 6;
    }
    cSaved gFrom;
    cSaved gTo;
    bool Fill() {
      cSaved@ s = gFrom;
      s.mbOn = true; s.mlCount = -42; s.mlBig = 0xFFFFFFFFFFFFFFF0; s.mfTime = 0.1f; s.mMode = eTestMode_B;
      s.msText = "a=b;c%\n\"d\""; s.mwsText = tWString("wide ; text");
      s.mvSize = cVector2f(1.5f, -2); s.mvPos = cVector3f(0.1f, 1e-7f, 3e9f); s.mColor = cColor(0.1f, 0.2f, 0.3f, 0.4f);
      s.m_mtx = cMath_MatrixTranslate(cVector3f(1, 2, 3));
      s.mInner.mlDepth = 9; s.mInner.mvPos = cVector3f(4, 5, 6);
      @s.mpHandle = cInner(); s.mpHandle.mlDepth = 11; @s.mpNull = null;
      s.mvNumbers.resize(3); s.mvNumbers[2] = 33;
      s.mvNames.push_back(""); s.mvNames.push_back("x;y");
      s.mvPoints.push_back(cVector3f(7, 8, 9));
      s.mvInner.push_back(cInner()); s.mvInner.push_back(null); s.mvInner[0].mlDepth = 21;
      s.mlTemp = 100; s.mfTemp = 100;
      gTo.mvNumbers.resize(8); // must shrink
      return true;
    }
    bool Same(const cVector3f&in a, const cVector3f&in b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
    bool Compare() {
      cSaved@ s = gTo;
      if (!s.mbOn || s.mlCount != -42 || s.mlBig != 0xFFFFFFFFFFFFFFF0 || s.mfTime != 0.1f || s.mMode != eTestMode_B) return false;
      if (s.msText != gFrom.msText || s.mwsText != gFrom.mwsText) return false;
      if (s.mvSize.x != 1.5f || s.mvSize.y != -2 || !Same(s.mvPos, gFrom.mvPos)) return false;
      if (s.mColor.r != 0.1f || s.mColor.a != 0.4f || !Same(s.m_mtx.GetTranslation(), cVector3f(1, 2, 3))) return false;
      if (s.mInner.mlDepth != 9 || !Same(s.mInner.mvPos, cVector3f(4, 5, 6))) return false;
      if (s.mpHandle is null || s.mpHandle.mlDepth != 11 || s.mpHandle is gFrom.mpHandle || s.mpNull !is null) return false;
      if (s.mvNumbers.length() != 3 || s.mvNumbers[2] != 33) return false;
      if (s.mvNames.length() != 2 || s.mvNames[0] != "" || s.mvNames[1] != "x;y") return false;
      if (s.mvPoints.length() != 1 || !Same(s.mvPoints[0], cVector3f(7, 8, 9))) return false;
      if (s.mvInner.length() != 2 || s.mvInner[0].mlDepth != 21 || s.mvInner[1] !is null) return false;
      return s.mlTemp == 5 && s.mfTemp == 6;
    }
    bool Keep() { return gTo.mlCount == 77 && gTo.mbOn; }
    bool SetKeep() { gTo.mlCount = 77; gTo.mbOn = false; return true; }
  )";
  CScriptBuilder builder;
  if (builder.StartNewModule(engine, "serializer") < 0 || builder.AddSectionFromMemory(source, "serializer") < 0 ||
      builder.BuildModule() < 0)
    return false;
  auto *module = engine->GetModule("serializer");
  auto Global = [&](const char *name) {
    return static_cast<asIScriptObject *>(module->GetAddressOfGlobalVar(module->GetGlobalVarIndexByName(name)));
  };
  TestLinks links;
  if (!RunBool(module, "bool Fill()")) return false;
  cLuxStateArchive out;
  cLuxScriptSerializer(out, links).Object(Global("gFrom"));
  const std::string text = out.ToString();
  if (text.find("mlTemp") != std::string::npos || text.find("mfTemp") != std::string::npos) return false;

  cLuxStateArchive in(text);
  cLuxScriptSerializer(in, links).Object(Global("gTo"));
  if (!in.GetUnusedNames().empty() || !RunBool(module, "bool Compare()")) return false;

  // A member the save lacks, or holds as something else, keeps its value.
  cLuxStateArchive changed;
  bool on = true;
  std::string number = "not a number", gone = "x";
  changed.Var("mbOn", on);
  changed.Var("mlCount", number);
  changed.Var("mRemovedMember", gone);
  cLuxStateArchive old(changed.ToString());
  if (!RunBool(module, "bool SetKeep()")) return false;
  cLuxScriptSerializer(old, links).Object(Global("gTo"));
  return RunBool(module, "bool Keep()") && old.GetUnusedNames().count("mRemovedMember") == 1;
}

// CreditsHandler.hps copies a default object over itself in a constructor.
bool CheckThisAssignment(asIScriptEngine *engine) {
  constexpr const char *source = R"(
    class cStyle {
      cStyle() { mfWidth = 2; }
      cStyle(const tString&in asName) { this = cStyle(); msName = asName; }
      tString msName;
      float mfWidth;
    }
    bool Test() { cStyle s("x"); return s.msName == "x" && s.mfWidth == 2; }
  )";
  CScriptBuilder builder;
  return builder.StartNewModule(engine, "this") >= 0 && builder.AddSectionFromMemory(source, "this") >= 0 &&
         builder.BuildModule() >= 0 && RunBool(engine->GetModule("this"), "bool Test()");
}

// Text of files that are not language files: credits names, line breaks.
bool CheckDecodedString(asIScriptEngine *engine) {
  constexpr const char *source = R"(
    bool A() { return cString_GetDecodedString("a[br]b") == cString_To16Char("a\nb"); }
    bool B() { return cString_GetDecodedString("[x] y") == cString_To16Char("[x] y"); }
    bool C() { return cString_GetDecodedString("") == cString_To16Char(""); }
    bool D() { return cString_GetDecodedString("Fern[u225]ndez").length() == 9; }
    bool E() { return cString_GetDecodedString("[u65][u98]") == cString_To16Char("Ab"); }
  )";
  CScriptBuilder builder;
  return builder.StartNewModule(engine, "decode") >= 0 && builder.AddSectionFromMemory(source, "decode") >= 0 &&
         builder.BuildModule() >= 0 && RunBool(engine->GetModule("decode"), "bool A()") &&
         RunBool(engine->GetModule("decode"), "bool B()") && RunBool(engine->GetModule("decode"), "bool C()") &&
         RunBool(engine->GetModule("decode"), "bool D()") && RunBool(engine->GetModule("decode"), "bool E()");
}
// "$Name" is a global function of the module even when the map class has a
// method of that name; a plain name is the method first, then the function.
bool CheckScriptCallbacks(asIScriptEngine *engine) {
  constexpr const char *source = R"(
    tString gCalled;
    void _Timer(const tString &in asName) { gCalled = "global " + asName; }
    void OnlyGlobal(const tString &in asName) { gCalled = "only " + asName; }
    class cMap { void _Timer(const tString &in asName) { gCalled = "method " + asName; } }
    bool IsGlobal() { return gCalled == "global Panel,Tool"; }
    bool IsMethod() { return gCalled == "method Panel,Tool"; }
    bool IsOnly() { return gCalled == "only Panel,Tool"; }
  )";
  CScriptBuilder builder;
  if (builder.StartNewModule(engine, "callbacks") < 0 || builder.AddSectionFromMemory(source, "callbacks") < 0 ||
      builder.BuildModule() < 0)
    return false;
  asIScriptModule *module = engine->GetModule("callbacks");
  auto *map = static_cast<asIScriptObject *>(engine->CreateScriptObject(module->GetTypeInfoByName("cMap")));
  const std::string params = "const tString &in asTimer";
  auto calls = [&](const char *name, const char *expected) {
    asIScriptObject *object = map;
    asIScriptFunction *function = LuxFindScriptCallback(module, &object, name, "void", params);
    if (!function) return false;
    std::string arg = "Panel,Tool";
    asIScriptContext *context = engine->CreateContext();
    bool ran = context->Prepare(function) >= 0;
    if (ran && object) context->SetObject(object);
    ran = ran && context->SetArgObject(0, &arg) >= 0 && context->Execute() == asEXECUTION_FINISHED;
    context->Release();
    return ran && RunBool(module, expected);
  };
  asIScriptObject *object = map;
  const bool ok = calls("$_Timer", "bool IsGlobal()") && calls("_Timer", "bool IsMethod()") &&
                  calls("OnlyGlobal", "bool IsOnly()") && calls("$OnlyGlobal", "bool IsOnly()") &&
                  LuxFindScriptCallback(module, &object, "$Missing", "void", params) == nullptr;
  map->Release();
  return ok;
}
}

int main() {
  auto *engine = asCreateScriptEngine();
  engine->SetMessageCallback(asFUNCTION(Message), nullptr, asCALL_CDECL);
  engine->SetEngineProperty(asEP_USE_CHARACTER_LITERALS, true);
  engine->SetEngineProperty(asEP_ALLOW_UNSAFE_REFERENCES, true);
  engine->SetEngineProperty(asEP_HPL_LEGACY_COMPAT, true);
  engine->SetEngineProperty(asEP_MEMBER_INIT_MODE, 0);
  hpl::script::RegisterArrayType(engine);
  RegisterScriptTString(engine);
  cReflection reflection(engine);
  if (hpl3script::RegisterHpl3ScriptApi(reflection)) return 1;
  for (asUINT i = 0; i < engine->GetObjectTypeCount(); ++i) {
    auto *type = engine->GetObjectTypeByIndex(i);
    for (asUINT j = 0; j < type->GetMethodCount(); ++j)
      std::printf("API %s %s\n", type->GetName(), type->GetMethodByIndex(j)->GetDeclaration(false, false, true));
  }
  for (asUINT i = 0; i < engine->GetGlobalFunctionCount(); ++i)
    std::printf("API GLOBAL %s\n", engine->GetGlobalFunctionByIndex(i)->GetDeclaration(false, false, true));
  bool ok = Check(engine);
  if (!CheckSerializer(engine)) {
    std::fprintf(stderr, "Script object save and load failed\n");
    ok = false;
  }
  if (!CheckThisAssignment(engine)) {
    std::fprintf(stderr, "Assigning to this in a constructor failed\n");
    ok = false;
  }
  if (!CheckDecodedString(engine)) {
    std::fprintf(stderr, "cString_GetDecodedString failed\n");
    ok = false;
  }
  if (!CheckScriptCallbacks(engine)) {
    std::fprintf(stderr, "Script callback lookup failed\n");
    ok = false;
  }
  if (!CheckRumble()) {
    std::fprintf(stderr, "SDL virtual controller rumble failed: %s\n", SDL_GetError());
    ok = false;
  }
  engine->ShutDownAndRelease();
  return ok ? 0 : 1;
}
