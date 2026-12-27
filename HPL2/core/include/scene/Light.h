/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see
 <https://www.gnu.org/licenses/>.
 */

#ifndef HPL_LIGHT_H
#define HPL_LIGHT_H

#include "graphics/GraphicsTypes.h"
#include "graphics/Renderable.h"
#include "resources/ResourceBase.h"
#include "scene/Entity3D.h"
#include "scene/LightParameters.h"

namespace tinyxml2 {
class XMLElement;
}

namespace hpl {
class IReflection;

//------------------------------------------

class cRenderSettings;
class cCamera;
class cFrustum;
class iGpuProgram;
class Image;
class cTextureManager;
class cResources;
class cFileSearcher;
class cBillboard;
class cSectorVisibilityContainer;
class cWorld;

//------------------------------------------

enum eLightType {
  eLightType_Point,
  eLightType_Spot,
  eLightType_Area,
  eLightType_Box,
  eLightType_Directional,
  eLightType_LastEnum
};


//------------------------------------------

// eLightGoboType (HPL3 map "GoboType") lives in scene/LightParameters.h so
// the map loader and the editor share one parser (ParseLightGoboType).

class cLightBillboardConnection {
public:
  cBillboard *mpBillboard;
  cColor mBaseColor;
  float mfBaseBrightness = 1.0f;
};

//------------------------------------------

class iLight : public iRenderable {
public:
  static void Reflect(hpl::IReflection &context);
  iLight(tString asName, cResources *apResources);
  virtual ~iLight();

  void UpdateLogic(float afTimeStep);

  eLightType GetLightType() { return mLightType; }

  // Stable per-type GPU light slot, assigned by the owning cWorld's
  // light-slot pool at creation and kept for the light's lifetime (returned
  // on destroy). Makes the light's packed GPU id (packLightId(type, slot))
  // identical every frame — the stable identity ReSTIR DI reservoirs persist
  // across temporal/spatial reuse. UINT32_MAX until assigned (and for light
  // types not uploaded to the GPU, e.g. box lights).
  uint32_t GetGpuLightSlot() const { return mGpuLightSlot; }
  void SetGpuLightSlot(uint32_t aSlot) { mGpuLightSlot = aSlot; }

  // Image* binding API.
  void SetFalloffMap(Image *apImage);
  Image *GetFalloffImage() const;

  void SetGoboTexture(Image *apImage);
  Image *GetGoboImage() const;
  // A static fixture filter, independent of the authored (possibly animated) gobo.
  void SetEmissionProfile(const tString &file);
  Image *GetEmissionProfile() const { return mEmissionProfile.Get(); }
  // Glass emission bake of the fixture this light stands for: what leaves each
  // point of its glass (glow) and in which directions (lobe), in the owning
  // mesh's UVs. Both or neither. See scripts/fixture_profiles.md.
  void SetGlassEmission(const tString &asGlow, const tString &asLobe);
  void SetFaceStrengthMap(const tString &file);
  Image *GetFaceStrengthMap() const { return mFaceStrengthMap.Get(); }
  void SetEmissivePatch(int id) { mlEmissivePatch = id; }
  int GetEmissivePatch() const { return mlEmissivePatch; }
  Image *GetGlassGlow() const { return mGlassGlow.Get(); }
  Image *GetGlassLobe() const { return mGlassLobe.Get(); }
  // A box in the light's own space whose geometry does not block this light's
  // shadow rays: the fixture a baked emission profile already accounts for.
  // A zero size means none.
  void SetShadowExcludeBox(const cVector3f &avCenter, const cVector3f &avSize) {
    mvShadowExcludeCenter = avCenter;
    mvShadowExcludeSize = avSize;
  }
  // Where the bulb of a glass emission bake sits, in the light's space: half
  // of this light's fixture rays are aimed there, the rest at its own box.
  // A zero size means none.
  void SetGlassBulbBox(const cVector3f &avCenter, const cVector3f &avSize) {
    mvGlassBulbCenter = avCenter;
    mvGlassBulbSize = avSize;
  }
  // The sub mesh of the owning mesh whose glass the maps are of, as the .ent
  // names it (a BakedLight). The entity loader resolves it to a slot.
  void SetBakedSubMesh(const tString &asName, int alIndex) {
    msBakedSubMesh = asName;
    mlBakedSubMeshIndex = alIndex;
    mbBaked = true;
  }
  bool IsBaked() const { return mbBaked; }
  const tString &GetBakedSubMeshName() const { return msBakedSubMesh; }
  int GetBakedSubMeshIndex() const { return mlBakedSubMeshIndex; }
  // cSubMeshEntity::GetEmitterSlot of that sub mesh; 0 = any of the mesh.
  void SetBakedSubMeshSlot(uint32_t alX) { mlBakedSubMeshSlot = alX; }
  uint32_t GetBakedSubMeshSlot() const { return mlBakedSubMeshSlot; }
  const cVector3f &GetGlassBulbCenter() const { return mvGlassBulbCenter; }
  const cVector3f &GetGlassBulbSize() const { return mvGlassBulbSize; }
  const cVector3f &GetShadowExcludeCenter() const { return mvShadowExcludeCenter; }
  const cVector3f &GetShadowExcludeSize() const { return mvShadowExcludeSize; }

