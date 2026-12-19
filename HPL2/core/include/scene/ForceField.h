#ifndef HPL_FORCE_FIELD_H
#define HPL_FORCE_FIELD_H
#include "graphics/Renderable.h"
#include <cstdint>
#include <vector>
namespace hpl {
  class ReflectContext;

class cForceField : public iRenderable {
public:
  static void Reflect(hpl::ReflectContext& context);
 explicit cForceField(const tString& name);
 tString GetEntityType() override { return "cForceField"; }
 uint64_t GetID() const { return mID; }
 void SetID(uint64_t id) { mID=id; }
 void UpdateLogic(float dt) override;
 void FadeTo(float amount,float time);
 void FadeOut(float time) { FadeTo(0,time); }
 void FadeIn(float time) { mAmount=0; FadeTo(1,time); }
 bool IsDead() const { return mAmount<=0; }
 void SetRadius(float x);
 float GetRadius() const { return mRadius; }
 float GetFinalRadius() const { return mRadius*mPulsateRadius; }
 void SetFalloffStartRadius(float x) { mFalloff=x; }
 float GetFalloffStartRadius() const { return mFalloff; }
 float GetFinalFalloffStartRadius() const { return mFalloff*mPulsateRadius; }
 void SetForce(float x) { mForce=x; }
 float GetForce() const { return mForce; }
 float GetFinalForce() const { return mForce*mAmount*mPulsateForce; }
 void SetFreq(float x) { mFreq=x; }
 float GetFreq() const { return mFreq; }
 float GetFinalFreq() const { return mFreq*mAmount*mPulsateFreq; }
 void SetAutoRemove(bool x) { mAutoRemove=x; }
 bool GetAutoRemove() const { return mAutoRemove; }
 float GetT() const { return mTime; }

 bool GetScriptableIsSaved() { return IsSaved(); }
 void SetScriptableIsSaved(bool value) { SetIsSaved(value); }
void SetPulsateActive(bool x) { mPulsateActive=x; mPulsateFirst=true; }
 bool GetPulsateActive() const { return mPulsateActive; }
 void SetPulsateRadiusMulMin(const cVector2f& x) { mRadiusMin=x; }
 void SetPulsateRadiusMulMax(const cVector2f& x) { mRadiusMax=x; SetRadius(mRadius); }
 void SetPulsateForceMulMin(const cVector2f& x) { mForceMin=x; }
 void SetPulsateForceMulMax(const cVector2f& x) { mForceMax=x; }
 void SetPulsateDecSpeed(const cVector2f& x) { mDecSpeed=x; }
 void SetPulsateIncSpeed(const cVector2f& x) { mIncSpeed=x; }
 const cVector2f& GetPulsateRadiusMulMin() const { return mRadiusMin; }
 const cVector2f& GetPulsateRadiusMulMax() const { return mRadiusMax; }
 const cVector2f& GetPulsateForceMulMin() const { return mForceMin; }
 const cVector2f& GetPulsateForceMulMax() const { return mForceMax; }
 const cVector2f& GetPulsateDecSpeed() const { return mDecSpeed; }
 const cVector2f& GetPulsateIncSpeed() const { return mIncSpeed; }
 void UpdatePulsate(float dt);
 bool IsVisible() override { return GetVisibleVar() && IsActive() && mForce*mAmount*mPulsateForce>0 && mRadius>0; }
 cMaterial* GetMaterial() override { return nullptr; }
 cVertexBuffer* GetVertexBuffer() override { return nullptr; }
 cMatrixf* GetModelMatrix(cFrustum*) override { return &GetWorldMatrix(); }
 int GetMatrixUpdateCount() override { return GetTransformUpdateCount(); }
 eRenderableType GetRenderType() override { return eRenderableType_ForceField; }
private:
 uint64_t mID=0;
 float mRadius=0,mFalloff=0,mForce=0,mFreq=0,mAmount=1,mTarget=1,mSpeed=1,mTime=0;
 float mPulsateRadius=1,mPulsateForce=1,mPulsateFreq=1;
 bool mAutoRemove=false;
 bool mPulsateActive=false,mPulsateFirst=true;
 cVector2f mRadiusMin=cVector2f(1),mRadiusMax=cVector2f(1),mForceMin=cVector2f(1),mForceMax=cVector2f(1);
 cVector2f mFreqMin=cVector2f(1),mFreqMax=cVector2f(1),mIncSpeed=cVector2f(1),mDecSpeed=cVector2f(1);
 float mPulseT=0,mPulseSpeed=1,mRadiusLow=1,mRadiusHigh=1,mForceLow=1,mForceHigh=1,mFreqLow=1,mFreqHigh=1;
};
class cForceFieldIterator {
public:
  static void Reflect(hpl::ReflectContext& context);
 explicit cForceFieldIterator(const std::vector<cForceField*>& fields):mFields(fields.begin(),fields.end()) {}
 void AddRef() { ++mRefs; }
 void Release() { if(--mRefs==0) hplDelete(this); }
 bool HasNext() const { return mIndex<mFields.size(); }
 cForceField* Next() { return HasNext()?mFields[mIndex++]:nullptr; }
 cForceField* PeekNext() { return HasNext()?mFields[mIndex]:nullptr; }
private:
 std::vector<cForceField*> mFields;
 size_t mIndex=0;
 int mRefs=1;
};
}
#endif
