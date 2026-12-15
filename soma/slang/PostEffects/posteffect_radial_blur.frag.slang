/// SPDX-License-Identifier: GPL-3.0
//
// SOMA (HPL3) radial blur (posteffect_radial_blur_frag.hpsl): blur along the
// direction to the screen centre, growing with distance past BlurStartDist.
// Size is in uv units, Alpha weights the blurred samples against the source.
//
// Bindings (set 0):
//   binding 0 : SamplerState inputSampler
//   binding 1 : Texture2D<float4> sourceInput

#include "../HostDefinitions.h"

[vk::binding(0, 0)]
SamplerState inputSampler;

[vk::binding(1, 0)]
Texture2D<float4> sourceInput;

struct RadialBlurPC
{
    float size;
    float blurStartDist;
    float alpha;
    float pad;
};

[vk::push_constant]
RadialBlurPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct PSIn
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
};

[shader("fragment")]
float4 psMain(PSIn pin) : SV_Target
{
    const float2 uv = pin.v_uv;
    float2 dir = float2(0.5f, 0.5f) - uv;
    float dist = length(dir) / 0.5f;
    dir = length(dir) > 1e-6f ? normalize(dir) : float2(0.0f, 0.0f);
    dist = max(0.0f, dist - gPushConstants.blurStartDist);
    dir *= dist * gPushConstants.size;

    float3 blurred = float3(0.0f, 0.0f, 0.0f);
    float totalWeight = 0.0f;
    [unroll]
    for (int i = 1; i < 4; ++i)
    {
        const float d = i / 7.0f;
        float weight = (1.0f - d) * (1.0f - d);
        totalWeight += weight;
        blurred += sourceInput.Sample(inputSampler, uv + dir * d).rgb * weight;

        // Second tap at the same spot, dropped once it leaves the screen
        // (matches the retail shader).
        const float2 mirror = uv + dir * d;
        const float2 outside = abs(mirror - 0.5f);
        weight *= float(max(outside.x, outside.y) < 1.0f);
        totalWeight += weight;
        blurred += sourceInput.Sample(inputSampler, mirror).rgb * weight;
    }

    const float alpha = gPushConstants.alpha;
    const float3 color = (sourceInput.Sample(inputSampler, uv).rgb + blurred * alpha) / (1.0f + totalWeight * alpha);
    return float4(color, 1.0f);
}
