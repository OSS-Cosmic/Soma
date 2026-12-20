#pragma once
#include "BindlessAccess.h"
// Shared diffuse-shading helpers, used by both the composite / direct stack
// (MainCompositePass.cs, DirectLightingPass.cs) and the path tracer
// (PathTracePass.rt.slang):
//   * DiffuseShading + prepareDiffuseShading — surface shading state from a hit.
//   * shadeAnalyticLight / *Soft / unshadowedAnalyticLight — the per-light
//     diffuse shade (hard / jittered-disk / no shadow ray). These were Scene
//     methods, but they're lighting-evaluation utilities (not scene-data
//     accessors), so they live here next to the eval/reservoir helpers that use
//     them; they compose Scene's data primitives (getLight().sample /
//     getSourceRadius / getPosition, materials.traceShadowRay).
// Previously copy-pasted into each consumer.

#include "HostDefinitions.h"
#include "Constants.h"

import SceneTypes;          // VertexData, DiffuseMaterial, kInvalidTextureIndex, kDefaultDiffuseRoughness
import Scene;               // scene data primitives (+ ILight/LightSample via __exported)
import Material;             // load*Material / materialAlphaTest / traceShadowRay / traceReflectionHit
import bindless;            // gTextures2D, gMaterialSampler
import Brdf;                // decodeMaterialRoughness, evalDiffuseDemodulated
import PerFrame.resource;   // gPerFrame.point/spotLightCount
import Random;              // RNG for the soft-shadow disk sample
import Utils.Color.ColorHelpers; // linearToSRGB / sRGBToLinear (rtCubeMapFold)
import Decal.DecalSurface;  // SOMA world decals on the receiver (decalApplyToShading)

public struct DiffuseShading
{
    public float3 posW;
    public float3 normalW;
    public float3 albedo;
    public float3 emission;
    public float  rough;    // perceptual diffuse-lobe roughness
    public float  surfaceFootprintW; // world-space footprint DIAMETER at the hit
    // Direct specular lobe, as the Standard resolve sets it up
    // (StandardLightResolve.h): F0 = 0.04 * spec-map intensity, GGX alpha from
    // the spec-map gloss, the material's fresnel power. Not demodulated -- the
    // composite adds it after the albedo multiply. hasSpecular false when the
    // material has no spec map (cube-map-only materials included).
    public float3 specF0;
    public float  specAlpha;
    public float  specFresnelPow;
    public bool   hasSpecular;
    // SOMA detail layer weights (diffuse, specular, normal) at posW; pass to
    // Brdf.prepareSurface so the BSDF albedo/spec match.
    public float3 detailWeights;
    // Interpolated (un-bumped) world vertex normal; projectedUV weights in
    // Brdf.prepareSurface derive from it.
    public float3 vertexNormalW;
    // The object's linear albedo tint (UniformObject.colorMul), already applied
    // to albedo. Brdf.prepareSurface samples the albedo again; callers multiply
    // its result by this.
    public float3 albedoMul;
    // SOMA world decals: albedo blended in (decalTouched), and decal specular
    // folded into specF0/specAlpha/hasSpecular (decalSpecular). prepareSurface
    // knows neither; diffuseShadingFinishBrdf carries them over.
    public bool   decalTouched;
    public bool   decalSpecular;
};

// Diffuse (demodulated) and specular (radiance) parts of one light at a point.
public struct DirectShade
{
    public float3 diffuse;
    public float3 specular;
};

// SOMA world decals (deferred_gbuffer_decal): blended over the finished
// G-buffer-equivalent surface — albedo (after the object tint), and for
// Alpha decals the shading normal and specular.
void diffuseShadingApplyDecals(inout DiffuseShading sd, UniformObject obj, float surfaceFootprintW,
                               bool receiverHasSpec, float2 receiverSpec)
{
    sd.decalTouched = false;
    sd.decalSpecular = false;
    if ((obj.decalList & 0xFFu) != 0u)
    {
        float4 decalSpec = float4(0.0f);
        sd.decalTouched = decalApplyToShading(obj.decalList, sd.posW, sd.vertexNormalW,
                                              surfaceFootprintW,
                                              -mul(gPerFrame.viewMat, float4(sd.posW, 1.0f)).z,
                                              sd.albedo, sd.normalW, decalSpec);
        float2 spec = receiverSpec;
        if (decalResolveSpecular(decalSpec, receiverHasSpec, spec))
        {
            sd.specF0 = float3(0.04f * saturate(spec.x));
            sd.specAlpha = clamp(glossToGGXAlpha(spec.y), kMinRough, 1.0f);
            sd.hasSpecular = spec.x > 0.f;
            sd.decalSpecular = true;
        }
    }
}

