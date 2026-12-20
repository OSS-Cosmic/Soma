#include "LuxPathfinder.h"
#include "LuxEntityScript.h"
#include "LuxMap.h"
#include "LuxProp_Script.h"
#include "ai/AStar.h"
#include "impl/ReflectContext.h"
#include "physics/CharacterBody.h"
#include "scene/World.h"
#include <cmath>

cLuxCharMover *cLuxPathfinder::Mover() {
  for (auto *component : mpEntity->GetComponents())
    if (auto *m = dynamic_cast<cLuxCharMover *>(component))
      return m;
  return nullptr;
}

cAINodeContainer *cLuxPathfinder::GetNodeContainer() {
  // SetupAfterLoad can run before the map's PathNode areas have loaded.
  if (!nodes) {
    auto *m = Mover();
    auto *body = m ? m->GetCharBody() : nullptr;
    if (body)
      nodes = mpEntity->GetMap()->GetWorld()->CreateAINodeContainer(
          containerName, "Default", body->GetSize(), false, 2, 6, 5, maxHeight);
  }
  return nodes;
}

cAINode *cLuxPathfinder::GetNodeFromName(const tString &name) {
  auto *graph = GetNodeContainer();
  return graph ? graph->GetNodeFromName(name) : nullptr;
}

bool cLuxPathfinder::Plan() {
  auto *graph = GetNodeContainer();
  auto *m = Mover();
  auto *body = m ? m->GetCharBody() : nullptr;
  if (!graph || !body)
    return false;
  cAStarHandler search(graph);
  tAINodeList route;
  if (!search.GetPath(body->GetFeetPosition() + cVector3f(0, 0.05f, 0), goal,
                      &route))
    return false;
  path.swap(route);
  // A previous look-at command must not steer against the next waypoint.
  m->StopTurning();
  if (auto *agent = dynamic_cast<cLuxProp_Script *>(mpEntity))
    agent->EnableNavigation();
  moving = true;
  replan = frequency > 0 ? 1.f / frequency : 0;
  return true;
}

void cLuxPathfinder::Halt() {
  if (moving) {
    if (auto *m = Mover())
      m->StopMoving();
  }
  moving = false;
  path.clear();
}

void cLuxPathfinder::Stop() {
  Halt();
  followingTrack = false;
  endCallback.clear();
}

void cLuxPathfinder::MoveTo(const cVector3f &pos, float freq, bool exactStop,
                            const tString &result, bool inMap) {
  // Re-planning (hunt states call MoveTo several times a second) must not stop
  // the mover: a stopped frame flips the move-state animation to idle.
  path.clear();
  followingTrack = false;
  endCallback.clear();
  goal = pos;
  exact = exactStop;
  frequency = freq;
  bool success = Plan();
  if (success) {
    if (auto *m = Mover())
      m->MoveToPos(path.empty() ? goal : path.back()->GetPosition());
  } else {
    Halt();
  }
  if (!result.empty()) {
    if (inMap)
      mpEntity->GetMap()->RunScript(result + (success ? "(true)" : "(false)"));
    else if (auto *script = mpEntity->GetScriptComponent()) {
      auto arg = cLuxScriptObject::cArg::B(success);
      script->GetObject()->CallArgs(("void " + result + "(bool)").c_str(), &arg,
                                    1);
    }
  }
}

void cLuxPathfinder::MoveToNode(const tString &name, float freq, bool exactStop,
                                const tString &result, bool inMap) {
  if (auto *node = GetNodeFromName(name))
    MoveTo(node->GetPosition(), freq, exactStop, result, inMap);
  else
    Stop();
}

void cLuxPathfinder::Notify(int id) {
  if (auto *script = mpEntity->GetScriptComponent())
    script->OnRecieveMessage(id,
                             id == eLuxEntityMessage_AtTrackNode ? index : 0);
}

void cLuxPathfinder::ClearTrackNodes() {
  StopTrack();
  track.clear();
  index = 0;
}

void cLuxPathfinder::AddTrackNode(const tString &name, float minWait,
                                  float maxWait, const tString &anim,
                                  bool loopAnim) {
  track.push_back({name, minWait, std::max(minWait, maxWait), anim, loopAnim});
}

