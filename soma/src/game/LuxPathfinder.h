#pragma once
#include "LuxEntityComponent.h"
#include "ai/AINodeContainer.h"
#include <deque>

struct cLuxTrackNode {
  tString name;
  float minWait, maxWait;
  tString animation;
  bool loop;
  void SerializeState(cLuxStateArchive &ar);
};

class cLuxPathfinder final : public iLuxEntityComponent {
public:
  explicit cLuxPathfinder(iLuxEntity *entity)
      : iLuxEntityComponent(entity, 1) {}
  static void Reflect(hpl::IReflection &context);
  void Update(float dt) override;
  void OnRecieveMessage(const cLuxEntityMessage &message) override;
  void SerializeState(cLuxStateArchive &ar) override;
  void MoveTo(const cVector3f &pos, float freq, bool exact,
              const tString &callback, bool inMap);
  void MoveToNode(const tString &name, float freq, bool exact,
                  const tString &callback, bool inMap);
  void Stop();
  void ClearTrackNodes();
  void AddTrackNode(const tString &name, float minWait, float maxWait,
                    const tString &animation, bool loop);
  void StartTrack(bool loop, float freq, const tString &callback);
  void StopTrack();
  void SetTrackPaused(bool paused);
  void GoToNextTrackNode();
  cLuxTrackNode *GetCurrentTrackNodeData();
  void SetCurrentTrackWaitTime(float x) { wait = x; }
  cAINodeContainer *GetNodeContainer();
  cAINode *GetNodeFromName(const tString &name);

  ///////////////////////////
  // Queries, all relative to the current node container
  bool CheckFreePath(const cVector3f &start, const cVector3f &target);
  /** A node between minDist and maxDist from pos: the closest, or a random one. */
  cAINode *GetNodeAtPos(const cVector3f &pos, float minDist, float maxDist, bool closest, bool posFreePath,
                        bool agentFreePath, cAINode *skip, int rayNum, unsigned flags, bool skipUsed);
  /** The closest node in range from which pos can be seen. */
  cAINode *GetNodeInPosLOS(const cVector3f &pos, float minDist, float maxDist, bool agentFreePath);
  /** Plans a path without following it; read it with the GetPathNodeArray functions. */
  bool BuildPathNodeArrayToPos(const cVector3f &pos);

private:
  cLuxCharMover *Mover();
  bool Plan();
  void MoveStraight();
  void Halt();
  cVector3f SearchStart(iCharacterBody *body) const;
  bool Reached(iCharacterBody *body, const cVector3f &pos) const;
  bool AgentHasFreePath(cAINode *node);
  bool NodeIsUsedAsGoal(cAINode *node);
  void EndOfPath(bool success, bool onTrack);
  cAINodeContainer *nodes = nullptr;
  tString containerName = "humanoid";
  float maxHeight = 0.41f;
  tString nodeName = "Default";
  int minEdges = 2, maxEdges = 6;
  float maxEdgeDistance = 5;
  bool nodeIsAtCenter = false;
  struct cPathNode {
    cAINode *node;
    float distance; // along the path from its start
  };
  std::vector<cPathNode> pathArray;
  float pathArrayLength = 0;
  std::deque<float> goalDistances; // squared, of the last updates
  std::deque<cLuxTrackNode> track;
  int index = 0;
  bool active = false, paused = false, loop = false, waiting = false;
  float wait = 0, trackFrequency = 0;
  tString trackCallback, endCallback;
  tAINodeList path;
  cVector3f goal = 0;
  bool moving = false, followingTrack = false, exact = false;
  float frequency = 0, replan = 0;
};
