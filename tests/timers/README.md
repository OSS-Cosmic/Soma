Run `python3 tests/timers/run_native_timers.py` from the repository root.
Requires g++ and the existing build-premake/lib/Release/libAngelScript.a.

The runner compiles unchanged timer method bodies extracted from production
LuxUserModule.cpp and LuxMap.cpp, using their timer fields/declarations and the
production Math.cpp easing implementation. This isolates timers from renderer
and game-singleton dependencies. The script host is a callback test double;
these tests do not load a game or exercise LuxScriptObject dispatch itself.

Coverage:
- Module pause/resume, expiry, create-if-existing, TimeHasPassed, repeat phase
  and long-step recovery, numeric/string callback arguments, callback reset,
  clear/add/remove/replace during dispatch, reset, nonlinear easing and abs.
- Map pause/resume of duplicate names, callback cancellation and insertion,
  and paused timer deletion cleanup.
- Vendored AngelScript runtime registers the actual RegisterTimers definitions
  through production ScriptBind generic adapters, checks all 15 module methods,
  compiles and executes both ID overloads/default arguments, pause, nonlinear
  easing/absolute value, clear, and inert-sentinel dispatch.

ASan and UBSan pass with alignment checking excluded: the shared ScriptBind.h
adapter reads pointers from AngelScript's 4-byte stack slots (line 56), which
raises alignment UBSan. LeakSanitizer is disabled because this host runs under a
tracer. Neither shared adapter nor unrelated workspace edits are changed here.

Retail GetValue evidence: Soma.bin.x86_64, cLuxScriptClassTimerContainer::GetValue
at 0xac7da0 calls cMath::Easing, then takes fabs when requested. Its denominator
minimum at .rodata 0x198f3ac is 0.00001f. The module implementation follows this.

Integration observed in the shared workspace: Hpl3ScriptApi.h declares
RegisterTimers; Hpl3ScriptGame.cpp invokes it; build-premake/Soma.make includes
the translation unit. This is an isolated runtime registration test, not a full
SOMA launch. Herschel was not discoverable among available tools or listed
threads, so coordination/confirmation with Herschel remains outstanding.
