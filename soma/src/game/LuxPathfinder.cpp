#include "LuxPathfinder.h"
#include "LuxEntityScript.h"
#include "LuxMap.h"
#include "LuxProp_Script.h"
#include "ai/AStar.h"
#include "impl/Reflection.h"
#include "physics/CharacterBody.h"
#include "scene/World.h"
#include "LuxMapHelper.h"
#include "impl/ScriptBind.h"
#include <algorithm>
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
          containerName, nodeName, body->GetSize(), nodeIsAtCenter, minEdges, maxEdges, maxEdgeDistance, maxHeight);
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
  if (!search.GetPath(SearchStart(body), goal, &route))
    return false;
  path.swap(route);
  goalDistances.clear();
  if (auto *agent = dynamic_cast<cLuxProp_Script *>(mpEntity))
    agent->EnableNavigation();
  moving = true;
  replan = frequency > 0 ? 1.f / frequency : 0;
  return true;
}

// Without a path retail walks straight at the goal, and fails by getting stuck.
void cLuxPathfinder::MoveStraight() {
  path.clear();
  goalDistances.clear();
  moving = true;
  replan = frequency > 0 ? 1.f / frequency : 0;
}

// The character brakes by itself once it is no longer told to move.
void cLuxPathfinder::Halt() {
  moving = false;
  path.clear();
}

void cLuxPathfinder::Stop() {
  Halt();
  followingTrack = false;
}

void cLuxPathfinder::MoveTo(const cVector3f &pos, float freq, bool exactStop,
                            const tString &result, bool inMap) {
  path.clear();
  followingTrack = false;
  goal = pos;
  exact = exactStop;
  frequency = freq;
  bool success = Plan();
  if (!success)
    MoveStraight();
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

// Retail cLuxPathfinder::EndOfPathCallbacks (0x100181da0).
void cLuxPathfinder::EndOfPath(bool success, bool onTrack) {
  mpEntity->BroadcastMessage(cLuxEntityMessage(eLuxEntityMessage_EndOfPath, success));
  tString callback;
  callback.swap(endCallback); // it may set a new one
  if (!callback.empty())
    mpEntity->GetMap()->RunScript(callback + "(\"" + mpEntity->GetName() + "\"," + (success ? "true)" : "false)"));
  if (!onTrack || !active || paused)
    return;

  wait = 0;
  if (success) {
    if (auto *target = GetCurrentTrackNodeData())
      wait = cMath::RandRectf(target->minWait, target->maxWait);
    waiting = true;
    // The script plays the node's animation, which sets the wait to its length.
    cLuxEntityMessage message(eLuxEntityMessage_AtTrackNode, index);
    message.mvX = cVector3f(wait);
    mpEntity->BroadcastMessage(message);
  } else if (!loop && index == int(track.size()) - 1) {
    active = waiting = false;
    index = 0;
  }
  if (wait <= 0)
    GoToNextTrackNode();
}

// Retail cLuxPathfinder::OnRecieveMessage (0x100181ca0).
void cLuxPathfinder::OnRecieveMessage(const cLuxEntityMessage &message) {
  if (message.mlId != eLuxEntityMessage_StuckCounterIsAtMax)
    return;
  const bool onTrack = followingTrack;
  Stop();
  EndOfPath(false, onTrack);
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
  // A looping track also reports every round (retail 0x10017f630).
  index = 0;
  active = loop;
  mpEntity->BroadcastMessage(cLuxEntityMessage(eLuxEntityMessage_EndOfTrack));
  if (!trackCallback.empty())
    mpEntity->GetMap()->RunScript(trackCallback + "(\"" + mpEntity->GetName() +
                                  "\")");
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
    if (!Plan())
      MoveStraight();
    followingTrack = true;
  } else if (frequency > 0 && (replan -= dt) <= 0) {
    if (!Plan())
      replan = 1.f / frequency;
  }
  auto *m = Mover();
  auto *body = m ? m->GetCharBody() : nullptr;
  if (!body)
    return;
  // A* returns the parent chain in reverse order, excluding the final goal.
  while (!path.empty() && Reached(body, path.back()->GetPosition())) {
    path.pop_back();
    goalDistances.clear();
  }
  const cVector3f next = path.empty() ? goal : path.back()->GetPosition();
  const float distance = cMath::Vector3DistSqr(body->GetPosition(), next);
  bool reached = path.empty() && Reached(body, next);
  if (!reached) {
    // Circling a point it cannot quite hit: close enough counts after a while.
    goalDistances.push_back(distance);
    if (goalDistances.size() > 150) {
      goalDistances.pop_front();
      if (goalDistances.back() > goalDistances.front() && distance < body->GetSize().x * 1.5f) {
        goalDistances.clear();
        if (!path.empty()) {
          path.pop_back();
          return;
        }
        reached = true;
      }
    }
  }
  if (!reached) {
    m->MoveToPos(next, path.empty() && exact);
    return;
  }
  const bool onTrack = followingTrack;
  Stop();
  EndOfPath(true, onTrack);
}