// SOMA terrain (MATERIAL_TYPE_TERRAIN): the layer blend of MaterialTerrain.slang
// at the ray-cone LOD. The vertex UV is world xz.
DiffuseShading prepareTerrainShading(VertexData v, uint materialID, UniformObject obj,
                                     float texLodBase, float surfaceFootprintW,
                                     bool decodeRoughness, bool applyNormalMap)
{
    DiffuseShading sd;
    sd.posW    = v.posW;
    sd.normalW = normalize(v.normalW);
    sd.vertexNormalW = sd.normalW;
    sd.surfaceFootprintW = surfaceFootprintW;
    sd.detailWeights = float3(0.0f);
    TerrainMaterial m = loadTerrainMaterial(materialID);
    TerrainSurface ts = evalTerrain(m, v.texC, -mul(gPerFrame.viewMat, float4(v.posW, 1.0f)).z,
                                    terrainLodCone(texLodBase),
                                    /*sampleAlbedo=*/true, /*sampleNormal=*/applyNormalMap,
                                    /*sampleSpecular=*/true);
    if (applyNormalMap)
    {
        float3 N = sd.normalW;
        float3 T = v.tangentW - N * dot(N, v.tangentW);
        if (dot(T, T) > 1e-8f)
        {
            T = normalize(T);
            float3 B = cross(N, T);
            sd.normalW = normalize(ts.normalTS.x * T + ts.normalTS.y * B + ts.normalTS.z * N);
        }
    }
    sd.albedoMul = obj.colorMul.rgb;
    sd.albedo = ts.albedo * sd.albedoMul;
    sd.emission = float3(0.0f);
    sd.hasSpecular = ts.hasSpecular;
    sd.specF0 = float3(0.f);
    sd.specAlpha = 1.0f;
    sd.specFresnelPow = max(m.base.frenselPow, 1.0f);
    sd.rough = decodeRoughness && ts.hasSpecular
        ? clamp(sqrt(glossToGGXAlpha(ts.specular.y)), kMinRough, 1.0f)
        : kDefaultDiffuseRoughness;
    if (ts.hasSpecular)
    {
        sd.specF0 = float3(0.04f * saturate(ts.specular.x));
        sd.specAlpha = clamp(glossToGGXAlpha(ts.specular.y), kMinRough, 1.0f);
        sd.hasSpecular = ts.specular.x > 0.f;
    }
    diffuseShadingApplyDecals(sd, obj, surfaceFootprintW, ts.hasSpecular, ts.specular);
    // Brdf.prepareSurface re-samples the DiffuseMaterial view (the base layer
    // only); diffuseShadingFinishBrdf takes the blended values from sd instead.
    sd.decalTouched = true;
    sd.decalSpecular = true;
    return sd;
}

