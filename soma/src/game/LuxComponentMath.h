#ifndef LUX_COMPONENT_MATH_H
#define LUX_COMPONENT_MATH_H
#include <algorithm>
#include <cmath>
#include <vector>
namespace luxcomponent {
constexpr float Pi=3.14159265358979323846f;
inline float AngleDistance(float from,float to) { return std::remainder(to-from,2*Pi); }
inline float ApproachAngle(float current,float goal,float mul,float maxSpeed,float dt) {
 if(!(dt>0) || !std::isfinite(dt) || !std::isfinite(goal)) return current;
 float delta=AngleDistance(current,goal);
 float step=std::min(std::fabs(delta),std::min(std::fabs(delta)*std::max(0.f,mul)*dt,std::max(0.f,maxSpeed)*dt));
 return current+std::copysign(step,delta);
}
// Short stair and landing corrections should not set the pace of a whole stride.
inline float FilterGaitVerticalSpeed(float previous, float measured, float dt) {
 constexpr float responseSeconds = 0.1f;
 return previous + (measured - previous) * -std::expm1(-dt / responseSeconds);
}
// Retail cLuxHeadTracker::OnUpdate: the turn toward a target, from how far it lies
// along the mesh's right (+X) and forward (+Z). Negative to the right.
inline float BoundedYaw(float right,float forward,float maxAngle) {
 if(!std::isfinite(right) || !std::isfinite(forward)) return 0;
 const float limit=std::max(0.f,maxAngle);
 return std::max(-limit,std::min(limit,-std::atan2(right,forward)));
}
// Retail cLuxAgentLoader::AfterLoad: MeshRotationOffset is in degrees and the
// mesh is turned a further half turn about Y to face the body's -Z forward.
inline void AgentMeshEuler(const float degrees[3], float radians[3]) {
 for(int i=0;i<3;++i) radians[i]=degrees[i]*(Pi/180.f);
 radians[1]+=Pi;
}
// MeshPositionOffset is scaled with the entity; the body origin is its centre.
inline void AgentMeshTranslation(const float offset[3], const float scale[3], float bodyHeight, float out[3]) {
 for(int i=0;i<3;++i) out[i]=offset[i]*scale[i];
 out[1]-=0.5f*bodyHeight;
}
// Retail cLuxPlayer::UpdateCameraRotate: turn speed is the remaining angle
// times the multiplier, capped in length. Works on any 2D vector type.
template <class V> inline V CameraRotateGoal(V distance, float speedMul, float maxSpeed) {
 distance.x*=speedMul; distance.y*=speedMul;
 float length=std::sqrt(distance.x*distance.x+distance.y*distance.y);
 if(length>maxSpeed) { distance.x=distance.x/length*maxSpeed; distance.y=distance.y/length*maxSpeed; }
 return distance;
}
// Retail cLuxPlayer::UpdateAutomoveCharBody: XZ velocity toward the target,
// false once it is within 5 cm.
inline bool AutomoveGoalVelocity(float dx, float dz, float speedMul, float maxSpeed, float out[2]) {
 float distance=std::sqrt(dx*dx+dz*dz);
 if(distance<0.05f) return false;
 float speed=std::min(distance*speedMul,maxSpeed);
 out[0]=dx/distance*speed; out[1]=dz/distance*speed;
 return true;
}
// Weight is zero outside the sensing radius and rises continuously near a collider.
inline float AvoidanceWeight(float distance,float radius) {
 if(!(radius>0) || !std::isfinite(distance)) return 0;
 return std::max(0.f,std::min(1.f,1-distance/radius));
}
struct Sphere { float center[3]; float radius; };
// Replaces each group of touching spheres (by their boxes) with one: the mean center,
// and a radius that holds them all.
inline void MergeSpheres(std::vector<Sphere>& spheres) {
 const size_t num=spheres.size();
 std::vector<size_t> group(num);
 for(size_t i=0;i<num;++i) group[i]=i;
 for(size_t i=0;i<num;++i) for(size_t j=i+1;j<num;++j) {
  bool touch=group[i]!=group[j];
  for(int k=0;k<3 && touch;++k) touch=std::fabs(spheres[i].center[k]-spheres[j].center[k])<=spheres[i].radius+spheres[j].radius;
  if(!touch) continue;
  const size_t from=group[j],to=group[i];
  for(auto& g:group) if(g==from) g=to;
 }
 std::vector<Sphere> merged;
 for(size_t g=0;g<num;++g) {
  Sphere sum={{0,0,0},0}; int count=0;
  for(size_t i=0;i<num;++i) if(group[i]==g) { ++count; for(int k=0;k<3;++k) sum.center[k]+=spheres[i].center[k]; }
  if(!count) continue;
  for(float& c:sum.center) c/=count;
  for(size_t i=0;i<num;++i) if(group[i]==g) {
   float sqr=0;
   for(int k=0;k<3;++k) { const float d=spheres[i].center[k]-sum.center[k]; sqr+=d*d; }
   sum.radius=std::max(sum.radius,std::sqrt(sqr)+spheres[i].radius);
  }
  merged.push_back(sum);
 }
 spheres.swap(merged);
}
}
#endif
