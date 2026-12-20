#ifndef HPL_FORCE_FIELD_H
#define HPL_FORCE_FIELD_H
#include "graphics/Renderable.h"
#include <cstdint>
#include <vector>
namespace hpl {
class ReflectContext;

class cForceField : public iRenderable {
public:
  static void Reflect(hpl::ReflectContext &context);
  explicit cForceField(const tString &name);
  tString GetEntityType() override { return "cForceField"; }
  void UpdateLogic(float dt) override;
  void FadeTo(float amount, float time);
  void FadeOut(float time) { FadeTo(0, time); }
  void FadeIn(float time) {
    mAmount = 0;
    FadeTo(1, time);
  }
  bool IsDead() const { return mAmount <= 0; }
  void SetRadius(float x);
  float GetRadius() const { return mRadius; }
  float GetFinalRadius() const { return mRadius * mPulsateRadius; }
  float GetFinalFalloffStartRadius() const { return mFalloff * mPulsateRadius; }
  float GetFinalForce() const { return mForce * mAmount * mPulsateForce; }
  float GetFinalFreq() const { return mFreq * mAmount * mPulsateFreq; }
  float GetT() const { return mTime; }

  bool GetScriptableIsSaved() { return IsSaved(); }
  void SetScriptableIsSaved(bool value) { SetIsSaved(value); }
  void SetPulsateActive(bool x) {
    mPulsateActive = x;
    mPulsateFirst = true;
  }
  bool GetPulsateActive() const { return mPulsateActive; }
  void SetPulsateRadiusMulMax(const cVector2f &x) {
    mRadiusMax = x;
    SetRadius(mRadius);
  }
  const cVector2f &GetPulsateRadiusMulMax() const { return mRadiusMax; }
  void UpdatePulsate(float dt);
  bool IsVisible() override {
    return GetVisibleVar() && IsActive() &&
           mForce * mAmount * mPulsateForce > 0 && mRadius > 0;
  }
  cMaterial *GetMaterial() override { return nullptr; }
  cVertexBuffer *GetVertexBuffer() override { return nullptr; }
  cMatrixf *GetModelMatrix(cFrustum *) override { return &GetWorldMatrix(); }
  int GetMatrixUpdateCount() override { return GetTransformUpdateCount(); }
  eRenderableType GetRenderType() override {
    return eRenderableType_ForceField;
  }

  // Plain configuration: no side effects on write.
  uint64_t mID = 0;
  float mFalloff = 0, mForce = 0, mFreq = 0;
  bool mAutoRemove = false;
  cVector2f mRadiusMin = cVector2f(1), mForceMin = cVector2f(1),
            mForceMax = cVector2f(1), mFreqMin = cVector2f(1),
            mFreqMax = cVector2f(1), mIncSpeed = cVector2f(1),
            mDecSpeed = cVector2f(1);

private:
  float mRadius = 0, mAmount = 1, mTarget = 1, mSpeed = 1, mTime = 0;
  float mPulsateRadius = 1, mPulsateForce = 1, mPulsateFreq = 1;
  bool mPulsateActive = false, mPulsateFirst = true;
  cVector2f mRadiusMax = cVector2f(1);
  float mPulseT = 0, mPulseSpeed = 1, mRadiusLow = 1, mRadiusHigh = 1,
        mForceLow = 1, mForceHigh = 1, mFreqLow = 1, mFreqHigh = 1;
};
class cForceFieldIterator {
public:
  static void Reflect(hpl::ReflectContext &context);
  explicit cForceFieldIterator(const std::vector<cForceField *> &fields)
      : mFields(fields.begin(), fields.end()) {}
  void AddRef() { ++mRefs; }
  void Release() {
    if (--mRefs == 0)
      hplDelete(this);
  }
  bool HasNext() const { return mIndex < mFields.size(); }
  cForceField *Next() { return HasNext() ? mFields[mIndex++] : nullptr; }
  cForceField *PeekNext() { return HasNext() ? mFields[mIndex] : nullptr; }

private:
  std::vector<cForceField *> mFields;
  size_t mIndex = 0;
  int mRefs = 1;
};
} // namespace hpl
#endif
