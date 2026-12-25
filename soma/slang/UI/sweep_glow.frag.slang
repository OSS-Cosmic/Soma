/// Copyright © 2009-2020 Frictional Games
/// Copyright 2026 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// The band of light that sweeps over things the player can pick up: a port of
// SOMA's game_object_outline.hpsl. Added into the linear-HDR scene (alpha 0).
// Pairs with edge_glow.vert.

#include "../HostDefinitions.h"

struct SweepGlowPC
{
    float4x4 model;
    float4   color;  // rgb = glow colour, a = strength
    float4   params; // x = sweep position (0 top - 1 bottom), yz = the object's top and height in pixels
};

[vk::push_constant]
SweepGlowPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

[vk::binding(1, 0)]
SamplerState diffuseSampler;

[vk::binding(2, 0)]
Texture2D<float4> diffuseMap;

struct PSIn
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
    [vk::location(1)] float3 v_normal : TEXCOORD1;
    [vk::location(2)] float3 v_viewPos : TEXCOORD2;
    float4 pos : SV_Position;
};

[shader("fragment")]
float4 psMain(PSIn pin) : SV_Target
{
    const float y = saturate((pin.pos.y - gPushConstants.params.y) / gPushConstants.params.z);
    float band = (y - (gPushConstants.params.x - 0.4f)) / 0.8f;
    band = saturate(1.0f - abs(2.0f * band - 1.0f));

    const float facing = abs(normalize(pin.v_normal).z);
    const float edge = lerp(gPushConstants.color.a * band, 1.0f - facing, facing);
    const float3 diffuse = diffuseMap.Sample(diffuseSampler, pin.v_uv).rgb;
    return float4(diffuse * gPushConstants.color.rgb * (band * band * band) * gPushConstants.color.a * edge, 0.0f);
}
