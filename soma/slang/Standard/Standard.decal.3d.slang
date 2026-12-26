#include "BindlessAccess.h"
// Standard opaque decal resolve.  This is a separate fullscreen graphics pass
// before lighting, following SOMA's deferred_gbuffer_decal_frag
// (Decal/DecalSurface.slang). It writes three targets read by the lighting:
//   0: albedo with the decals blended in (alpha preserved)
//   1: view-space shading normal with Alpha decals' normal maps blended in
//      (.w keeps the UV footprint the reconstruct pass stored there)
//   2: decal specular, premultiplied: xy = spec (intensity, gloss), w = coverage
//
// The packed surface contract is Standard.reconstruct/fallback's uint4:
//   x = gSceneObjects object slot, y = material ID, z/w = UV bits.
// The object slot's decalList is the prepared World receiver list, packed as
// (offset << 8) | count.  Thus overlap order is the stable order in that list.
// No spatial grid, Scene, Material, or ray-tracing module is used here.
import PerFrame.resource;
import SceneTypes;
import MaterialRaster;
import bindless;
import StandardDecals;
import Decal.DecalSurface;

[vk::binding(0,2)] Texture2D<float4> standardColorInput;
[vk::binding(1,2)] Texture2D<float4> standardPositionInput;
[vk::binding(2,2)] Texture2D<float4> standardNormalInput;
[vk::binding(3,2)] Texture2D<uint4>  standardSurfaceInput;
// gDecals / gObjectDecalIndices: world set (bindless.slang).
[vk::binding(6,2)] Texture2D<float4> standardShadingNormalInput;

struct DecalOut
{
    float4 color         : SV_TARGET0;
    float4 shadingNormal : SV_TARGET1;
    float4 specular      : SV_TARGET2;
};

struct V { float4 posH : SV_POSITION; float2 uv : TEXCOORD0; };

[shader("vertex")]
V vsMain(uint id : SV_VertexID)
{
    V v;
    v.uv = float2(float((id << 1) & 2), float(id & 2));
    v.posH = float4(v.uv * 2.0f - 1.0f, 0.0f, 1.0f);
    return v;
}

[shader("pixel")]
DecalOut psMain(V v)
{
    uint2 pixel = uint2(v.posH.xy);
    float4 color = standardColorInput.Load(int3(pixel, 0));
    float4 position = standardPositionInput.Load(int3(pixel, 0));
    float4 normalView = standardNormalInput.Load(int3(pixel, 0));
    float4 shadingView = standardShadingNormalInput.Load(int3(pixel, 0));
    uint4 packed = standardSurfaceInput.Load(int3(pixel, 0));
    // Derivatives are captured before any divergent return or decal-loop hit
    // test.  They remain valid while each receiver-associated decal chooses a
    // different box/atlas transform below.
    float3 positionDx = ddx(position.xyz);
    float3 positionDy = ddy(position.xyz);

    DecalOut o;
    o.color = color;
    o.shadingNormal = shadingView;
    o.specular = float4(0.0f);
    if (position.w <= 0.0f)
        return o;

    UniformObject object = BINDLESS_SCENE_OBJECTS(packed.x);
    float3 normalW = mul((float3x3)gPerFrame.invViewRotationMat,
                         normalView.xyz);
    float3 shadingW = mul((float3x3)gPerFrame.invViewRotationMat,
                          shadingView.xyz);
    bool normalTouched = false;
    float viewDepth = -mul(gPerFrame.viewMat, float4(position.xyz, 1.0f)).z;
    uint count = object.decalList & 0xffu;
    uint offset = object.decalList >> 8;
    for (uint k = 0u; k < count; ++k)
    {
        GpuDecal decal = gDecals[gObjectDecalIndices[offset + k]];
        float3 localPosition;
        if (!standardDecalBoxHit(decal, position.xyz, normalW, localPosition))
            continue;
        // World::Compile already filtered this list by receiver category. The
        // receiverMask remains in the record for CPU/diagnostic parity but is
        // not reinterpreted against object flags that are not in the packed
        // Standard surface contract.
        if (decal.diffuseTexIndex == kInvalidTextureIndex)
            continue; // neutral fallback for every blend mode
        float3 localPositionDx = mul((float3x3)decal.invModelMat, positionDx);
        float3 localPositionDy = mul((float3x3)decal.invModelMat, positionDy);
        float2 uv, uvDx, uvDy;
        standardDecalAtlasUVGrad(decal, localPosition, localPositionDx,
                                 localPositionDy, uv, uvDx, uvDy);
        uv = decalParallaxUV(decal, uv, uvDx, uvDy, position.xyz - gPerFrame.posW, normalW);
        float4 texel = sampleBindless2DGrad(decal.diffuseTexIndex, uv,
                                            uvDx, uvDy);
        float detailWeight = decalDetailWeight(decal, viewDepth);
        float3 detail = float3(0.5f);
        if (detailWeight > 0.0f)
            detail = sampleBindless2DGrad(decal.detailTexIndex, uv * decal.detailUvMul,
                                          uvDx * decal.detailUvMul,
                                          uvDy * decal.detailUvMul).rgb;
        float4 source = decalSourceDisplay(decal, texel, detail, detailWeight);
        if (decalRejected(source))
            continue;
        color.rgb = decalBlendAlbedo(decal.blendMode, color.rgb, source);

        if (!decalWritesSurface(decal.blendMode))
            continue;
        float alpha = saturate(source.a);
        if (decal.normalTexIndex != kInvalidTextureIndex)
        {
            float3 T, B;
            decalTangentFrame(decal, normalW, T, B);
            float3 n = decalNormal(decal,
                sampleBindless2DGrad(decal.normalTexIndex, uv, uvDx, uvDy),
                normalW, T, B);
            shadingW = normalize(lerp(shadingW, n, alpha));
            normalTouched = true;
        }
        if (decal.specularTexIndex != kInvalidTextureIndex)
        {
            decalAccumulateSpecular(o.specular,
                sampleBindless2DGrad(decal.specularTexIndex, uv, uvDx, uvDy).xy, alpha);
        }
    }
    o.color = color;
    if (normalTouched)
        o.shadingNormal.xyz = normalize(mul((float3x3)gPerFrame.viewMat, shadingW));
    return o;
}
