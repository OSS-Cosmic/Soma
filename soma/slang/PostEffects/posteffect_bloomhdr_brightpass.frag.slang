/// Copyright 2023 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// SOMA (HPL3) tone map bloom, bright pass: port of retail
// posteffect_bloomhdr_brightpass_frag.hpsl. Renders a quarter-resolution
// target: a 4x4 box of the HDR scene, each sample minus the bright pass,
// faded towards the screen edges. Output is in retail scene-buffer units
// (radiance * retailScale, ToneMapCurve.h kRetailSceneBufferScale) so the
// authored BrightPass and the tone map's bloom composite behave as in HPL3.
//
// Bindings (set 0):
//   binding 0 : SamplerState inputSampler  (bilinear, clamp)
//   binding 1 : Texture2D<float4> sourceInput (full-res HDR scene)

#include "../HostDefinitions.h"

[vk::binding(0, 0)]
SamplerState inputSampler;

[vk::binding(1, 0)]
Texture2D<float4> sourceInput;

struct BloomBrightPassPC
{
    float2 invSourceSize; // 1 / full-res scene size
    float brightPass;     // retail units (ScriptParams::mfBrightPass)
    float retailScale;    // kRetailSceneBufferScale
};

[vk::push_constant]
BloomBrightPassPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct PSIn
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
};

[shader("fragment")]
float4 psMain(PSIn pin) : SV_Target
{
    const float2 uv = pin.v_uv;
    float3 sum = float3(0.0f);
    // Retail samples x,y in 0..3 from the corner; centred here so the
    // quarter-res texel covers the 4x4 block it stands for.
    [unroll]
    for (int x = 0; x < 4; ++x)
    {
        [unroll]
        for (int y = 0; y < 4; ++y)
        {
            const float2 offset = (float2(x, y) - 1.5f) * gPushConstants.invSourceSize;
            float3 c = sourceInput.SampleLevel(inputSampler, uv + offset, 0.0f).rgb;
            c = select(isfinite(c), max(c, 0.0f), float3(0.0f)) * gPushConstants.retailScale;
            sum += max(float3(0.0f), c - gPushConstants.brightPass);
        }
    }
    const float2 n = abs(uv * 2.0f - 1.0f);
    const float edge = 1.0f - max(n.x, n.y);
    return float4(max(float3(1e-8f), sum / 16.0f * edge * 2.0f), 1.0f);
}
