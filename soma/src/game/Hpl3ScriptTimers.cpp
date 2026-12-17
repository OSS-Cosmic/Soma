#include "Hpl3ScriptApi.h"
#include "impl/ScriptBind.h"
#include "LuxUserModule.h"
#include "LuxEntityScript.h"
#include "LuxMap.h"
namespace hpl3script {
namespace {
std::string Num(uint64_t id) { return cLuxEntityScript::NumericTimerId(id); }

void TimerClearAll(cLuxUserModule *e) { if (e && !hpl::script::IsNullObject(e)) e->TimerClearAll(); }
void TimerAddN(cLuxUserModule *e, uint64_t id, float t, const std::string &f, bool create, bool repeat) {
  if (e && !hpl::script::IsNullObject(e)) e->TimerAdd(Num(id), true, id, t, f, create, repeat);
}
void TimerRemoveN(cLuxUserModule *e, uint64_t id) { if (e && !hpl::script::IsNullObject(e)) e->TimerRemove(Num(id)); }
bool TimerExistsN(cLuxUserModule *e, uint64_t id) { return e && !hpl::script::IsNullObject(e) && e->TimerExists(Num(id)); }
float TimerGetTimeLeftN(cLuxUserModule *e, uint64_t id) { return e && !hpl::script::IsNullObject(e) ? e->TimerGetTimeLeft(Num(id)) : 0.0f; }
void TimerSetPausedN(cLuxUserModule *e, uint64_t id, bool b) { if (e && !hpl::script::IsNullObject(e)) e->TimerSetPaused(Num(id), b); }
bool TimerTimeHasPassedN(cLuxUserModule *e, uint64_t id, float l) {
  return !e || hpl::script::IsNullObject(e) || e->TimerTimeHasPassed(Num(id), true, id, l);
}
float TimerGetValueN(cLuxUserModule *e, uint64_t id, float a, float b, int easing, bool absolute) {
  return e && !hpl::script::IsNullObject(e) ? e->TimerGetValue(Num(id), a, b, static_cast<hpl::eEasing>(easing), absolute) : b;
}
void TimerAddS(cLuxUserModule *e, const std::string &id, float t, const std::string &f, bool create, bool repeat) {
  if (e && !hpl::script::IsNullObject(e)) e->TimerAdd(id, false, 0, t, f, create, repeat);
}
void TimerRemoveS(cLuxUserModule *e, const std::string &id) { if (e && !hpl::script::IsNullObject(e)) e->TimerRemove(id); }
bool TimerExistsS(cLuxUserModule *e, const std::string &id) { return e && !hpl::script::IsNullObject(e) && e->TimerExists(id); }
float TimerGetTimeLeftS(cLuxUserModule *e, const std::string &id) { return e && !hpl::script::IsNullObject(e) ? e->TimerGetTimeLeft(id) : 0.0f; }
void TimerSetPausedS(cLuxUserModule *e, const std::string &id, bool b) { if (e && !hpl::script::IsNullObject(e)) e->TimerSetPaused(id, b); }
bool TimerTimeHasPassedS(cLuxUserModule *e, const std::string &id, float l) {
  return !e || hpl::script::IsNullObject(e) || e->TimerTimeHasPassed(id, false, 0, l);
}
float TimerGetValueS(cLuxUserModule *e, const std::string &id, float a, float b, int easing, bool absolute) {
  return e && !hpl::script::IsNullObject(e) ? e->TimerGetValue(id, a, b, static_cast<hpl::eEasing>(easing), absolute) : b;
}


void MapRestart(cLuxMap* m, float time) { if(m && !hpl::script::IsNullObject(m)) m->RestartCurrentTimer(time); }
void MapPause(cLuxMap* m, const tString& name, bool paused) { if(m && !hpl::script::IsNullObject(m)) m->SetTimerPaused(name, paused); }
}
void RegisterTimers() {
  hpl::script::RegMethod("cLuxMap", "void RestartCurrentTimer(float afNewTime=-1)", &hpl::script::GenObj<&MapRestart>);
  hpl::script::RegMethod("cLuxUserModule", "void Timer_ClearAll()", &hpl::script::GenObj<&TimerClearAll>);
  hpl::script::RegMethod("cLuxUserModule", "void Timer_Add(uint64 alID, float afTime, const tString&in asFunc=\"\", bool abCreateIfExist=true, bool abRepeat=false)", &hpl::script::GenObj<&TimerAddN>);
  hpl::script::RegMethod("cLuxUserModule", "void Timer_Remove(uint64 alID)", &hpl::script::GenObj<&TimerRemoveN>);
  hpl::script::RegMethod("cLuxUserModule", "bool Timer_Exists(uint64 alID)", &hpl::script::GenObj<&TimerExistsN>);
  hpl::script::RegMethod("cLuxUserModule", "float Timer_GetTimeLeft(uint64 alID)", &hpl::script::GenObj<&TimerGetTimeLeftN>);
  hpl::script::RegMethod("cLuxUserModule", "void Timer_SetPaused(uint64 alID, bool abX)", &hpl::script::GenObj<&TimerSetPausedN>);
  hpl::script::RegMethod("cLuxUserModule", "bool Timer_TimeHasPassed(uint64 alID, float afLength)", &hpl::script::GenObj<&TimerTimeHasPassedN>);
  hpl::script::RegMethod("cLuxUserModule", "float Timer_GetValue(uint64 alID, float afMin=0, float afMax=1, eEasing aEasing=eEasing_Linear, bool abAbsValue=false)", &hpl::script::GenObj<&TimerGetValueN>);
  hpl::script::RegMethod("cLuxUserModule", "void Timer_Add(const tString&in asID, float afTime, const tString&in asFunc=\"\", bool abCreateIfExist=true, bool abRepeat=false)", &hpl::script::GenObj<&TimerAddS>);
  hpl::script::RegMethod("cLuxUserModule", "void Timer_Remove(const tString&in asID)", &hpl::script::GenObj<&TimerRemoveS>);
  hpl::script::RegMethod("cLuxUserModule", "bool Timer_Exists(const tString&in asID)", &hpl::script::GenObj<&TimerExistsS>);
  hpl::script::RegMethod("cLuxUserModule", "float Timer_GetTimeLeft(const tString&in asID)", &hpl::script::GenObj<&TimerGetTimeLeftS>);
  hpl::script::RegMethod("cLuxUserModule", "void Timer_SetPaused(const tString&in asID, bool abX)", &hpl::script::GenObj<&TimerSetPausedS>);
  hpl::script::RegMethod("cLuxUserModule", "bool Timer_TimeHasPassed(const tString&in asID, float afLength)", &hpl::script::GenObj<&TimerTimeHasPassedS>);
  hpl::script::RegMethod("cLuxUserModule", "float Timer_GetValue(const tString&in asID, float afMin=0, float afMax=1, eEasing aEasing=eEasing_Linear, bool abAbsValue=false)", &hpl::script::GenObj<&TimerGetValueS>);
  hpl::script::RegMethod("cLuxMap", "void SetTimerPaused(const tString&in asName, bool abX)", &hpl::script::GenObj<&MapPause>);
}
}
