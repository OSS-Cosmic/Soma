/// Copyright © 2009-2020 Frictional Games
/// Copyright 2026 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// Edge glow of cLuxEdgeGlow: a port of SOMA's game_edge_glow.hpsl. Added into the
// linear-HDR scene (alpha 0). Pairs with edge_glow.vert.

#include "../HostDefinitions.h"

struct EdgeGlowPC
{
    float4x4 model;
    float4   color;  // rgb = glow colour, a = strength (alpha * darkness)
    float4   params; // x = edge thickness
};

[vk::push_constant]
EdgeGlowPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

[vk::binding(1, 0)]
SamplerState diffuseSampler;

[vk::binding(2, 0)]
Texture2D<float4> diffuseMap;

struct PSIn
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
    [vk::location(1)] float3 v_normal : TEXCOORD1;
    [vk::location(2)] float3 v_viewPos : TEXCOORD2;
};

static const float kGlowEdgeSharpness = 5.0f;

[shader("fragment")]
float4 psMain(PSIn pin) : SV_Target
{
    const float facing = saturate(dot(normalize(pin.v_normal), -normalize(pin.v_viewPos)));
    const float edge = pow(1.0f - facing, (1.0f - gPushConstants.params.x) * kGlowEdgeSharpness);
    const float strength = gPushConstants.color.a * edge;
    if (strength <= 1e-5f)
        discard;
    const float3 diffuse = diffuseMap.Sample(diffuseSampler, pin.v_uv).rgb;
    return float4(gPushConstants.color.rgb * diffuse * 8.0f * strength, 0.0f);
}
