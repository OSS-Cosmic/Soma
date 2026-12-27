#pragma once

#include "graphics/Material.h"
#include "scene/ParticleEmitter.h"
#include "scene/ParticleSystem.h"

namespace tinyxml2 {
class XMLElement;
}

namespace hpl {
class IReflection;
class cLightSpot;

// A camera-following field is one emitter, with independently moving copies
// of a deterministic distribution. Viewports share motion but wrap separately.
class cEnvironmentParticles final : public iParticleEmitter {
public:
  static void Reflect(IReflection &context);
  cEnvironmentParticles(const tinyxml2::XMLElement *xml, int count,
                        int iterations,
                        SharedResourceHandle<cMaterial> material,
                        cGraphics *graphics, cResources *resources);
  void UpdateMotion(float dt) override;
  void SetColor(const cColor &color) { mSystem.SetColor(color); }
  cColor GetColor() { return mSystem.GetColor(); }
  void SetBrightness(float value) { mSystem.SetBrightness(value); }
  float GetBrightness() { return mSystem.GetBrightness(); }
  void SetGravityVelocity(const cVector3f &value) { mGravity = value; }
  cVector3f GetGravityVelocity() { return mGravity; }
  void SetWindVelocity(const cVector3f &value) { mWind = value; }
  cVector3f GetWindVelocity() { return mWind; }
  void SetRotateVelocity(const cVector3f &value) { mRotation = value; }
  cVector3f GetRotateVelocity() { return mRotation; }
  void SetBoxDistance(float value) { mDistance = value; }
  void SetFadeInStart(float value) { mFadeInStart = value; }
  void SetFadeInEnd(float value) { mFadeInEnd = value; }
  void SetFadeOutStart(float value) { mFadeOutStart = value; }
  void SetFadeOutEnd(float value) { mFadeOutEnd = value; }
  float GetBoxDistance() const { return mDistance; }
  float GetFadeInStart() const { return mFadeInStart; }
  float GetFadeInEnd() const { return mFadeInEnd; }
  float GetFadeOutStart() const { return mFadeOutStart; }
  float GetFadeOutEnd() const { return mFadeOutEnd; }
  void SetSpotLight(cLightSpot *light, float mul);
  // The particle pass then scales each particle's alpha by the light there.
  bool IsAffectedByLight() const { return mAffectedByLight; }

  // Boxes of entities the field is kept inside of (any of them) or, when
  // subtractive, outside of. An inactive or missing entity does not count.
  struct ClipArea {
    tString msName;
    bool mbBody = false; // a physics body, else a mesh entity
    bool mbSubtractive = false;
  };
  void AddClipArea(iEntity3D *entity, bool subtractive);
  void RemoveClipArea(iEntity3D *entity);
  const std::vector<ClipArea> &GetClipAreas() const { return mClipAreas; }
  void SetClipAreas(const std::vector<ClipArea> &areas) { mClipAreas = areas; }
  void SetIterationNum(float value);
  float GetIterationNum() { return mIterations; }
  int GetIterationNumInt() { return int(std::ceil(mIterations)); }

private:
  void PrepareViewport(cFrustum *frustum) override;
  void SetParticleDefaults(cParticle *) override {}
  struct Layer {
    cVector3f offset, angles, windRotation;
    float gravityScale, windScale, rotateScale;
  };
  cParticleSystem mSystem;
  SharedResourceHandle<cMaterial> mMaterial;
  tMaterialVec mMaterials;
  std::vector<Layer> mLayers;
  std::vector<ClipArea> mClipAreas;
  std::vector<cVector3f> mSeeds;
  cVector3f mGravity, mWind, mRotation;
  bool mAffectedByLight;
  uint64_t mSpotCookie = 0;
  float mSpotMul = 0;
  float mSize, mDistance, mIterations;
  float mFadeInStart, mFadeInEnd, mFadeOutStart, mFadeOutEnd;
};
} // namespace hpl
