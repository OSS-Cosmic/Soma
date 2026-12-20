#pragma once
// Froxel volumetric fog for the Standard renderer (cStandardVolumetricFogPass).
//
// The grid is camera aligned: x/y follow the render target in
// kVolumetricTile-pixel columns, z is exponentially sliced view depth from
// zNear to gPerFrame.volumetricFar (VolumetricMedium.h). Passes:
//   VolumetricInject    medium + single scattering at a jittered point in
//                       every froxel, blended with the reprojected history;
//   VolumetricIntegrate front-to-back integral along each column;
//   VolumetricFog.slang applies the integrated in-scatter / transmittance.
#include "../HostDefinitions.h"
#include "../Constants.h"
#include "../VolumetricMedium.h"

public struct VolumetricConstants
{
    public uint3 grid;          // froxel counts
    public uint frame;          // jitter / hash seed
    public uint historyValid;   // 0: ignore the history volume (reset, resize)
    public uint lightSamples;   // RIS light samples per froxel (1 or 2)
    public uint shadowsEnabled; // 0: lights are unshadowed (no geometry bound)
    public float historyBlend;  // weight of the new sample (e.g. 0.1)
};

[vk::binding(80, 2)] ConstantBuffer<VolumetricConstants> gVolumetric;

// Pixel-space centre of a froxel column (top-left origin, render pixels).
float2 volumetricColumnUv(float2 cell, uint3 grid)
{
    return cell / float2(grid.xy);
}

// World position at normalised screen uv (top-left origin) and view depth.
// Inverse of the projection used by volumetricFroxelCoord, so inject and
// apply agree on where every froxel sits.
float3 volumetricWorldPos(float2 uv, float viewDepth, out float3 viewDirW)
{
    float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float4 v = mul(gPerFrame.invProjMat, float4(ndc, 0.5f, 1.0f));
    float3 dirV = v.xyz / v.w;
    dirV *= viewDepth / max(abs(dirV.z), 1.0e-6f);
    float3 posW = mul(gPerFrame.invViewMat, float4(dirV, 1.0f)).xyz;
    viewDirW = normalize(posW - gPerFrame.posW);
    return posW;
}

// Continuous froxel coordinate of a world position (x, y in columns, z in
// slices, each 0 at the front edge). w: view depth.
float4 volumetricFroxelCoord(float3 posW, float4x4 viewMat, float4x4 projMat, uint3 grid, float zFar)
{
    float4 v = mul(viewMat, float4(posW, 1.0f));
    float4 clip = mul(projMat, v);
    float2 uv = clip.xy / max(clip.w, 1.0e-6f) * float2(0.5f, -0.5f) + 0.5f;
    float depth = abs(v.z);
    float slice = volumetricDepthToSlice(depth, gPerFrame.zNear, zFar);
    return float4(uv * float2(grid.xy), slice * float(grid.z), depth);
}

uint volumetricHash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float volumetricRandom(inout uint state)
{
    state = volumetricHash(state + 0x9e3779b9u);
    return float(state >> 8) * (1.0f / 16777216.0f);
}

float volumetricLuminance(float3 c)
{
    return dot(c, float3(0.2126f, 0.7152f, 0.0722f));
}
