// Script timers of cLuxMap. run_map_timer_test.py puts the functions from
// soma/src/game/LuxMap.cpp in map_timer_functions.inc.
#include <algorithm>
#include <cassert>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

typedef std::string tString;
#define HPL_Error(...) ((void)0)

struct cLuxEventTimer {
  tString msName, msFunction;
  float mfCount;
  bool mbDestroyMe;
};
typedef std::vector<cLuxEventTimer *> tLuxEventTimerList;
typedef tLuxEventTimerList::iterator tLuxEventTimerListIt;

class cLuxMap {
public:
  ~cLuxMap() { Clear(); }
  void AddTimer(const tString &asName, float afTime, const tString &asFunction);
  void RemoveTimer(const tString &asName);
  cLuxEventTimer *GetTimer(const tString &asName);
  void SetTimerPaused(const tString &asName, bool abPaused);
  void RestartCurrentTimer(float afNewTime);
  void UpdateTimers(float afTimeStep);

  void RunTimer(const tString &asFunction, const tString &asName) {
    msRan += asName + " ";
    if (mFuncs.count(asFunction)) mFuncs[asFunction]();
  }
  void Clear() {
    for (cLuxEventTimer *t : mlstTimers) delete t;
    mlstTimers.clear();
    msetPausedTimers.clear();
    mmapTimerIntervals.clear();
  }
  // Script GetTimerTime, and SequenceStates_IsActive on top of it.
  bool IsActive(const tString &asName) {
    cLuxEventTimer *t = GetTimer(asName);
    return t && t->mfCount > 0;
  }

  std::map<tString, std::function<void()>> mFuncs;
  tString msRan;
  bool mbUpdatingTimers = false;
  cLuxEventTimer *mpCurrentTimer = nullptr;
  tLuxEventTimerList mlstTimers;
  std::set<cLuxEventTimer *> msetPausedTimers;
  std::map<cLuxEventTimer *, float> mmapTimerIntervals;
};

#include "map_timer_functions.inc"

int main() {
  { // A sequence step adds the timer of the next step and counts as running.
    cLuxMap m;
    int steps = 0;
    bool active = false;
    m.mFuncs["Seq"] = [&] {
      if (++steps == 3) return;
      m.AddTimer("Seq_Timer", steps == 1 ? 1.0f : 0.0f, "Seq");
      active = m.IsActive("Seq_Timer");
    };
    m.AddTimer("Seq_Timer", 0.5f, "Seq");
    m.UpdateTimers(0.5f);
    assert(steps == 1 && active);
    active = false;
    m.UpdateTimers(1.0f);
    assert(steps == 2 && active); // also when the next step has no wait
    m.UpdateTimers(0.5f);
    assert(steps == 3 && !m.IsActive("Seq_Timer") && m.mlstTimers.empty());
  }
  { // Newest first, each once; timers added meanwhile wait for the next update.
    cLuxMap m;
    m.mFuncs["Add"] = [&] {
      m.AddTimer("x", 0.0f, "");
      m.AddTimer("y", 0.0f, "");
    };
    m.AddTimer("a", 1.0f, "");
    m.AddTimer("b", 1.0f, "Add");
    m.AddTimer("c", 1.0f, "");
    m.UpdateTimers(1.0f);
    assert(m.msRan == "c b a " && m.mlstTimers.size() == 2);
    m.UpdateTimers(1.0f);
    assert(m.msRan == "c b a y x " && m.mlstTimers.empty());
  }
  { // Restarting while adding: the timer stays, with its own interval.
    cLuxMap m;
    m.mFuncs["Again"] = [&] {
      m.AddTimer("other", 9.0f, "");
      m.RestartCurrentTimer(-1);
    };
    m.AddTimer("again", 2.0f, "Again");
    m.UpdateTimers(2.0f);
    assert(m.msRan == "again " && m.GetTimer("again")->mfCount == 2.0f);
    m.UpdateTimers(1.0f);
    assert(m.msRan == "again ");
    m.UpdateTimers(1.0f);
    assert(m.msRan == "again again ");
  }
  { // Removing: a due timer does not run, and the running one is not run twice.
    cLuxMap m;
    m.mFuncs["Remove"] = [&] {
      m.RemoveTimer("old");
      m.RemoveTimer("self");
    };
    m.AddTimer("old", 1.0f, "");
    m.AddTimer("self", 1.0f, "Remove");
    m.UpdateTimers(1.0f);
    assert(m.msRan == "self " && m.mlstTimers.empty());
  }
  { // Pausing the step that was just added (Sequence_DoStepAndPause).
    cLuxMap m;
    m.mFuncs["Pause"] = [&] {
      m.AddTimer("p", 0.0f, "");
      m.SetTimerPaused("p", true);
    };
    m.AddTimer("p", 1.0f, "Pause");
    m.UpdateTimers(1.0f);
    m.UpdateTimers(5.0f);
    assert(m.msRan == "p " && m.mlstTimers.size() == 1);
    m.SetTimerPaused("p", false);
    m.UpdateTimers(1.0f);
    assert(m.msRan == "p p " && m.mlstTimers.empty());
  }
  { // A function that resets the map.
    cLuxMap m;
    m.mFuncs["Reset"] = [&] { m.Clear(); };
    m.AddTimer("a", 1.0f, "");
    m.AddTimer("r", 1.0f, "Reset");
    m.UpdateTimers(1.0f);
    assert(m.msRan == "r " && m.mlstTimers.empty() && !m.mbUpdatingTimers);
  }
}
