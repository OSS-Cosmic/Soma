"""Run production timer methods in an isolated native fixture and real AngelScript.

Extracts unchanged method bodies to avoid linking the renderer/game singleton.
Only script callback dispatch and engine plumbing are test doubles. Bindings use
production ScriptBind generic adapters and the vendored AngelScript runtime.
"""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
GAME = ROOT / 'soma/src/game'

def function(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end] + '\n'

header = (GAME / 'LuxUserModule.h').read_text()
source = (GAME / 'LuxUserModule.cpp').read_text()
math = (ROOT / 'HPL2/core/sources/math/Math.cpp').read_text()
bindings = (GAME / 'Hpl3ScriptTimers.cpp').read_text()
fixture = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "math/Easing.h"
#include "impl/ScriptBind.h"
#include "impl/scriptstring.h"
using tString = std::string;
using namespace hpl;
constexpr float kPif = 3.14159265358979323846f;
struct cMath {
 static float Max(float a,float b) { return std::max(a,b); }
 static float Clamp(float x,float a,float b) { return std::clamp(x,a,b); }
 static float Easing(eEasing,float,float=0,float=1);
};
struct cLuxScriptObject {
 struct cArg {
  uint64_t q=0; const void* p=nullptr;
  static cArg Q(uint64_t x) { cArg a; a.q=x; return a; }
  static cArg O(const void* x) { cArg a; a.p=x; return a; }
 };
 std::function<void(const char*,const cArg*)> callback;
 void CallArgs(const char* d,const cArg* a,int) { if(callback) callback(d,a); }
 void CallVoid(const char*) {}
 void CallFloat(const char*,float) {}
};
class cLuxUserModule { public:
'''
fixture += header[header.index('\tvoid TimerAdd('):header.index('\n\tint mlId;')].replace('private:', 'public:')
fixture += '\ncLuxScriptObject mScriptObject; void Update(float); void Reset(); };\n'
for name in ['TimerAdd','TimerRemove','TimerExists','TimerGetTimeLeft','TimerSetPaused','TimerTimeHasPassed','TimerGetValue','UpdateTimers','NumericTimerId','Update','Reset']:
    # exact qualifier excludes PostUpdate / UpdateTimers collisions
    signature = next(line.strip()[:line.strip().index('(')+1] for line in source.splitlines() if f'cLuxUserModule::{name}(' in line)
    fixture += function(source, signature)
fixture += function(math, 'float cMath::Easing(')
fixture += r'''
struct cLuxEventTimer { tString msName,msFunction; float mfCount; bool mbDestroyMe; };
using tLuxEventTimerList = std::list<cLuxEventTimer*>;
using tLuxEventTimerListIt = tLuxEventTimerList::iterator;
#define hplNew(T,args) new T args
#define hplDelete(x) delete x
struct cLuxMap;
struct TestMapHandler { cLuxMap* current=nullptr; cLuxMap* GetCurrentMap() { return current; } };
struct TestBase { TestMapHandler* mpMapHandler; };
TestMapHandler testHandler; TestBase testBase{&testHandler}; TestBase* gpBase=&testBase;
struct TestMapScript {
 std::function<void(const tString&,const tString&)>* callback;
 bool RunFuncString(const tString& f,const tString& n) { if(*callback) (*callback)(f,n); return true; }
 void Run(const tString&) { assert(false); }
};
struct cLuxMap {
 tLuxEventTimerList mlstTimers; std::set<cLuxEventTimer*> msetPausedTimers;
 bool mbUpdatingTimers=false;
 std::map<cLuxEventTimer*,float> mmapTimerIntervals;
 cLuxEventTimer* mpCurrentTimer=nullptr;
 std::function<void(const tString&,const tString&)> callback;
 TestMapScript script{&callback}; TestMapScript* mpScript=&script;
 cLuxMap() { testHandler.current=this; }
 void RunTimer(const tString&,const tString&);
 void AddTimer(const tString&,float,const tString&);
 void RemoveTimer(const tString&);
 void SetTimerPaused(const tString&,bool);
 void UpdateTimers(float);
 void RestartCurrentTimer(float=-1);
 ~cLuxMap() { for(auto* t:mlstTimers) delete t; }
};
'''
map_source = (GAME / 'LuxMap.cpp').read_text()
for name in ['AddTimer','RemoveTimer','SetTimerPaused','UpdateTimers','RestartCurrentTimer','RunTimer']:
    fixture += function(map_source, f'void cLuxMap::{name}(')
fixture += r'''
struct cLuxEntityScript { static tString NumericTimerId(uint64_t x) { return cLuxUserModule::NumericTimerId(x); } };
asIScriptEngine* engine;
namespace hpl::script {
 void* NullObject() { static char sentinel[4096]; return sentinel; }
 bool IsNullObject(const void* p) { return p==NullObject(); }
 namespace detail { void CheckReturn(asIScriptGeneric*,RetKind,size_t,const char*) {} }
 bool RegMethod(const char* t,const char* d,asGENFUNC_t f) {
  int r=engine->RegisterObjectMethod(t,d,asFUNCTION(f),asCALL_GENERIC);
  if(r<0) std::cerr << t << " " << d << " error " << r << "\n";
  assert(r>=0); return true;
 }
}
'''
fixture += '\n'.join(line for line in bindings.splitlines() if not line.startswith('#include'))
fixture += (Path(__file__).with_name('timer_cases.cpp')).read_text()
with tempfile.TemporaryDirectory(prefix='soma-timers-') as tmp:
    cpp=Path(tmp)/'timers.cpp'; cpp.write_text(fixture)
    exe=Path(tmp)/'timers'
    includes=[ROOT/'HPL2/core/include',ROOT/'HPL2/extern/AngelScript/include']
    # Locate the actual vendored include (case differs across checkouts).
    includes.append(next(ROOT.glob('HPL2/**/angelscript.h')).parent)
    subprocess.run(['g++','-std=c++17','-O0','-g','-fsanitize=address,undefined','-fno-sanitize=alignment',
        *['-I'+str(x) for x in includes],str(cpp),
        str(ROOT/'build-premake/lib/Release/libAngelScript.a'),'-lpthread','-o',str(exe)],check=True)
    # AngelScript uses 4-byte stack slots, including pointer arguments; the
    # shared adapter currently triggers alignment UBSan. LeakSanitizer cannot
    # run under the host tracer; retain ASan and the other UB checks.
    subprocess.run([str(exe)],check=True,env={**os.environ,
        "ASAN_OPTIONS":"detect_leaks=0", "UBSAN_OPTIONS":"halt_on_error=1"})
