/// SPDX-License-Identifier: GPL-3.0
//
// SOMA (HPL3) image fade (posteffect_image_fade_fx_frag): the fade texture's
// brightness sets when each pixel fades to black as the amount rises, with a
// slow shimmer over time. Runs before the tone map, on HDR values.
//
// Bindings (set 0):
//   binding 0 : SamplerState inputSampler
//   binding 1 : Texture2D<float4> sourceInput
//   binding 2 : Texture2D<float4> fadeMap

#include "../HostDefinitions.h"

[vk::binding(0, 0)]
SamplerState inputSampler;

[vk::binding(1, 0)]
Texture2D<float4> sourceInput;

[vk::binding(2, 0)]
Texture2D<float4> fadeMap;

struct ImageFadeFXPC
{
    float amount;
    float t;       // accumulated frame time
    float hasFade; // 0: no fade texture bound, pass through
    float pad;
};

[vk::push_constant]
ImageFadeFXPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct PSIn
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
};

[shader("fragment")]
float4 psMain(PSIn pin) : SV_Target
{
    const float4 vScreen = sourceInput.Sample(inputSampler, pin.v_uv);
    if (gPushConstants.hasFade <= 0.0f)
        return vScreen;

    // Retail flips GL uv to image rows; this target's uv is already top-left.
    const float3 vFadeColor = fadeMap.Sample(inputSampler, pin.v_uv).rgb;
    const float fDist = (vFadeColor.r + vFadeColor.g + vFadeColor.b) * 0.333f;
    float fAlpha = saturate((fDist - (1.0f - gPushConstants.amount)) / 0.3f);
    fAlpha *= 0.7f + sin(gPushConstants.t * 4.0f + fDist * 35.0f) * 0.15f;
    return float4(vScreen.rgb * (1.0f - fAlpha), vScreen.a);
}