  ///////////////////////////////
  // iEntity implementation
  tString GetEntityType() { return "iLight"; }

  virtual bool IsVisible();
  void OnChangeVisible();

  ///////////////////////////////
  // Renderable implementation:
  cMaterial *GetMaterial() { return NULL; }
  cVertexBuffer *GetVertexBuffer() { return NULL; }

  eRenderableType GetRenderType() { return eRenderableType_Light; }

  cBoundingVolume *GetBoundingVolume();

  int GetMatrixUpdateCount() { return GetTransformUpdateCount(); }

  cMatrixf *GetModelMatrix(cFrustum *apFrustum);

  void LoadXMLProperties(const tString asFile);

  void AttachBillboard(cBillboard *apBillboard, const cColor &aBaseColor,
                       float afBaseBrightness = 1.0f);
  void RemoveBillboard(cBillboard *apBillboard);
  // Re-sync one connected billboard's colour (base × this light's diffuse)
  // and visibility — used by the editor when the connection's colour
  // updates so the billboard tracks the light instead of desyncing.
  void UpdateBillboard(cBillboard *apBillboard, const cColor &aBaseColor);

  // SOMA ConnectLight: the light's colour and brightness scale the particles'
  // own from here on, and they share its visibility.
  void AttachParticleSystem(cParticleSystem *apParticleSystem);
  void RemoveParticleSystem(cParticleSystem *apParticleSystem);
  std::vector<cLightBillboardConnection> *GetBillboardVec() {
    return &mvBillboards;
  }

  //////////////////////////
  // Fading
  //  Fades the intensity; GetDestIntensity returns its destination.
  void FadeTo(const cColor &aCol, float afIntensity, float afTime);
  void StopFading();
  bool IsFading();
  // 0 at the start of the current FadeTo, 1 when done (or no fade yet).
  float GetFadeProgress() {
    return mfFadeDuration > 0 ? 1.0f - mfFadeTime / mfFadeDuration : 1.0f;
  }
  // Finishes an in-flight fade at its destination.
  void SnapFadeToDestination();
  // A running fade, to be taken up again later (saves).
  struct cFadeState {
    float mfTime = 0, mfDuration = 0, mfIntensity = 0, mfDestIntensity = 0;
    cColor mColor, mDestColor;
    template <class A> void SerializeState(A &ar) {
      ar.Var("Time", mfTime);
      ar.Var("Duration", mfDuration);
      ar.Var("Intensity", mfIntensity);
      ar.Var("DestIntensity", mfDestIntensity);
      ar.Var("Color", mColor);
      ar.Var("DestColor", mDestColor);
    }
  };
  cFadeState GetFadeState() {
    return {mfFadeTime, mfFadeDuration, mfIntensity, mfDestIntensity, GetDiffuseColor(), mDestCol};
  }
  void SetFadeState(const cFadeState &aState) {
    SetDiffuseColor(aState.mColor);
    SetIntensity(aState.mfIntensity);
    FadeTo(aState.mDestColor, aState.mfDestIntensity, aState.mfTime);
    mfFadeDuration = aState.mfDuration;
  }
  cColor GetDestColor() { return mDestCol; }
  float GetDestIntensity() { return mfDestIntensity; }