void cLuxPathfinder::StartTrack(bool repeat, float freq,
                                const tString &callback) {
  Stop();
  index = 0;
  loop = repeat;
  trackFrequency = freq;
  trackCallback = callback;
  active = !track.empty();
  paused = waiting = false;
  wait = 0;
}

void cLuxPathfinder::StopTrack() {
  if (followingTrack)
    Stop();
  active = paused = waiting = false;
  wait = 0;
}

void cLuxPathfinder::SetTrackPaused(bool value) {
  if (value && followingTrack)
    Stop();
  paused = value;
}

cLuxTrackNode *cLuxPathfinder::GetCurrentTrackNodeData() {
  return index >= 0 && index < int(track.size()) ? &track[index] : nullptr;
}

void cLuxPathfinder::GoToNextTrackNode() {
  if (!active)
    return;
  if (followingTrack)
    Stop();
  waiting = false;
  wait = 0;
  if (++index < int(track.size()))
    return;
  index = 0;
  if (loop)
    return;
  active = false;
  if (!trackCallback.empty())
    mpEntity->GetMap()->RunScript(trackCallback + "(\"" + mpEntity->GetName() +
                                  "\")");
  Notify(eLuxEntityMessage_EndOfTrack);
}

void cLuxPathfinder::Update(float dt) {
  if (!moving) {
    if (!active || paused)
      return;
    if (wait > 0 && (wait -= dt) > 0)
      return;
    if (waiting) {
      GoToNextTrackNode();
      return;
    }
    auto *target = GetCurrentTrackNodeData();
    if (!target)
      return;
    auto *node = GetNodeFromName(target->name);
    if (!node) {
      wait = 1;
      return;
    }
    goal = node->GetPosition();
    frequency = trackFrequency;
    exact = false;
    if (!Plan()) {
      wait = frequency > 0 ? 1.f / frequency : 1.f;
      return;
    }
    followingTrack = true;
  } else if (frequency > 0 && (replan -= dt) <= 0) {
    if (!Plan())
      replan = 1.f / frequency;
  }
  auto *m = Mover();
  const auto feet = m->GetCharBody()->GetFeetPosition();
  auto reached = [&](const cVector3f &p, float radius) {
    auto d = p - feet;
    return std::abs(d.y) <= maxHeight &&
           d.x * d.x + d.z * d.z <= radius * radius;
  };
  // A* returns the parent chain in reverse order, excluding the final goal.
  while (!path.empty() && reached(path.back()->GetPosition(), 0.45f))
    path.pop_back();
  if (!path.empty()) {
    m->MoveToPos(path.back()->GetPosition());
    return;
  }
  if (!reached(goal, exact ? 0.07f : 0.45f)) {
    m->MoveToPos(goal);
    return;
  }
  Halt();
  if (followingTrack) {
    followingTrack = false;
    waiting = true;
    if (auto *target = GetCurrentTrackNodeData()) {
      wait = cMath::RandRectf(target->minWait, target->maxWait);
      if (!target->animation.empty())
        m->PlayAnimation(target->animation, 0.2f, target->loop, false, "");
    }
    Notify(eLuxEntityMessage_AtTrackNode);
  } else {
    tString callback;
    callback.swap(endCallback);
    if (!callback.empty())
      mpEntity->GetMap()->RunScript(callback + "(\"" + mpEntity->GetName() +
                                    "\",true)");
    Notify(eLuxEntityMessage_EndOfPath);
  }
}
void cLuxPathfinder::Reflect(hpl::ReflectContext &context) {
  using T = cLuxTrackNode;
  auto t = context.Class<T>("cLuxTrackNode");
  t.Adapter<[](T *n) -> decltype(auto) { return (n->name); }>(
      "const tString& GetNodeName()");
  t.Adapter<[](T *n) { return n->minWait; }>("float GetMinWaitTime()");
  t.Adapter<[](T *n) { return n->maxWait; }>("float GetMaxWaitTime()");
  t.Adapter<[](T *n) -> decltype(auto) { return (n->animation); }>(
      "const tString& GetAnimName()");
  t.Adapter<[](T *n) { return n->loop; }>("bool GetLoopAnim()");
  using P = cLuxPathfinder;
  auto b = context.Class<P>("cLuxPathfinder");
  b.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  context.Function<[](iLuxEntity *e) -> P * {
    return e ? e->GetOrCreateComponent<P>() : nullptr;
  }>("cLuxPathfinder@ cLux_CreateEntityComponent_Pathfinder(iLuxEntity "
     "@apEntity)");
  b.Method<&P::GetEntity>("iLuxEntity@ GetEntity()");
  b.Method<&P::GetType>("eLuxEntityComponentType GetType()");
  b.Method<&P::MoveTo>("void MoveTo(const cVector3f&in avPos, float "
                       "afUpdateFreq, bool abExactStopAtEnd, const tString&in "
                       "asResultCallback=\"\", bool abCallbackInMap=false)");
  b.Method<&P::MoveToNode>(
      "void MoveToNode(const tString&in asNodeName, float afUpdateFreq, bool "
      "abExactStopAtEnd, const tString&in asResultCallback=\"\", bool "
      "abCallbackInMap=false)");
  b.Method<&P::Stop>("void Stop()");
  b.Method<&P::GetNodeFromName>(
      "cAINode@ GetNodeFromName(const tString&in asName)");
  b.Method<&P::ClearTrackNodes>("void ClearTrackNodes()");
  b.Method<&P::AddTrackNode>(
      "void AddTrackNode(const tString&in asNodeName, float afMinWaitTime, "
      "float afMaxWaitTime, const tString&in asAnimName, bool abLoopAnim)");
  b.Method<&P::StartTrack>("void StartTrack(bool abLoop, float afUpdateFreq, "
                           "const tString &in asEndOfTrackCallback)");
  b.Method<&P::StopTrack>("void StopTrack()");
  b.Method<&P::GetCurrentTrackNodeData>(
      "cLuxTrackNode@ GetCurrentTrackNodeData()");
  b.Method<&P::GoToNextTrackNode>("void GoToNextTrackNode()");
  b.Method<&P::SetTrackPaused>("void SetTrackPaused(bool abX)");
  b.Method<&P::GetNodeContainer>("cAINodeContainer@ GetNodeContainer()");
  b.Adapter<[](P *p) { return int(p->track.size()); }>("int GetTrackNodeNum()");
  b.Adapter<[](P *p) { return p->index; }>("int GetCurrentTrackNode()");
  b.Adapter<[](P *p) { return p->active; }>("bool GetTrackActive()");
  b.Adapter<[](P *p) { return p->paused; }>("bool GetTrackPaused()");
  b.Adapter<[](P *p) { return p->loop; }>("bool GetTrackLoop()");
  b.Adapter<[](P *p) { return p->trackFrequency; }>(
      "float GetTrackUpdateFreq()");
  b.Adapter<[](P *p) { return p->wait; }>("float GetCurrentTrackWaitTime()");
  b.Adapter<[](P *p) { return p->moving; }>("bool IsMoving()");
  b.Adapter<[](P *p) {
    return p->path.empty() ? p->goal : p->path.back()->GetPosition();
  }>("cVector3f GetNextGoalPos()");
  b.Adapter<[](P *p, float h) { p->maxHeight = h; }>(
      "void SetMaxHeight(float afX)");
  b.Adapter<[](P *p, const tString &name) {
    p->containerName = name;
    p->nodes = nullptr;
  }>("void SetNodeContainerName(const tString &in asName)");
  b.Adapter<[](P *p, const tString &name) { p->endCallback = name; }>(
      "void SetEndOfPathCallbackFunc(const tString &in asCallbackFunc)");
  b.Adapter<[](P *p, int i) {
    return i >= 0 && i < int(p->track.size()) ? &p->track[i] : nullptr;
  }>("cLuxTrackNode@ GetTrackNode(int alIdx)");
  b.Adapter<[](P *p, bool v) { p->loop = v; }>("void SetTrackLoop(bool abX)");
  b.Adapter<[](P *p, float v) { p->wait = v; }>(
      "void SetCurrentTrackWaitTime(float afX)");
  b.Adapter<[](P *p) -> const tString & { return p->trackCallback; }>(
      "const tString& GetTrackCallback()");
  b.Adapter<[](P *p) {
    p->index = 0;
    p->waiting = false;
    p->wait = 0;
    if (p->followingTrack)
      p->Stop();
  }>("void ResetCurrentTrackNode()");
}