cVector3f cLuxPathfinder::SearchStart(iCharacterBody *body) const {
  return (nodeIsAtCenter ? body->GetPosition() : body->GetFeetPosition()) + cVector3f(0, 0.01f, 0);
}

// Retail cLuxPathfinder::UpdateMoving: the point is inside a box a bit larger than the body.
bool cLuxPathfinder::Reached(iCharacterBody *body, const cVector3f &pos) const {
  const cVector3f size = body->GetSize();
  const cVector3f d = pos - (body->GetPosition() - cVector3f(0, size.y * 0.1f, 0));
  return std::abs(d.x) <= size.x * 0.65f && std::abs(d.z) <= size.z * 0.65f && std::abs(d.y) <= size.y * 0.6f + 0.225f;
}

bool cLuxPathfinder::CheckFreePath(const cVector3f &start, const cVector3f &target) {
  auto *graph = GetNodeContainer();
  return graph && graph->FreePath(start, target, -1, eAIFreePathFlag_SkipDynamic);
}

bool cLuxPathfinder::AgentHasFreePath(cAINode *node) {
  auto *m = Mover();
  auto *body = m ? m->GetCharBody() : nullptr;
  if (!body)
    return false;
  const cVector3f up(0, 0.1f, 0);
  return CheckFreePath((nodeIsAtCenter ? body->GetPosition() : body->GetFeetPosition() - up), node->GetPosition() + up);
}

bool cLuxPathfinder::NodeIsUsedAsGoal(cAINode *node) {
  for (iLuxEntity *entity : mpEntity->GetMap()->GetEntityList()) {
    if (entity == mpEntity || !entity->IsActive())
      continue;
    for (auto *component : entity->GetComponents()) {
      auto *other = dynamic_cast<cLuxPathfinder *>(component);
      if (other && other->moving && cMath::Vector3DistSqr(other->goal, node->GetPosition()) < 0.01f)
        return true;
    }
  }
  return false;
}

cAINode *cLuxPathfinder::GetNodeAtPos(const cVector3f &pos, float minDist, float maxDist, bool closest, bool posFreePath,
                                      bool agentFreePath, cAINode *skip, int rayNum, unsigned flags, bool skipUsed) {
  auto *graph = GetNodeContainer();
  if (!graph)
    return nullptr;
  if (hpl::script::IsNullObject(skip))
    skip = nullptr;
  std::vector<std::pair<float, cAINode *>> candidates;
  auto it = graph->GetNodeIterator(pos, maxDist);
  while (it.HasNext()) {
    cAINode *node = it.Next();
    const float distance = cMath::Vector3DistSqr(pos, node->GetPosition());
    if (node != skip && distance >= minDist * minDist && distance <= maxDist * maxDist)
      candidates.push_back({distance, node});
  }
  // Try the best candidates first: the path checks are what costs.
  if (closest)
    std::sort(candidates.begin(), candidates.end());
  else
    for (size_t i = candidates.size(); i > 1; --i)
      std::swap(candidates[i - 1], candidates[cMath::RandRectl(0, int(i) - 1)]);
  for (auto &[distance, node] : candidates) {
    if (skipUsed && NodeIsUsedAsGoal(node))
      continue;
    if (posFreePath && !graph->FreePath(pos, node->GetPosition(), rayNum, flags))
      continue;
    if (agentFreePath && !AgentHasFreePath(node))
      continue;
    return node;
  }
  return nullptr;
}

cAINode *cLuxPathfinder::GetNodeInPosLOS(const cVector3f &pos, float minDist, float maxDist, bool agentFreePath) {
  auto *graph = GetNodeContainer();
  auto *m = Mover();
  auto *body = m ? m->GetCharBody() : nullptr;
  if (!graph || !body)
    return nullptr;
  std::vector<std::pair<float, cAINode *>> candidates;
  auto it = graph->GetNodeIterator(pos, maxDist);
  while (it.HasNext()) {
    cAINode *node = it.Next();
    const float distance = cMath::Vector3DistSqr(pos, node->GetPosition());
    if (distance >= minDist * minDist && distance <= maxDist * maxDist)
      candidates.push_back({distance, node});
  }
  std::sort(candidates.begin(), candidates.end());
  // One clear ray is enough; the target end stops short of what is at pos.
  static const cVector3f kOffsets[] = {cVector3f(0, 0, 0), cVector3f(0.15f, 0, 0), cVector3f(0, 0.3f, 0)};
  auto *helper = Interface<cLuxBase>::Get()->mpMapHelper;
  for (auto &[distance, node] : candidates) {
    const cVector3f eye = node->GetPosition() + cVector3f(0, body->GetSize().y * 0.5f, 0);
    const cVector3f target = pos + cMath::Vector3Normalize(eye - pos) * 0.05f;
    const bool seen = std::any_of(std::begin(kOffsets), std::end(kOffsets), [&](const cVector3f &offset) {
      return helper->CheckLineOfSight(eye + offset, target + offset, false, true);
    });
    if (seen && (!agentFreePath || AgentHasFreePath(node)))
      return node;
  }
  return nullptr;
}

