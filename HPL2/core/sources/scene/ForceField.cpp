#include "scene/ForceField.h"
#include <algorithm>
#include <cmath>
#include "math/Math.h"
#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"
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

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

void cForceField::Reflect(ReflectContext& context) {
  auto binding = context.Class<cForceField>("cForceField");
  binding.Adapter<[](cForceField* self) { return script::tID(self->mID); }>("tID GetID()");
  // Retail enum values: eEntityType_ForceField = 11, eRenderableType_ForceField = 9.
  binding.Adapter<[](cForceField*) { return 11; }>("eEntityType GetEntityType()");
  binding.Adapter<[](cForceField*) { return 9; }>("eRenderableType GetRenderType()");
  context.Function<[](iEntity3D* e) -> cForceField* { return script::IsNullObject(e) ? nullptr : dynamic_cast<cForceField*>(e); }>(
      "cForceField@ cScene_ToForceField(iEntity3D@ apEntity)");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cForceField::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cForceField::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cForceField* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cForceField::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cForceField::HasParent>("bool HasParent()");
  binding.Method<&cForceField::IsActive>("bool IsActive() const");
  binding.Method<&cForceField::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cForceField::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cForceField* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cForceField::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cForceField* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cForceField::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cForceField* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cForceField::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cForceField* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cForceField::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cForceField::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cForceField::GetScriptableIsSaved>("bool GetScriptableIsSaved()");
  binding.Method<&cForceField::SetScriptableIsSaved>("void SetScriptableIsSaved(bool abX)");
  binding.Method<&cForceField::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cForceField::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cForceField::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cForceField::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cForceField::GetMaterial>("cMaterial@ GetMaterial()");
  binding.Method<&cForceField::CollidesWithBV>("bool CollidesWithBV(cBoundingVolume@ apBV)");
  binding.Method<&cForceField::CollidesWithFrustum>("bool CollidesWithFrustum(cFrustum @apFrustum)");
  binding.Adapter<[](cForceField* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cForceField* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cForceField* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Method<&cForceField::IsStatic>("bool IsStatic()");
  binding.Method<&cForceField::IsVisible>("bool IsVisible()");
  binding.Method<&cForceField::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cForceField::GetVisibleVar>("bool GetVisibleVar()");
  binding.Method<&cForceField::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.Method<&cForceField::GetCoverageAmount>("float GetCoverageAmount() const");
  binding.Method<&cForceField::GetMatrixUpdateCount>("int GetMatrixUpdateCount()");
  binding.Method<&cForceField::GetRenderFrameCount>("int GetRenderFrameCount() const");
  binding.Method<&cForceField::SetRenderFrameCount>("void SetRenderFrameCount(int alCount)");
  binding.Method<&cForceField::FadeTo>("void FadeTo(float afAmount, float afTime)");
  binding.Method<&cForceField::FadeOut>("void FadeOut(float afTime)");
  binding.Method<&cForceField::SetRadius>("void SetRadius(float afX)");
  binding.Method<&cForceField::GetRadius>("float GetRadius()");
  binding.Method<&cForceField::GetFinalRadius>("float GetFinalRadius()");
  binding.Setter<&cForceField::mFalloff>("void SetFalloffStartRadius(float afX)");
  binding.Getter<&cForceField::mFalloff>("float GetFalloffStartRadius()");
  binding.Method<&cForceField::GetFinalFalloffStartRadius>("float GetFinalFalloffStartRadius()");
  binding.Setter<&cForceField::mForce>("void SetForce(float afX)");
  binding.Getter<&cForceField::mForce>("float GetForce()");
  binding.Method<&cForceField::GetFinalForce>("float GetFinalForce()");
  binding.Setter<&cForceField::mFreq>("void SetFreq(float afX)");
  binding.Getter<&cForceField::mFreq>("float GetFreq()");
  binding.Method<&cForceField::GetFinalFreq>("float GetFinalFreq()");
  binding.Setter<&cForceField::mAutoRemove>("void SetAutoRemove(bool abX)");
  binding.Getter<&cForceField::mAutoRemove>("bool GetAutoRemove()");
  binding.Method<&cForceField::GetT>("float GetT()");
  binding.Method<&cForceField::SetPulsateActive>("void SetPulsateActive(bool abX)");
  binding.Method<&cForceField::GetPulsateActive>("bool GetPulsateActive()");
  binding.Setter<&cForceField::mRadiusMin>("void SetPulsateRadiusMulMin(const cVector2f&in avVec)");
  binding.Method<&cForceField::SetPulsateRadiusMulMax>("void SetPulsateRadiusMulMax(const cVector2f&in avVec)");
  binding.Setter<&cForceField::mForceMin>("void SetPulsateForceMulMin(const cVector2f&in avVec)");
  binding.Setter<&cForceField::mForceMax>("void SetPulsateForceMulMax(const cVector2f&in avVec)");
  binding.Setter<&cForceField::mDecSpeed>("void SetPulsateDecSpeed(const cVector2f&in avVec)");
  binding.Setter<&cForceField::mIncSpeed>("void SetPulsateIncSpeed(const cVector2f&in avVec)");
  binding.Getter<&cForceField::mRadiusMin>("const cVector2f& GetPulsateRadiusMulMin()");
  binding.Method<&cForceField::GetPulsateRadiusMulMax>("const cVector2f& GetPulsateRadiusMulMax()");
  binding.Getter<&cForceField::mForceMin>("const cVector2f& GetPulsateForceMulMin()");
  binding.Getter<&cForceField::mForceMax>("const cVector2f& GetPulsateForceMulMax()");
  binding.Getter<&cForceField::mDecSpeed>("const cVector2f& GetPulsateDecSpeed()");
  binding.Getter<&cForceField::mIncSpeed>("const cVector2f& GetPulsateIncSpeed()");
}

void cForceFieldIterator::Reflect(ReflectContext& context) {
  auto binding = context.Class<cForceFieldIterator>("cForceFieldIterator", asOBJ_REF);
  binding.Behaviour(asBEHAVE_ADDREF, "void f()", &script::GenObj<+[](cForceFieldIterator* it) { it->AddRef(); }>);
  binding.Behaviour(asBEHAVE_RELEASE, "void f()", &script::GenObj<+[](cForceFieldIterator* it) { it->Release(); }>);
  binding.Method<&cForceFieldIterator::HasNext>("bool HasNext()");
  binding.Method<&cForceFieldIterator::Next>("cForceField@ Next()");
  binding.Method<&cForceFieldIterator::PeekNext>("cForceField@ PeekNext()");
}

} // namespace hpl
