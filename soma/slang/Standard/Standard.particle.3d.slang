#include "BindlessAccess.h"
// Raster-only Standard billboard/beam/particle pass.  This intentionally
// shares the particle material, blend, fog, and light-level contracts with
// Particle/Particle.frag.slang, but has no water or ray-tracing binding.

#include "../HostDefinitions.h"

import bindless;
import GeometryStream;
import Particle.ParticleFade;
import SceneTypes;
import PerFrame.resource;
import MaterialRaster;
import Fog;
import BlendModes;
import TranslucentFade;

[vk::binding(0, 2)] Texture2D<float> standardSceneDepth;
// Refraction source, shared with the mesh translucent pass. The pass copies
// the target into it immediately before each refractive emitter, so it holds
// everything drawn before that emitter.
[vk::binding(1, 2)] Texture2D<float4> sceneColorInput;
[vk::binding(2, 2)] SamplerState sceneColorSampler;
// One physical probe per AffectedByLightLevel emitter (cStandardLightLevelProbes).
[vk::binding(80, 2)] StructuredBuffer<LightProbeResult> gLightLevelProbes;

struct StandardParticleVertex
{
    float3 viewPos : VIEWPOS;
    float2 uv : TEXCRD;
    float4 color : COLOR;
    nointerpolation uint objectId : OBJECTID;
    float4 positionH : SV_POSITION;
};

struct StandardParticlePushConstants
{
    uint blendMode;
    float sceneAlpha;
    // gLightLevelProbes index, or kLightLevelProbeNone / kLightLevelProbePending.
    uint lightProbeIndex;
    // Material DepthTest; zero skips the soft-depth fade (legacy nodepth sprites).
    // Nonzero: compose against sceneColorInput and replace the target, except
    // Mul, which blends by the diffuse alpha.
    uint refractive;
    uint environment;
    float focusEnd;
    float focusScale;
};

[vk::push_constant]
StandardParticlePushConstants gPushConstants HPL_PUSH_CONSTANT_REGISTER;

// Standard/Vulkan projections use a [0, 1] device-depth range: zero is the
// near plane and one is the far plane. Perspective depth needs the usual
// reciprocal reconstruction; orthographic depth is already affine in view
// distance and must not go through the perspective reciprocal.
[shader("vertex")]
StandardParticleVertex vsMain(uint vertexId : SV_VertexID,
                             uint drawInst : SV_InstanceID,
                             uint baseInst : SV_StartInstanceLocation)
{
    uint instanceId = drawInst + baseInst;
    UniformObject object = BINDLESS_SCENE_OBJECTS(instanceId);
    uint index = object.indexHandle != 0ull
        ? geometryLoad(object.indexHandle, vertexId * 4u) : vertexId;
    float3 position = object.posHandle != 0ull
        ? asfloat(geometryLoad4(object.posHandle, index * 16u)).xyz : float3(0.0f);
    float2 uv = object.uv0Handle != 0ull
        ? asfloat(geometryLoad3(object.uv0Handle, index * 12u)).xy : float2(0.0f);
    float4 color = object.colorHandle != 0ull
        ? asfloat(geometryLoad4(object.colorHandle, index * 16u)) : float4(1.0f);

    float4 viewPosition = mul(gPerFrame.viewMat,
                              mul(object.modelMat, float4(position, 1.0f)));
    StandardParticleVertex result;
    result.viewPos = viewPosition.xyz;
    result.uv = mul(object.uvMat, float4(uv, 0.0f, 1.0f)).xy;
    result.color = color;
    if (gPushConstants.environment != 0u)
    {
        result.color.a *= translucentFocusWeight(-result.viewPos.z, gPushConstants.focusEnd,
                                                 gPushConstants.focusScale);
    }
    else
        result.color.a *= particleAngleFade(object, vertexId, position,
                                            mul(gPerFrame.viewMat, object.modelMat), result.viewPos);
    result.objectId = instanceId;
    result.positionH = mul(gPerFrame.projMat, viewPosition);
    return result;
}

