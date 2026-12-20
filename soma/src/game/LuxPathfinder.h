#pragma once
#include "LuxEntityComponent.h"
#include "ai/AINodeContainer.h"
#include <deque>

struct cLuxTrackNode {
  tString name;
  float minWait, maxWait;
  tString animation;
  bool loop;
};

class cLuxPathfinder final : public iLuxEntityComponent {
public:
  explicit cLuxPathfinder(iLuxEntity *entity)
      : iLuxEntityComponent(entity, 1) {}
  static void Reflect(hpl::ReflectContext &context);
  void Update(float dt) override;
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
  cAINodeContainer *GetNodeContainer();
  cAINode *GetNodeFromName(const tString &name);

private:
  cLuxCharMover *Mover();
  bool Plan();
  void Halt();
  void Notify(int id);
  cAINodeContainer *nodes = nullptr;
  tString containerName = "humanoid";
  float maxHeight = 0.41f;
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
