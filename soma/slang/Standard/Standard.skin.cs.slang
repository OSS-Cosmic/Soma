// GPU linear-blend skinning for one skinned submesh.
//
// One thread per vertex. Reads the shared bind-pose streams of the cSubMesh
// and writes the per-entity skinned copy (cSubMeshEntity::mpDynVtxBuffer) in
// place, so every consumer -- raster vertex pulling, translucent/water passes,
// the BLAS refit -- keeps reading the same buffers it always did. Recorded by
// cGpuSkinningPass from cWorld::PrepareFrame, ahead of the BLAS refits.
//
// Mirrors the CPU path in cSubMeshEntity::UpdateGraphicsForFrame: up to four
// influences, stopping at the first zero weight; a vertex whose first weight
// is zero keeps its bind pose. Matrices are mesh-local (invWorld * boneWorld *
// boneInvBind), stored as the top three rows of cMatrixf (48 bytes per bone).

#include "../HostDefinitions.h"

// Bind pose (shared cSubMesh vertex buffer).
[vk::binding(0, 2)] ByteAddressBuffer   gSkinBindPos;
[vk::binding(1, 2)] ByteAddressBuffer   gSkinBindNormal;
[vk::binding(2, 2)] ByteAddressBuffer   gSkinBindTangent;
// 20 bytes per vertex: uint (4 x uint8 bone index, low byte first), float4 weights.
[vk::binding(3, 2)] ByteAddressBuffer   gSkinInfluences;
// 48 bytes per bone: three float4 rows of the 3x4 bone matrix.
[vk::binding(4, 2)] ByteAddressBuffer   gSkinBones;
// Skinned output (per-entity copy).
[vk::binding(5, 2)] RWByteAddressBuffer gSkinOutPos;
[vk::binding(6, 2)] RWByteAddressBuffer gSkinOutNormal;
[vk::binding(7, 2)] RWByteAddressBuffer gSkinOutTangent;

static const uint kSkinHasNormal  = 1u;
static const uint kSkinHasTangent = 2u;
static const uint kSkinInfluenceStride = 20u;
static const uint kSkinBoneStride = 48u;

struct SkinPC
{
    uint vertexCount;
    uint boneCount;
    uint posStride;     // bytes
    uint normalStride;  // bytes
    uint tangentStride; // bytes
    uint flags;         // kSkinHas*
    uint pad0;
    uint pad1;
};

[vk::push_constant]
SkinPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

float3x4 skinLoadBone(uint index)
{
    uint offset = min(index, gPushConstants.boneCount - 1u) * kSkinBoneStride;
    float4 r0 = asfloat(gSkinBones.Load4(offset));
    float4 r1 = asfloat(gSkinBones.Load4(offset + 16u));
    float4 r2 = asfloat(gSkinBones.Load4(offset + 32u));
    return float3x4(r0, r1, r2);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csMain(uint3 dtid : SV_DispatchThreadID)
{
    uint v = dtid.x;
    if (v >= gPushConstants.vertexCount || gPushConstants.boneCount == 0u)
        return;

    const bool hasNormal  = (gPushConstants.flags & kSkinHasNormal) != 0u;
    const bool hasTangent = (gPushConstants.flags & kSkinHasTangent) != 0u;

    uint   infOffset = v * kSkinInfluenceStride;
    uint   bones     = gSkinInfluences.Load(infOffset);
    float4 weights   = asfloat(gSkinInfluences.Load4(infOffset + 4u));

    float3 bindPos = asfloat(gSkinBindPos.Load3(v * gPushConstants.posStride));
    float3 bindNormal = hasNormal
        ? asfloat(gSkinBindNormal.Load3(v * gPushConstants.normalStride))
        : float3(0.0f, 0.0f, 1.0f);
    float4 bindTangent = hasTangent
        ? asfloat(gSkinBindTangent.Load4(v * gPushConstants.tangentStride))
        : float4(1.0f, 0.0f, 0.0f, 1.0f);

    float3 pos     = bindPos;
    float3 normal  = bindNormal;
    float3 tangent = bindTangent.xyz;

    if (weights.x != 0.0f)
    {
        pos = float3(0.0f, 0.0f, 0.0f);
        normal = float3(0.0f, 0.0f, 0.0f);
        tangent = float3(0.0f, 0.0f, 0.0f);

        [unroll]
        for (uint k = 0u; k < 4u; ++k)
        {
            float w = weights[k];
            if (w == 0.0f)
                break;
            float3x4 m = skinLoadBone((bones >> (8u * k)) & 0xFFu);
            float3x3 r = float3x3(m[0].xyz, m[1].xyz, m[2].xyz);
            pos     += mul(m, float4(bindPos, 1.0f)) * w;
            normal  += mul(r, bindNormal) * w;
            tangent += mul(r, bindTangent.xyz) * w;
        }

        // Weights are normalised at load, so for rigid bones this is already
        // unit length; renormalise to absorb any scale or shear in the pose.
        float nl = dot(normal, normal);
        if (nl > 1e-12f)
            normal *= rsqrt(nl);
        float tl = dot(tangent, tangent);
        if (tl > 1e-12f)
            tangent *= rsqrt(tl);
    }

    gSkinOutPos.Store3(v * gPushConstants.posStride, asuint(pos));
    if (hasNormal)
        gSkinOutNormal.Store3(v * gPushConstants.normalStride, asuint(normal));
    if (hasTangent)
        gSkinOutTangent.Store4(v * gPushConstants.tangentStride,
                               asuint(float4(tangent, bindTangent.w)));
}
