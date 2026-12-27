#include "BindlessAccess.h"
#include "HostDefinitions.h"
// Interpolated fallback. It emits the same material inputs as reconstruction
// (albedo, world position, view normal, UV/material/object IDs) without using
// barycentrics or any ray-tracing module.
import PerFrame.resource;
import MaterialRaster;
import StandardRaster;
import SceneTypes;
import bindless;
struct V { float4 posH:SV_POSITION; float3 posW:POSW; float3 geometricNormalV:GEOMETRIC_NORMAL; float3 normalV:NORMAL; float3 tangentV:TANGENT; float3 bitangentV:BITANGENT; float2 uv:TEXCOORD0; nointerpolation uint objectID:OBJECT_ID; nointerpolation uint materialID:MATERIAL_ID; float4 curClip:CLIP; float4 prevClip:PREVCLIP; float fade:FADE; float3 tint:TINT; };
struct O { float4 albedo:SV_TARGET0; float4 position:SV_TARGET1; float4 normal:SV_TARGET2; float4 shadingNormal:SV_TARGET3; uint4 surface:SV_TARGET4; float2 velocity:SV_TARGET5; };
[shader("vertex")]
V vsMain(uint vertexID : SV_VertexID, uint drawInst : SV_InstanceID,
         uint baseInst : SV_StartInstanceLocation)
{
    uint id = drawInst + baseInst;
    UniformObject obj = BINDLESS_SCENE_OBJECTS(id);
    StandardRasterVertex vertex = fetchStandardRasterVertex(obj, vertexID);
    float4 worldPosition = mul(obj.modelMat, float4(vertex.position, 1.0f));
    V v;
    v.posH = mul(mul(gPerFrame.projMat, gPerFrame.viewMat), worldPosition);
    // curClip must be UNJITTERED: the velocity target is the unjittered
    // curUV - prevUV that FSR/NRD expect, and prevClip already uses the
    // unjittered prevProjMat. Using the jittered projMat here folds this
    // frame's Halton offset into the motion vector, which reads as
    // per-frame pixel jitter after upscaling.
    v.curClip = mul(mul(gPerFrame.unjitteredProjMat, gPerFrame.viewMat), worldPosition);
    v.prevClip = mul(mul(gPerFrame.prevProjMat, gPerFrame.prevViewMat), mul(standardRasterPreviousModel(obj), float4(standardRasterPreviousPosition(obj, vertexID, vertex.position), 1.0f)));
    v.posW = worldPosition.xyz;
    // Preserve the reference geometric-normal contract: this is the raw
    // inverse-transpose normal carried to the fragment and normalized there.
    v.geometricNormalV = standardViewNormal(obj, vertex.normal);
    standardViewBasis(obj, vertex.normal, vertex.tangent,
                      v.normalV, v.tangentV, v.bitangentV);
    v.uv = standardTransformUV(obj, vertex.uv);
    v.fade = vertex.fade;
    v.tint = vertex.tint;
    v.objectID = id;
    v.materialID = obj.materialID;
    return v;
}

