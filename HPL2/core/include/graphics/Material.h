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

#ifndef HPL_MATERIAL_H
#define HPL_MATERIAL_H

#include "engine/EngineTypes.h"
#include "graphics/GraphicsTypes.h"
#include "math/MathTypes.h"
#include "resources/ResourceBase.h"
#include "system/SystemTypes.h"

#include <cstdint>
#include <memory>
#include <span>
#include <variant>
#include <vector>

namespace hpl {
class IReflection;

//---------------------------------------------------

class cGraphics;
class cResources;
class Image;
class cMaterial;
class cResourceVarsObject;

//---------------------------------------------------
// Per-material-type data blob. Each alternative owns its own texture set
// (different per type) plus its scalar params; cMaterial stores exactly one of
// these in the MaterialData variant below. LoadVariablesFromVarsObject fills
// the blob directly from XML (no separate compile pass). The renderer packs
// each into its per-type GPU material table.
//
// Pipeline-side settings (blend/alpha/depth, sampler, refraction/reflection
// routing, physics material, UV animation) are NOT material data and live on
// cMaterial — they feed pipeline state, sorting and physics, not the buffer.

// SOMA terrain blend (the terrain composite material built by
// cWorldLoaderHplMap::CreateTerrain). The owning MaterialDiffuseSolid's own
// diffuse / nmap / specular are the base material's, so renderers that do
// not know terrain still draw the base layer; the GPU packs this into
// TerrainMaterial (SceneTypes.slang, MaterialTerrain.slang).
struct MaterialTerrainLayer {
  SharedResourceHandle<Image> m_diffuse; // empty = unused slot
  SharedResourceHandle<Image> m_nmap;
  SharedResourceHandle<Image> m_specular;
  float m_tile = 1.0f;      // TileAmount (uv = world xz * tile)
  float m_fadeStart = 0.0f; // StartFadeValue
  cVector3f m_detailAmount = cVector3f(0.0f); // DetailTextureAmount
};

struct MaterialTerrainData {
  float m_baseTile = 1.0f;
  cVector3f m_baseDetailAmount = cVector3f(0.0f);
  // Slot = blend layer * 4 + channel (R,G,B,A of that layer's blend map).
  std::vector<MaterialTerrainLayer> m_layers;
  SharedResourceHandle<Image> m_blend[2];
  // Blend-map uv = world xz * scale + offset.
  float m_blendUvScale[2] = {1.0f, 1.0f};
  float m_blendUvOffset[2] = {0.0f, 0.0f};
  SharedResourceHandle<Image> m_detail[3];
  float m_detailScale[3] = {1.0f, 1.0f, 1.0f};
  float m_detailFadeStart = 10.0f;
  float m_detailFadeEnd = 20.0f;
  // Cliff texture, projected from the sides onto steep ground (Cliff* attributes).
  SharedResourceHandle<Image> m_cliffDiffuse; // empty = no cliffs
  SharedResourceHandle<Image> m_cliffNmap;
  float m_cliffScale = 1.0f;    // CliffTextureSize (uv = world * scale)
  float m_cliffAngleMul = 1.0f; // CliffTextureFadeAngleMul
};

struct MaterialDiffuseSolid final {
  SharedResourceHandle<Image> m_diffuse;
  SharedResourceHandle<Image> m_nmap;
  SharedResourceHandle<Image> m_specular;
  SharedResourceHandle<Image> m_alpha;
  SharedResourceHandle<Image> m_height;
  SharedResourceHandle<Image> m_illumination;
  SharedResourceHandle<Image> m_dissolveAlpha;
  SharedResourceHandle<Image> m_cubeMap;
  SharedResourceHandle<Image> m_cubeMapAlpha;
  SharedResourceHandle<Image> m_detailDiffuse;
  SharedResourceHandle<Image> m_detailNMap;
  // SOMA projectedUV (triplanar) top / bottom sets; Side reuses the
  // diffuse / nmap / specular handles above.
  SharedResourceHandle<Image> m_diffuseTop;
  SharedResourceHandle<Image> m_diffuseBottom;
  SharedResourceHandle<Image> m_nmapTop;
  SharedResourceHandle<Image> m_nmapBottom;
  SharedResourceHandle<Image> m_specularTop;
  SharedResourceHandle<Image> m_specularBottom;
  SharedResourceHandle<Image> m_translucency;