bool cLuxPathfinder::BuildPathNodeArrayToPos(const cVector3f &pos) {
  pathArray.clear();
  pathArrayLength = 0;
  auto *graph = GetNodeContainer();
  auto *m = Mover();
  auto *body = m ? m->GetCharBody() : nullptr;
  if (!graph || !body)
    return false;
  const cVector3f start = SearchStart(body);
  cAStarHandler search(graph);
  tAINodeList route;
  if (!search.GetPath(start, pos, &route))
    return false;
  cVector3f last = start;
  for (auto node = route.rbegin(); node != route.rend(); ++node) {
    pathArrayLength += cMath::Vector3Dist(last, (*node)->GetPosition());
    last = (*node)->GetPosition();
    pathArray.push_back({*node, pathArrayLength});
  }
  pathArrayLength += cMath::Vector3Dist(last, pos);
  return true;
}

void cLuxPathfinder::Reflect(hpl::IReflection &context) {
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
  b.Method<&P::CheckFreePath>("bool CheckFreePath(const cVector3f &in avStartPos, const cVector3f &in avTargetPos)");
  b.Adapter<[](P *p, const cVector3f &pos, float minDist, float maxDist, bool closest, bool posFree, bool agentFree,
               cAINode *skip) {
    return p->GetNodeAtPos(pos, minDist, maxDist, closest, posFree, agentFree, skip, -1, eAIFreePathFlag_SkipDynamic, false);
  }>("cAINode@ GetNodeAtPos(const cVector3f &in avPos, float afMinDistance, float afMaxDistance, bool abGetClosest, bool abPosToNodeFreeDirectPathCheck, bool abAgentToNodeFreeDirectPathCheck, cAINode@ apSkipNode)");
  b.Method<&P::GetNodeAtPos>("cAINode@ GetNodeAtPos(const cVector3f &in avPos, float afMinDistance, float afMaxDistance, bool abGetClosest, bool abPosToNodeFreeDirectPathCheck, bool abAgentToNodeFreeDirectPathCheck, cAINode@ apSkipNode, int alFreePathRayNum, uint alFreePathFlags, bool abSkipUsedNodes)");
  b.Method<&P::GetNodeInPosLOS>("cAINode@ GetNodeInPosLOS(const cVector3f &in avPos, float afMinDistance, float afMaxDistance, bool abAgentToNodeFreeDirectPathCheck=false)");
  b.Method<&P::BuildPathNodeArrayToPos>("bool BuildPathNodeArrayToPos(const cVector3f &in avPos)");
  b.Adapter<[](P *p) { return int(p->pathArray.size()); }>("int GetPathNodeArraySize()");
  b.Adapter<[](P *p, int i) -> cAINode * {
    return i >= 0 && i < int(p->pathArray.size()) ? p->pathArray[i].node : nullptr;
  }>("cAINode@ GetPathNodeArrayNode(int alIdx)");
  b.Adapter<[](P *p, int i) {
    return i >= 0 && i < int(p->pathArray.size()) ? p->pathArray[i].distance : 0.0f;
  }>("float GetPathNodeArrayDist(int alIdx)");
  b.Adapter<[](P *p) { return p->pathArrayLength; }>("float GetPathNodeArrayFullLength()");
  // Container settings: used when the container is created, on first use.
  b.Adapter<[](P *p, float x) { p->maxEdgeDistance = x; }>("void SetMaxEdgeDistance(float afX)");
  b.Adapter<[](P *p, int x) { p->maxEdges = x; }>("void SetMaxEdges(int alX)");
  b.Adapter<[](P *p, int x) { p->minEdges = x; }>("void SetMinEdges(int alX)");
  b.Adapter<[](P *p, bool x) { p->nodeIsAtCenter = x; }>("void SetNodeIsAtCenter(bool abX)");
  b.Adapter<[](P *p, const tString &name) { p->nodeName = name; }>("void SetNodeName(const tString &in asName)");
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
  b.Method<&P::SetCurrentTrackWaitTime>("void SetCurrentTrackWaitTime(float afX)");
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