// emission = illumination-map texel (DiffuseMaterial slot 5) * per-object glow
// scalar (UniformObject.illuminationAmount) * illumColor. Without this the
// composite pass ignores illumination entirely and glowing textures render dark.
// albedo is scaled by the object's colorMul tint.
//
// decodeRoughness: the path tracer decodes per-texel roughness
// (decodeMaterialRoughness); the composite/direct stack uses the flat
// kDefaultDiffuseRoughness (decode was disabled there). Defaulting to false
// preserves the composite-side behavior for its callers.
//
// applyNormalMap: perturb normalW with the material's tangent-space normal map
// (tex[1], gated by kMaterialFlagEnableNormal). Defaults to false so existing
// callers (composite / water) are unchanged; the ReSTIR direct pass
// opts in so its lighting picks up bump detail. World-space TBN built from the
// interpolated normal + tangent: T is Gram-Schmidt orthogonalized against N,
// B = cross(N, T) with the tangent handedness dropped, and the map is decoded
// as 2*sample-1.
public DiffuseShading prepareDiffuseShading(VertexData v, uint materialID,
                                            UniformObject obj,
                                            float texLodBase,
                                            float surfaceFootprintW,
                                            bool decodeRoughness = false,
                                            bool applyNormalMap   = false)
{
    if (loadMaterialHeader(materialID).type == MATERIAL_TYPE_TERRAIN)
        return prepareTerrainShading(v, materialID, obj, texLodBase, surfaceFootprintW,
                                     decodeRoughness, applyNormalMap);
    DiffuseShading sd;
    sd.posW    = v.posW;
    sd.normalW = normalize(v.normalW);
    sd.surfaceFootprintW = surfaceFootprintW;
    DiffuseMaterial m = loadDiffuseMaterial(materialID);
    sd.detailWeights = materialDetailWeights(m, -mul(gPerFrame.viewMat, float4(v.posW, 1.0f)).z);
    float2 detailUv = materialDetailUv(m, v.texC);
    float detailLod = texLodBase + materialDetailLodOffset(m);
    sd.vertexNormalW = sd.normalW;

    // SOMA projectedUV: world-space triplanar instead of the mesh UV.
    bool projected = materialIsProjected(m);
    ProjectedSurface proj = {};
    if (projected)
        proj = evalProjectedSurface(m, v.posW, sd.normalW,
                                    projectedLodCone(surfaceFootprintW, texLodBase),
                                    applyNormalMap);

    bool hasNormalMap = (m.materialConfig & kMaterialFlagEnableNormal) != 0u &&
                        m.tex[1] != kInvalidTextureIndex;
    bool hasDetailNormal = sd.detailWeights.z > 0.0f && m.detailNormalTex != kInvalidTextureIndex;
    if (projected)
    {
        sd.normalW = proj.normalW;
    }
    else if (applyNormalMap && (hasNormalMap || hasDetailNormal))
    {
        float3 N = sd.normalW;
        float3 T = v.tangentW - N * dot(N, v.tangentW);   // Gram-Schmidt orthogonalize
        if (dot(T, T) > 1e-8f)
        {
            T = normalize(T);
            float3 B = cross(N, T);                        // world-space TBN (tangent.w dropped)
            float3 mn = hasNormalMap
                ? decodeNormalMap(sampleBindless2DCone(m.tex[1], v.texC, texLodBase),
                                  m.materialConfig)
                : float3(0.0f, 0.0f, 1.0f);
            if (hasDetailNormal)
                mn = applyDetailNormal(mn, sampleBindless2DCone(m.detailNormalTex, detailUv, detailLod),
                                       m.materialConfig, sd.detailWeights.z);
            sd.normalW = normalize(mn.x * T + mn.y * B + mn.z * N);
        }
    }

    uint diffuseTex = m.tex[0];
    if (projected)
        sd.albedo = proj.albedo;
    else if (diffuseTex == kInvalidTextureIndex)
        sd.albedo = float3(0.5f);
    else
        sd.albedo = sampleBindless2DCone(diffuseTex, v.texC, texLodBase).rgb;

    bool hasDetailColor = (sd.detailWeights.x > 0.0f || sd.detailWeights.y > 0.0f) &&
                          m.detailDiffuseTex != kInvalidTextureIndex;
    float3 detailTexel = hasDetailColor
        ? sampleBindless2DCone(m.detailDiffuseTex, detailUv, detailLod).rgb
        : float3(0.5f);
    if (hasDetailColor && sd.detailWeights.x > 0.0f)
        sd.albedo *= detailColorMul(detailTexel, sd.detailWeights.x);
    sd.albedoMul = obj.colorMul.rgb;
    sd.albedo *= sd.albedoMul;

    uint illumTex = m.tex[5];
    float illuminationAmount = obj.illuminationAmount;
    if (illumTex == kInvalidTextureIndex || illuminationAmount <= 0.f)
        sd.emission = float3(0.f);
    else
        sd.emission = sampleBindless2DCone(illumTex, v.texC, texLodBase).rgb
                      * illuminationAmount * m.illuminationMul * obj.illumColor.rgb * obj.illumColor.a
                      / kSceneRadianceUnit; // unlit colour -> scene radiance (Constants.h)

    if (projected && decodeRoughness)
        sd.rough = proj.hasSpecular
            ? clamp(sqrt(glossToGGXAlpha(proj.specular.y)), kMinRough, 1.0f)
            : kDefaultDiffuseRoughness;
    else
        sd.rough = decodeRoughness ? decodeMaterialRoughness(m, v.texC, texLodBase)
                                   : kDefaultDiffuseRoughness;

    sd.hasSpecular = (m.materialConfig & kMaterialFlagEnableSpecular) != 0u &&
                     m.tex[3] != kInvalidTextureIndex;
    sd.specF0 = float3(0.f);
    sd.specAlpha = 1.0f;
    sd.specFresnelPow = max(m.frenselPow, 1.0f);
    bool receiverHasSpec = sd.hasSpecular;
    float2 receiverSpec = float2(0.0f);
    if (sd.hasSpecular)
    {
        float2 spec = projected ? proj.specular
                                : sampleBindless2DCone(m.tex[3], v.texC, texLodBase).xy;
        if (hasDetailColor && sd.detailWeights.y > 0.0f)
            spec *= detailColorMul(detailTexel, sd.detailWeights.y).xy;
        receiverSpec = spec;
        sd.specF0 = float3(0.04f * saturate(spec.x));
        sd.specAlpha = clamp(glossToGGXAlpha(spec.y), kMinRough, 1.0f);
        sd.hasSpecular = spec.x > 0.f;
    }

    diffuseShadingApplyDecals(sd, obj, surfaceFootprintW, receiverHasSpec, receiverSpec);
    return sd;
}

