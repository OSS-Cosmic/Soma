#pragma once
#include "BindlessAccess.h"
#include "HostDefinitions.h"

// SOMA terrain (MATERIAL_TYPE_TERRAIN): per-pixel blend of the painted
// material layers, ported from the retail terrain cache shaders
// (cache_terrain_diffuse_frag, deferred_terrain_gbuffer_frag).
//
// Starting from the base material, each layer slot i (blend layer i / 4,
// channel i % 4) with painted weight w and its diffuse alpha a (the height /
// dissolve mask that lets sand fill the rock's crevices first) does
//
//   blend = saturate((a - (1 - w)) / (a * (1 - StartFadeValue)))
//   value = lerp(value, layerValue, blend)
//
// for albedo, tangent-space normal (renormalized) and the spec map. The blended
// albedo is then squared. The per-material DetailTextureAmount (which of the 3
// terrain detail maps, how much) blends the same way; the detail maps tile in
// world xz and fade with view depth:
//
//   detail = sqrt(sum_k detailMap_k * amount_k / |amount|)
//   albedo *= lerp(1, detail * 2, fade * |amount|)^2
//
// The detail maps are sRGB, so mid-grey (about 0.25 linear) changes nothing. The terrain mesh's vertex UV is world xz, so the caller's UV
// footprint is the world footprint and each layer scales it by its tile.

import SceneTypes;
import NormalMap;
import bindless;

static const uint kTerrainLodGrad = 0u;  // explicit UV derivatives (raster)
static const uint kTerrainLodCone = 1u;  // ray-cone LOD base (rays)

public struct TerrainLod
{
    uint   mode;
    float2 dx;
    float2 dy;
    float  lodBase;
};

public TerrainLod terrainLodGrad(float2 dUVdx, float2 dUVdy)
{
    TerrainLod l;
    l.mode = kTerrainLodGrad;
    l.dx = dUVdx;
    l.dy = dUVdy;
    l.lodBase = 0.0f;
    return l;
}

public TerrainLod terrainLodCone(float lodBase)
{
    TerrainLod l;
    l.mode = kTerrainLodCone;
    l.dx = float2(0.0f);
    l.dy = float2(0.0f);
    l.lodBase = lodBase;
    return l;
}

// Sample at uv * scale with the footprint scaled to match.
float4 terrainSample(uint tex, float2 uv, float scale, TerrainLod lod)
{
    if (tex == kInvalidTextureIndex)
        return float4(0.0f, 0.0f, 0.0f, 1.0f);
    if (lod.mode == kTerrainLodGrad)
        return sampleBindless2DGrad(tex, uv * scale, lod.dx * scale, lod.dy * scale);
    return sampleBindless2DCone(tex, uv * scale, lod.lodBase + log2(max(abs(scale), 1.0e-4f)));
}

float3 terrainUnpackDetailAmount(uint packed)
{
    return float3(float(packed & 0xFFu), float((packed >> 8) & 0xFFu),
                  float((packed >> 16) & 0xFFu)) * (1.0f / 255.0f);
}

bool terrainPackedBC5(uint packed) { return (packed & (1u << 24)) != 0u; }

public bool materialIsTerrain(uint materialID)
{
    return loadMaterialHeaderTerrain(materialID).type == MATERIAL_TYPE_TERRAIN;
}

MaterialHeader loadMaterialHeaderTerrain(uint materialID)
{
    return reinterpret<MaterialHeader, MaterialDataBlob>(BINDLESS_MATERIALS(materialID));
}

public TerrainMaterial loadTerrainMaterial(uint materialID)
{
    return reinterpret<TerrainMaterial, MaterialDataBlob>(BINDLESS_MATERIALS(materialID));
}

public struct TerrainSurface
{
    public float3 albedo;      // linear
    public float3 normalTS;    // tangent space (x = +u, y = -v), normalized
    public float2 specular;    // spec-map (intensity, gloss)
    public bool   hasSpecular;
};

