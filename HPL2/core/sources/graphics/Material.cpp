/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "graphics/Material.h"

#include "system/LowLevelSystem.h"
#include "system/String.h"

#include "resources/Resources.h"
#include "resources/TextureManager.h"
#include "resources/ImageManager.h"

#include "graphics/Graphics.h"
#include "graphics/Image.h"

#include "math/Math.h"

#include <iterator>
#include <string_view>
#include <type_traits>


namespace hpl {

namespace {

//////////////////////////////////////////////////////////////////////////
// ROW HELPERS
//////////////////////////////////////////////////////////////////////////

template <typename T> struct MemberTraits;
template <typename Owner_, typename Value_>
struct MemberTraits<Value_ Owner_::*> {
  using Owner = Owner_;
  using Value = Value_;
};

template <typename T>
T ReadVar(cResourceVarsObject &aVars, const MaterialVarDesc &aDesc) {
  if constexpr (std::is_same_v<T, bool>)
    return aVars.GetVarBool(aDesc.name, aDesc.defaultValue[0] != 0.0f);
  else
    return aVars.GetVarFloat(aDesc.name, aDesc.defaultValue[0]);
}

template <typename T>
void WriteVar(cResourceVarsObject &aVars, const MaterialVarDesc &aDesc,
              T aValue) {
  if constexpr (std::is_same_v<T, bool>)
    aVars.AddVarBool(aDesc.name, aValue);
  else
    aVars.AddVarFloat(aDesc.name, aValue);
}

template <typename T> constexpr eVariableType VarTypeOf() {
  static_assert(std::is_same_v<T, bool> || std::is_same_v<T, float>);
  return std::is_same_v<T, bool> ? eVariableType_Bool : eVariableType_Float;
}

// A bool or float member of the type's data blob.
template <auto Member>
constexpr MaterialVarDesc
Var(const char *apName,
    typename MemberTraits<decltype(Member)>::Value aDefault,
    const char *apDesc) {
  using Owner = typename MemberTraits<decltype(Member)>::Owner;
  using Value = typename MemberTraits<decltype(Member)>::Value;
  return {apName,
          VarTypeOf<Value>(),
          {static_cast<float>(aDefault), 0.0f},
          apDesc,
          [](cMaterial &aMat, cResourceVarsObject &aVars,
             const MaterialVarDesc &aDesc) {
            if (Owner *pData = std::get_if<Owner>(&aMat.Data()))
              pData->*Member = ReadVar<Value>(aVars, aDesc);
          },
          [](cMaterial &aMat, cResourceVarsObject &aVars,
             const MaterialVarDesc &aDesc) {
            if (const Owner *pData = std::get_if<Owner>(&aMat.Data()))
              WriteVar<Value>(aVars, aDesc, pData->*Member);
          }};
}

// A vec2 stored as two float members of the type's data blob.
template <auto MemberX, auto MemberY>
constexpr MaterialVarDesc VarVec2(const char *apName, float afDefaultX,
                                  float afDefaultY, const char *apDesc) {
  using Owner = typename MemberTraits<decltype(MemberX)>::Owner;
  return {apName,
          eVariableType_Vec2,
          {afDefaultX, afDefaultY},
          apDesc,
          [](cMaterial &aMat, cResourceVarsObject &aVars,
             const MaterialVarDesc &aDesc) {
            if (Owner *pData = std::get_if<Owner>(&aMat.Data())) {
              const cVector2f vValue = aVars.GetVarVector2f(
                  aDesc.name,
                  cVector2f(aDesc.defaultValue[0], aDesc.defaultValue[1]));
              pData->*MemberX = vValue.x;
              pData->*MemberY = vValue.y;
            }
          },
          [](cMaterial &aMat, cResourceVarsObject &aVars,
             const MaterialVarDesc &aDesc) {
            if (const Owner *pData = std::get_if<Owner>(&aMat.Data()))
              aVars.AddVarVector2f(aDesc.name, cVector2f(pData->*MemberX,
                                                         pData->*MemberY));
          }};
}

// A bool pipeline setting that lives on cMaterial rather than in the blob.
template <bool (cMaterial::*Get)(), void (cMaterial::*Set)(bool)>
constexpr MaterialVarDesc VarProp(const char *apName, bool abDefault,
                                  const char *apDesc) {
  return {apName,
          eVariableType_Bool,
          {abDefault ? 1.0f : 0.0f, 0.0f},
          apDesc,
          [](cMaterial &aMat, cResourceVarsObject &aVars,
             const MaterialVarDesc &aDesc) {
            (aMat.*Set)(ReadVar<bool>(aVars, aDesc));
          },
          [](cMaterial &aMat, cResourceVarsObject &aVars,
             const MaterialVarDesc &aDesc) {
            WriteVar<bool>(aVars, aDesc, (aMat.*Get)());
          }};
}

//////////////////////////////////////////////////////////////////////////
// SOLID DIFFUSE
//////////////////////////////////////////////////////////////////////////

constexpr eMaterialTexture kSolidTextures[] = {
    eMaterialTexture_Diffuse,
    eMaterialTexture_NMap,
    eMaterialTexture_Alpha,
    eMaterialTexture_Specular,
    eMaterialTexture_Height,
    eMaterialTexture_Illumination,
    eMaterialTexture_DissolveAlpha,
    eMaterialTexture_CubeMap,
    eMaterialTexture_CubeMapAlpha,
    eMaterialTexture_DetailDiffuse,
    eMaterialTexture_DetailNMap,
    eMaterialTexture_DiffuseTop,
    eMaterialTexture_DiffuseBottom,
    eMaterialTexture_NMapTop,
    eMaterialTexture_NMapBottom,
    eMaterialTexture_SpecularTop,
    eMaterialTexture_SpecularBottom,
    eMaterialTexture_Translucency,
};

constexpr MaterialVarDesc kSolidVars[] = {
    Var<&MaterialDiffuseSolid::m_heightMapScale>(
        "HeightMapScale", 0.1f,
        ""),
    Var<&MaterialDiffuseSolid::m_heightMapBias>(
        "HeightMapBias", 0.0f,
        ""),
    Var<&MaterialDiffuseSolid::m_frenselBias>(
        "FrenselBias", 0.2f,
        "Bias for Fresnel term. values: 0-1. Higher means that more of "
        "reflection is seen when looking straight at object."),
    Var<&MaterialDiffuseSolid::m_frenselPow>(
        "FrenselPow", 8.0f,
        "The higher the 'sharper' the reflection is, meaning that it is "
        "only clearly seen at sharp angles."),
    Var<&MaterialDiffuseSolid::m_alphaDissolveFilter>(
        "AlphaDissolveFilter", false,
        "If alpha values between 0 and 1 should be used and dissolve the "
        "texture. This can be useful for things like hair."),
    Var<&MaterialDiffuseSolid::m_illuminationBrightness>(
        "IlluminationBrightness", 1.0f,
        "Multiplier on the illumination map."),
    VarVec2<&MaterialDiffuseSolid::m_detailUvMulX, &MaterialDiffuseSolid::m_detailUvMulY>(
        "DetailUvMul", 4.0f, 4.0f,
        "UV scale of the detail textures."),
    Var<&MaterialDiffuseSolid::m_detailWeightDiffuse>(
        "DetailWeight_Diffuse", 1.0f,
        "Detail diffuse strength. 0-1."),
    Var<&MaterialDiffuseSolid::m_detailWeightSpecular>(
        "DetailWeight_Specular", 1.0f,
        "Detail specular strength. 0-1."),
    Var<&MaterialDiffuseSolid::m_detailWeightNormal>(
        "DetailWeight_Normal", 1.0f,
        "Detail normal strength. 0-1."),
    Var<&MaterialDiffuseSolid::m_detailFadeStart>(
        "DetailFadeStart", 5.0f,
        "View distance where the detail layer starts to fade."),
    Var<&MaterialDiffuseSolid::m_detailFadeEnd>(
        "DetailFadeEnd", 10.0f,
        "View distance where the detail layer is gone."),
    Var<&MaterialDiffuseSolid::m_projScaleSide>(
        "TextureUVScaleSide", 1.0f,
        "projectedUV: meters per side texture tile."),
    Var<&MaterialDiffuseSolid::m_projScaleTop>(
        "TextureUVScaleTop", 1.0f,
        "projectedUV: meters per top texture tile."),
    Var<&MaterialDiffuseSolid::m_projScaleBottom>(
        "TextureUVScaleBottom", 1.0f,
        "projectedUV: meters per bottom texture tile."),
    Var<&MaterialDiffuseSolid::m_projBlendSmoothness>(
        "BlendSmoothness", 0.5f,
        "projectedUV: softness of the blend between projections. 0-1."),
    Var<&MaterialDiffuseSolid::m_projNormalMapBlendImpact>(
        "NormalMapBlendImpact", 0.0f,
        "projectedUV: how much the normal map steers the projection blend. "
        "0-1."),
};

//////////////////////////////////////////////////////////////////////////
// TRANSLUCENT
//////////////////////////////////////////////////////////////////////////

constexpr eMaterialTexture kTranslucentTextures[] = {
    eMaterialTexture_Diffuse,
    eMaterialTexture_NMap,
    eMaterialTexture_CubeMap,
    eMaterialTexture_CubeMapAlpha,
};

constexpr MaterialVarDesc kTranslucentVars[] = {
    Var<&MaterialTranslucent::m_refraction>(
        "Refraction", false,
        "If the material has refraction (distortion of bg). Uses NMap "
        "and/or normals of mesh"),
    Var<&MaterialTranslucent::m_refractionEdgeCheck>(
        "RefractionEdgeCheck", true,
        "If true, there is no bleeding with foreground objects, but takes "
        "some extra power."),
    Var<&MaterialTranslucent::m_refractionNormals>(
        "RefractionNormals", true,
        "If normals should be used when refracting. If no NMap is set this "
        "is forced true!"),
    Var<&MaterialTranslucent::m_refractionAlphaBlend>(
        "RefractionAlphaBlend", false,
        "If the refraction gets weaker with the alpha of the surface."),
    Var<&MaterialTranslucent::m_affectedByDepthOfField>(
        "AffectedByDepthOfField", true,
        "If false, the surface is drawn after depth of field and stays sharp."),
    Var<&MaterialTranslucent::m_refractionScale>(
        "RefractionScale", 1.0f,
        "The amount refraction offsets the background"),
    Var<&MaterialTranslucent::m_frenselBias>(
        "FrenselBias", 0.2f,
        "Bias for Fresnel term. values: 0-1. Higher means that more of "
        "reflection is seen when looking straight at the surface."),
    Var<&MaterialTranslucent::m_frenselPow>(
        "FrenselPow", 8.0f,
        "The higher the 'sharper' the reflection is, meaning that it is "
        "only clearly seen at sharp angles."),
    Var<&MaterialTranslucent::m_rimLightMul>(
        "RimLightMul", 0.0f,
        "The amount of rim light based on the reflection. This gives an "
        "edge to the object. Values: 0 - inf (although 1.0f should be used "
        "for max)"),
    Var<&MaterialTranslucent::m_rimLightPow>(
        "RimLightPow", 8.0f,
        "The sharpness of the rim lighting."),
    Var<&MaterialTranslucent::m_isAffectedByLightLevel>(
        "AffectedByLightLevel", false,
        "The the material alpha is affected by the light level."),
    Var<&MaterialTranslucent::m_diffuseIsMask>(
        "DiffuseIsMask", false,
        "Interpret diffuse red as a linear emission mask; vertex RGB "
        "supplies color."),
    Var<&MaterialTranslucent::m_smoothHalo>(
        "SmoothHalo", false,
        "Replace additive diffuse with a continuous white halo falloff, "
        "colored by vertex RGB."),
    Var<&MaterialTranslucent::m_litDiffuse>(
        "LitDiffuse", false,
        "Light alpha-blended translucent meshes with direct diffuse "
        "lighting and ray-traced shadows."),
    Var<&MaterialTranslucent::m_litDiffuseScale>(
        "LitDiffuseScale", 1.0f,
        "Nonnegative linear diffuse-light multiplier for LitDiffuse "
        "meshes; does not change alpha or add ambient light."),
    Var<&MaterialTranslucent::m_particleOpacityScale>(
        "ParticleOpacityScale", 1.0f,
        "Particle opacity multiplier (0-1), independent of display gamma."),
    Var<&MaterialTranslucent::m_particleBrightnessScale>(
        "ParticleBrightnessScale", 1.0f,
        "Nonnegative linear particle brightness multiplier, independent of "
        "display gamma."),
    Var<&MaterialTranslucent::m_softParticle>(
        "SoftParticleActive", false,
        "Fade the surface out where it nears scene geometry."),
    Var<&MaterialTranslucent::m_softThickness>(
        "SoftPartThickness", 1.0f,
        "Soft fade distance in meters."),
    Var<&MaterialTranslucent::m_softAlphaThickness>(
        "SoftPartAlphaBasedThickness", 0.0f,
        "Extra soft fade distance in meters, scaled by the texel opacity."),
    Var<&MaterialTranslucent::m_softDepthBias>(
        "SoftPartDepthBias", 0.0f,
        "Meters the scene depth is pulled toward the camera before fading."),
    Var<&MaterialTranslucent::m_angleFade>(
        "AngleFadeActive", false,
        "Fade the surface out when seen edge-on."),
    Var<&MaterialTranslucent::m_fogWeight>(
        "FogWeight", 1.0f,
        "How strongly fog fades the surface. 0 ignores fog."),
};

//////////////////////////////////////////////////////////////////////////
// WATER
//////////////////////////////////////////////////////////////////////////

constexpr eMaterialTexture kWaterTextures[] = {
    eMaterialTexture_Diffuse,
    eMaterialTexture_NMap,
    eMaterialTexture_CubeMap,
};

constexpr MaterialVarDesc kWaterVars[] = {
    Var<&MaterialWater::m_refractionScale>(
        "RefractionScale", 0.1f,
        "The amount reflection and refraction is offset by ripples in "
        "water."),
    Var<&MaterialWater::m_frenselBias>(
        "FrenselBias", 0.2f,
        "Bias for Fresnel term. values: 0-1. Higher means that more of "
        "reflection is seen when looking straight at water."),
    Var<&MaterialWater::m_frenselPow>(
        "FrenselPow", 8.0f,
        "The higher the 'sharper' the reflection is, meaning that it is "
        "only clearly seen at sharp angles."),
    Var<&MaterialWater::m_waveSpeed>(
        "WaveSpeed", 1.0f,
        "The speed of the waves."),
    Var<&MaterialWater::m_waveAmplitude>(
        "WaveAmplitude", 1.0f,
        "The size of the waves."),
    Var<&MaterialWater::m_waveFreq>(
        "WaveFreq", 1.0f,
        "The frequency of the waves."),
    Var<&MaterialWater::m_reflectionFadeStart>(
        "ReflectionFadeStart", 0.0f,
        "Where the reflection starts fading."),
    Var<&MaterialWater::m_reflectionFadeEnd>(
        "ReflectionFadeEnd", 0.0f,
        "Where the reflection stops fading. 0 or less means no fading."),
    Var<&MaterialWater::m_fadeWhenShallowMul>(
        "FadeWhenShallowMul", 0.0f,
        "SOMA: water depth (m) over which the surface fades in at the "
        "shore. 0 or less disables the fade."),
    Var<&MaterialWater::m_fadeWhenShallowPow>(
        "FadeWhenShallowPow", 1.0f,
        "SOMA: shape of the shore fade."),
    Var<&MaterialWater::m_hasVertexWaves>(
        "HasVertexWaves", false,
        "SOMA: displace the surface with waves."),
    Var<&MaterialWater::m_vertexWaveSpeed>(
        "VertexWaveSpeed", 1.0f,
        "SOMA: speed of the vertex waves."),
    Var<&MaterialWater::m_vertexWaveAmplitude>(
        "VertexWaveAmplitude", 0.05f,
        "SOMA: height of the vertex waves."),
    Var<&MaterialWater::m_vertexWaveFreq>(
        "VertexWaveFreq", 3.0f,
        "SOMA: frequency of the vertex waves."),
    Var<&MaterialWater::m_hasReflection>(
        "HasReflection", true,
        "If a reflection should be shown or not."),
    VarProp<&cMaterial::GetWorldReflectionOcclusionTest,
            &cMaterial::SetWorldReflectionOcclusionTest>(
        "OcclusionCullWorldReflection", true,
        "If occlusion culling should be used on reflection."),
    VarProp<&cMaterial::GetLargeTransperantSurface,
            &cMaterial::SetLargeTransperantSurface>(
        "LargeSurface", false,
        "If the water will cover a large surface and will need special "
        "sorting when rendering other transperant objects."),
};

//////////////////////////////////////////////////////////////////////////
// DECAL
//////////////////////////////////////////////////////////////////////////

constexpr eMaterialTexture kDecalTextures[] = {
    eMaterialTexture_Diffuse,
    eMaterialTexture_NMap,
    eMaterialTexture_Specular,
    eMaterialTexture_DetailDiffuse,
    eMaterialTexture_Height,
};

constexpr MaterialVarDesc kDecalVars[] = {
    Var<&MaterialDecal::m_heightMapScale>(
        "HeightMapScale", 0.05f,
        "Parallax depth of the height map. Negative raises the surface."),
    VarVec2<&MaterialDecal::m_detailUvMulX, &MaterialDecal::m_detailUvMulY>(
        "DetailUvMul", 4.0f, 4.0f,
        "UV scale of the detail texture."),
    Var<&MaterialDecal::m_detailWeight>(
        "DetailWeight", 1.0f,
        "Detail diffuse strength. 0-1."),
    Var<&MaterialDecal::m_detailFadeStart>(
        "DetailFadeStart", 5.0f,
        "View distance where the detail layer starts to fade."),
    Var<&MaterialDecal::m_detailFadeEnd>(
        "DetailFadeEnd", 10.0f,
        "View distance where the detail layer is gone."),
};

//////////////////////////////////////////////////////////////////////////
// TYPE TABLE
//////////////////////////////////////////////////////////////////////////

// Indexed by MaterialID.
constexpr MaterialTypeDesc kMaterialTypes[] = {
    {MaterialID::Unknown, "", {}, {}},
    {MaterialID::SolidDiffuse, "soliddiffuse", kSolidTextures, kSolidVars},
    {MaterialID::Translucent, "translucent", kTranslucentTextures,
     kTranslucentVars},
    {MaterialID::Water, "water", kWaterTextures, kWaterVars},
    {MaterialID::Decal, "decal", kDecalTextures, kDecalVars},
};

constexpr bool TableIsIndexedById() {
  for (size_t i = 0; i < std::size(kMaterialTypes); ++i)
    if (static_cast<size_t>(kMaterialTypes[i].id) != i)
      return false;
  return true;
}

constexpr bool VarNamesAreUnique() {
  for (const MaterialTypeDesc &type : kMaterialTypes)
    for (size_t i = 0; i < type.vars.size(); ++i)
      for (size_t j = i + 1; j < type.vars.size(); ++j)
        if (std::string_view(type.vars[i].name) == type.vars[j].name)
          return false;
  return true;
}

static_assert(std::size(kMaterialTypes) ==
              static_cast<size_t>(MaterialID::MaterialIDCount));
static_assert(TableIsIndexedById());
static_assert(VarNamesAreUnique());

} // namespace

//////////////////////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
//////////////////////////////////////////////////////////////////////////

tString MaterialVarDesc::DefaultString() const {
  switch (type) {
  case eVariableType_Bool:
    return defaultValue[0] != 0.0f ? "true" : "false";
  case eVariableType_Vec2:
    return cString::ToString(defaultValue[0], -1, true) + " " +
           cString::ToString(defaultValue[1], -1, true);
  default:
    return cString::ToString(defaultValue[0], -1, true);
  }
}

const MaterialTypeDesc &GetMaterialTypeDesc(MaterialID aId) {
  return kMaterialTypes[static_cast<size_t>(aId)];
}

std::span<const MaterialTypeDesc> GetMaterialTypes() {
  return std::span(kMaterialTypes).subspan(1);
}

MaterialID FindMaterialType(const tString &asName) {
  const tString sLowName = cString::ToLowerCase(asName);
  for (const MaterialTypeDesc &type : GetMaterialTypes())
    if (sLowName == type.name)
      return type.id;
  return MaterialID::Unknown;
}

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cMaterial::cMaterial(const tString& asName, const tWString& asFullPath, cGraphics *apGraphics, cResources *apResources, MaterialID aType)
		: iResourceBase(asName, asFullPath, 0)
	{
		mpGraphics = apGraphics;
		mpResources = apResources;

		SetType(aType);

		mbAutoDestroyTextures = true;

		mlRenderFrameCount = -1;

		mbWorldReflectionOcclusionTest = true;

		mbLargeTransperantSurface = false;

		mfAnimTime = 0;
		m_mtxUV = cMatrixf::Identity;

		///////////////////////
		//Set up depending in type
		if(IsTranslucent())
		{
			mBlendMode = eMaterialBlendMode_Add;
		}
		else
		{
			mBlendMode = eMaterialBlendMode_None;
		}
		mbDepthTest = true;
	}

