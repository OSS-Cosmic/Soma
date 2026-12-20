#pragma once
#include "LuxEntityComponent.h"
#include <map>

class cLuxScriptObject;
class cLuxStateMachine final : public iLuxEntityComponent {
public:
  explicit cLuxStateMachine(iLuxEntity *entity)
      : iLuxEntityComponent(entity, 4) {}
  static void Reflect(hpl::ReflectContext &);
  void Update(float dt) override;
  void Message(int id, void *data);

private:
  struct State {
    std::map<int, tString> names;
    int current = -1, previous = -1, next = -1;
    void Add(const tString &name, int id) {
      if (names.empty() && current < 0 && next < 0)
        next = id;
      names[id] = name;
    }
    tString Callback(const char *prefix, const char *suffix) const;
  } state, sub;
  struct Timer {
    uint64_t id;
    float left;
    bool due = false;
  };
  std::vector<Timer> timers;
  void *message = nullptr;
  cLuxScriptObject *Script();
  void Transitions();
  void AddTimer(uint64_t id, float seconds);
  void StopTimer(uint64_t id);
  bool TimerExists(uint64_t id) const;
};
