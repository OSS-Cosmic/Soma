#include "scene/ForceField.h"
#include <algorithm>
#include <cmath>
#include "math/Math.h"
namespace hpl {
cForceField::cForceField(const tString& name):iRenderable(name) { SetRadius(0); }
// Retail FadeTo (0xdfc2b0) uses unit amount per time, not distance/time.
void cForceField::FadeTo(float amount,float time) { mTarget=amount; mSpeed=time>0?1/time:1000; }
void cForceField::UpdateLogic(float dt) {
 mTime+=GetFinalFreq()*dt;
 float step=mSpeed*dt;
 if(mAmount<mTarget) mAmount=std::min(mTarget,mAmount+step);
 else mAmount=std::max(mTarget,mAmount-step);
 UpdatePulsate(dt);
}

void cForceField::SetRadius(float x) {
 mRadius=x; GetBoundingVolume()->SetSize(cVector3f(x*2*mRadiusMax.y)); SetTransformUpdated();
}
// Retail UpdatePulsate 0xdfbec0: randomized endpoints, clamped ping-pong
// phase and sigmoid interpolation. Disabling leaves the last multipliers intact.
void cForceField::UpdatePulsate(float dt) {
 if(!mPulsateActive) return;
 auto sample=[](const cVector2f& r){ return cMath::RandRectf(r.x,r.y); };
 if(mPulsateFirst) {
  mPulsateFirst=false; mPulseT=0; mPulseSpeed=sample(mIncSpeed);
  mForceLow=sample(mForceMin); mForceHigh=sample(mForceMax);
  mRadiusLow=sample(mRadiusMin); mRadiusHigh=sample(mRadiusMax);
  mFreqLow=sample(mFreqMin); mFreqHigh=sample(mFreqMax);
  mPulsateForce=mForceLow; mPulsateRadius=mRadiusLow;
 }
 mPulseT+=mPulseSpeed*dt;
 if(mPulseSpeed>0 && mPulseT>=1) {
  mPulseT=1; mForceLow=sample(mForceMin); mRadiusLow=sample(mRadiusMin);
  mFreqLow=sample(mFreqMin); mPulseSpeed=-sample(mDecSpeed);
 }
 if(mPulseSpeed<0 && mPulseT<=0) {
  mPulseT=0; mForceHigh=sample(mForceMax); mRadiusHigh=sample(mRadiusMax);
  mFreqLow=sample(mFreqMax); mPulseSpeed=sample(mIncSpeed);
 }
 auto interpolate=[&](float low,float high){ float t=mPulseT*mPulseT*(3-2*mPulseT); return low*(1-t)+high*t; };
 mPulsateForce=interpolate(mForceLow,mForceHigh);
 mPulsateRadius=interpolate(mRadiusLow,mRadiusHigh);
 mPulsateFreq=interpolate(mFreqLow,mFreqHigh);
}
}