  float m_heightMapScale = 0.05f;
  float m_heightMapBias = 0.0f;
  float m_frenselBias = 0.2f;
  float m_frenselPow = 8.0f;
  bool m_alphaDissolveFilter = false;

  // SOMA detail layer + emissive scale (SpecificVariables).
  float m_detailUvMulX = 4.0f;
  float m_detailUvMulY = 4.0f;
  float m_detailWeightDiffuse = 1.0f;
  float m_detailWeightSpecular = 1.0f;
  float m_detailWeightNormal = 1.0f;
  float m_detailFadeStart = 5.0f;
  float m_detailFadeEnd = 10.0f;
  float m_illuminationBrightness = 1.0f;

  // SOMA projectedUV. Set by cMaterialManager for Type="projectedUV".
  bool m_projectedUV = false;
  float m_projScaleSide = 1.0f; // meters per texture tile
  float m_projScaleTop = 1.0f;
  float m_projScaleBottom = 1.0f;
  float m_projBlendSmoothness = 0.5f;
  float m_projNormalMapBlendImpact = 0.0f;

  // SOMA terrain composite (null for every ordinary material).
  std::shared_ptr<MaterialTerrainData> m_terrain;
};

struct MaterialTranslucent final {
  SharedResourceHandle<Image> m_diffuse;
  SharedResourceHandle<Image> m_nmap;
  SharedResourceHandle<Image> m_cubeMap;
  SharedResourceHandle<Image> m_cubeMapAlpha;

  bool m_refraction = false; // authored value (round-tripped to XML)
  bool m_refractionEdgeCheck = true;
  bool m_refractionNormals = true;
  bool m_refractionAlphaBlend = false;    // the offset follows the alpha
  bool m_affectedByDepthOfField = true;   // false: drawn after the blur
  bool m_isAffectedByLightLevel = false;
  bool m_selfLitDiffuse = false; // light level dims only the reflection; set by code
  bool m_diffuseIsMask = false;
  bool m_smoothHalo = false;
  bool m_litDiffuse = false;
  float m_litDiffuseScale = 1.0f;
  float m_particleOpacityScale = 1.0f;
  float m_particleBrightnessScale = 1.0f;

  float m_refractionScale = 0.1f;
  float m_frenselBias = 0.2f;
  float m_frenselPow = 8.0f;
  float m_rimLightMul = 0.0f;
  float m_rimLightPow = 8.0f;

  // SOMA (HPL3) translucent extras.
  bool m_softParticle = false;       // SoftParticleActive
  float m_softThickness = 1.0f;      // SoftPartThickness (meters)
  float m_softAlphaThickness = 0.0f; // SoftPartAlphaBasedThickness (meters)
  float m_softDepthBias = 0.0f;      // SoftPartDepthBias (meters)
  bool m_angleFade = false;          // AngleFadeActive
  float m_fogWeight = 1.0f;          // FogWeight
};

struct MaterialWater final {
  SharedResourceHandle<Image> m_diffuse;
  SharedResourceHandle<Image> m_nmap;
  SharedResourceHandle<Image> m_cubeMap;

  bool m_hasReflection = true;

