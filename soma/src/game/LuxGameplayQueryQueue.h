#pragma once
#include <deque>
#include <memory>
#include <unordered_map>
#include <utility>

// A dispatch takes a snapshot: callbacks queued by callbacks wait for the next
// drain. Shared state keeps Clear safe even when teardown occurs in a callback.
template<class Owner, class Result>
class cLuxGameplayQueryQueue {
  struct State { std::deque<Result> pending; bool cancelled=false, draining=false; };
  std::unordered_map<Owner*, std::shared_ptr<State>> states;
public:
  void Push(Owner *owner, Result result) {
    auto &state=states[owner];
    if(!state) state=std::make_shared<State>();
    state->pending.push_back(std::move(result));
  }
  void Clear(Owner *owner) {
    auto it=states.find(owner);
    if(it==states.end()) return;
    it->second->cancelled=true;
    it->second->pending.clear();
    states.erase(it);
  }
  template<class Deliver> void Drain(Owner *owner, Deliver deliver) {
    auto it=states.find(owner);
    if(it==states.end() || it->second->draining) return;
    auto state=it->second;
    auto batch=std::move(state->pending);
    state->pending.clear();
    state->draining=true;
    for(auto &result:batch) {
      if(state->cancelled) break;
      deliver(result);
    }
    state->draining=false;
  }
};

class cLuxMap;
namespace hpl3script {
void DeliverGameplayPhysicsQueries(cLuxMap *map);
void ClearGameplayPhysicsQueries(cLuxMap *map);
}
