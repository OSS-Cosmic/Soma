/// Copyright © 2009-2020 Frictional Games
/// Copyright 2026 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// Edge glow of cLuxEdgeGlow, drawn by cLuxEffectRenderer. Streams: position,
// normal, texcoord. Pairs with edge_glow.frag.

#include "../HostDefinitions.h"

struct EdgeGlowPC
{
    float4x4 model;
    float4   color;  // rgb = glow colour, a = strength (alpha * darkness)
    float4   params; // x = edge thickness
};

[vk::push_constant]
EdgeGlowPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct OutlinePass
{
    float4x4 viewProj;
    float4x4 view;
};

[vk::binding(0, 0)]
ConstantBuffer<OutlinePass> pass;

struct VSIn
{
    [vk::location(0)] float3 a_position : TEXCOORD0;
    [vk::location(1)] float3 a_normal : TEXCOORD1;
    [vk::location(2)] float2 a_uv : TEXCOORD2;
};

struct VSOut
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
    [vk::location(1)] float3 v_normal : TEXCOORD1;  // view space
    [vk::location(2)] float3 v_viewPos : TEXCOORD2;
    float4 posH : SV_Position;
};

[shader("vertex")]
VSOut vsMain(VSIn vin)
{
    VSOut o;
    float4 worldPos = mul(gPushConstants.model, float4(vin.a_position, 1.0f));
    o.posH = mul(pass.viewProj, worldPos);
    o.v_viewPos = mul(pass.view, worldPos).xyz;
    o.v_normal = mul((float3x3)pass.view, mul((float3x3)gPushConstants.model, vin.a_normal));
    o.v_uv = vin.a_uv;
    return o;
}
