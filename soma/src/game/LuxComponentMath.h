#ifndef LUX_COMPONENT_MATH_H
#define LUX_COMPONENT_MATH_H
#include <algorithm>
#include <cmath>
namespace luxcomponent {
constexpr float Pi=3.14159265358979323846f;
inline float AngleDistance(float from,float to) { return std::remainder(to-from,2*Pi); }
inline float ApproachAngle(float current,float goal,float mul,float maxSpeed,float dt) {
 if(!(dt>0) || !std::isfinite(dt) || !std::isfinite(goal)) return current;
 float delta=AngleDistance(current,goal);
 float step=std::min(std::fabs(delta),std::min(std::fabs(delta)*std::max(0.f,mul)*dt,std::max(0.f,maxSpeed)*dt));
 return current+std::copysign(step,delta);
}
inline float BoundedYaw(float x,float z,float offset,float maxAngle) {
 if(!std::isfinite(x) || !std::isfinite(z)) return 0;
 float angle=std::atan2(-x,-z)+offset;
 return std::max(-std::max(0.f,maxAngle),std::min(std::max(0.f,maxAngle),AngleDistance(0,angle)));
}
// Weight is zero outside the sensing radius and rises continuously near a collider.
inline float AvoidanceWeight(float distance,float radius) {
 if(!(radius>0) || !std::isfinite(distance)) return 0;
 return std::max(0.f,std::min(1.f,1-distance/radius));
}
}
#endif