// Legacy fixed-function rule of each blend mode, applied in the shader for
// refractive draws (deferred_transparent_frag "Do blending in shader").
float3 standardParticleRefractionCompose(uint blendMode, float3 source, float alpha,
                                         float3 refracted)
{
    if (blendMode == kBlendModeAdd)
        return source + refracted;
    if (blendMode == kBlendModeMul)
        return source * refracted;
    if (blendMode == kBlendModeMulX2)
        return 2.0f * source * refracted;
    if (blendMode == kBlendModeAlpha || blendMode == kBlendModePremulAlpha)
        return source + refracted * (1.0f - alpha);
    return refracted;
}

// HPL3 particle refraction (deferred_transparent_frag UseRefraction with
// IsParticle): the NMap xy offsets the screen position, scaled by
// RefractionScale, inverse view distance (clamped to 3) and the particle's
// vertex alpha. Camera-facing quads have tangent space aligned with the
// screen, so the map's xy stands in for the RefractNormals screen normal.
float3 standardParticleRefracted(StandardParticleVertex input, TranslucentMaterial material)
{
    float2 undistortedUV = input.positionH.xy * gPerFrame.viewTexel;
    float2 uv = undistortedUV;
    uint cfg = material.materialConfig;
    if ((cfg & kMaterialFlagHasRefraction) != 0u &&
        material.tex[1] != kInvalidTextureIndex)
    {
        float2 dir = decodeNormalMap(sampleBindless2D(material.tex[1], input.uv), cfg).xy;
        float invDist = min(1.0f / max(-input.viewPos.z, 1.0e-3f), 3.0f);
        // View-space +Y is up while texture V grows down (flipped viewport).
        uv += float2(dir.x, -dir.y) * material.refractionScale * invDist *
              saturate(input.color.a);
        if (!all(isfinite(uv)) || any(uv < float2(0.0f)) || any(uv > float2(1.0f)))
            uv = undistortedUV;
        else if ((cfg & kMaterialFlagUseRefractionEdgeCheck) != 0u)
        {
            // Device depth: a nearer occluder at the distorted sample must
            // not bleed into the particle.
            float sceneZ = standardSceneDepth.SampleLevel(sceneColorSampler, uv, 0);
            if (!isfinite(sceneZ) || sceneZ < input.positionH.z - 1.0e-3f)
                uv = undistortedUV;
        }
    }
    return sceneColorInput.SampleLevel(sceneColorSampler, uv, 0).rgb;
}

