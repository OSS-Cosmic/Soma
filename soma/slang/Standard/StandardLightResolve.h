#pragma once
#include "BindlessAccess.h"
#include "LightChange.h"   // light-grid count packing (count / saturated bit)
// Shared direct lighting with optional RC visibility and indirect diffuse.
import PerFrame.resource;
import StandardLighting;
import SceneTypes;
import MaterialRaster;
import bindless;
import ILight;
import Grid;                     // light-grid cell lookup (gridCellPos / gridFlattenCellIndex)
import Brdf;
import Utils.Color.ColorHelpers; // linearToSRGB / sRGBToLinear for the decal fold
import Decal.DecalSurface;       // decalResolveSpecular

// Packed light id written by LightGridBuildPass: top 2 bits type, low 30 bits
// slot. Mirrors packLightId / kLightType* in Scene.slang, which this pass does
// not import (it would pull the ray-tracing scene bindings into the resolve).
static const uint kStandardLightSlotBits = 30u;
static const uint kStandardLightTypePoint = 0u;
static const uint kStandardLightTypeSpot = 1u;
static const uint kStandardLightTypeArea = 2u;

[vk::binding(0,2)] Texture2D<float4> standardColorInput;
[vk::binding(1,2)] Texture2D<float4> standardPositionInput;
[vk::binding(2,2)] Texture2D<float4> standardNormalInput;
[vk::binding(3,2)] Texture2D<float4> standardShadingNormalInput;
[vk::binding(4,2)] Texture2D<uint4>  standardSurfaceInput;
[vk::binding(7,2)] ConstantBuffer<StandardLightCounts> standardLightCounts;
#if defined(STANDARD_RC)
import RC.RcCommon;
import RC.RcSample;
[vk::binding(58,2)] Texture2DArray<float4> gRcVisibility;
// Denoised half-resolution indirect (RcFilter.cs.slang rcIndirect*): layer 0
// rgb diffuse irradiance, a = view depth; layer 1 world normal; layer 2 rgb
// specular radiance along the reflection vector.
[vk::binding(73,2)] Texture2DArray<float4> gRcIndirect;

// Depth- and normal-aware upsample of gRcIndirect to `pixel`: the bilinear
// taps that lie on this surface. Returns diffuse (rgb) and specular.
float3 standardRcIndirect(uint2 pixel, float depth, float3 normal, out float3 specular)
{
    uint w, h, layers;
    gRcIndirect.GetDimensions(w, h, layers);
    float2 at = (float2(pixel) + 0.5f) * 0.5f - 0.5f;
    int2 base = int2(floor(at));
    float2 f = at - float2(base);
    float tolerance = depth * 0.02f + 0.02f;
    float3 sum = float3(0), sumSpec = float3(0);
    float total = 0;
    // Fallback when no tap passes the edge test: the tap nearest in depth.
    float3 nearest = float3(0), nearestSpec = float3(0);
    float nearestError = 1e30f;
    [unroll]
    for (uint i = 0; i < 4; ++i)
    {
        int2 c = int2(i & 1u, i >> 1u);
        int2 q = clamp(base + c, int2(0), int2(int(w) - 1, int(h) - 1));
        float4 v = gRcIndirect.Load(int4(q, 0, 0));
        if (v.a <= 0) continue;
        float3 spec = gRcIndirect.Load(int4(q, 2, 0)).rgb;
        float error = abs(v.a - depth);
        if (error < nearestError) { nearestError = error; nearest = v.rgb; nearestSpec = spec; }
        float2 b = lerp(1 - f, f, float2(c));
        float wt = max(b.x * b.y, 1e-3f) * rcEdgeWeight(error, tolerance)
                 * rcEdgeWeight(1 - dot(gRcIndirect.Load(int4(q, 1, 0)).xyz, normal), 0.5f);
        if (!(wt > 0)) continue;
        sum += wt * v.rgb;
        sumSpec += wt * spec;
        total += wt;
    }
    specular = total > 1e-5f ? sumSpec / total : nearestSpec;
    return total > 1e-5f ? sum / total : nearest;
}
#endif
[vk::binding(12,2)] Texture2D<float> standardAmbientOcclusionInput;
// Type="Decal" mesh accumulators: multiply (cleared white), add (cleared black).
[vk::binding(14,2)] Texture2D<float4> standardDecalMulInput;
[vk::binding(15,2)] Texture2D<float4> standardDecalAddInput;
// Standard.decal.3d target 2: premultiplied decal specular (xy) and coverage
// (w). Only read when standardLightCounts.decalSurface is set.
[vk::binding(16,2)] Texture2D<float4> standardDecalSpecularInput;

