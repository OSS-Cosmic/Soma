#pragma once
#include "BindlessAccess.h"

// SOMA projectedUV: world-space triplanar mapping for DiffuseMaterial
// (kMaterialFlagProjectedUV), ported from the retail
// deferred_projected_uv_{vtx,frag} pair.
//
//   uvw     = world position; each projection divides by its scale
//             (meters per tile): side xy / zy, top / bottom xz.
//   w       = |N|; w = max(0, w - max(w) * hardness); w /= sum(w)
//   bottom  = N.y < 0 picks the Bottom set for the Y projection (Top when
//             no bottom texture is bound).
//   normal  = blended tangent-space normal through a blended per-axis
//             tangent frame (retail vTangent{X,Y,Z} / vBinormal{X,Y,Z}).
//   With NormalMapBlendImpact > 0 the diffuse / specular weights are
//   recomputed from lerp(|N|, |mappedN|, impact), as retail did.
//
// Side set = tex[0] diffuse, tex[1] normal, tex[3] specular. Each renderer
// samples with its own LOD scheme, chosen by ProjectedLod.

import SceneTypes;
import NormalMap;
import bindless;

static const uint kProjLodGrad  = 0u;  // explicit world-position derivatives
static const uint kProjLodCone  = 1u;  // ray-cone world footprint
static const uint kProjLodLevel = 2u;  // fixed mip level

public struct ProjectedLod
{
    public uint   mode;
    public float3 dPdx;            // Grad
    public float3 dPdy;            // Grad
    public float  footprintW;      // Cone: world footprint diameter (<= 0: use lodBase)
    public float  lodBase;         // Cone fallback lodBase / Level mip
};

public ProjectedLod projectedLodGrad(float3 dPdx, float3 dPdy)
{
    ProjectedLod l = {};
    l.mode = kProjLodGrad;
    l.dPdx = dPdx;
    l.dPdy = dPdy;
    return l;
}

public ProjectedLod projectedLodCone(float footprintW, float fallbackLodBase)
{
    ProjectedLod l = {};
    l.mode = kProjLodCone;
    l.footprintW = footprintW;
    l.lodBase = fallbackLodBase;
    return l;
}

public ProjectedLod projectedLodLevel(float mip)
{
    ProjectedLod l = {};
    l.mode = kProjLodLevel;
    l.lodBase = mip;
    return l;
}

public bool materialIsProjected(DiffuseMaterial m)
{
    return (m.materialConfig & kMaterialFlagProjectedUV) != 0u;
}

public float3 projectedBlendWeights(float3 n, float hardness)
{
    float3 w = abs(n);
    w = max(float3(0.0f), w - max(w.x, max(w.y, w.z)) * hardness);
    return w / max(dot(float3(1.0f), w), 1.0e-6f);
}

float4 projSample(uint idx, float2 p, float2 pdx, float2 pdy, float scale, ProjectedLod lod)
{
    float inv = 1.0f / scale;
    float2 uv = p * inv;
    if (lod.mode == kProjLodCone)
    {
        float base = lod.footprintW > 0.0f ? log2(lod.footprintW * abs(inv)) : lod.lodBase;
        return sampleBindless2DCone(idx, uv, base);
    }
    if (lod.mode == kProjLodLevel)
        return sampleBindless2DLevel(idx, uv, lod.lodBase);
    return sampleBindless2DGrad(idx, uv, pdx * inv, pdy * inv);
}

// Y-projection texture + scale: bottom set below the horizon when bound,
// else top, else the side texture.
void projYTexture(DiffuseMaterial m, uint sideTex, uint topTex, uint bottomTex, bool bottom,
                  out uint tex, out float scale)
{
    if (bottom && bottomTex != kInvalidTextureIndex)
    {
        tex = bottomTex; scale = m.projScaleBottom;
    }
    else if (topTex != kInvalidTextureIndex)
    {
        tex = topTex; scale = m.projScaleTop;
    }
    else
    {
        tex = sideTex; scale = m.projScaleSide;
    }
}

float4 projPlanar(DiffuseMaterial m, uint sideTex, uint topTex, uint bottomTex,
                  float3 uvw, float3 w, bool bottom, ProjectedLod lod)
{
    float4 r = float4(0.0f);
    if (w.z > 0.0f)
        r += projSample(sideTex, uvw.xy, lod.dPdx.xy, lod.dPdy.xy, m.projScaleSide, lod) * w.z;
    if (w.x > 0.0f)
        r += projSample(sideTex, uvw.zy, lod.dPdx.zy, lod.dPdy.zy, m.projScaleSide, lod) * w.x;
    if (w.y > 0.0f)
    {
        uint tex; float scale;
        projYTexture(m, sideTex, topTex, bottomTex, bottom, tex, scale);
        r += projSample(tex, uvw.xz, lod.dPdx.xz, lod.dPdy.xz, scale, lod) * w.y;
    }
    return r;
}

