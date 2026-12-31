#include "BindlessAccess.h"
// Raster-only Standard billboard/beam/particle pass.

#include "../HostDefinitions.h"
#include "../ToneMapCurve.h" // kRetailSceneBufferScale

import bindless;
import GeometryStream;
import Particle.ParticleFade;
import SceneTypes;
import PerFrame.resource;
import MaterialRaster;
import Fog;
import BlendModes;
import TranslucentFade;
import StandardLighting;
import StandardLightLevel;

[vk::binding(0, 2)] Texture2D<float> standardSceneDepth;
// Refraction source, shared with the mesh translucent pass. The host refreshes
// it when a draw would show that it is out of date (RefractionCopyTracker).
[vk::binding(1, 2)] Texture2D<float4> sceneColorInput;
[vk::binding(2, 2)] SamplerState sceneColorSampler;

struct StandardParticleVertex
{
    float3 viewPos : VIEWPOS;
    float2 uv : TEXCRD;
    float4 color : COLOR;
    nointerpolation uint objectId : OBJECTID;
    nointerpolation float lightLevel : LIGHTLEVEL; // of the whole emitter; environment: of the particle
    float4 positionH : SV_POSITION;
};

struct StandardParticlePushConstants
{
    uint blendMode;
    float sceneAlpha;
    // Material DepthTest; zero skips the soft-depth fade (legacy nodepth sprites).
    // Nonzero: drawn with psRefract. 1 composeRefraction, 2 composeRefractionReplace.
    uint refractive;
    uint environment;
    float focusEnd;
    float focusScale;
    // Emitter centre, where its light level is measured. Scalars only: a float3
    // would be 16-aligned on some backends.
    float centreX;
    float centreY;
    float centreZ;
    uint lightGrid; // kStandardLightGrid*
    uint measureLight; // nonzero: AffectedByLightLevel, or AffectedByLight of the environment field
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
    // Not interpolated: a triangle reads its first vertex, so only that one
    // measures. The draw is a triangle list pulled by vertexId.
    result.lightLevel = 1.0f;
    if (gPushConstants.measureLight != 0u && vertexId % 3u == 0u)
    {
        const bool environment = gPushConstants.environment != 0u;
        float3 centre = float3(gPushConstants.centreX, gPushConstants.centreY, gPushConstants.centreZ);
        if (environment && object.posHandle != 0ull)
        {
            // The field spans many metres, so each particle is lit where it is.
            // Its centre, not this corner: both triangles must agree. Quads are
            // four vertices, six indices (iParticleEmitter::BuildScratchGeometry).
            const uint quad = vertexId / 6u * 4u;
            const float3 a = asfloat(geometryLoad4(object.posHandle, quad * 16u)).xyz;
            const float3 b = asfloat(geometryLoad4(object.posHandle, (quad + 2u) * 16u)).xyz;
            centre = mul(object.modelMat, float4((a + b) * 0.5f, 1.0f)).xyz;
        }
        // The field surrounds the camera, where the player's own lights sit.
        result.lightLevel = standardEmitterLightLevel(centre, gPushConstants.lightGrid, environment);
    }
    result.positionH = mul(gPerFrame.projMat, viewPosition);
    return result;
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

// As translucentShade in Standard.translucent.3d.slang.
float4 particleShade(StandardParticleVertex input, bool refract, out float3 transmit)
{
    transmit = float3(1.0f);
    if (gPushConstants.environment != 0u)
        input.color.a *= input.lightLevel;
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

    // Vertex alpha already holds the distance fade and the light level.
    // Retail draws the field with deferred_base_frag: no transparent-material fog,
    // and without the x8 of its scene buffer that every other colour gets, so the
    // dust is eight times dimmer than its authored colour.
    if (gPushConstants.environment != 0u)
        return encodeBlendOutputLinear(kBlendModeAlpha,
            float4(source.rgb / kRetailSceneBufferScale, source.a));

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
    float lightLevel = input.lightLevel * max(material.particleBrightnessScale, 0.0f);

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
                                        fog.visibility, fog.color, material.fogWeight,
                                        gPerFrame.fogEnabled != 0u);
    float4 result = encodeBlendOutputLinear(gPushConstants.blendMode, modulated);
    float focus = (material.materialConfig & kMaterialFlagIgnoresDepthOfField) != 0u
        ? 1.0f : translucentFocusWeight(-input.viewPos.z, gPushConstants.focusEnd, gPushConstants.focusScale);
    if (refract)
    {
        float3 refracted = standardParticleRefracted(input, material);
        const float3 base = sceneColorInput.Load(int3(int2(input.positionH.xy), 0)).rgb;
        // Heat haze blends by its mask below, which carries the focus weight.
        if (gPushConstants.blendMode != kBlendModeMul && focus < 1.0f)
        {
            result = translucentFadeEncoded(gPushConstants.blendMode, result, focus);
            refracted = lerp(base, refracted, focus);
        }
        if (!all(isfinite(refracted)) || !all(isfinite(base)))
            discard;
        // Heat haze (Mul): the diffuse is white and only its alpha holds the
        // shape. Retail ignores it and overwrites the whole quad, so a tinted
        // system or overlapping quads show as squares. Blend by it instead;
        // the gain keeps the thin parts of the shape visible.
        const float weight = gPushConstants.blendMode == kBlendModeMul
            ? saturate(textureSample.a * 4.0f) * focus : 1.0f;
        float3 composed;
        if (gPushConstants.refractive == 2u)
        {
            composeRefractionReplace(gPushConstants.blendMode, result, refracted, weight,
                                     composed, transmit);
        }
        else
        {
            composeRefraction(gPushConstants.blendMode, result, base, refracted, composed, transmit);
            composed *= weight;
            transmit = lerp(float3(1.0f), transmit, weight);
        }
        if (!all(isfinite(composed)) || !all(isfinite(transmit)))
            discard;
        return float4(composed, 1.0f);
    }
    return translucentFadeEncoded(gPushConstants.blendMode, result, focus);
}

[shader("fragment")]
float4 psMain(StandardParticleVertex input) : SV_TARGET
{
    float3 transmit;
    return particleShade(input, false, transmit);
}

// Refractive emitters: dual-source blending, ONE / SRC1_COLOR (BLEND_REFRACT).
struct RefractOutput
{
    [[vk::location(0), vk::index(0)]] float4 add : SV_TARGET0;
    [[vk::location(0), vk::index(1)]] float4 transmit : SV_TARGET1;
};

[shader("fragment")]
RefractOutput psRefract(StandardParticleVertex input)
{
    RefractOutput o;
    float3 transmit;
    o.add = particleShade(input, true, transmit);
    o.transmit = float4(transmit, 1.0f);
    return o;
}
