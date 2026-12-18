static void near(float a,float b) { assert(std::fabs(a-b)<0.0001f); }
static void module_tests() {
 cLuxUserModule m;
 m.TimerAdd("pause",false,0,2,"",true,false);
 m.Update(.5f); m.TimerSetPaused("pause",true); m.Update(10);
 near(m.TimerGetTimeLeft("pause"),1.5f); assert(m.TimerExists("pause"));
 m.TimerSetPaused("pause",false); m.Update(1.5f);
 assert(!m.TimerExists("pause")); near(m.TimerGetValue("pause",0,1),1);
 assert(m.TimerTimeHasPassed("pause",false,0,2));
 assert(!m.TimerTimeHasPassed("pause",false,0,2));
 m.TimerAdd("pause",false,0,10,"",false,false);
 near(m.TimerGetTimeLeft("pause"),2);
 m.TimerClearAll();
 int calls=0;
 m.mScriptObject.callback=[&](const char* decl,const cLuxScriptObject::cArg* arg) {
  assert(std::string(decl)=="void Tick(uint64)"); assert(arg[0].q==42); ++calls;
 };
 m.TimerAdd("#42",true,42,1,"Tick",true,true);
 m.Update(.75f); assert(calls==0); m.Update(.5f); assert(calls==1);
 near(m.TimerGetTimeLeft("#42"),.75f);
 m.TimerSetPaused("#42",true); m.Update(2); assert(calls==1);
 m.TimerSetPaused("#42",false); m.Update(.75f); assert(calls==2);
 // Oversized steps must not leave a repeating timer permanently expired.
 m.Update(3.5f); assert(calls==3); m.Update(1); assert(calls==4);
 m.Reset(); assert(!m.TimerExists("#42"));
 // Mutation during dispatch: clearing and adding is safe and defers new timer.
 m.mScriptObject.callback=[&](const char*,const cLuxScriptObject::cArg* arg) {
  assert(*static_cast<const tString*>(arg[0].p)=="mutate"); ++calls;
  m.Reset(); m.TimerAdd("new",false,0,1,"",true,false);
 };
 m.TimerAdd("mutate",false,0,1,"Mutate",true,false);
 m.Update(1); assert(calls==5); near(m.TimerGetTimeLeft("new"),1);
 m.Update(.5f); near(m.TimerGetTimeLeft("new"),.5f);
 // Removal and replacement from a repeating callback survive dispatch.
 m.TimerClearAll();
 m.mScriptObject.callback=[&](const char*,const cLuxScriptObject::cArg*) {
  m.TimerRemove("self"); m.TimerAdd("self",false,0,4,"",true,false);
 };
 m.TimerAdd("self",false,0,1,"Self",true,true); m.Update(1);
 near(m.TimerGetTimeLeft("self"),4);
 m.Reset(); m.Update(100); assert(!m.TimerExists("self"));
 m.TimerAdd("ease",false,0,2,"",true,false); m.Update(1);
 near(m.TimerGetValue("ease",0,1,eEasing_QuadIn,false),.25f);
 near(m.TimerGetValue("ease",-4,0,eEasing_QuadIn,false),-3);
 near(m.TimerGetValue("ease",-4,0,eEasing_QuadIn,true),3);
 near(m.TimerGetValue("missing",-4,-2,eEasing_QuadIn,true),2);
 std::cout << "PASS module pause/repeat/overshoot/mutation/reset/easing\n";
}
static void map_tests() {
 cLuxMap m; int calls=0;
 m.callback=[&](const tString&,const tString& name) {
  ++calls;
  if(name=="mutate") { m.RemoveTimer("cancel"); m.AddTimer("new",1,""); }
 };
 m.AddTimer("same",1,""); m.AddTimer("same",2,"");
 m.SetTimerPaused("same",true); m.UpdateTimers(10); assert(calls==0);
 for(auto* t:m.mlstTimers) assert(t->mfCount>=1);
 m.SetTimerPaused("same",false); m.UpdateTimers(1); assert(calls==1);
 m.UpdateTimers(1); assert(calls==2); assert(m.msetPausedTimers.empty());
 m.AddTimer("mutate",1,""); m.AddTimer("cancel",1,"");
 m.UpdateTimers(1); assert(calls==3); assert(m.mlstTimers.size()==1);
 m.UpdateTimers(1); assert(calls==4);
 m.AddTimer("remove",1,""); m.SetTimerPaused("remove",true);
 m.RemoveTimer("remove"); assert(m.msetPausedTimers.empty());
 std::cout << "PASS map duplicate-name pause/resume/callback mutation/cleanup\n";
}
struct StringFactory : asIStringFactory {
 const void* GetStringConstant(const char* data, asUINT length) override { return new std::string(data,length); }
 int ReleaseStringConstant(const void* p) override { delete static_cast<const std::string*>(p); return 0; }
 int GetRawStringData(const void* p,char* data,asUINT* length) const override {
  const auto& s=*static_cast<const std::string*>(p); if(length) *length=s.size(); if(data) memcpy(data,s.data(),s.size()); return 0;
 }
};
static void runtime_tests() {
 engine=asCreateScriptEngine(); assert(engine);
 StringFactory strings;
 assert(engine->RegisterObjectType("tString",0,asOBJ_REF|asOBJ_NOCOUNT)>=0);
 assert(engine->RegisterStringFactory("tString",&strings)>=0);
 assert(engine->RegisterEnum("eEasing")>=0);
 assert(engine->RegisterEnumValue("eEasing","eEasing_Linear",0)>=0);
 assert(engine->RegisterEnumValue("eEasing","eEasing_QuadIn",eEasing_QuadIn)>=0);
 assert(engine->RegisterObjectType("cLuxUserModule",0,asOBJ_REF|asOBJ_NOCOUNT)>=0);
 assert(engine->RegisterObjectType("cLuxMap",0,asOBJ_REF|asOBJ_NOCOUNT)>=0);
 hpl3script::RegisterTimers();
 assert(engine->GetTypeInfoByName("cLuxUserModule")->GetMethodCount()==15);
 cLuxMap map; cLuxMap* mapHandle=&map;
 assert(engine->RegisterGlobalProperty("cLuxMap@ map",&mapHandle)>=0);
 cLuxUserModule m;
 cLuxUserModule* handle=&m;
 assert(engine->RegisterGlobalProperty("cLuxUserModule@ timer",&handle)>=0);
 auto* mod=engine->GetModule("timers",asGM_ALWAYS_CREATE);
 const char* code=R"(
 void Run() {
  timer.Timer_Add(uint64(7), 2);
  timer.Timer_SetPaused(uint64(7), true);
  timer.Timer_Add("ease", 2);
 }
 float Value() { return timer.Timer_GetValue("ease", -4, 0, eEasing_QuadIn, true); }
 void Clear() { timer.Timer_ClearAll(); }
 void RestartDefault() { map.RestartCurrentTimer(); }
 void RestartNew() { map.RestartCurrentTimer(3); }
 void RestartZero() { map.RestartCurrentTimer(0); }
 void RestartTwice() { map.RestartCurrentTimer(8); map.RestartCurrentTimer(); }

 )";
 assert(mod->AddScriptSection("timer bindings",code)>=0); assert(mod->Build()>=0);
 auto* ctx=engine->CreateContext();
 auto run=[&](const char* decl) { assert(ctx->Prepare(mod->GetFunctionByDecl(decl))>=0); assert(ctx->Execute()==asEXECUTION_FINISHED); };
 run("void Run()"); m.Update(1);
 near(m.TimerGetTimeLeft("#7"),2); run("float Value()"); near(ctx->GetReturnFloat(),3);
 run("void Clear()"); assert(!m.TimerExists("#7"));
 handle=static_cast<cLuxUserModule*>(hpl::script::NullObject());
 run("void Run()"); run("float Value()"); near(ctx->GetReturnFloat(),0); run("void Clear()");
 // Execute real script callbacks from the production native timer dispatch.
 int fired=0;
 const char* callback="void RestartDefault()";
 map.callback=[&](const tString&,const tString&) { ++fired; run(callback); };
 map.AddTimer("restart",2,""); auto* original=map.mlstTimers.front();
 run("void RestartNew()"); near(original->mfCount,2); // outside callback: no-op
 map.UpdateTimers(2); assert(fired==1); assert(map.mlstTimers.front()==original);
 near(original->mfCount,2); assert(map.mpCurrentTimer==nullptr);
 callback="void RestartNew()"; map.UpdateTimers(2); near(original->mfCount,3);
 callback="void RestartDefault()"; map.UpdateTimers(3); near(original->mfCount,2);
 callback="void RestartTwice()"; map.UpdateTimers(2); near(original->mfCount,2);
 map.SetTimerPaused("restart",true); map.UpdateTimers(20); assert(fired==4);
 map.SetTimerPaused("restart",false);
 callback="void RestartZero()"; map.UpdateTimers(2); assert(map.mlstTimers.empty());
 assert(map.mmapTimerIntervals.empty()); assert(map.mpCurrentTimer==nullptr);
 // Removing/replacing one's own name must never restart the replacement.
 map.AddTimer("same",1,"");
 map.callback=[&](const tString&,const tString&) {
  map.RemoveTimer("same"); map.AddTimer("same",5,""); run("void RestartNew()");
  map.UpdateTimers(10); // recursive update must not invalidate active dispatch
 };
 map.UpdateTimers(1); assert(map.mlstTimers.size()==1);
 near(map.mlstTimers.front()->mfCount,5); assert(map.mmapTimerIntervals.size()==1);
 map.RemoveTimer("same"); assert(map.mmapTimerIntervals.empty());
 // Removing another due timer cancels its callback; new timers wait a tick.
 map.AddTimer("first",1,""); map.AddTimer("cancel",1,"");
 fired=0;
 map.callback=[&](const tString&,const tString& name) {
  ++fired; assert(name=="first"); map.RemoveTimer("cancel");
  map.AddTimer("new",4,""); run("void RestartDefault()");
 };
 map.UpdateTimers(1); assert(fired==1); assert(map.mlstTimers.size()==2);
 assert(map.mpCurrentTimer==nullptr);
 mapHandle=static_cast<cLuxMap*>(hpl::script::NullObject()); run("void RestartDefault()");
 std::cout << "PASS actual script callback restart/default/new/zero/scope/removal/reentry\n";
 ctx->Release(); engine->ShutDownAndRelease();
 std::cout << "PASS actual AngelScript registration/defaults/overloads/generic dispatch/sentinel\n";
}
int main() { module_tests(); map_tests(); runtime_tests(); }