  float m_refractionScale = 0.1f;
  float m_frenselBias = 0.2f;
  float m_frenselPow = 8.0f;
  float m_reflectionFadeStart = 0.0f;
  float m_reflectionFadeEnd = 0.0f;
  float m_waveSpeed = 1.0f;
  float m_waveAmplitude = 1.0f;
  float m_waveFreq = 1.0f;
  // SOMA water_surface: shallow-water fade (transparency =
  // pow(saturate(depthDiff / Mul), Pow); Mul <= 0 disables) and the
  // vertex waves of water_surface_vtx.
  float m_fadeWhenShallowMul = 0.0f;
  float m_fadeWhenShallowPow = 1.0f;
  bool m_hasVertexWaves = false;
  float m_vertexWaveSpeed = 1.0f;
  float m_vertexWaveAmplitude = 0.05f;
  float m_vertexWaveFreq = 3.0f;
};

struct MaterialDecal final {
  SharedResourceHandle<Image> m_diffuse;
  // SOMA deferred_gbuffer_decal: Alpha decals also write the normal and
  // specular G-buffer; DetailDiffuse multiplies the diffuse by detail*2.
  SharedResourceHandle<Image> m_nmap;
  SharedResourceHandle<Image> m_specular;
  SharedResourceHandle<Image> m_detailDiffuse;
  SharedResourceHandle<Image> m_height; // parallax
  float m_heightMapScale = 0.05f;
  float m_detailUvMulX = 4.0f;
  float m_detailUvMulY = 4.0f;
  float m_detailWeight = 1.0f;
  float m_detailFadeStart = 5.0f;
  float m_detailFadeEnd = 10.0f;
  // <Main UVSubDivs>: the diffuse atlas grid. Decals pick a cell
  // (CurrentSubDiv) of this grid; the map's own SubDiv is often stale.
  // 0 = not set (fall back to the decal's SubDiv).
  int m_uvSubDivX = 0;
  int m_uvSubDivY = 0;
};

enum class MaterialID : uint8_t {
  Unknown = 0,
  SolidDiffuse,
  Translucent,
  Water,
  Decal,
  MaterialIDCount
};

// std::monostate is alternative 0: the blank/unknown state for a freshly
// constructed material and the fake-material loader path (neither calls
// LoadVariablesFromVarsObject). Each texture slot is a refcounted
// SharedResourceHandle<Image>, so MaterialData is copyable; cMaterial is
// heap-owned and holds exactly one alternative.
using MaterialData =
    std::variant<std::monostate, MaterialDiffuseSolid, MaterialTranslucent,
                 MaterialWater, MaterialDecal>;

//---------------------------------------------------
// The material types are a fixed set, described by one static table (see
// Material.cpp) indexed by MaterialID. To add a <SpecificVariables> entry,
// add one row to the type's variable list: that row drives the material
// editor's inputs as well as loading and saving.
//---------------------------------------------------

struct MaterialVarDesc {
  const char *name;
  eVariableType type; // Bool, Float or Vec2
  // Used when a .mat omits the variable, and as the editor's initial value.
  // Bools are stored as 0/1; only Vec2 uses the second element.
  float defaultValue[2];
  const char *description;

  void (*load)(cMaterial &aMaterial, cResourceVarsObject &aVars,
               const MaterialVarDesc &aDesc);
  void (*store)(cMaterial &aMaterial, cResourceVarsObject &aVars,
                const MaterialVarDesc &aDesc);

  // The default as written in a .mat file.
  tString DefaultString() const;
};

struct MaterialTypeDesc {
  MaterialID id;
  const char *name; // lower case
  // Slots the loader and editor offer; each must exist in
  // cMaterial::SlotForTexture for this type.
  std::span<const eMaterialTexture> textures;
  std::span<const MaterialVarDesc> vars;
};

// Unknown yields an empty description (no textures, no variables).
const MaterialTypeDesc &GetMaterialTypeDesc(MaterialID aId);

// Case-insensitive. Unknown if there is no such type.
MaterialID FindMaterialType(const tString &asName);

// Every real type, i.e. without Unknown.
std::span<const MaterialTypeDesc> GetMaterialTypes();

//---------------------------------------------------

class cMaterialUvAnimation {
public:
  cMaterialUvAnimation(eMaterialUvAnimation aType, float afSpeed, float afAmp,
                       eMaterialAnimationAxis aAxis)
      : mType(aType), mfSpeed(afSpeed), mfAmp(afAmp), mAxis(aAxis) {}

  eMaterialUvAnimation mType;

  float mfSpeed;
  float mfAmp;