// uv: the terrain vertex UV (world xz). viewDepth: positive view distance (m).
public TerrainSurface evalTerrain(TerrainMaterial m, float2 uv, float viewDepth, TerrainLod lod,
                                  bool sampleAlbedo = true, bool sampleNormal = true,
                                  bool sampleSpecular = true)
{
    TerrainSurface s;
    float3 albedo = float3(0.0f);
    float3 normalTS = float3(0.0f, 0.0f, 1.0f);
    float2 spec = float2(0.0f);
    bool hasSpec = false;

    uint baseDiffuse = m.base.tex[0];
    uint baseNormal = m.base.tex[1];
    uint baseSpec = m.base.tex[3];
    if (sampleAlbedo)
        albedo = baseDiffuse != kInvalidTextureIndex
                     ? terrainSample(baseDiffuse, uv, m.baseTile, lod).rgb
                     : float3(0.5f);
    if (sampleNormal && baseNormal != kInvalidTextureIndex)
        normalTS = decodeNormalMap(terrainSample(baseNormal, uv, m.baseTile, lod),
                                   terrainPackedBC5(m.basePacked));
    if (sampleSpecular && baseSpec != kInvalidTextureIndex)
    {
        spec = terrainSample(baseSpec, uv, m.baseTile, lod).xy;
        hasSpec = true;
    }
    float3 detailAmount = terrainUnpackDetailAmount(m.basePacked);

    float2 blendUv = uv * float2(m.blendUvScaleX, m.blendUvScaleZ)
                   + float2(m.blendUvOffsetX, m.blendUvOffsetZ);
    uint slotCount = min(m.layerSlotCount, kTerrainMaxLayers);
    float4 weights = float4(0.0f);
    for (uint i = 0u; i < slotCount; ++i)
    {
        uint channel = i & 3u;
        if (channel == 0u)
        {
            uint blendTex = m.blendTex[i >> 2];
            weights = blendTex != kInvalidTextureIndex
                          ? sampleBindless2DLevel(blendTex, blendUv, 0.0f)
                          : float4(0.0f);
        }
        TerrainLayer layer = m.layers[i];
        float w = weights[channel];
        if (layer.diffuseTex == kInvalidTextureIndex || w <= 0.0f)
            continue;

        float4 layerDiffuse = terrainSample(layer.diffuseTex, uv, layer.tile, lod);
        float a = max(layerDiffuse.a, 1.0e-4f);
        float blend = saturate((a - (1.0f - w)) / (a * max(layer.oneMinusFadeStart, 1.0e-4f)));
        if (blend <= 0.0f)
            continue;

        if (sampleAlbedo)
            albedo = lerp(albedo, layerDiffuse.rgb, blend);
        if (sampleNormal)
        {
            float3 n = layer.normalTex != kInvalidTextureIndex
                           ? decodeNormalMap(terrainSample(layer.normalTex, uv, layer.tile, lod),
                                             terrainPackedBC5(layer.packed))
                           : float3(0.0f, 0.0f, 1.0f);
            normalTS = lerp(normalTS, n, blend);
        }
        if (sampleSpecular)
        {
            float2 layerSpec = layer.specularTex != kInvalidTextureIndex
                                   ? terrainSample(layer.specularTex, uv, layer.tile, lod).xy
                                   : float2(0.0f);
            spec = lerp(spec, layerSpec, blend);
            hasSpec = hasSpec || layer.specularTex != kInvalidTextureIndex;
        }
        detailAmount = lerp(detailAmount, terrainUnpackDetailAmount(layer.packed), blend);
    }

    // Retail squares the blended layers when it reads its terrain cache, on top
    // of the sRGB decode, and before the detail maps. The cliff texture is not squared.
    albedo *= albedo;

    // Terrain detail maps (world xz), faded out with view depth.
    float amountLength = length(detailAmount);
    float fade = m.detailFadeLength > 1.0e-4f
                     ? saturate(1.0f - (viewDepth - m.detailFadeStart) / m.detailFadeLength)
                     : (viewDepth <= m.detailFadeStart ? 1.0f : 0.0f);
    float detailWeight = fade * amountLength;
    if (detailWeight > 1.0e-3f && (sampleAlbedo || sampleSpecular))
    {
        float3 amount = detailAmount / (amountLength + 1.0e-4f);
        float3 detail = float3(0.0f);
        [unroll]
        for (uint k = 0u; k < 3u; ++k)
        {
            if (amount[k] > 0.0f && m.detailTex[k] != kInvalidTextureIndex)
                detail += terrainSample(m.detailTex[k], uv, m.detailScale[k], lod).rgb * amount[k];
        }
        float3 factor = lerp(float3(1.0f), sqrt(max(detail, 0.0f)) * 2.0f, saturate(detailWeight));
        albedo *= factor * factor;
    }

    s.albedo = albedo;
    s.normalTS = normalize(normalTS);
    s.specular = spec;
    s.hasSpecular = hasSpec;
    return s;
}

