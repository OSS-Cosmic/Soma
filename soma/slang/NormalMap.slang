#pragma once

// Tangent-space normal-map decode shared by every material path.
//
// Two encodings reach the material normal slot:
//   * RGB/RGBA maps (DXT1/DXT5, uncompressed): X in .r, Y in .g, Z in .b.
//   * Two-channel BC5 ('ATI2'/'BC5U' DDS, kMaterialFlagNormalMapBC5): SOMA's
//     normal maps. The file's first BC4 block carries Y and the second X, so a
//     sampled texel has Y in .r, X in .g and no Z. (Measured against the
//     shipped content; DevIL's ATI2 decoder uses the same order.)
// Z is always rebuilt from X/Y so both encodings produce a unit-length
// tangent-space normal, matching the legacy UnpackNormalmapYW.

import SceneTypes;   // kMaterialFlagNormalMapBC5 (shared constants live in SceneTypes)

public float3 decodeNormalMap(float4 texel, bool isBC5)
{
    float2 xy = (isBC5 ? texel.gr : texel.rg) * 2.0f - 1.0f;
    return float3(xy, sqrt(saturate(1.0f - dot(xy, xy))));
}

// Convenience overload over a material's packed materialConfig bits.
public float3 decodeNormalMap(float4 texel, uint materialConfig)
{
    return decodeNormalMap(texel, (materialConfig & kMaterialFlagNormalMapBC5) != 0u);
}