  //////////////////////////
  // FLickering
  void SetFlickerActive(bool abX);
  bool GetFlickerActive() { return mbFlickering; }
  // Whether the flicker is currently in its on phase.
  bool GetFlickerOn() { return mbFlickerOn; }

  void SetFlicker(const cColor &aOffCol, float afOffIntensity,
                  float afOnMinLength, float afOnMaxLength,
                  const tString &asOnSound, const tString &asOnPS,
                  float afOffMinLength, float afOffMaxLength,
                  const tString &asOffSound, const tString &asOffPS,
                  bool abFade, float afOnFadeMinLength, float afOnFadeMaxLength,
                  float afOffFadeMinLength, float afOffFadeMaxLength);

  tString GetFlickerOffSound() { return msFlickerOffSound; }
  tString GetFlickerOnSound() { return msFlickerOnSound; }
  tString GetFlickerOffPS() { return msFlickerOffPS; }
  tString GetFlickerOnPS() { return msFlickerOnPS; }
  float GetFlickerOnMinLength() { return mfFlickerOnMinLength; }
  float GetFlickerOffMinLength() { return mfFlickerOffMinLength; }
  float GetFlickerOnMaxLength() { return mfFlickerOnMaxLength; }
  float GetFlickerOffMaxLength() { return mfFlickerOffMaxLength; }
  cColor GetFlickerOffColor() { return mFlickerOffColor; }
  bool GetFlickerFade() { return mbFlickerFade; }
  float GetFlickerOnFadeMinLength() { return mfFlickerOnFadeMinLength; }
  float GetFlickerOnFadeMaxLength() { return mfFlickerOnFadeMaxLength; }
  float GetFlickerOffFadeMinLength() { return mfFlickerOffFadeMinLength; }
  float GetFlickerOffFadeMaxLength() { return mfFlickerOffFadeMaxLength; }

  // The colour and intensity a flicker returns to, and the intensity it drops to.
  const cColor &GetFlickerOnColor() const { return mFlickerOnColor; }
  float GetFlickerOnValue() const { return mfFlickerOnValue; }
  float GetFlickerOffValue() const { return mfFlickerOffValue; }

  // Light for bounce (radiance-cascade indirect) shading: the recent
  // peak of the light, so flicker -- iLight flicker held at its ON
  // endpoint, and on/off toggles from props or scripts -- does not reach
  // the indirect light. Brightening is followed at once; dimming only
  // after kBounceHoldTime, then with time constant kBounceDecayTime.
  // Returns false when the held light is dark or the light inactive.
  bool GetSteadyLight(cColor &aColor, float &afIntensity, float &afReach);

  //////////////////////////
  // Properties
  const cColor &GetDiffuseColor() const { return mDiffuseColor; }

  // AMFP light tuning. Brightness scales the rgb light colour; defaults to 1
  // and is only loaded by the AMFP build.
  float GetBrightness() { return mfBrightness; }
  void SetBrightness(float afBrightness);

  // Point/spot lights render with the retail SOMA (HPL3) model
  // (deferred_light_frag): radiance C * Brightness * pow(1 - d/R, 2 *
  // FalloffPow), zero at R. A light whose reach follows its intensity (promoted
  // from the retail Radius) carries intensity = R * RetailBrightness, so its
  // reach is intensity / RetailBrightness and radius fades move R.
  float GetFalloffPow() const { return mfFalloffPow; }
  void SetFalloffPow(float afX) { mfFalloffPow = afX > 0.0f ? afX : 0.0f; }
  float GetRetailBrightness() const { return mfRetailBrightness; }

  void SetGoboType(eLightGoboType aType) { mGoboType = aType; }
  eLightGoboType GetGoboType() const { return mGoboType; }

  // HPL3 "GoboAnimStartTime": seconds an animated gobo runs ahead of others
  // using the same texture. Only spot lights draw it.
  void SetGoboAnimStartTime(float afX) { mfGoboAnimStartTime = afX; }
  float GetGoboAnimStartTime() const { return mfGoboAnimStartTime; }