[shader("fragment")]
float4 psMain(StandardParticleVertex input) : SV_TARGET
{
    TranslucentMaterial material =
        loadTranslucentMaterial(BINDLESS_SCENE_OBJECTS(input.objectId).materialID);
    uint diffuseTexture = material.tex[0];
    bool smoothHalo = gPushConstants.blendMode == kBlendModeAdd &&
        (material.materialConfig & kMaterialFlagSmoothHalo) != 0u;

    float4 textureSample = float4(0.0f, 0.0f, 0.0f, 1.0f);
    if (!smoothHalo && diffuseTexture != kInvalidTextureIndex)
        textureSample = sampleBindless2D(diffuseTexture, input.uv);
    float4 source = smoothHalo
        ? smoothHaloLinearSample(input.uv, input.color)
        : translucentLinearSample(textureSample, input.color, gPushConstants.blendMode,
            (material.materialConfig & kMaterialFlagDiffuseIsMask) != 0u);
    // HPL3 Mul particles (all heat-refraction emitters): vertex alpha weights the
    // multiply toward neutral white, so fading colours (rgb 0 at alpha 0) do not
    // darken the scene.
    if (gPushConstants.blendMode == kBlendModeMul)
        source.rgb = lerp(float3(1.0f), source.rgb, saturate(input.color.a));

    // The environment vertex path already supplies distance fade and lighting.
    // Retail uses a simple textured colour here, without transparent-material fog.
    if (gPushConstants.environment != 0u)
        return encodeBlendOutputLinear(kBlendModeAlpha,
            encodeStandardBlendSource(kBlendModeAlpha, source));

    float3 worldPosition = mul(gPerFrame.invViewMat,
                               float4(input.viewPos, 1.0f)).xyz;
    FogResult fog = clearFog();
    if (gPerFrame.fogEnabled != 0u || gPerFrame.fogAreaCount != 0u)
        fog = computeFog(worldPosition, gPerFrame.posW, true);

    // DepthTest=false materials (torch halos, nodepth fog) ignore scene depth
    // entirely, as the legacy renderer did; only depth-tested sprites soften
    // where they meet geometry.
    // Fog tints the prepared source per blend mode (translucentApplyFog).
    float opacity = gPushConstants.sceneAlpha *
                    saturate(material.particleOpacityScale);
    float lightLevel = 1.0f;
    uint probe = gPushConstants.lightProbeIndex;
    if ((material.materialConfig & kMaterialFlagAffectedByLightLevel) != 0u &&
        probe != kLightLevelProbeNone)
    {
        // Retail GetLightLevelAtBV: luminance of the light reaching the
        // emitter, each light's distance term halved.
        float3 rgb = probe == kLightLevelProbePending ? float3(0) : gLightLevelProbes[probe].irradiance;
        rgb = select(isfinite(rgb), max(rgb, 0.0f), float3(0));
        lightLevel = saturate(0.5f * dot(rgb, float3(0.2126f, 0.7153f, 0.0721f)));
    }
    lightLevel *= max(material.particleBrightnessScale, 0.0f);

    if (!particleContributes(gPushConstants.blendMode, source, opacity, lightLevel))
        discard;
    if (translucentHasSoftFade(material))
    {
        float deviceDepth = standardSceneDepth.Load(int3(int2(input.positionH.xy), 0)).r;
        float sceneDepth = translucentLinearDepth(deviceDepth, gPerFrame.zNear,
            gPerFrame.zFar, gPerFrame.orthographicCamera != 0u);
        opacity *= translucentSoftFade(material, -input.viewPos.z, sceneDepth,
                                       source.a * opacity, gPerFrame.zNear);
    }
    else if (opacity <= 0.01f)
        discard;

    float4 modulated = applyBlendModulation(gPushConstants.blendMode, source, opacity, lightLevel);
    modulated = encodeStandardBlendSource(gPushConstants.blendMode, modulated);
    modulated.rgb = translucentApplyFog(gPushConstants.blendMode, modulated.rgb * fog.absorption,
                                        fog.visibility, fog.color, material.fogWeight);
    float4 result = encodeBlendOutputLinear(gPushConstants.blendMode, modulated);
    float focus = translucentFocusWeight(-input.viewPos.z, gPushConstants.focusEnd,
                                         gPushConstants.focusScale);
    if (gPushConstants.refractive != 0u)
    {
        // The copy at this pixel is the destination the hardware blend would
        // have read (before this emitter's own quads).
        float3 refracted = standardParticleRefracted(input, material);
        // Heat haze blends by its mask below, which carries the focus weight.
        if (gPushConstants.blendMode != kBlendModeMul && focus < 1.0f)
        {
            result = translucentFadeEncoded(gPushConstants.blendMode, result, focus);
            float3 undistorted = sceneColorInput.SampleLevel(
                sceneColorSampler, input.positionH.xy * gPerFrame.viewTexel, 0).rgb;
            refracted = lerp(undistorted, refracted, focus);
        }
        float3 composed = standardParticleRefractionCompose(
            gPushConstants.blendMode, result.rgb, result.a, refracted);
        if (!all(isfinite(composed)))
            discard;
        // Heat haze (Mul): the diffuse is white and only its alpha holds the
        // shape. Retail ignores it and overwrites the whole quad, so a tinted
        // system or overlapping quads show as squares. Blend by it instead;
        // the gain keeps the thin parts of the shape visible.
        if (gPushConstants.blendMode == kBlendModeMul)
        {
            float mask = saturate(textureSample.a * 4.0f) * focus;
            return float4(composed * mask, mask);
        }
        return float4(composed, 1.0f);
    }
    return translucentFadeEncoded(gPushConstants.blendMode, result, focus);
}
