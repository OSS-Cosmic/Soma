#include "LuxComponentMath.h"
#include <cassert>
#include <limits>
using namespace luxcomponent;
static bool close(float a,float b) { return std::fabs(a-b)<0.0001f; }
int main() {
 // Crossing the +/- pi seam must take the short route, not rotate a full turn.
 assert(close(AngleDistance(Pi-.1f,-Pi+.1f),.2f));
 assert(close(ApproachAngle(Pi-.1f,-Pi+.1f,100,1,.1f),Pi));
 // Follow a moving target at multiple frame rates, respecting the angular cap.
 for(float dt: {1.f/30,1.f/60,1.f/144}) {
  float current=0;
  for(int i=0;i<600;++i) {
   float next=ApproachAngle(current,1,5,2,dt);
   assert(next>=current && next<=1);
   assert(next-current<=2*dt+.00001f);
   current=next;
  }
  assert(close(current,1));
 }
 assert(close(ApproachAngle(.4f,1,4,2,0),.4f));
 assert(close(ApproachAngle(.4f,1,4,2,-1),.4f));
 assert(close(ApproachAngle(.4f,1,4,2,std::numeric_limits<float>::infinity()),.4f));
 assert(close(BoundedYaw(-1,0,0,.5f),.5f));
 assert(close(BoundedYaw(1,0,0,.5f),-.5f));
 assert(close(BoundedYaw(0,-1,.2f,.5f),.2f));
 assert(close(BoundedYaw(1,0,0,0),0));
 // A missing target/disabled tracker returns smoothly to the rest pose.
 float angle=.6f;
 for(int i=0;i<600;++i) angle=ApproachAngle(angle,0,5,1,1.f/60);
 assert(close(angle,0));
 // Collider influence is continuous at the radius, bounded, and monotonic.
 assert(close(AvoidanceWeight(2,2),0));
 assert(close(AvoidanceWeight(3,2),0));
 assert(close(AvoidanceWeight(1,2),.5f));
 assert(close(AvoidanceWeight(0,2),1));
 assert(close(AvoidanceWeight(1,0),0));
 for(int i=0;i<100;++i)
  assert(AvoidanceWeight(i*.02f,2)>=AvoidanceWeight((i+1)*.02f,2));
}