  // Retail SOMA light mask (LightMaskBox + ConnectedLightMaskID): a world
  // axis-aligned box; the light reaches only shading points inside it.
  void SetMask(const cVector3f &avCenter, const cVector3f &avSize) {
    mvMaskCenter = avCenter;
    mvMaskSize = avSize;
    mbHasMask = true;
  }
  void ClearMask() { mbHasMask = false; }
  bool HasMask() const { return mbHasMask; }
  const cVector3f &GetMaskCenter() const { return mvMaskCenter; }
  const cVector3f &GetMaskSize() const { return mvMaskSize; }
  void SetRetailBrightness(float afX);
  // A light with the retail attributes: intensity = radius * Brightness, and the
  // reach is the radius and moves with the intensity.
  void SetRetailPhotometry(float afRadius, float afBrightness);
  // Diffuse colour with brightness applied to rgb.
  cColor GetColor() const;
  void SetDiffuseColor(cColor aColor);

  const cColor &GetDefaultDiffuseColor() const {
    return mDefaultDiffuseColor;
  }
  void SetDefaultDiffuseColor(const cColor &aColor) {
    mDefaultDiffuseColor = aColor;
  }

  const cColor &GetSpecularColor() { return mSpecularColor; }
  void SetSpecularColor(cColor aColor) { mSpecularColor = aColor; }

  // Kept for scripts, map files and saves. The renderer ignores it: every light
  // casts shadows.
  bool GetCastShadows() const { return mbCastShadows; }
  void SetCastShadows(bool afX) { mbCastShadows = afX; }

  tObjectVariabilityFlag GetShadowCastersAffected() {
    return mlShadowCastersAffected;
  }
  void SetShadowCastersAffected(tObjectVariabilityFlag alX) {
    mlShadowCastersAffected = alX;
  }

  inline float GetShadowMapBlurAmount() const { return mfShadowMapBlurAmount; }
  inline void SetShadowMapBlurAmount(float afX) { mfShadowMapBlurAmount = afX; }

  inline bool GetOcclusionCullShadowCasters() const {
    return mbOcclusionCullShadowCasters;
  }
  inline void SetOcclusionCullShadowCasters(bool abX) {
    mbOcclusionCullShadowCasters = abX;
  }

  // Fades and flicker animate this too.
  void SetIntensity(float afX);
  float GetIntensity() const { return mfIntensity; }

  // Reach: where attenuation ends.
  void SetRadius(float afX);
  // Retail (HPL3) lights made by script carry intensity = radius * Brightness;
  // with this set, SetRadius drives the intensity too.
  void SetIntensityFollowsRadius(bool abX) { mbIntensityFollowsRadius = abX; }
  float GetRadius() const { return mfReach; }

  bool GetReachFollowsIntensity() const { return mbReachFollowsIntensity; }

  void SetSourceRadius(float afX) { mfSourceRadius = afX; }
  float GetSourceRadius() const { return mfSourceRadius; }

  // Emitter owner: the id of the mesh this light is the bulb of
  // (cMeshEntity::GetEmitterOwnerId), 0 = none. Uploaded with the light so a
  // path-tracer bounce ray that hits the owning mesh continues to the emitter.
  void SetEmitterOwnerId(uint32_t alX) { mlEmitterOwnerId = alX; }
  uint32_t GetEmitterOwnerId() const { return mlEmitterOwnerId; }

  void UpdateLight(float afTimeStep);
  // Target of the bounce hold: flicker at its ON endpoint, else current.
  bool GetBounceTarget(cColor &aColor, float &afIntensity, float &afReach);
  void UpdateBounceHold(float afTimeStep);

  void SetWorld(cWorld *apWorld);

protected:
  void OnFlickerOff();
  void OnFlickerOn();
  void OnSetDiffuse();

  // The fade's destination applied outright; SnapFadeToDestination and the
  // end of UpdateLight's fade both land here.
  void ApplyFadeDestination();

  float ReachAtIntensity(float afIntensity) const;
  // Bounds and render-container bookkeeping after an intensity, reach or
  // colour change.
  virtual void OnLightChanged();
  virtual void ExtraXMLProperties(tinyxml2::XMLElement *apMainElem) {}
  virtual void UpdateBoundingVolume() = 0;