// Finish a Brdf.prepareSurface result for the same hit: the object tint, and
// the world decals prepareDiffuseShading applied (prepareSurface resamples the
// material and knows neither).
public void diffuseShadingFinishBrdf(inout SurfaceBRDF s, DiffuseShading sd)
{
    s.albedo *= sd.albedoMul;
    if (sd.decalTouched)
        s.albedo = sd.albedo;
    if (sd.decalSpecular)
    {
        s.F0 = sd.specF0;
        s.rough = sd.specAlpha;
        s.hasSpecular = sd.hasSpecular;
    }
}

// Legacy solid_diffuse environment-map fold: the cube-map reflection (masked
// by CubeMapAlpha, weighted by the material fresnel) is added to the albedo in
// display space, so it is lit like the surface. World-space twin of
// standardCubeMapFold (Standard/StandardRaster.slang) -- keep the two in sync.
// Compute callers have no derivatives, so the cube is read at its top mip and
// the mask through the ray-cone LOD.
public float3 rtCubeMapFold(uint materialID, float3 albedoLinear, float3 posW,
                            float3 normalW, float2 uv, float texLodBase)
{
    // Translucent / water blobs place cubeMapTextureIndex differently.
    if (loadMaterialHeader(materialID).type != MATERIAL_TYPE_DIFFUSE)
        return albedoLinear;
    DiffuseMaterial m = loadDiffuseMaterial(materialID);
    if ((m.materialConfig & kMaterialFlagEnableCubeMap) == 0u ||
        m.cubeMapTextureIndex == kInvalidTextureIndex)
        return albedoLinear;
    float3 toSurface = posW - gPerFrame.posW;
    float eyeLengthSq = dot(toSurface, toSurface);
    float normalLengthSq = dot(normalW, normalW);
    if (!isfinite(eyeLengthSq) || eyeLengthSq <= 1.0e-12f ||
        !isfinite(normalLengthSq) || normalLengthSq <= 1.0e-12f)
        return albedoLinear;
    float3 eye = toSurface * rsqrt(eyeLengthSq);
    float3 normal = normalW * rsqrt(normalLengthSq);
    float4 reflection = BINDLESS_TEXCUBE(NonUniformResourceIndex(m.cubeMapTextureIndex))
                            .SampleLevel(BINDLESS_MATERIAL_SAMPLER, reflect(eye, normal), 0.0f);
    float facing = 1.0f - max(dot(-eye, normal), 0.0f);
    float fresnel = max(m.frenselBias + (1.0f - m.frenselBias) *
                        pow(abs(facing), m.frenselPow), 0.0f);
    if ((m.materialConfig & kMaterialFlagEnableCubeMapAlpha) != 0u &&
        m.tex[7] != kInvalidTextureIndex)
    {
        float4 envAlpha = sampleBindless2DCone(m.tex[7], uv, texLodBase);
        reflection *= (m.materialConfig & kMaterialFlagIsCubeMapAlphaSingleChannel) != 0u
                          ? envAlpha.r : envAlpha.a;
    }
    return sRGBToLinear(saturate(linearToSRGB(max(albedoLinear, 0.0f)) +
                                 reflection.rgb * fresnel));
}

// --- Per-light analytic diffuse shading -----------------------------------
// Demodulated throughout: Li·NdotL·f_d/albedo (no albedo — the caller applies
// it). f_d is the standard diffuse lobe (kDiffuseBrdf, carries its 1/π). V is
// toward the camera for the composite/direct stack.