// Retail UseWallMapping (deferred_terrain_gbuffer_frag): on steep ground the
// cliff texture, projected along world z and x, replaces the painted layers,
// whose top-down UVs stretch there. Changes albedo and the world-space normal;
// the specular stays the layers'. posDx / posDy: world position derivatives.
public void applyTerrainCliff(TerrainMaterial m, float3 positionW, float3 vertexNormalW,
                              float3 posDx, float3 posDy, inout float3 albedo, inout float3 normalW)
{
    if (m.cliffDiffuseTex == kInvalidTextureIndex)
        return;
    float3 w = abs(vertexNormalW * float3(1.0f, m.cliffAngleMul, 1.0f));
    w = max(w - max(w.x, max(w.y, w.z)) * 0.75f, 0.0f);
    w /= max(w.x + w.y + w.z, 1.0e-6f);
    if (w.x + w.z <= 0.0f)
        return;

    float3 p = positionW * m.cliffScale;
    float3 dx = posDx * m.cliffScale;
    float3 dy = posDy * m.cliffScale;
    albedo *= w.y;
    float3 cliffNormal = float3(0.0f);
    bool hasNormal = m.cliffNormalTex != kInvalidTextureIndex;
    bool isBC5 = m.cliffNormalIsBC5 != 0u;
    if (w.z > 0.0f)
    {
        albedo += sampleBindless2DGrad(m.cliffDiffuseTex, p.xy, dx.xy, dy.xy).rgb * w.z;
        if (hasNormal)
        {
            float3 n = decodeNormalMap(sampleBindless2DGrad(m.cliffNormalTex, p.xy, dx.xy, dy.xy), isBC5);
            cliffNormal += (n.z * vertexNormalW - float3(n.x, n.y, 0.0f)) * w.z;
        }
    }
    if (w.x > 0.0f)
    {
        albedo += sampleBindless2DGrad(m.cliffDiffuseTex, p.zy, dx.zy, dy.zy).rgb * w.x;
        if (hasNormal)
        {
            float3 n = decodeNormalMap(sampleBindless2DGrad(m.cliffNormalTex, p.zy, dx.zy, dy.zy), isBC5);
            cliffNormal += (n.z * vertexNormalW - float3(0.0f, n.y, n.x)) * w.x;
        }
    }
    if (!hasNormal)
        return;

    // Overlay blend; 0.75 is how much the cliff normal map counts in retail.
    float ground = 1.0f - (1.0f - w.y) * 0.75f;
    float3 blended = lerp(cliffNormal, normalW, ground) +
                     2.0f * abs(normalW) * cliffNormal * ground * (1.0f - ground);
    float lengthSq = dot(blended, blended);
    if (lengthSq > 1.0e-8f)
        normalW = blended / sqrt(lengthSq);
}
