// Exercise the same probe and real-engine passes as cLuxScriptHandler.
#include "Hpl3ScriptApi.h"
#include "impl/PhysicsWorldNewton.h"
#include "impl/ReflectContext.h"
#include "impl/ScriptTString.h"

#include <cstdio>

class cLuxBase;
cLuxBase *gpBase = nullptr;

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

bool Check(asIScriptEngine *engine) {
  Settings settings;
  Settings *handle = &settings;
  cPhysicsWorldNewton world;
  world.CreateBody("probe", world.CreateBoxShape(cVector3f(1, 1, 1), nullptr));
  iPhysicsWorld *physics = &world;
  if (script::RegisterWithProbe(engine, RegisterTestTypes, "reflection test") ||
      engine->RegisterGlobalProperty("Settings@ settings", &handle) < 0 ||
      engine->RegisterGlobalProperty("iPhysicsWorld@ physics", &physics) < 0)
    return false;

  constexpr const char *source = R"(
    bool Check() {
      settings.value = int(ModeActive);
      if (Read(settings) != 4 || settings.Add() != 5 || settings.Add(0.5f) != 4.5f) return false;
      physics.SetGravity(cVector3f(1, -2, 3));
      cVector3f g = physics.GetGravity();
      if (g.x != 1 || g.y != -2 || g.z != 3) return false;
      physics.SetNumberOfThreads(1);
      if (physics.GetNumberOfThreads() != 1) return false;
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
  engine->ShutDownAndRelease();
  return ok ? 0 : 1;
}
