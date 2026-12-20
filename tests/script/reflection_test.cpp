// Exercise the same probe and real-engine passes as cLuxScriptHandler.
#include "Hpl3ScriptApi.h"
#include "LuxStateMachine.h"
#include "LuxPathfinder.h"
#include "impl/GamepadSDL2.h"
#include "impl/PhysicsWorldNewton.h"
#include "impl/ReflectContext.h"
#include "impl/ScriptTString.h"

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
  static void Reflect(ReflectContext &ctx) {
    ctx.Class<Settings>("Settings")
        .Property("int value", offsetof(Settings, value))
        .Method<static_cast<int (Settings::*)(int) const>(&Settings::Add)>("int Add(int n = 1) const")
        .Method<static_cast<float (Settings::*)(float) const>(&Settings::Add)>("float Add(float n) const");
  }
};
int Read(Settings *s) { return s->value; }
void RegisterTestTypes(asIScriptEngine *) {
  for (auto pass : {ReflectContext::Pass::Declare, ReflectContext::Pass::Bind}) {
    ReflectContext ctx(pass);
    ctx.Function<&Read>("int Read(Settings@)");
    Settings::Reflect(ctx);
    ctx.Enum("TestMode").Value("ModeActive", 4);
  }
}

// Exercise the actual SDL backend without touching a physical controller.
bool CheckRumble() {
  if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) return false;
  SDL_VirtualJoystickDesc desc{};
  desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
  desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
  desc.naxes = SDL_CONTROLLER_AXIS_MAX;
  desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
  Uint16 motors[2]{};
  desc.userdata = motors;
  desc.Rumble = [](void *user, Uint16 low, Uint16 high) {
    auto *values = static_cast<Uint16 *>(user);
    values[0] = low;
    values[1] = high;
    return 0;
  };
  int index = SDL_JoystickAttachVirtualEx(&desc);
  if (index < 0) return false;
  bool ok;
  {
    cGamepadSDL2 pad(nullptr, index);
    pad.SetRumble(2.f, 100);
    ok = motors[0] == 65535 && motors[1] == 65535;
    pad.SetRumble(0, 0);
    ok = ok && !motors[0] && !motors[1];
    SDL_JoystickDetachVirtual(index);
    pad.SetRumble(0.5f, 100);
  }
  SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
  return ok;
}

bool Check(asIScriptEngine *engine) {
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
  if (script::RegisterWithProbe(engine, RegisterTestTypes, "reflection test") ||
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
}

int main() {
  auto *engine = asCreateScriptEngine();
  engine->SetMessageCallback(asFUNCTION(Message), nullptr, asCALL_CDECL);
  engine->SetEngineProperty(asEP_USE_CHARACTER_LITERALS, true);
  engine->SetEngineProperty(asEP_ALLOW_UNSAFE_REFERENCES, true);
  engine->SetEngineProperty(asEP_HPL_LEGACY_COMPAT, true);
  hpl::script::RegisterArrayType(engine);
  RegisterScriptTString(engine);
  if (hpl3script::RegisterHpl3ScriptApi(engine)) return 1;
  for (asUINT i = 0; i < engine->GetObjectTypeCount(); ++i) {
    auto *type = engine->GetObjectTypeByIndex(i);
    for (asUINT j = 0; j < type->GetMethodCount(); ++j)
      std::printf("API %s %s\n", type->GetName(), type->GetMethodByIndex(j)->GetDeclaration(false, false, true));
  }
  for (asUINT i = 0; i < engine->GetGlobalFunctionCount(); ++i)
    std::printf("API GLOBAL %s\n", engine->GetGlobalFunctionByIndex(i)->GetDeclaration(false, false, true));
  bool ok = Check(engine);
  if (!CheckRumble()) {
    std::fprintf(stderr, "SDL virtual controller rumble failed: %s\n", SDL_GetError());
    ok = false;
  }
  engine->ShutDownAndRelease();
  return ok ? 0 : 1;
}
