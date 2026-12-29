#pragma once
#include "LuxEntityComponent.h"
#include <map>

class cLuxScriptObject;
class cLuxStateMachine final : public iLuxEntityComponent {
public:
  explicit cLuxStateMachine(iLuxEntity *entity)
      : iLuxEntityComponent(entity, 4) {}
  static void Reflect(hpl::IReflection &);
  void Update(float dt) override;
  void Message(int id, void *data);
  void OnSetActive(bool active) override;
  void SerializeState(cLuxStateArchive &ar) override;

  struct State {
    std::map<int, tString> names;
    int current = -1, previous = -1, next = -1;
    // Retail cLuxStateMachine::AddState: a machine starts in state 0, whichever is added first.
    void Add(const tString &name, int id) {
      if (names.empty() && current < 0 && next < 0)
        next = 0;
      names[id] = name;
    }
    // Retail cLuxStateMachine::OnUpdate: asking for the current state does nothing.
    bool IsChange() const { return next != current && names.count(next) != 0; }
    void Reset(int first) {
      current = previous = -1;
      next = names.empty() ? -1 : first;
    }
    void SerializeState(cLuxStateArchive &ar);
    tString Callback(const char *prefix, const char *suffix) const;
  };

private:
  State state, sub;
  struct Timer {
    uint64_t id;
    float left;
    bool due = false;
    void SerializeState(cLuxStateArchive &ar);
  };
  std::vector<Timer> timers;
  void *message = nullptr;
  cLuxScriptObject *Script();
  void Transitions();
  void AddTimer(uint64_t id, float seconds);
  void StopTimer(uint64_t id);
  bool TimerExists(uint64_t id) const;
};