float3 projPlanarNormal(DiffuseMaterial m, float3 uvw, float3 w, bool bottom, ProjectedLod lod)
{
    uint cfg = m.materialConfig;
    float3 n = float3(0.0f);
    bool sideBC5 = (cfg & kMaterialFlagNormalMapBC5) != 0u;
    if (w.z > 0.0f)
        n += decodeNormalMap(projSample(m.tex[1], uvw.xy, lod.dPdx.xy, lod.dPdy.xy,
                                        m.projScaleSide, lod), sideBC5) * w.z;
    if (w.x > 0.0f)
        n += decodeNormalMap(projSample(m.tex[1], uvw.zy, lod.dPdx.zy, lod.dPdy.zy,
                                        m.projScaleSide, lod), sideBC5) * w.x;
    if (w.y > 0.0f)
    {
        uint tex; float scale;
        projYTexture(m, m.tex[1], m.projTopNormalTex, m.projBottomNormalTex, bottom, tex, scale);
        bool bc5 = tex == m.projBottomNormalTex ? (cfg & kMaterialFlagProjBottomNormalMapBC5) != 0u
                 : tex == m.projTopNormalTex    ? (cfg & kMaterialFlagProjTopNormalMapBC5) != 0u
                 : sideBC5;
        n += decodeNormalMap(projSample(tex, uvw.xz, lod.dPdx.xz, lod.dPdy.xz, scale, lod), bc5) * w.y;
    }
    return n;
}

// Retail per-axis tangent frame, blended by the projection weights.
void projTangentFrame(float3 n, float3 w, out float3 T, out float3 B)
{
    float3 a = abs(n);
    float3 tX = float3(-n.z, -n.y, a.x),  bX = float3(n.y, -a.x, n.z);
    float3 tY = float3(a.y, -n.z, -n.x),  bY = float3(n.z, n.x, -a.y);
    float3 tZ = float3(a.z, -n.x, -n.y),  bZ = float3(n.y, -a.z, n.x);
    T = tX * w.x + tY * w.y + tZ * w.z;
    B = bX * w.x + bY * w.y + bZ * w.z;
    T = dot(T, T) > 1.0e-12f ? normalize(T) : float3(1.0f, 0.0f, 0.0f);
    B = dot(B, B) > 1.0e-12f ? normalize(B) : float3(0.0f, 0.0f, 1.0f);
}

public struct ProjectedSurface
{
    public float3 albedo;      // linear (Diffuse* are sRGB-decoded)
    public float2 specular;    // packed spec map .xy (intensity, gloss)
    public bool   hasSpecular;
    public float3 normalW;     // normal-mapped world normal
};

// vertexNormalW: interpolated (smooth) world-space vertex normal.
// Set useGivenNormal to skip the normal-map lookup and steer the
// NormalMapBlendImpact weights with an already mapped givenNormalW
// (the Standard light resolve reads the G-buffer shading normal).
public ProjectedSurface evalProjectedSurface(DiffuseMaterial m, float3 posW, float3 vertexNormalW,
                                             ProjectedLod lod, bool applyNormalMap = true,
                                             bool useGivenNormal = false,
                                             float3 givenNormalW = float3(0.0f),
                                             bool sampleAlbedo = true)
{
    ProjectedSurface s;
    float3 N = dot(vertexNormalW, vertexNormalW) > 1.0e-12f ? normalize(vertexNormalW)
                                                            : float3(0.0f, 1.0f, 0.0f);
    float3 w = projectedBlendWeights(N, m.projBlendHardness);
    bool bottom = N.y < 0.0f;

    s.normalW = N;
    if (useGivenNormal)
    {
        s.normalW = givenNormalW;
    }
    else if (applyNormalMap && (m.materialConfig & kMaterialFlagEnableNormal) != 0u &&
             m.tex[1] != kInvalidTextureIndex)
    {
        float3 T, B;
        projTangentFrame(N, w, T, B);
        float3 nTS = projPlanarNormal(m, posW, w, bottom, lod);
        float3 nW = nTS.x * T + nTS.y * B + nTS.z * N;
        s.normalW = dot(nW, nW) > 1.0e-12f ? normalize(nW) : N;
    }

    if (m.projNormalMapBlendImpact > 0.0f)
    {
        w = projectedBlendWeights(lerp(abs(N), abs(s.normalW), m.projNormalMapBlendImpact),
                                  m.projBlendHardness);
        bottom = s.normalW.y < 0.0f;
    }

    s.albedo = (!sampleAlbedo || m.tex[0] == kInvalidTextureIndex)
        ? float3(0.5f)
        : projPlanar(m, m.tex[0], m.projTopDiffuseTex, m.projBottomDiffuseTex,
                     posW, w, bottom, lod).rgb;

    s.hasSpecular = (m.materialConfig & kMaterialFlagEnableSpecular) != 0u &&
                    m.tex[3] != kInvalidTextureIndex;
    s.specular = s.hasSpecular
        ? projPlanar(m, m.tex[3], m.projTopSpecularTex, m.projBottomSpecularTex,
                     posW, w, bottom, lod).xy
        : float2(0.0f);
    return s;
}