// Shared core: sample + back-face cull + demodulated contribution. Returns false
// (contrib unset) when the sample fails or N·L ≤ 0. The three public variants
// differ ONLY in the shadow ray.
// Specular-only BRDF of a DiffuseShading (albedo 0), the Standard resolve's.
SurfaceBRDF directSpecularBrdf(DiffuseShading sd)
{
    SurfaceBRDF s;
    s.N = sd.normalW;
    s.albedo = float3(0.f);
    s.F0 = sd.specF0;
    s.rough = sd.specAlpha;
    s.fresnelPow = sd.specFresnelPow;
    s.hasSpecular = sd.hasSpecular;
    return s;
}

// Diffuse + specular of one light, unshadowed. False on sample fail/back face.
bool sampleLightShadeSplit(uint lightIndex, DiffuseShading sd, float3 V,
                           out LightSample ls, out DirectShade shade)
{
    shade.diffuse = float3(0.f);
    shade.specular = float3(0.f);
    if (!getLight(lightIndex).sample(sd.posW, sd.surfaceFootprintW, ls)) return false;
    float NdotL = dot(sd.normalW, ls.dir);
    if (NdotL <= 0.f) return false;
    float3 LiNoL = ls.Li * NdotL;
    shade.diffuse = LiNoL * evalDiffuseDemodulated(sd.normalW, V, ls.dir, sd.rough);
    // Light highlights as the Standard resolve shades them: the light's legacy
    // specular amount (authored diffuse alpha) and no Fresnel term.
    float specularScale = getLight(lightIndex).getSpecularScale();
    if (sd.hasSpecular && specularScale > 0.f)
        shade.specular = LiNoL * (evalSpecularNoFresnel(directSpecularBrdf(sd), V, ls.dir) *
                                  specularScale);
    return true;
}

// Unshadowed diffuse + specular: the ReSTIR target (both lobes, so a glossy
// highlight's light is picked as often as its share of what the eye sees).
public DirectShade unshadowedDirectShade(DiffuseShading sd, float3 V, uint lightIndex)
{
    LightSample ls;
    DirectShade shade;
    sampleLightShadeSplit(lightIndex, sd, V, ls, shade);
    return shade;
}

// Diffuse + specular with one hard shadow ray at the light centre (gobo lights).
public DirectShade shadeDirectHard(DiffuseShading sd, float3 V, uint lightIndex, float3 origin)
{
    LightSample ls;
    DirectShade shade;
    if (!sampleLightShadeSplit(lightIndex, sd, V, ls, shade)) return shade;
    if ((gPerFrame.allLightsCastShadows != 0u || getLight(lightIndex).castsShadow()) &&
        !traceShadowRay(origin, ls.dir, ls.distance, getLight(lightIndex).getExcludeList()))
    {
        shade.diffuse = float3(0.f);
        shade.specular = float3(0.f);
    }
    return shade;
}

// Diffuse + specular with one soft (jittered source point) shadow ray.
public DirectShade shadeDirectSoft(DiffuseShading sd, float3 V, uint lightIndex,
                                   float3 origin, inout RNG rng)
{
    LightSample ls;
    DirectShade shade;
    if (!sampleLightShadeSplit(lightIndex, sd, V, ls, shade)) return shade;
    float3 target = getLight(lightIndex).sampleSourcePoint(sd.posW, ls.dir, rng.next_float2());
    float3 toT  = target - origin;
    float  sMax = length(toT);
    float3 sDir = toT / max(sMax, 1.0e-6f);
    if ((gPerFrame.allLightsCastShadows != 0u || getLight(lightIndex).castsShadow()) &&
        !traceShadowRay(origin, sDir, sMax, getLight(lightIndex).getExcludeList()))
    {
        shade.diffuse = float3(0.f);
        shade.specular = float3(0.f);
    }
    return shade;
}

bool sampleLightShade(uint lightIndex, float3 posW, float3 normalW,
                      float surfaceFootprintW, float3 V, float rough,
                      out LightSample ls, out float3 contrib)
{
    contrib = float3(0.f);
    if (!getLight(lightIndex).sample(posW, surfaceFootprintW, ls)) return false;
    float NdotL = dot(normalW, ls.dir);
    if (NdotL <= 0.f) return false;
    contrib = ls.Li * NdotL * evalDiffuseDemodulated(normalW, V, ls.dir, rough);
    return true;
}

