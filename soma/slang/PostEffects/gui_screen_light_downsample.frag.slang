/// Copyright 2023 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// Reduces a prop screen's GUI texture to the few texels its area light samples
// (soma/src/game/LuxScreenLightPass.cpp). Every output texel is a tent-weighted
// average over twice its footprint, so no text or UI edge survives to be
// projected onto the room. The source is read through its sRGB view and the
// target is linear.
//
// Bindings (set 0):
//   binding 0 : SamplerState inputSampler  (bilinear, clamp)
//   binding 1 : Texture2D<float4> sourceInput

#include "../HostDefinitions.h"

[vk::binding(0, 0)]
SamplerState inputSampler;

[vk::binding(1, 0)]
Texture2D<float4> sourceInput;

struct ScreenLightDownsamplePC
{
    float2 targetTexel; // 1 / target size
    float2 pad;
};

[vk::push_constant]
ScreenLightDownsamplePC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct PSIn
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
};

static const int kTaps = 24;

[shader("fragment")]
float4 psMain(PSIn pin) : SV_Target
{
    float3 sum = float3(0.0f);
    float total = 0.0f;
    for (int y = 0; y < kTaps; ++y)
    {
        for (int x = 0; x < kTaps; ++x)
        {
            const float2 o = (float2(float(x), float(y)) + 0.5f) / float(kTaps) * 2.0f - 1.0f;
            const float2 tent = 1.0f - abs(o);
            const float weight = tent.x * tent.y;
            sum += sourceInput.SampleLevel(inputSampler, pin.v_uv + o * gPushConstants.targetTexel, 0.0f).rgb * weight;
            total += weight;
        }
    }
    return float4(sum / total, 1.0f);
}
