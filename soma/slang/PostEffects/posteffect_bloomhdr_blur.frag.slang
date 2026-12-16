/// Copyright 2023 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// SOMA (HPL3) tone map bloom, separable blur: port of retail
// posteffect_bloomhdr_blur_frag.hpsl. Retail compiles kBlurSamples =
// max(8, screenWidth * 8 / 1280); here the count is a push constant (max 16).
// One direction per pass (`direction` is the uv step per unit offset, i.e.
// texel size along x or y); tap 0 is the centre, taps 1..N-1 are sampled on
// both sides. With sampleCount 1 the pass is a plain bilinear copy.
//
// Bindings (set 0):
//   binding 0 : SamplerState inputSampler  (bilinear, clamp)
//   binding 1 : Texture2D<float4> sourceInput

#include "../HostDefinitions.h"

[vk::binding(0, 0)]
SamplerState inputSampler;

[vk::binding(1, 0)]
Texture2D<float4> sourceInput;

static const int kMaxBlurSamples = 16;

struct BloomBlurHdrPC
{
    float2 direction;  // uv per unit offset (one texel of the level, along one axis)
    float sampleCount; // N, 1..kMaxBlurSamples
    float pad;
    float4 weights[4]; // avWeights[N]
    float4 offsets[4]; // avOffsets[N], in texels
};

[vk::push_constant]
BloomBlurHdrPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct PSIn
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
};

float tapWeight(int i) { return gPushConstants.weights[i >> 2][i & 3]; }
float tapOffset(int i) { return gPushConstants.offsets[i >> 2][i & 3]; }

[shader("fragment")]
float4 psMain(PSIn pin) : SV_Target
{
    const float2 uv = pin.v_uv;
    const float2 dir = gPushConstants.direction;
    float weight = tapWeight(0) * 0.5f;
    float4 amount = sourceInput.SampleLevel(inputSampler, uv + tapOffset(0) * dir, 0.0f) * tapWeight(0);
    const int count = clamp(int(gPushConstants.sampleCount), 1, kMaxBlurSamples);
    for (int i = 1; i < count; ++i)
    {
        const float2 offset = tapOffset(i) * dir;
        const float4 c = sourceInput.SampleLevel(inputSampler, uv + offset, 0.0f) +
                         sourceInput.SampleLevel(inputSampler, uv - offset, 0.0f);
        amount += c * tapWeight(i);
        weight += tapWeight(i);
    }
    return amount / (2.0f * weight);
}