  eMaterialAnimationAxis mAxis;
};

//---------------------------------------------------

class cMaterial : public iResourceBase {
public:
  static void Reflect(hpl::IReflection &context);
  static constexpr bool IsTranslucent(MaterialID id) {
    return id == MaterialID::Water || id == MaterialID::Translucent ||
           id == MaterialID::Decal;
  }

  cMaterial(const tString &asName, const tWString &asFullPath,
            cGraphics *apGraphics, cResources *apResources, MaterialID aType);
  virtual ~cMaterial();

  // Per-type material data blob (textures + scalar params). Built directly by
  // LoadVariablesFromVarsObject; the renderer reads it via
  // std::visit and packs it into the per-type GPU material table. Mutated in
  // place by it and by SetImage.
  inline MaterialData &Data() { return m_data; }
  inline const MaterialData &Data() const { return m_data; }

  // Which alternative the variant holds, mapped to the stable MaterialID enum.
  MaterialID GetMaterialID() const;

  // Bumped whenever the blob changes (end of LoadVariablesFromVarsObject); the
  // renderer's per-material upload cookie folds this in so edits re-upload next
  // frame.
  inline uint32_t Generation() const { return m_generation; }
  inline void IncreaseGeneration() { m_generation++; }

  // Resets the data blob to the new type's, unless the type is unchanged.
  void SetType(MaterialID aType);
  // Name, texture slots and variables of the current type.
  const MaterialTypeDesc &GetTypeDesc() const;
  bool IsTranslucent() const { return IsTranslucent(GetMaterialID()); }

  // Image* binding API. Storage owns the Image (auto-destroyed when the
  // material is destroyed), unless SetAutoDestroyTextures(false) was set.
  void SetImage(eMaterialTexture aType, Image *apImage);
  Image *GetImage(eMaterialTexture aType) const;

  // Storage slot for aType in the variant alternative currently held, or
  // nullptr if this material type has no such slot. Assign a
  // SharedResourceHandle<Image> to bind/own an image directly (this is what
  // SetImage does); callers loading textures use it to skip the SetImage hop.
  SharedResourceHandle<Image> *SlotForTexture(eMaterialTexture aType);

  // Per-material sampler state. Applied uniformly to all texture bindings
  // at draw time by the Forward+ shader's static samplers.
  inline eTextureWrap GetTextureWrap() const { return m_textureWrap; }
  inline eTextureFilter GetTextureFilter() const { return m_textureFilter; }
  inline float GetTextureAnisotropy() const { return m_textureAnisotropy; }
  void setTextureWrap(eTextureWrap aWrap);
  void setTextureFilter(eTextureFilter aFilter);
  void SetTextureAnisotropy(float afX);

  cResourceVarsObject *GetVarsObject();
  void LoadVariablesFromVarsObject(cResourceVarsObject *apVarsObject);

  void SetAutoDestroyTextures(bool abX) { mbAutoDestroyTextures = abX; }

  void SetBlendMode(eMaterialBlendMode aBlendMode);
  void SetDepthTest(bool abDepthTest);

  // Derived from the MaterialData blob (no stored flag): translucent uses its
  // authored m_refraction, water always refracts; water reflects when authored
  // and no cubemap is bound. The global refraction toggle is treated as on.
  bool HasRefraction() const;
  bool HasWorldReflection() const;

  void SetWorldReflectionOcclusionTest(bool abX) {
    mbWorldReflectionOcclusionTest = abX;
  }
  bool GetWorldReflectionOcclusionTest() {
    return mbWorldReflectionOcclusionTest;
  }

  void SetLargeTransperantSurface(bool abX) { mbLargeTransperantSurface = abX; }
  bool GetLargeTransperantSurface() { return mbLargeTransperantSurface; }

  // SolidDiffuse-only var, read from the variant blob; used by the material
  // editor UI and the RT path. False for every other material type.
  bool GetUseAlphaDissolveFilter() const;

  inline eMaterialBlendMode GetBlendMode() const { return mBlendMode; }
  // Derived: SolidDiffuse with a bound alpha texture is Trans, else Solid.
  eMaterialAlphaMode GetAlphaMode() const;
  inline bool GetDepthTest() const { return mbDepthTest; }