// Hard shadow: trace one ray at the light centre. `origin` is the
// (epsilon-offset) shadow-ray origin the caller computes.
public float3 shadeAnalyticLight(float3 posW, float3 normalW, float3 V,
                                 float surfaceFootprintW, float rough,
                                 uint lightIndex, float3 origin)
{
    LightSample ls;
    float3 contrib;
    if (!sampleLightShade(lightIndex, posW, normalW, surfaceFootprintW,
                          V, rough, ls, contrib))
        return float3(0.f);
    // Default policy: every light is shadow-casting, so every light traces a
    // shadow ray. The authored flag only decides in the legacy opt-out mode.
    if ((gPerFrame.allLightsCastShadows != 0u || getLight(lightIndex).castsShadow()) &&
        !traceShadowRay(origin, ls.dir, ls.distance, getLight(lightIndex).getExcludeList())) return float3(0.f);
    return contrib;
}

// Soft shadow: for a non-zero sourceRadius, aim the shadow ray at a jittered
// point on the light disk (facing the shading point), so one noisy sample per
// frame, accumulated temporally, resolves to a penumbra. Energy still uses the
// light centre — only occlusion is softened. sourceRadius == 0 falls back to the
// hard centre ray.
public float3 shadeAnalyticLightSoft(float3 posW, float3 normalW, float3 V,
                                     float surfaceFootprintW, float rough,
                                     uint lightIndex,
                                     float3 origin, inout RNG rng)
{
    LightSample ls;
    float3 contrib;
    if (!sampleLightShade(lightIndex, posW, normalW, surfaceFootprintW,
                          V, rough, ls, contrib))
        return float3(0.f);

    // Aim the shadow ray at a jittered point on the light's source via the ILight
    // interface — getLight() does the point/spot/area index slicing, so this
    // function no longer touches the typed SSBOs or knows the source shape. Spheres
    // (point/spot) return a disk point; area lights sample their rectangle; a
    // degenerate source returns the centre (hard ray).
    float3 target = getLight(lightIndex).sampleSourcePoint(posW, ls.dir, rng.next_float2());
    float3 toT  = target - origin;
    float  sMax = length(toT);
    float3 sDir = toT / max(sMax, 1.0e-6f);

    // Default policy: every light is shadow-casting, so every light traces a
    // shadow ray. The authored flag only decides in the legacy opt-out mode.
    if ((gPerFrame.allLightsCastShadows != 0u || getLight(lightIndex).castsShadow()) &&
        !traceShadowRay(origin, sDir, sMax, getLight(lightIndex).getExcludeList())) return float3(0.f);
    return contrib;
}

// Undemodulated, BRDF-FREE light contribution: returns Li·NdotL plus the light
// direction `L`, so the caller can weight it with its own BSDF
// (`evalBrdf(s, V, L) * LiNdotL`). Unlike the three demodulated variants above
// — which bake in the diffuse lobe with albedo factored out — the path tracer
// evaluates the full Cook-Torrance GGX BSDF (diffuse + specular) at the hit and
// keeps albedo in, so it needs the raw radiance rather than a
// diffuse-only/albedo-less one. Same sample + NdotL cull + shadow-ray gate as
// shadeAnalyticLight, so the shadow policy stays in one place.
// Returns false (outs zeroed) on sample failure, back-face, or occlusion.
public bool shadeAnalyticLightRadiance(float3 posW, float3 normalW,
                                       float surfaceFootprintW, uint lightIndex,
                                       float3 origin, out float3 L,
                                       out float3 LiNdotL)
{
    L       = float3(0.f);
    LiNdotL = float3(0.f);

    LightSample ls;
    if (!getLight(lightIndex).sample(posW, surfaceFootprintW, ls)) return false;
    float NdotL = dot(normalW, ls.dir);
    if (NdotL <= 0.f) return false;

    // Default policy: every light is shadow-casting, so every light traces a
    // shadow ray. The authored flag only decides in the legacy opt-out mode.
    if ((gPerFrame.allLightsCastShadows != 0u || getLight(lightIndex).castsShadow()) &&
        !traceShadowRay(origin, ls.dir, ls.distance, getLight(lightIndex).getExcludeList())) return false;

    L       = ls.dir;
    LiNdotL = ls.Li * NdotL;
    return true;
}

// Unshadowed contribution (no ray). Used as the RIS target weight for stochastic
// light selection — keeping the lobe keeps the target proportional to the true
// integrand.
public float3 unshadowedAnalyticLight(float3 posW, float3 normalW, float3 V,
                                      float surfaceFootprintW, float rough,
                                      uint lightIndex)
{
    LightSample ls;
    float3 contrib;
    sampleLightShade(lightIndex, posW, normalW, surfaceFootprintW,
                     V, rough, ls, contrib);
    return contrib;   // contrib stays float3(0) on sample-fail / back-face
}