  eLightType mLightType;
  uint32_t mGpuLightSlot =
      UINT32_MAX; // stable per-type GPU slot (cWorld light-slot pool)

  cTextureManager *mpTextureManager;
  cFileSearcher *mpFileSearcher;
  cWorld *mpWorld;

  // Image* texture storage.
  SharedResourceHandle<Image> m_falloffMap;
  SharedResourceHandle<Image> m_goboImage;
  SharedResourceHandle<Image> mEmissionProfile;
  int mlEmissivePatch = -1;
  SharedResourceHandle<Image> mFaceStrengthMap;
  SharedResourceHandle<Image> mGlassGlow;
  SharedResourceHandle<Image> mGlassLobe;
  cVector3f mvShadowExcludeCenter = cVector3f(0);
  cVector3f mvShadowExcludeSize = cVector3f(0);
  cVector3f mvGlassBulbCenter = cVector3f(0);
  cVector3f mvGlassBulbSize = cVector3f(0);
  tString msBakedSubMesh;
  int mlBakedSubMeshIndex = -1;
  uint32_t mlBakedSubMeshSlot = 0;
  bool mbBaked = false;

  float mfShadowMapBlurAmount;
  bool mbOcclusionCullShadowCasters;

  void UpdateConnectedParticles();
  std::vector<cLightBillboardConnection> mvBillboards;
  std::vector<cParticleSystem *> mvConnectedParticles;

  cColor mSpecularColor;

  cColor mDiffuseColor = cColor(0);
  // What scripts read as the light's original colour.
  cColor mDefaultDiffuseColor = cColor(0);
  float mfIntensity = 0.0f;
  // Where attenuation ends.
  float mfReach = 0.0f;
  float mfSourceRadius = 0.0f;
  // Retail lights: the reach is intensity / Brightness (the radius).
  bool mbReachFollowsIntensity = false;
  bool mbCastShadows = false;

  // Bounce hold (GetSteadyLight).
  cColor mBounceColor;
  float mfBounceIntensity = 0.0f;
  float mfBounceReach = 0.0f;
  float mfBounceHoldTimer = 0.0f;
  bool mbBounceValid = false;
  tObjectVariabilityFlag mlShadowCastersAffected;

  ///////////////////////////
  // Fading.
  cColor mColAdd;
  float mfIntensityAdd;
  cColor mDestCol;
  float mfDestIntensity;
  float mfFadeTime;
  float mfFadeDuration;

  float mfBrightness;
  float mfFalloffPow = 1.0f;
  float mfRetailBrightness = 1.0f;
  uint32_t mlEmitterOwnerId = 0;
  bool mbIntensityFollowsRadius = false;
  eLightGoboType mGoboType = eLightGoboType_Diffuse;
  float mfGoboAnimStartTime = 0.0f;
  bool mbHasMask = false;
  cVector3f mvMaskCenter = cVector3f(0.0f);
  cVector3f mvMaskSize = cVector3f(0.0f);

  ///////////////////////////
  // Flicker
  bool mbFlickering;
  tString msFlickerOffSound;
  tString msFlickerOnSound;
  tString msFlickerOffPS;
  tString msFlickerOnPS;
  float mfFlickerOnMinLength;
  float mfFlickerOffMinLength;
  float mfFlickerOnMaxLength;
  float mfFlickerOffMaxLength;
  cColor mFlickerOffColor;
  float mfFlickerOffValue = 0.0f;
  cColor mFlickerOnColor = cColor(0);
  float mfFlickerOnValue = 0.0f;
  bool mbFlickerFade;
  float mfFlickerOnFadeMinLength;
  float mfFlickerOnFadeMaxLength;
  float mfFlickerOffFadeMinLength;
  float mfFlickerOffFadeMaxLength;

  bool mbFlickerOn;
  float mfFlickerTime;
  float mfFlickerStateLength;
};

typedef std::vector<iLight *> tLightList;
typedef tLightList::iterator tLightListIt;
}; // namespace hpl
#endif // HPL_LIGHT_H
