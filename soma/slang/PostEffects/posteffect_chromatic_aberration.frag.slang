/// SPDX-License-Identifier: GPL-3.0
//
// SOMA (HPL3) chromatic aberration (posteffect_chromatic_aberration_frag.hpsl):
// three offset samples, each weighted by a hue-rotated colour. The host
// derives offsets and colours from the script params (amount, rotation, hue,
// offset) the way the retail cPostEffect_ChromaticAberration::RenderEffect
// does. Runs before the tone map, on HDR values.
//
// Bindings (set 0):
//   binding 0 : SamplerState inputSampler
//   binding 1 : Texture2D<float4> sourceInput

#include "../HostDefinitions.h"

[vk::binding(0, 0)]
SamplerState inputSampler;

[vk::binding(1, 0)]
Texture2D<float4> sourceInput;

struct ChromaticAberrationPC
{
    float4 offsetAB;  // xy = offset A, zw = offset B (uv)
    float4 offsetC;   // xy = offset C
    float4 colorA;
    float4 colorB;
    float4 colorC;
};

[vk::push_constant]
ChromaticAberrationPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct PSIn
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
};

// Shrink the offset toward the screen edge so no sample leaves the texture.
static float2 LimitedCoords(float2 uv, float2 offset)
{
    const float2 coords = uv + offset;
    const float2 limit = abs(2.0f * coords - 1.0f);
    return uv + offset * saturate(1.0f - dot(limit, limit) * 0.707f);
}

[shader("fragment")]
float4 psMain(PSIn pin) : SV_Target
{
    const float2 uv = pin.v_uv;
    const float4 a = sourceInput.Sample(inputSampler, LimitedCoords(uv, gPushConstants.offsetAB.xy));
    const float4 b = sourceInput.Sample(inputSampler, LimitedCoords(uv, gPushConstants.offsetAB.zw));
    const float4 c = sourceInput.Sample(inputSampler, LimitedCoords(uv, gPushConstants.offsetC.xy));
    return a * gPushConstants.colorA + b * gPushConstants.colorB + c * gPushConstants.colorC;
}
