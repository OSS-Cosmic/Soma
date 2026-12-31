#pragma once
#include "BindlessAccess.h"

// Shared vertex-stream and transform helpers for the Standard raster paths.
// Missing streams deliberately have the same safe defaults in every path.
#include "Constants.h"
import PerFrame.resource;
import bindless;
import GeometryStream;
import Utils.Color.ColorHelpers;
import SceneTypes;
#include "../ForceField.slang"

public struct StandardRasterVertex
{
    public float3 position;
    public float3 normal;
    public float4 tangent;
    public float2 uv;
    public float3 tint;     // per-plant colour, white for ordinary meshes
    public float fade;      // undergrowth distance fade, 1 for ordinary meshes
};

float3 rotateByQuaternion(float4 q, float3 v)
{
    return v + 2.0f * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

// Undergrowth: vertexID walks the copies, each drawn twice with the second
// pass wound the other way (retail draws plants without culling). Follows
// deferred_undergrowth_gbuffer_vtx.hpsl; uv.z of the mesh is the wind weight.
StandardRasterVertex fetchInstancedVertex(UniformObject obj, uint vertexID, bool previousFrame)
{
    uint corners = obj.instanceVertexCount;
    uint record = (vertexID / (corners * 2u)) * 80u;
    uint corner = vertexID % (corners * 2u);
    if (corner >= corners)
    {
        corner -= corners;
        corner += 2u - 2u * (corner % 3u);
    }
    uint index = obj.indexHandle != 0ull ? geometryLoad(obj.indexHandle, corner * 4u) : corner;
    float3 position = asfloat(geometryLoad4(obj.posHandle, index * 16u)).xyz;
    float3 uv = asfloat(geometryLoad3(obj.uv0Handle, index * 12u));
    float4 plantPosition = asfloat(geometryLoad4(obj.instanceHandle, record));
    float4 plantRotation = asfloat(geometryLoad4(obj.instanceHandle, record + 16u));
    float4 plantSize = asfloat(geometryLoad4(obj.instanceHandle, record + 32u));
    float4 plantColor = asfloat(geometryLoad4(obj.instanceHandle, record + 48u));
    float4 plantUp = asfloat(geometryLoad4(obj.instanceHandle, record + 64u));

    StandardRasterVertex v;
    v.position = rotateByQuaternion(plantRotation, position) * plantSize.xyz + plantPosition.xyz;
    float time = previousFrame ? obj.forceFieldConfig.w : obj.forceFieldConfig.y;
    // One force field gets a phase per plant, several share theirs.
    float phase = obj.forceFieldConfig.z == 1.0f ? plantColor.w * 6.28f : 0.0f;
    float3 offset = swayWorldOffset(obj, v.position, time) +
                    forceFieldWorldOffset(obj, v.position, time + phase);
    offset *= uv.z;
    offset.y -= length(offset.xz); // keep the length instead of stretching
    v.position += offset;

    v.normal = normalize(plantUp.xyz + offset);
    float3 axis = abs(v.normal.x) < 0.9f ? float3(1, 0, 0) : float3(0, 0, 1);
    v.tangent = float4(normalize(cross(axis, v.normal)), 1.0f);
    float row = floor(plantUp.w / obj.instanceParams.x);
    v.uv = (uv.xy + float2(plantUp.w - row * obj.instanceParams.x, row)) / obj.instanceParams.xy;
    v.tint = plantColor.xyz;

    // Tips go first, at a distance that differs per plant.
    float fadeLength = max(obj.instanceParams.w - obj.instanceParams.z, 1.0e-3f) * (plantColor.w * 0.75f + 0.25f);
    float fadeStart = obj.instanceParams.z - fadeLength * uv.z;
    v.fade = 1.0f - saturate((distance(v.position, gPerFrame.posW) - fadeStart) / fadeLength);
    return v;
}

public uint standardRasterVertexIndex(UniformObject obj, uint vertexID)
{
    return obj.indexHandle != 0ull
        ? geometryLoad(obj.indexHandle, vertexID * 4u)
        : vertexID;
}

public StandardRasterVertex fetchStandardRasterVertex(UniformObject obj, uint vertexID)
{
    if (obj.instanceVertexCount != 0u) return fetchInstancedVertex(obj, vertexID, false);
    uint index = standardRasterVertexIndex(obj, vertexID);
    StandardRasterVertex v;
    v.tint = (obj.renderFlags & kObjectFlagParticle) != 0u && obj.colorHandle != 0ull
        ? asfloat(geometryLoad4(obj.colorHandle, index * 16u)).rgb
        : float3(1.0f);
    v.fade = 1.0f;
    v.position = obj.posHandle != 0ull
        ? asfloat(geometryLoad4(obj.posHandle, index * 16u)).xyz
        : float3(0.0f);
    v.normal = obj.normalHandle != 0ull
        ? asfloat(geometryLoad3(obj.normalHandle, index * 12u))
        : float3(0.0f, 0.0f, 1.0f);
    v.tangent = obj.tangentHandle != 0ull
        ? asfloat(geometryLoad4(obj.tangentHandle, index * 16u))
        : float4(0.0f, 0.0f, 0.0f, 1.0f);
    v.uv = obj.uv0Handle != 0ull
        ? asfloat(geometryLoad3(obj.uv0Handle, index * 12u)).xy
        : float2(0.0f);
    v.position += vertexMotionOffset(obj, v.position, v.uv, false);
    return v;
}

// Particle vertices follow the camera through modelMat. Last frame's matrix would
// pin them to the screen, so they count as standing still in the world.
public float4x4 standardRasterPreviousModel(UniformObject obj)
{
    return (obj.renderFlags & kObjectFlagParticle) != 0u ? obj.modelMat : obj.prevModelMat;
}

// Local position the vertex had last frame, for motion vectors.
public float3 standardRasterPreviousPosition(UniformObject obj, uint vertexID, float3 currentPosition)
{
    if (!hasVertexMotion(obj)) return currentPosition;
    if (obj.instanceVertexCount != 0u) return fetchInstancedVertex(obj, vertexID, true).position;
    uint index = standardRasterVertexIndex(obj, vertexID);
    float3 position = obj.posHandle != 0ull ? asfloat(geometryLoad4(obj.posHandle, index * 16u)).xyz : float3(0.0f);
    float2 uv = obj.uv0Handle != 0ull ? asfloat(geometryLoad3(obj.uv0Handle, index * 12u)).xy : float2(0.0f);
    return position + vertexMotionOffset(obj, position, uv, true);
}

// Undergrowth cutout: the diffuse alpha times the distance fade, at retail's
// threshold (deferred_undergrowth_gbuffer_frag.hpsl).
public bool instancedAlphaTest(DiffuseMaterial material, float2 uv, float fade)
{
    return sampleBindless2D(material.tex[0], uv).a * fade < 0.25f;
}

public float3 standardSafeNormalize(float3 value, float3 fallback)
{
    float l2 = dot(value, value);
    return isfinite(l2) && l2 > 1.0e-12f ? value * rsqrt(l2) : fallback;
}

public float3 standardOrthoTangent(float3 normal)
{
    float3 axis = abs(normal.z) < 0.999f
        ? float3(0, 0, 1) : float3(0, 1, 0);
    return standardSafeNormalize(cross(axis, normal), float3(1, 0, 0));
}

public float3 standardViewNormal(UniformObject obj, float3 normal)
{
    // invModelMat contains inverse rows; transpose is required for the
    // inverse-transpose normal transform. Keep this unnormalized until after
    // interpolation so raster and reconstructed normals use identical math.
    float3 worldNormal = mul(transpose((float3x3)obj.invModelMat), normal);
    return mul(gPerFrame.viewMat, float4(worldNormal, 0.0f)).xyz;
}

public void standardViewBasis(UniformObject obj, float3 normal, float4 tangent,
                              out float3 viewNormal, out float3 viewTangent,
                              out float3 viewBitangent)
{
    // Enhanced solid_diffuse.vert.fsl reference: transform N, T, and
    // cross(T,N) with the inverse-transpose normal matrix, then normalize
    // each result independently at the vertex. Do not Gram-Schmidt authored
    // tangent data; its orientation is part of the material contract.
    float3x3 normalMat = transpose((float3x3)obj.invModelMat);
    float3 localN = standardSafeNormalize(normal, float3(0, 0, 1));
    float3 localT = tangent.xyz;
    // tangent.w is the handedness: -1 where the UVs are mirrored. SOMA's vertex
    // shaders use cross(T, N) * w; without it the normal map's Y is inverted
    // there, which shows as a seam where mirrored halves meet.
    // A missing/invalid tangent gets one deterministic finite tangent, and B
    // is always derived from that same T and N before the inverse transpose.
    localT = standardSafeNormalize(localT, standardOrthoTangent(localN));
    float3 localB = cross(localT, localN) * (tangent.w < 0.0f ? -1.0f : 1.0f);
    float3 fallbackN = float3(0, 0, 1);
    float3 n = standardSafeNormalize(mul(normalMat, localN), fallbackN);
    float3 t = standardSafeNormalize(mul(normalMat, localT), standardOrthoTangent(n));
    float3 b = standardSafeNormalize(mul(normalMat, localB), standardOrthoTangent(n));
    viewNormal = standardSafeNormalize(mul((float3x3)gPerFrame.viewMat, n), float3(0, 0, 1));
    viewTangent = standardSafeNormalize(mul((float3x3)gPerFrame.viewMat, t), standardOrthoTangent(viewNormal));
    viewBitangent = standardSafeNormalize(mul((float3x3)gPerFrame.viewMat, b), standardOrthoTangent(viewNormal));
}

public float2 standardTransformUV(UniformObject obj, float2 uv)
{
    return mul(obj.uvMat, float4(uv, 0.0f, 1.0f)).xy;
}

// Legacy solid_diffuse.frag.fsl cube-map reflection. The enhanced deferred
// renderer adds cube x Fresnel (x cube alpha) to the diffuse texel in display
// space and stores it in an RGBA8 target, so the sum clamps at 1 and is then
// lit like the rest of the albedo. The bindless cube view is not sRGB-decoded
// (the Standard translucent pass decodes it), while tex[0] arrives linear.
float3 standardSolidCubeReflectionImpl(DiffuseMaterial material, float3 albedo,
                                       float3 positionW, float3 shadingNormalV,
                                       float2 uv, bool explicitFootprint,
                                       float2 uvDx, float2 uvDy)
{
    if ((material.materialConfig & kMaterialFlagEnableCubeMap) == 0u ||
        material.cubeMapTextureIndex == kInvalidTextureIndex)
        return albedo;
    float3 eyeV = standardSafeNormalize(mul(gPerFrame.viewMat, float4(positionW, 1.0f)).xyz,
                                        float3(0.0f, 0.0f, -1.0f));
    float3 dirW = mul((float3x3)gPerFrame.invViewRotationMat, reflect(eyeV, shadingNormalV));
    float4 reflection = explicitFootprint
        ? BINDLESS_TEXCUBE(NonUniformResourceIndex(material.cubeMapTextureIndex))
              .SampleLevel(BINDLESS_MATERIAL_SAMPLER, dirW, 0.0f)
        : BINDLESS_TEXCUBE(NonUniformResourceIndex(material.cubeMapTextureIndex))
              .Sample(BINDLESS_MATERIAL_SAMPLER, dirW);
    if ((material.materialConfig & kMaterialFlagEnableCubeMapAlpha) != 0u &&
        material.tex[7] != kInvalidTextureIndex)
    {
        float4 envAlpha = explicitFootprint ? sampleBindless2DGrad(material.tex[7], uv, uvDx, uvDy)
                                            : sampleBindless2D(material.tex[7], uv);
        reflection *= (material.materialConfig & kMaterialFlagIsCubeMapAlphaSingleChannel) != 0u
                          ? envAlpha.r : envAlpha.a;
    }
    float eDotN = max(dot(-eyeV, shadingNormalV), 0.0f);
    float fresnel = max(material.frenselBias + (1.0f - material.frenselBias) *
                        pow(max(abs(1.0f - eDotN), 1.0e-6f), material.frenselPow), 0.0f);
    return sRGBToLinear(saturate(linearToSRGB(albedo) + reflection.rgb * fresnel));
}

public float3 standardSolidCubeReflection(DiffuseMaterial material, float3 albedo,
                                          float3 positionW, float3 shadingNormalV,
                                          float2 uv)
{
    return standardSolidCubeReflectionImpl(material, albedo, positionW, shadingNormalV, uv,
                                           false, float2(0.0f), float2(0.0f));
}

public float3 standardSolidCubeReflectionGrad(DiffuseMaterial material, float3 albedo,
                                              float3 positionW, float3 shadingNormalV,
                                              float2 uv, float2 uvDx, float2 uvDy)
{
    return standardSolidCubeReflectionImpl(material, albedo, positionW, shadingNormalV, uv,
                                           true, uvDx, uvDy);
}

// Legacy enhanced deferred parallax (deferred_common.h.fsl ParallaxAdvance:
// 32-step search plus contact refinement, heightMapScale x
// PARALLAX_MULTIPLIER 0.7). Inputs are view space, like the legacy
// solid_diffuse vertex outputs. The legacy search loops are unbounded; these
// stop at the step count so a degenerate height field or basis can never hang
// the device. Gradients come from the unshifted UV so sampling inside the
// loops stays well defined.
static const float kStandardParallaxMultiplier = 0.7f;
static const uint kStandardParallaxSteps = 32u;

float standardParallaxDepth(DiffuseMaterial material, float2 uv, float2 dUVdx, float2 dUVdy)
{
    float4 s = sampleBindless2DGrad(material.tex[4], uv, dUVdx, dUVdy);
    return (material.materialConfig & kMaterialFlagIsHeightMapSingleChannel) != 0u ? s.r : s.a;
}

public float2 standardParallaxUV(DiffuseMaterial material, float2 uv, float3 positionV,
                                 float3 normalV, float3 tangentV, float3 bitangentV,
                                 float2 dUVdx, float2 dUVdy)
{
    if ((material.materialConfig & kMaterialFlagEnableHeight) == 0u ||
        material.tex[4] == kInvalidTextureIndex)
        return uv;
    float heightMapScale = material.heightMapScale * kStandardParallaxMultiplier;
    // Legacy GetNormalizedDepth yields 0 for a collapsed depth range.
    if (!(heightMapScale > 0.0001f))
        return uv;
    // cross(T, N) * w points against the texture's V, so the offset needs its
    // negative. SOMA's px_vTangentEyePos.y is inverted for the same reason.
    float3 dirToCameraTS = float3(dot(tangentV, positionV), -dot(bitangentV, positionV),
                                  dot(normalV, positionV));
    float lengthTS = length(dirToCameraTS);
    if (!(lengthTS > 1.0e-6f))
        return uv;
    dirToCameraTS /= lengthTS;
    // Legacy divides by z unguarded; grazing views have no meaningful march.
    if (!(abs(dirToCameraTS.z) > 1.0e-3f))
        return uv;

    float step = 1.0f / float(kStandardParallaxSteps);
    float3 delta = -dirToCameraTS * heightMapScale * (1.0f / dirToCameraTS.z) * step;
    float3 parallaxOffset = float3(0.0f, 0.0f, 0.0f);
    float currentStep = 0.0f;
    float currentSample = standardParallaxDepth(material, uv, dUVdx, dUVdy);
    float prevSample = currentSample;
    [loop]
    for (uint i = 0u; i <= kStandardParallaxSteps && currentSample > currentStep; ++i)
    {
        currentStep += step;
        parallaxOffset += delta;
        prevSample = currentSample;
        currentSample = max(standardParallaxDepth(material, uv + parallaxOffset.xy,
                                                  dUVdx, dUVdy), 0.0f);
    }
    if (currentStep > 0.0f)
    {
        // Contact refinement: roll back one step and re-march it at step^2.
        parallaxOffset -= delta;
        currentStep -= step;
        currentSample = prevSample;
        float3 adjustedDelta = delta * step;
        float adjustedStep = step * step;
        [loop]
        for (uint i = 0u; i <= kStandardParallaxSteps && currentSample > currentStep; ++i)
        {
            currentStep += adjustedStep;
            parallaxOffset += adjustedDelta;
            currentSample = max(standardParallaxDepth(material, uv + parallaxOffset.xy,
                                                      dUVdx, dUVdy), 0.0f);
        }
    }
    if (parallaxOffset.z > 0.0f)
        return uv;
    return uv + parallaxOffset.xy;
}