[shader("pixel")]
O psMain(V v)
{
    DiffuseMaterial material = loadDiffuseMaterial(v.materialID);
    // Parallax shifts every material lookup, the alpha test included, as the
    // legacy solid_z and solid_diffuse passes both did.
    float2 uv = standardParallaxUV(material, v.uv,
                                   mul(gPerFrame.viewMat, float4(v.posW, 1.0f)).xyz,
                                   v.normalV, v.tangentV, v.bitangentV,
                                   ddx(v.uv), ddy(v.uv));
    VertexData vertexData = {};
    vertexData.posW = v.posW;
    vertexData.normalW = v.normalV;
    vertexData.texC = uv;
    if (BINDLESS_SCENE_OBJECTS(v.objectID).instanceVertexCount != 0u)
    {
        if (instancedAlphaTest(material, uv, v.fade)) discard;
    }
    else if (materialAlphaTest(vertexData, v.materialID,
                          BINDLESS_SCENE_OBJECTS(v.objectID).dissolveAmount))
        discard;

    O o;
    o.albedo = float4(sampleBindless2D(material.tex[0], uv).rgb, 1.0f);
    // SOMA detail layer (see Standard.reconstruct.3d.slang).
    float3 detailWeights = materialDetailWeights(material,
                                                 -mul(gPerFrame.viewMat, float4(v.posW, 1.0f)).z);
    float2 detailUv = materialDetailUv(material, uv);
    if (detailWeights.x > 0.0f && material.detailDiffuseTex != kInvalidTextureIndex)
        o.albedo.rgb *= detailColorMul(sampleBindless2D(material.detailDiffuseTex, detailUv).rgb,
                                       detailWeights.x);
    o.albedo.rgb *= BINDLESS_SCENE_OBJECTS(v.objectID).colorMul.rgb * v.tint; // SOMA ColorMul
    o.position = float4(v.posW, material.translucencyTex != kInvalidTextureIndex ? 2.0f : 1.0f); // as reconstruct
    // .w: UV footprint for the light resolve's texture reads (as reconstruct).
    o.normal = float4(standardSafeNormalize(v.geometricNormalV, float3(0, 0, 1)), length(ddx(v.uv)));
    float3 normalizedBasis = standardSafeNormalize(v.normalV, float3(0, 0, 1));
    float3 shadingNormal = normalizedBasis;
    bool hasNormalMap = (material.materialConfig & kMaterialFlagEnableNormal) != 0u &&
                        material.tex[1] != kInvalidTextureIndex;
    bool hasDetailNormal = detailWeights.z > 0.0f &&
                           material.detailNormalTex != kInvalidTextureIndex;
    if (hasNormalMap || hasDetailNormal)
    {
        float3 mapNormal = hasNormalMap
            ? decodeNormalMap(sampleBindless2D(material.tex[1], uv), material.materialConfig)
            : float3(0.0f, 0.0f, 1.0f);
        if (hasDetailNormal)
            mapNormal = applyDetailNormal(mapNormal, sampleBindless2D(material.detailNormalTex, detailUv),
                                          material.materialConfig, detailWeights.z);
        shadingNormal = standardSafeNormalize(mapNormal.x * v.tangentV +
                                               mapNormal.y * v.bitangentV +
                                               mapNormal.z * v.normalV, normalizedBasis);
    }
    // Derivatives outside the (per-draw uniform) branch.
    float3 posWDx = ddx(v.posW);
    float3 posWDy = ddy(v.posW);
    float2 uvDx = ddx(v.uv);
    float2 uvDy = ddy(v.uv);
    if (materialIsProjected(material))
    {
        ProjectedSurface projected = evalProjectedSurface(
            material, v.posW, mul((float3x3)gPerFrame.invViewRotationMat, v.normalV),
            projectedLodGrad(posWDx, posWDy));
        o.albedo.rgb = projected.albedo;
        shadingNormal = standardSafeNormalize(mul((float3x3)gPerFrame.viewMat, projected.normalW),
                                              normalizedBasis);
    }
    if (material.type == MATERIAL_TYPE_TERRAIN)
    {
        // SOMA terrain: per-pixel blend of the painted layers, then the cliffs
        // (as Standard.reconstruct.3d.slang). The vertex UV is world xz.
        TerrainMaterial terrain = loadTerrainMaterial(v.materialID);
        uv = v.uv;
        TerrainSurface ts = evalTerrain(terrain, uv, -mul(gPerFrame.viewMat, float4(v.posW, 1.0f)).z,
                                        terrainLodGrad(uvDx, uvDy),
                                        /*sampleAlbedo=*/true, /*sampleNormal=*/true,
                                        /*sampleSpecular=*/false);
        float3 normalV = standardSafeNormalize(ts.normalTS.x * v.tangentV +
                                               ts.normalTS.y * v.bitangentV +
                                               ts.normalTS.z * v.normalV, normalizedBasis);
        float3 normalW = mul((float3x3)gPerFrame.invViewRotationMat, normalV);
        applyTerrainCliff(terrain, v.posW, mul((float3x3)gPerFrame.invViewRotationMat, normalizedBasis),
                          posWDx, posWDy, ts.albedo, normalW);
        shadingNormal = standardSafeNormalize(mul((float3x3)gPerFrame.viewMat, normalW), normalizedBasis);
        o.albedo.rgb = ts.albedo * BINDLESS_SCENE_OBJECTS(v.objectID).colorMul.rgb * v.tint;
    }
    o.albedo.rgb = standardSolidCubeReflection(material, o.albedo.rgb, v.posW,
                                               shadingNormal, uv);
    o.shadingNormal = float4(shadingNormal, length(ddy(v.uv)));
    o.surface = uint4(v.objectID, v.materialID, asuint(uv.x), asuint(uv.y));
    float2 curUV = v.curClip.xy / v.curClip.w * float2(0.5, -0.5) + float2(0.5, 0.5);
    float2 prevUV = v.prevClip.xy / v.prevClip.w * float2(0.5, -0.5) + float2(0.5, 0.5);
    o.velocity = curUV - prevUV;
    return o;
}