	//-----------------------------------------------------------------------

	cMaterial::~cMaterial()
	{
		// Texture images own their own lifecycle via the SharedResourceHandle<Image>
		// members inside the m_data variant alternative — destroying the variant
		// drops each handle's reference (freeing the image when it was the last one).
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cMaterial::SetType(MaterialID aType)
	{
		if(GetMaterialID()==aType) return;

		// Establish the variant alternative up front so SetImage (called by the
		// loader before LoadVariablesFromVarsObject) has a slot to route textures into.
		switch(aType)
		{
		case MaterialID::SolidDiffuse: m_data.emplace<MaterialDiffuseSolid>(); break;
		case MaterialID::Translucent:  m_data.emplace<MaterialTranslucent>();  break;
		case MaterialID::Water:        m_data.emplace<MaterialWater>();        break;
		case MaterialID::Decal:        m_data.emplace<MaterialDecal>();        break;
		default:                       m_data.emplace<std::monostate>();       break;
		}
	}

	//-----------------------------------------------------------------------

	const MaterialTypeDesc& cMaterial::GetTypeDesc() const
	{
		return GetMaterialTypeDesc(GetMaterialID());
	}

	//-----------------------------------------------------------------------

	MaterialID cMaterial::GetMaterialID() const
	{
		return std::visit([](auto&& a) -> MaterialID {
			using T = std::decay_t<decltype(a)>;
			if constexpr (std::is_same_v<T, MaterialDiffuseSolid>) return MaterialID::SolidDiffuse;
			else if constexpr (std::is_same_v<T, MaterialTranslucent>) return MaterialID::Translucent;
			else if constexpr (std::is_same_v<T, MaterialWater>) return MaterialID::Water;
			else if constexpr (std::is_same_v<T, MaterialDecal>) return MaterialID::Decal;
			else return MaterialID::Unknown;
		}, m_data);
	}

	//-----------------------------------------------------------------------

	// Maps an eMaterialTexture slot onto the matching SharedResourceHandle<Image> field
	// of whatever variant alternative is currently held. Returns nullptr for slots the
	// alternative does not have (incl. eMaterialTexture_Special and monostate), so
	// Get/SetImage stay no-ops there and every existing enum-based caller keeps
	// working unchanged.
	SharedResourceHandle<Image>* cMaterial::SlotForTexture(eMaterialTexture aType)
	{
		return std::visit([aType](auto& a) -> SharedResourceHandle<Image>* {
			using T = std::decay_t<decltype(a)>;
			if constexpr (std::is_same_v<T, MaterialDiffuseSolid>)
			{
				switch(aType)
				{
				case eMaterialTexture_Diffuse:      return &a.m_diffuse;
				case eMaterialTexture_NMap:         return &a.m_nmap;
				case eMaterialTexture_Specular:     return &a.m_specular;
				case eMaterialTexture_Alpha:        return &a.m_alpha;
				case eMaterialTexture_Height:       return &a.m_height;
				case eMaterialTexture_Illumination: return &a.m_illumination;
				case eMaterialTexture_DissolveAlpha:return &a.m_dissolveAlpha;
				case eMaterialTexture_CubeMap:      return &a.m_cubeMap;
				case eMaterialTexture_CubeMapAlpha: return &a.m_cubeMapAlpha;
				case eMaterialTexture_DetailDiffuse:return &a.m_detailDiffuse;
				case eMaterialTexture_DetailNMap:   return &a.m_detailNMap;
				case eMaterialTexture_DiffuseTop:   return &a.m_diffuseTop;
				case eMaterialTexture_DiffuseBottom:return &a.m_diffuseBottom;
				case eMaterialTexture_NMapTop:      return &a.m_nmapTop;
				case eMaterialTexture_NMapBottom:   return &a.m_nmapBottom;
				case eMaterialTexture_SpecularTop:  return &a.m_specularTop;
				case eMaterialTexture_SpecularBottom:return &a.m_specularBottom;
				case eMaterialTexture_Translucency: return &a.m_translucency;
				default: return nullptr;
				}
			}
			else if constexpr (std::is_same_v<T, MaterialTranslucent>)
			{
				switch(aType)
				{
				case eMaterialTexture_Diffuse:      return &a.m_diffuse;
				case eMaterialTexture_NMap:         return &a.m_nmap;
				case eMaterialTexture_CubeMap:      return &a.m_cubeMap;
				case eMaterialTexture_CubeMapAlpha: return &a.m_cubeMapAlpha;
				default: return nullptr;
				}
			}
			else if constexpr (std::is_same_v<T, MaterialWater>)
			{
				switch(aType)
				{
				case eMaterialTexture_Diffuse: return &a.m_diffuse;
				case eMaterialTexture_NMap:    return &a.m_nmap;
				case eMaterialTexture_CubeMap: return &a.m_cubeMap;
				default: return nullptr;
				}
			}
			else if constexpr (std::is_same_v<T, MaterialDecal>)
			{
				switch(aType)
				{
				case eMaterialTexture_Diffuse:       return &a.m_diffuse;
				case eMaterialTexture_NMap:          return &a.m_nmap;
				case eMaterialTexture_Specular:      return &a.m_specular;
				case eMaterialTexture_DetailDiffuse: return &a.m_detailDiffuse;
				case eMaterialTexture_Height:        return &a.m_height;
				default: return nullptr;
				}
			}
			else
			{
				return nullptr; // monostate
			}
		}, m_data);
	}

	//-----------------------------------------------------------------------

	bool cMaterial::GetUseAlphaDissolveFilter() const
	{
		if(auto* d = std::get_if<MaterialDiffuseSolid>(&m_data))
			return d->m_alphaDissolveFilter;
		return false;
	}

	//-----------------------------------------------------------------------

	// Derived from the data blob (global refraction toggle assumed on): translucent
	// refracts per its authored flag, water always refracts.
	bool cMaterial::HasRefraction() const
	{
		if(std::get_if<MaterialWater>(&m_data))
			return true;
		if(auto* t = std::get_if<MaterialTranslucent>(&m_data))
			return t->m_refraction;
		return false;
	}

	// World (planar) reflection: water only, when authored and no cubemap is bound.
	bool cMaterial::HasWorldReflection() const
	{
		if(auto* w = std::get_if<MaterialWater>(&m_data))
			return w->m_hasReflection && GetImage(eMaterialTexture_CubeMap) == nullptr;
		return false;
	}

	//-----------------------------------------------------------------------

	void cMaterial::SetImage(eMaterialTexture aType, Image* apImage)
	{
		if(SharedResourceHandle<Image>* pSlot = SlotForTexture(aType))
			*pSlot = SharedResourceHandle<Image>(mpResources->GetTextureManager(), apImage);
	}

	Image* cMaterial::GetImage(eMaterialTexture aType) const
	{
		if(SharedResourceHandle<Image>* pSlot = const_cast<cMaterial*>(this)->SlotForTexture(aType))
			return pSlot->Get();
		return nullptr;
	}

	//-----------------------------------------------------------------------

	void cMaterial::setTextureWrap(eTextureWrap aWrap)
	{
		m_textureWrap = aWrap;
	}

	void cMaterial::setTextureFilter(eTextureFilter aFilter)
	{
		m_textureFilter = aFilter;
	}

	void cMaterial::SetTextureAnisotropy(float afX)
	{
		m_textureAnisotropy = afX;
	}

	//-----------------------------------------------------------------------

	cResourceVarsObject* cMaterial::GetVarsObject()
	{
		cResourceVarsObject* pVarsObject = hplNew(cResourceVarsObject,());
		for(const MaterialVarDesc& var : GetTypeDesc().vars)
			var.store(*this, *pVarsObject, var);

		return pVarsObject;
	}

	//-----------------------------------------------------------------------

	void cMaterial::LoadVariablesFromVarsObject(cResourceVarsObject* apVarsObject)
	{
		// Textures are already bound by the caller (the loader or the editor).
		for(const MaterialVarDesc& var : GetTypeDesc().vars)
			var.load(*this, *apVarsObject, var);

		// Water ignores the authored blend mode.
		if(GetMaterialID()==MaterialID::Water)
			SetBlendMode(eMaterialBlendMode_None);

		IncreaseGeneration();
	}

	//-----------------------------------------------------------------------

	void cMaterial::SetBlendMode(eMaterialBlendMode aBlendMode)
	{
		if(IsTranslucent()==false) return;

		mBlendMode = aBlendMode;
	}

	// Derived from the data blob + alpha binding: a SolidDiffuse material with a
	// bound alpha texture is alpha-tested (Trans); every other case is Solid.
	eMaterialAlphaMode cMaterial::GetAlphaMode() const
	{
		if(std::get_if<MaterialDiffuseSolid>(&m_data) && GetImage(eMaterialTexture_Alpha))
			return eMaterialAlphaMode_Trans;
		return eMaterialAlphaMode_Solid;
	}

	void cMaterial::SetDepthTest(bool abDepthTest)
	{
		if(IsTranslucent()==false) return;

		mbDepthTest = abDepthTest;
	}

	//-----------------------------------------------------------------------

	void cMaterial::UpdateBeforeRendering(float afTimeStep)
	{
		if(HasUvAnimation()) UpdateAnimations(afTimeStep);
	}

	//-----------------------------------------------------------------------

	void cMaterial::AddUvAnimation(eMaterialUvAnimation aType, float afSpeed, float afAmp, eMaterialAnimationAxis aAxis)
	{
		mvUvAnimations.push_back(cMaterialUvAnimation(aType, afSpeed, afAmp, aAxis));
	}

	//-----------------------------------------------------------------------

	void cMaterial::ClearUvAnimations()
	{
		mvUvAnimations.clear();

		m_mtxUV = cMatrixf::Identity;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	static cVector3f GetAxisVector(eMaterialAnimationAxis aAxis)
	{
		switch(aAxis)
		{
		case eMaterialAnimationAxis_X: return cVector3f(1,0,0);
		case eMaterialAnimationAxis_Y: return cVector3f(0,1,0);
		case eMaterialAnimationAxis_Z: return cVector3f(0,0,1);
		}
		return 0;
	}

	//-----------------------------------------------------------------------

	void cMaterial::UpdateAnimations(float afTimeStep)
	{
		m_mtxUV = cMatrixf::Identity;

        for(size_t i=0; i<mvUvAnimations.size(); ++i)
		{
			cMaterialUvAnimation *pAnim = &mvUvAnimations[i];

			///////////////////////////
			// Translate
			if(pAnim->mType == eMaterialUvAnimation_Translate)
			{
				cVector3f vDir = GetAxisVector(pAnim->mAxis);

				cMatrixf mtxAdd = cMath::MatrixTranslate(vDir * pAnim->mfSpeed * mfAnimTime);
				m_mtxUV = cMath::MatrixMul(m_mtxUV, mtxAdd);
			}
			///////////////////////////
			// Sin
			else if(pAnim->mType == eMaterialUvAnimation_Sin)
			{
				cVector3f vDir = GetAxisVector(pAnim->mAxis);

				cMatrixf mtxAdd = cMath::MatrixTranslate(vDir * sin(mfAnimTime * pAnim->mfSpeed) * pAnim->mfAmp);
				m_mtxUV = cMath::MatrixMul(m_mtxUV, mtxAdd);
			}
			///////////////////////////
			// Rotate
			else if(pAnim->mType == eMaterialUvAnimation_Rotate)
			{
				cVector3f vDir = GetAxisVector(pAnim->mAxis);

				cMatrixf mtxRot = cMath::MatrixRotate(vDir * pAnim->mfSpeed * mfAnimTime,eEulerRotationOrder_XYZ);
				m_mtxUV = cMath::MatrixMul(m_mtxUV, mtxRot);
			}
		}

		mfAnimTime += afTimeStep;
	}

	//-----------------------------------------------------------------------

}