  // <Main UVSubDivs> for any material type: the diffuse atlas grid a
  // decal picks its cell from. SOMA puts solid materials on decals too
  // (e.g. textures/decals/oil). (0,0) = not set.
  inline const cVector2l &GetUvSubDivs() const { return mvUvSubDivs; }
  inline void SetUvSubDivs(const cVector2l &avSubDivs) {
    mvUvSubDivs = avSubDivs;
  }

  void SetPhysicsMaterial(const tString &asPhysicsMaterial) {
    msPhysicsMaterial = asPhysicsMaterial;
  }
  const tString &GetPhysicsMaterial() { return msPhysicsMaterial; }

  void UpdateBeforeRendering(float afTimeStep);

  inline int GetRenderFrameCount() const { return mlRenderFrameCount; }
  inline void SetRenderFrameCount(const int alCount) {
    mlRenderFrameCount = alCount;
  }

  // Animation
  void AddUvAnimation(eMaterialUvAnimation aType, float afSpeed, float afAmp,
                      eMaterialAnimationAxis aAxis);
  bool HasUvAnimation() const { return !mvUvAnimations.empty(); }
  int GetUvAnimationNum() { return (int)mvUvAnimations.size(); }
  cMaterialUvAnimation *GetUvAnimation(int alIdx) {
    return &mvUvAnimations[alIdx];
  }
  inline const cMatrixf &GetUvMatrix() const { return m_mtxUV; }
  void ClearUvAnimations();

  // resources stuff.
  bool Reload() { return false; }
  void Unload() {}
  void Destroy() {}

  void SetForceFieldSway(bool active, float mul, float maximum) {
    mbForceFieldAffected = active;
    mfForceFieldMul = mul;
    mfForceFieldMax = maximum;
  }
  // SOMA Sway* variables: vertices move with the current. Weighted by the
  // alpha of the Height texture when there is one.
  struct cSway {
    bool mbActive = false;
    float mfFreq = 1, mfAmplitude = 0.1f, mfSpeed = 1, mfYFreqMul = 0;
    cVector3f mvOctaveMuls = cVector3f(0.125f, 0.25f, 1.0f);
    bool mbSingleDir = false;
    cVector3f mvDir = cVector3f(0, 0, 1);
    cVector3f mvSampleDir = cVector3f(1, 0, 0);
  };
  void SetSway(const cSway &sway) { mSway = sway; IncreaseGeneration(); }
  const cSway &GetSway() const { return mSway; }
  // True when the vertices move on their own, so per-frame data is needed.
  bool HasVertexMotion() const { return mSway.mbActive || mbForceFieldAffected; }
  bool GetForceFieldAffected() const { return mbForceFieldAffected; }
  float GetForceFieldMul() const { return mfForceFieldMul; }
  float GetForceFieldMax() const { return mfForceFieldMax; }

private:
  cSway mSway;
  bool mbForceFieldAffected = false;
  float mfForceFieldMul = 0.3f, mfForceFieldMax = 0.6f;
  void UpdateAnimations(float afTimeStep);

  cGraphics *mpGraphics;
  cResources *mpResources;

  bool mbAutoDestroyTextures;

  eMaterialBlendMode mBlendMode;
  bool mbDepthTest;
  cVector2l mvUvSubDivs = cVector2l(0, 0);

  bool mbWorldReflectionOcclusionTest;

  bool mbLargeTransperantSurface;

  // Per-type material data blob (textures + scalar params).
  MaterialData m_data;

  // Per-material sampler state.
  eTextureWrap m_textureWrap = eTextureWrap_Repeat;
  eTextureFilter m_textureFilter = eTextureFilter_Bilinear;
  float m_textureAnisotropy = 1.0f;

  std::vector<cMaterialUvAnimation> mvUvAnimations;
  cMatrixf m_mtxUV;
  float mfAnimTime;

  int mlRenderFrameCount;

  tString msPhysicsMaterial;

  uint32_t m_generation = 0;
};

//---------------------------------------------------

}; // namespace hpl
#endif // HPL_MATERIAL_H
