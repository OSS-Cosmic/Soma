#include "LuxComponentMath.h"
#include "system/Trace.h"
#include <cassert>
#include <limits>
using namespace luxcomponent;
static bool close(float a,float b) { return std::fabs(a-b)<0.0001f; }
int main() {
 // Crossing the +/- pi seam must take the short route, not rotate a full turn.
 HPL_Assert(close(AngleDistance(Pi-.1f,-Pi+.1f),.2f));
 HPL_Assert(close(ApproachAngle(Pi-.1f,-Pi+.1f,100,1,.1f),Pi));
 // Follow a moving target at multiple frame rates, respecting the angular cap.
 for(float dt: {1.f/30,1.f/60,1.f/144}) {
  float current=0;
  for(int i=0;i<600;++i) {
   float next=ApproachAngle(current,1,5,2,dt);
   HPL_Assert(next>=current && next<=1);
   HPL_Assert(next-current<=2*dt+.00001f);
   current=next;
  }
  HPL_Assert(close(current,1));
 }
 HPL_Assert(close(ApproachAngle(.4f,1,4,2,0),.4f));
 HPL_Assert(close(ApproachAngle(.4f,1,4,2,-1),.4f));
 HPL_Assert(close(ApproachAngle(.4f,1,4,2,std::numeric_limits<float>::infinity()),.4f));
 HPL_Assert(close(BoundedYaw(0,1,.5f),0)); // straight ahead is +Z, as in retail
 HPL_Assert(close(BoundedYaw(-1,0,.5f),.5f));
 HPL_Assert(close(BoundedYaw(1,0,.5f),-.5f));
 HPL_Assert(close(BoundedYaw(.1f,1,.5f),-std::atan(.1f)));
 HPL_Assert(close(BoundedYaw(1,0,0),0));
 // Agent mesh offset: degrees to radians plus retail's half turn about Y.
 {
  const float deg[3]={0,270,0}, zero[3]={0,0,0}; float rad[3];
  AgentMeshEuler(deg,rad);
  HPL_Assert(close(rad[0],0) && close(rad[2],0) && close(AngleDistance(0,rad[1]),Pi/2));
  AgentMeshEuler(zero,rad);
  HPL_Assert(close(rad[1],Pi));
  const float off[3]={0,0,.3f}, scale[3]={2,2,2}; float pos[3];
  AgentMeshTranslation(off,scale,1.8f,pos);
  HPL_Assert(close(pos[0],0) && close(pos[1],-.9f) && close(pos[2],.6f));
 }
 // Camera rotate goal scales with the angle left and is capped in length.
 {
  struct V { float x,y; };
  V g=CameraRotateGoal(V{.1f,.2f},2,10);
  HPL_Assert(close(g.x,.2f) && close(g.y,.4f));
  g=CameraRotateGoal(V{3,4},1,2.5f);
  HPL_Assert(close(g.x,1.5f) && close(g.y,2));
 }
 // Automove heads for the target, slows near it and stops within 5 cm.
 {
  float v[2];
  HPL_Assert(AutomoveGoalVelocity(3,4,1,2,v) && close(v[0],1.2f) && close(v[1],1.6f));
  HPL_Assert(AutomoveGoalVelocity(0,.5f,2,4,v) && close(v[0],0) && close(v[1],1));
  HPL_Assert(!AutomoveGoalVelocity(.03f,.03f,1,1,v));
 }
 // A missing target/disabled tracker returns smoothly to the rest pose.
 float angle=.6f;
 for(int i=0;i<600;++i) angle=ApproachAngle(angle,0,5,1,1.f/60);
 HPL_Assert(close(angle,0));
 // A single step has little effect, sustained climbing still reaches its full rate.
 for (int hz : {30,60,144}) {
  float speed = 0;
  for (int i=0; i<hz; ++i) speed=FilterGaitVerticalSpeed(speed,1.f,1.f/hz);
  HPL_Assert(close(speed,1.f-std::exp(-10.f)));
 }
 float drop=0;
 for (int i=1; i<=6; ++i) drop=FilterGaitVerticalSpeed(drop,-.2f*i,1.f/60);
 HPL_Assert(drop<0 && drop>-.55f);
 for (int i=0; i<30; ++i) drop=FilterGaitVerticalSpeed(drop,0,1.f/60);
 HPL_Assert(std::fabs(drop)<.005f);
 // Collider influence is continuous at the radius, bounded, and monotonic.
 HPL_Assert(close(AvoidanceWeight(2,2),0));
 HPL_Assert(close(AvoidanceWeight(3,2),0));
 HPL_Assert(close(AvoidanceWeight(1,2),.5f));
 HPL_Assert(close(AvoidanceWeight(0,2),1));
 HPL_Assert(close(AvoidanceWeight(1,0),0));
 for(int i=0;i<100;++i)
  HPL_Assert(AvoidanceWeight(i*.02f,2)>=AvoidanceWeight((i+1)*.02f,2));
 // Touching obstacles become one that holds them all; a lone one stays as it is.
 {
  std::vector<Sphere> spheres={{{0,0,0},1},{{10,0,0},.5f},{{1.5f,0,0},1},{{3,0,0},1}};
  MergeSpheres(spheres);
  HPL_Assert(spheres.size()==2);
  HPL_Assert(close(spheres[0].center[0],1.5f) && close(spheres[0].radius,2.5f));
  HPL_Assert(close(spheres[1].center[0],10) && close(spheres[1].radius,.5f));
  spheres.clear();
  MergeSpheres(spheres);
  HPL_Assert(spheres.empty());
 }
}