struct LightAccum
{
    float3 diffuse;
    float3 specular;
};

// `specularScale`: the light's legacy specular amount (authored diffuse
// alpha). Fill lights authored with 0 must not add highlights.
void accumulateLight(inout LightAccum acc, SurfaceBRDF s, float3 V,
                     LightSample ls, float visibility, float specularScale)
{
    float NoL = dot(s.N, ls.dir);
    if (NoL <= 0.0f || visibility <= 0.0f) return;
    float3 LiNoL = ls.Li * (NoL * visibility);
    acc.diffuse += LiNoL * evalDiffuseDemodulated(s.N, V, ls.dir, kDefaultDiffuseRoughness);
    if (s.hasSpecular && specularScale > 0.0f)
        // Legacy light highlights had no Fresnel term: constant F0, GGX shape.
        acc.specular += LiNoL * (evalSpecularNoFresnel(s, V, ls.dir) * specularScale);
}

struct V { float4 posH : SV_POSITION; float2 uv : TEXCOORD0; };

V standardLightVertex(uint id)
{
    V v;
    v.uv = float2(float((id << 1) & 2), float(id & 2));
    v.posH = float4(v.uv * 2.0f - 1.0f, 0.0f, 1.0f);
    return v;
}

float4 standardLightPixel(V v)
{
    uint2 pixel = uint2(v.posH.xy);
    float4 color = standardColorInput.Load(int3(pixel, 0));
    float4 position = standardPositionInput.Load(int3(pixel, 0));
    float4 normal = standardNormalInput.Load(int3(pixel, 0));
    uint4 packed = standardSurfaceInput.Load(int3(pixel, 0));
    if (position.w <= 0.0f) return float4(0.0f, 0.0f, 0.0f, 0.0f);

    uint materialID = packed.y;
    float2 uv = asfloat(packed.zw);
    DiffuseMaterial material = loadDiffuseMaterial(materialID);
    float2 specular = float2(0.0f);
    bool readsSpecular = material.tex[3] != kInvalidTextureIndex &&
        (material.materialConfig & kMaterialFlagEnableSpecular) != 0u;
    UniformObject object = BINDLESS_SCENE_OBJECTS(packed.x);
    bool readsEmission = material.tex[5] != kInvalidTextureIndex &&
        isfinite(object.illuminationAmount) && object.illuminationAmount > 0.0f;
    // Every material texture read in this fullscreen pass takes the surface's
    // own UV footprint, written by the G-buffer pass into the .w of the two
    // normal targets (|dUV/dx|, |dUV/dy|; reconstruct from the triangle,
    // fallback from hardware derivatives). Implicit derivatives would
    // differentiate across a silhouette, and a neighbour-pixel guess fails on
    // thin parts; both pick the coarsest mip and paint the texture's average
    // along the edge. Axis-aligned: the mip is exact, only the anisotropy
    // direction is approximated.
    float2 uvDx = float2(0.0f), uvDy = float2(0.0f);
    if (readsSpecular || readsEmission)
    {
        float footprintX = normal.w;
        float footprintY = standardShadingNormalInput.Load(int3(pixel, 0)).w;
        uvDx = float2(isfinite(footprintX) ? max(footprintX, 0.0f) : 0.0f, 0.0f);
        uvDy = float2(0.0f, isfinite(footprintY) ? max(footprintY, 0.0f) : 0.0f);
    }
    // projectedUV re-derives its triplanar spec from the world position;
    // derivatives taken before any material-dependent branch.
    float3 projPosDx = ddx(position.xyz);
    float3 projPosDy = ddy(position.xyz);
    bool isTerrain = material.type == MATERIAL_TYPE_TERRAIN;
    if (isTerrain)
    {
        // SOMA terrain blends the layers' spec maps like their albedo. The
        // stored surface UV is world xz.
        float footprintX = normal.w;
        float footprintY = standardShadingNormalInput.Load(int3(pixel, 0)).w;
        uvDx = float2(isfinite(footprintX) ? max(footprintX, 0.0f) : 0.0f, 0.0f);
        uvDy = float2(0.0f, isfinite(footprintY) ? max(footprintY, 0.0f) : 0.0f);
        TerrainSurface ts = evalTerrain(loadTerrainMaterial(materialID), uv,
                                        -mul(gPerFrame.viewMat, float4(position.xyz, 1.0f)).z,
                                        terrainLodGrad(uvDx, uvDy),
                                        /*sampleAlbedo=*/false, /*sampleNormal=*/false,
                                        /*sampleSpecular=*/true);
        readsSpecular = ts.hasSpecular;
        specular = ts.specular;
        readsEmission = false;
    }
    else if (readsSpecular && materialIsProjected(material))
    {
        float3 vertexNormalW = mul((float3x3)gPerFrame.invViewRotationMat, normal.xyz);
        float3 shadingNormalW = mul((float3x3)gPerFrame.invViewRotationMat,
                                    standardShadingNormalInput.Load(int3(pixel, 0)).xyz);
        specular = evalProjectedSurface(material, position.xyz, vertexNormalW,
                                        projectedLodGrad(projPosDx, projPosDy),
                                        /*applyNormalMap=*/false,
                                        /*useGivenNormal=*/true, shadingNormalW,
                                        /*sampleAlbedo=*/false).specular;
    }
    else if (readsSpecular)
    {
        specular = sampleBindless2DGrad(material.tex[3], uv, uvDx, uvDy).xy;
        // SOMA detail layer scales the spec map like the albedo (retail
        // vSpec.xyz *= detail); here both packed channels, intensity and gloss.
        float detailSpecWeight =
            materialDetailWeights(material, -mul(gPerFrame.viewMat, float4(position.xyz, 1.0f)).z).y;
        if (detailSpecWeight > 0.0f && material.detailDiffuseTex != kInvalidTextureIndex)
        {
            float2 detailMul = materialDetailUvMul(material);
            specular *= detailColorMul(sampleBindless2DGrad(material.detailDiffuseTex, uv * detailMul,
                                                            uvDx * detailMul, uvDy * detailMul).rgb,
                                       detailSpecWeight).xy;
        }
    }

    StandardLightSurface surface;
    // Base game order on its gamma G-buffer colour: Type="Decal" meshes blend
    // in, then SSAO multiplies it (eDeferredSSAO_OnColorBuffer), then lights
    // read it. Do both in display space. Untouched pixels skip the round trip
    // so plain surfaces keep exact albedo.
    float3 decalMul = standardDecalMulInput.Load(int3(pixel, 0)).rgb;
    float3 decalAdd = standardDecalAddInput.Load(int3(pixel, 0)).rgb;
    // Clamp so the 1x1 "unoccluded" fallback reads its only texel.
    uint aoWidth, aoHeight;
    standardAmbientOcclusionInput.GetDimensions(aoWidth, aoHeight);
    uint2 aoPixel = min(pixel, uint2(max(aoWidth, 1u) - 1u, max(aoHeight, 1u) - 1u));
    float surfaceAo = standardAmbientOcclusionInput.Load(int3(aoPixel, 0)).x;
#if defined(STANDARD_RC)
    // RC traces exact direct shadows and occludes indirect at cascade scale, so
    // AO only attenuates the indirect terms below; folding it into albedo would
    // darken lit surfaces and double the cascades' large-scale occlusion.
    const float albedoAo = 1.0f;
#else
    // No-RC fallback has no indirect term: keep the base game's albedo multiply.
    const float albedoAo = surfaceAo;
#endif
    float3 albedo = color.rgb;
    bool decalTouched = any(decalMul != float3(1.0f)) || any(decalAdd != float3(0.0f));
    if (decalTouched || albedoAo != 1.0f)
    {
        float3 albedoDisplay = linearToSRGB(max(albedo, 0.0f));
        if (decalTouched)
            albedoDisplay = saturate(albedoDisplay * decalMul + decalAdd);
        albedo = sRGBToLinear(albedoDisplay * albedoAo);
    }
    surface.color = albedo; // pre-light material color, decals (and fallback AO) applied
    surface.position = position.xyz;
    surface.uv = uv;
    surface.specular = specular;
    surface.specularScale = isTerrain
        ? (readsSpecular ? 1.0f : 0.0f)
        : (((material.materialConfig & kMaterialFlagEnableSpecular) != 0u &&
            material.tex[3] != kInvalidTextureIndex) ? 1.0f : 0.0f);
    // SOMA Alpha decals blend their specular map over the receiver's.
    if (standardLightCounts.decalSurface != 0u)
    {
        if (decalResolveSpecular(standardDecalSpecularInput.Load(int3(pixel, 0)),
                                 surface.specularScale > 0.0f, surface.specular))
            surface.specularScale = 1.0f;
    }
    surface.normal = mul((float3x3)gPerFrame.invViewRotationMat,
                         standardShadingNormalInput.Load(int3(pixel, 0)).xyz);

    // Hoisted: the light loops below are divergent, where derivatives are
    // undefined. The footprint drives projected-gobo LOD, as in ILight.
    float3 positionDx = ddx(surface.position);
    float3 positionDy = ddy(surface.position);
    float footprint = max(length(positionDx), length(positionDy));
    if (!isfinite(footprint)) footprint = 0.0f;

    float3 V = standardSafeNormalize(gPerFrame.posW - surface.position,
                                     surface.normal);
    // Specular-only BRDF: the diffuse lobe is accumulated demodulated.
    SurfaceBRDF brdf;
    brdf.N = standardSafeNormalize(surface.normal, float3(0.0f, 1.0f, 0.0f));
    brdf.albedo = float3(0.0f);
    brdf.hasSpecular = surface.specularScale > 0.0f;
    brdf.rough = clamp(glossToGGXAlpha(surface.specular.y), kMinRough, 1.0f);
    brdf.F0 = float3(0.04f * saturate(surface.specular.x));
    brdf.fresnelPow = max(material.frenselPow, 1.0f);

    // The counts are slot capacities: holes and lights this renderer must not
    // draw carry radius 0.
    LightAccum acc;
    acc.diffuse = float3(0.0f);
    acc.specular = float3(0.0f);
    LightAccum shadowed;
    shadowed.diffuse = float3(0.0f);
    shadowed.specular = float3(0.0f);
#if defined(STANDARD_RC)
    bool traceShadows = true;
#else
    bool traceShadows = false;
#endif
    bool allCast = gPerFrame.allLightsCastShadows != 0u;
    LightSample ls;
    // One body for every local light, whichever list it comes from.
#define STANDARD_SHADE_LOCAL_LIGHT(light)                                                          \
    if ((light).radius > 0.0f && (light).sample(surface.position, footprint, ls)                   \
        && dot(brdf.N, ls.dir) > 0.0f)                                                             \
    {                                                                                              \
        if (traceShadows && (allCast || (light).castsShadow()))                                    \
            accumulateLight(shadowed, brdf, V, ls, 1.0f, (light).getSpecularScale());              \
        else                                                                                       \
            accumulateLight(acc, brdf, V, ls, 1.0f, (light).getSpecularScale());                   \
    }

    // Local lights through the camera-centred world light grid (LightGridBuildPass,
    // dispatched by cStandardRenderer before this pass): only the lights whose
    // reach touches this pixel's cell. A cell that dropped lights over
    // kLightsPerCellMax, or a pixel outside the grid, takes every light instead,
    // so the sum stays exact either way.
    const int3 gridCell = gridCellPos(surface.position, gPerFrame.lightGridOriginW, kLightGridUnit);
    bool useGrid = standardLightCounts.useLightGrid != 0u && gridCellValid(gridCell, kLightGridDim);
    uint gridFlat = 0u;
    uint gridCount = 0u;
    if (useGrid)
    {
        gridFlat = gridFlattenCellIndex(gridCell, kLightGridDim);
        const uint packed = BINDLESS_LIGHT_GRID_COUNT(gridFlat);
        gridCount = min(lightGridUnpackCount(packed), kLightsPerCellMax);
        useGrid = !lightGridUnpackSaturated(packed);
    }
    if (useGrid)
    {
        for (uint k = 0u; k < gridCount; ++k)
        {
            const uint id = BINDLESS_LIGHT_GRID_LIST(gridFlat * kLightsPerCellMax + k);
            const uint slot = id & ((1u << kStandardLightSlotBits) - 1u);
            const uint type = id >> kStandardLightSlotBits;
            if (type == kStandardLightTypePoint)
            {
                PointLight light = gPointLights[slot];
                STANDARD_SHADE_LOCAL_LIGHT(light)
            }
            else if (type == kStandardLightTypeSpot)
            {
                SpotLight light = gSpotLights[slot];
                STANDARD_SHADE_LOCAL_LIGHT(light)
            }
            else if (type == kStandardLightTypeArea)
            {
                RectLight light = gAreaLights[slot];
                STANDARD_SHADE_LOCAL_LIGHT(light)
            }
        }
    }
    else
    {
        for (uint i = 0u; i < gPerFrame.pointLightCount; ++i)
        {
            PointLight light = gPointLights[i];
            STANDARD_SHADE_LOCAL_LIGHT(light)
        }
        for (uint i = 0u; i < gPerFrame.spotLightCount; ++i)
        {
            SpotLight light = gSpotLights[i];
            STANDARD_SHADE_LOCAL_LIGHT(light)
        }
        for (uint i = 0u; i < gPerFrame.areaLightCount; ++i)
        {
            RectLight light = gAreaLights[i];
            STANDARD_SHADE_LOCAL_LIGHT(light)
        }
    }
#undef STANDARD_SHADE_LOCAL_LIGHT
    // Directional (sun / moon) lights get their own visibility: pooled with
    // local lights, an occluded sun leaks by their share (RcShadowCommon.h).
    LightAccum sunShadowed;
    sunShadowed.diffuse = float3(0.0f);
    sunShadowed.specular = float3(0.0f);
    // Terminator fade on the vertex normal: the normal-mapped brdf.N can face
    // the sun where the surface itself does not, and the shadow ray from
    // there clips the receiver's own triangles.
    float3 vertexNormalW = standardSafeNormalize(
        mul((float3x3)gPerFrame.invViewRotationMat, normal.xyz), brdf.N);
    for (uint i = 0u; i < gPerFrame.directionalLightCount; ++i)
    {
        DirectionalLight light = gDirectionalLights[i];
        if (light.radius <= 0.0f || !light.sample(surface.position, footprint, ls))
            continue;
        float terminator = smoothstep(0.0f, 0.05f, dot(vertexNormalW, ls.dir));
        bool casts = allCast || light.castsShadow();
#if defined(STANDARD_RC)
        if (casts) accumulateLight(sunShadowed, brdf, V, ls, terminator, light.getSpecularScale());
        else accumulateLight(acc, brdf, V, ls, terminator, light.getSpecularScale());
#else
        // No tracer here: a shadow-casting sun would light every interior it
        // faces. Directional lights are ray-traced only (LightParameters.h),
        // so only non-shadowing fill directionals shade this variant.
        if (!casts) accumulateLight(acc, brdf, V, ls, terminator, light.getSpecularScale());
#endif
    }

#if defined(STANDARD_RC)
    // Screen-space AO supplies contact occlusion below the cascade cell size.
    float3 cascadeSpecular;
    float3 indirect = standardRcIndirect(
        pixel, abs(mul(gPerFrame.viewMat, float4(surface.position, 1.0f)).z),
        standardSafeNormalize(mul((float3x3)gPerFrame.invViewRotationMat, normal.xyz),
                              brdf.N),
        cascadeSpecular) * surfaceAo;
    // Diffuse and specular visibility are separate ratios: an occluded light's
    // highlight must not survive on other lights' diffuse visibility.
    float3 visibility = float3(1), specularVisibility = float3(1);
    float sunVisibility = 1.0f;
    if (traceShadows)
    {
        // Up to kRcVisibilityMax where a light's fixture glass is the emitter.
        visibility = clamp(gRcVisibility.Load(int4(pixel,0,0)).rgb, 0.0f, kRcVisibilityMax);
        float4 specularSun = gRcVisibility.Load(int4(pixel,2,0));
        specularVisibility = clamp(specularSun.rgb, 0.0f, kRcVisibilityMax);
        sunVisibility = saturate(specularSun.a);
    }
    // Indirect specular from the cascades along the reflection vector. Cubemap
    // materials already fold their reflection into the G-buffer colour.
    float3 indirectSpecular = float3(0);
    if (brdf.hasSpecular && (material.materialConfig & kMaterialFlagEnableCubeMap) == 0u)
    {
        float noV = saturate(dot(brdf.N, V));
        float2 sb = rcEnvBrdfScaleBias(noV, brdf.rough);
        float3 env = saturate(brdf.F0 * sb.x + sb.y);
        // Specular occlusion from AO (Lagarde & de Rousiers 2014).
        float specularAo = saturate(pow(noV + surfaceAo, exp2(-16.0f * sqrt(brdf.rough) - 1.0f)) - 1.0f + surfaceAo);
        // Radiance along R, evaluated with the indirect diffuse (RcFilter.cs).
        indirectSpecular = cascadeSpecular * env * specularAo;
    }
    if (gRc.shadowDebug == 7u)
        return float4(float3(gRcVisibility.Load(int4(pixel, 1, 0)).a), 1.0f);
    if (gRc.shadowDebug == 8u) return float4(indirect, 1.0f);
    if (gRc.shadowDebug == 9u)
        return float4(shadowed.specular * specularVisibility + sunShadowed.specular * sunVisibility
                      + acc.specular, 1.0f);
    if (gRc.shadowDebug == 10u) return float4(indirectSpecular, 1.0f);
    if (gRc.shadowDebug == 11u) return float4(rcConfidenceView(surface.position, brdf.N), 1.0f);
    if (gRc.shadowDebug == 12u) return float4(float3(sunVisibility), 1.0f);
    if (gRc.shadowDebug != 0u) return float4(visibility, 1.0f);
    acc.specular += shadowed.specular * specularVisibility;
    acc.diffuse += shadowed.diffuse * visibility;
    acc.specular += sunShadowed.specular * sunVisibility;
    acc.diffuse += sunShadowed.diffuse * sunVisibility;

    acc.diffuse += indirect;
    acc.specular += indirectSpecular;
#endif // STANDARD_RC

    acc.specular *= max(standardLightCounts.specularIntensity, 0.0f);

    // Same combine as the ray-traced composite: albedo once over the
    // demodulated diffuse, specular on top, then emission.
    float3 result = max(surface.color, 0.0f) * max(acc.diffuse, 0.0f)
                  + acc.specular;

    // Emission as the ray-traced composite adds it: illumination texel times the
    // object's glow, linear, in scene radiance units (an unlit colour c is
    // c / kSceneRadianceUnit, Constants.h) like every other unlit colour.
    if (readsEmission)
        result += max(sampleBindless2DGrad(material.tex[5], uv, uvDx, uvDy).rgb, 0.0f) *
                  object.illuminationAmount * material.illuminationMul * object.illumColor.rgb * object.illumColor.a /
                  kSceneRadianceUnit;

    // Scene radiance, the same quantity the ray-traced composite writes.
    return float4(result, 1.0f);
}
