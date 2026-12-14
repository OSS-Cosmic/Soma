#pragma once
#include "BindlessAccess.h"

// SOMA detail layer for DiffuseMaterial (DetailDiffuse / DetailNMap units),
// ported from the retail deferred_gbuffer_solid_frag:
//
//   w        = DetailWeight_{Diffuse,Specular,Normal}
//              * saturate(1 - (viewDepth - DetailFadeStart) / fadeLength)
//   diffuse *= lerp(1, (detail.rgb - 0.5) * 2, w.x)
//   spec    *= lerp(1, (detail.rgb - 0.5) * 2, w.y)
//   nTS     += decode(detailNormal) * w.z           (caller renormalizes)
//
// The detail colour is linear data (UNORM view) and multiplies the already
// linear albedo, as the retail shader did with hardware sRGB decode on the
// base map. Each renderer samples with its own LOD scheme, so this module
// provides the weights, UV, LOD offset and the blend math; the call sites do
// the sampling (Grad in Standard, ray-cone LOD in Hybrid).

import SceneTypes;
import NormalMap;

public bool materialHasDetail(DiffuseMaterial m)
{
    return m.detailDiffuseTex != kInvalidTextureIndex ||
           m.detailNormalTex != kInvalidTextureIndex;
}

public float2 materialDetailUvMul(DiffuseMaterial m)
{
    return float2(m.detailUvMulX, m.detailUvMulY);
}

public float2 materialDetailUv(DiffuseMaterial m, float2 uv)
{
    return uv * materialDetailUvMul(m);
}

// Ray-cone LOD offset for the scaled UV (sampleBindless2DCone lodBase is the
// log2 UV-space footprint, which scales with the UV multiplier).
public float materialDetailLodOffset(DiffuseMaterial m)
{
    float2 mul = abs(materialDetailUvMul(m));
    return log2(max(max(mul.x, mul.y), 1.0e-4f));
}

// (diffuse, specular, normal) weights at a positive view-space depth (meters).
// Zero for materials without a detail layer.
public float3 materialDetailWeights(DiffuseMaterial m, float viewDepth)
{
    if (!materialHasDetail(m))
        return float3(0.0f);
    float fade = m.detailFadeLength > 1.0e-4f
                     ? saturate(1.0f - (viewDepth - m.detailFadeStart) / m.detailFadeLength)
                     : (viewDepth <= m.detailFadeStart ? 1.0f : 0.0f);
    return float3(m.detailWeightDiffuse, m.detailWeightSpecular, m.detailWeightNormal) * fade;
}

// Multiplier for a colour (albedo or specular) from a detail texel.
public float3 detailColorMul(float3 detailTexel, float weight)
{
    return lerp(float3(1.0f), (detailTexel - 0.5f) * 2.0f, weight);
}

// Tangent-space normal with the detail normal added; normalized.
public float3 applyDetailNormal(float3 baseTS, float4 detailTexel, uint materialConfig, float weight)
{
    bool bc5 = (materialConfig & kMaterialFlagDetailNormalMapBC5) != 0u;
    return normalize(baseTS + decodeNormalMap(detailTexel, bc5) * weight);
}
