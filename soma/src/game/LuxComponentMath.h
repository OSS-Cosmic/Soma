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
// Short stair and landing corrections should not set the pace of a whole stride.
inline float FilterGaitVerticalSpeed(float previous, float measured, float dt) {
 constexpr float responseSeconds = 0.1f;
 return previous + (measured - previous) * -std::expm1(-dt / responseSeconds);
}
inline float BoundedYaw(float x,float z,float offset,float maxAngle) {
 if(!std::isfinite(x) || !std::isfinite(z)) return 0;
 float angle=std::atan2(-x,-z)+offset;
 return std::max(-std::max(0.f,maxAngle),std::min(std::max(0.f,maxAngle),AngleDistance(0,angle)));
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
}
#endif
