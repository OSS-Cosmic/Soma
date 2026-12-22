// Exercise the production ForceField registration, including fallback precedence.
#include "Hpl3ScriptApi.h"
#include "system/Trace.h"
#include "LuxBase.h"
#include "scene/World.h"
#include "impl/Reflection.h"
#include "impl/ScriptTString.h"
#include <cassert>
#include <cstdio>

using namespace hpl;
using namespace hpl::script;
static cWorld* world=nullptr;
static cForceField* field=nullptr;
static uint64_t expectedID=0;
static int stubCalls=0;
static tID StubID(cForceField*) { ++stubCalls; return tID(); }
static tID StubCreateID(cWorld*,const std::string&,bool,bool) { ++stubCalls; return tID(); }
static void Register(IReflection& reflection) {
 RegisterMathTypes(reflection);
 reflection.RegType("cWorld",0,asOBJ_REF|asOBJ_NOCOUNT);
 reflection.RegType("cForceField",0,asOBJ_REF|asOBJ_NOCOUNT);
 reflection.RegType("iEntity3D",0,asOBJ_REF|asOBJ_NOCOUNT);
 reflection.RegType("cForceFieldIterator",0,asOBJ_REF);
 for(const char* name:{"eEntityType","eRenderableType","eIDSpace"}) {
  reflection.RegEnum(name); reflection.RegEnumValue(name,"zero",0);
 }
 // Types referenced by the reflected cForceField/cWorld declarations.
 for(const char* name:{"cBoundingVolume","cMaterial","cFrustum","cLightSpot","cLightPoint","iLight"})
  reflection.RegType(name,0,asOBJ_REF|asOBJ_NOCOUNT);
 reflection.SetPass(IReflection::Pass::Bind);
 cForceField::Reflect(reflection);
 cForceFieldIterator::Reflect(reflection);
 cWorld::Reflect(reflection);
 hpl3script::RegisterForceFieldFunctions(reflection);
 // Production registers implementations before its generated fallback table.
 reflection.RegMethod("cForceField","tID GetID()",&GenObj<&StubID>);
 reflection.RegMethod("cWorld","tID CreateForceFieldID(const tString&in asName, bool abAutoRemove, bool abStatic)",&GenObj<&StubCreateID>);
 reflection.RegGlobalProp("cWorld@ world",&world);
 reflection.RegGlobalProp("cForceField@ field",&field);
 reflection.RegGlobalProp("const uint64 expectedID",&expectedID);
}
static void Message(const asSMessageInfo* message,void*) {
 std::fprintf(stderr,"%s:%d: %s\n",message->section,message->row,message->message);
}
int main() {
 cWorld owner("script-test",nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);
 world=&owner; field=owner.CreateForceField("probe",false,false); expectedID=field->mID;
 HPL_Assert(expectedID>UINT32_MAX); // Catch truncation of the native 64-bit ID.
 auto engine=asCreateScriptEngine(ANGELSCRIPT_VERSION);
 engine->SetEngineProperty(asEP_HPL_LEGACY_COMPAT,true);
 engine->SetEngineProperty(asEP_ALLOW_UNSAFE_REFERENCES,true);
 engine->SetMessageCallback(asFUNCTION(Message),nullptr,asCALL_CDECL);
 RegisterArrayType(engine); RegisterScriptTString(engine);
 HPL_Assert(cReflection(engine).Register(Register,"ForceField script test")==0);
 auto type=engine->GetTypeInfoByDecl("cForceField");
 auto method=type->GetMethodByDecl("tID GetID()");
 HPL_Assert(method && method->GetFuncType()==asFUNC_SYSTEM);
 const char* script=R"(
 bool Check() {
   tID id=field.GetID();
   if (!id.IsValid() || id.GetValue()!=expectedID) return false;
   if (world.GetForceFieldFromID(id) !is field) return false;
   if (world.GetEntityFromID(id) is null) return false;
   tID created=world.CreateForceFieldID("created",false,false);
   cForceField@ other=world.GetForceFieldFromID(created);
   if (!created.IsValid() || other is null || other.GetID()!=created) return false;
   world.DestroyForceField(other);
   return world.GetForceFieldFromID(created) is null;
 }
 )";
 auto module=engine->GetModule("forcefield",asGM_ALWAYS_CREATE);
 HPL_Assert(module->AddScriptSection("test",script)>=0);
 HPL_Assert(module->Build()>=0);
 auto context=engine->CreateContext();
 HPL_Assert(context->Prepare(module->GetFunctionByDecl("bool Check()"))>=0);
 int result=context->Execute();
 if(result==asEXECUTION_EXCEPTION) std::fprintf(stderr,"%s\n",context->GetExceptionString());
 HPL_Assert(result==asEXECUTION_FINISHED && context->GetReturnByte()!=0);
 HPL_Assert(stubCalls==0);
 context->Release(); engine->ShutDownAndRelease();
 std::puts("ForceField AngelScript GetID/factory/lookup roundtrip passed (zero stub calls)");
}
