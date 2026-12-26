/// SPDX-License-Identifier: GPL-3.0
//
// SOMA (HPL3) video distortion (posteffect_video_distortion_frag): random
// glitch rows offset horizontally, weighted toward very dark and very bright
// pixels, plus a screen offset and bend. Runs before the tone map, on HDR
// values. The math is done in retail's GL uv space (origin bottom-left) so
// the screen offset and row pattern match retail.
//
// Bindings (set 0):
//   binding 0 : SamplerState inputSampler
//   binding 1 : Texture2D<float4> sourceInput

#include "../HostDefinitions.h"
import SceneTypes;           // shared constants (Constants.h)
#include "../ToneMapCurve.h" // kRetailSceneBufferScale

[vk::binding(0, 0)]
SamplerState inputSampler;

[vk::binding(1, 0)]
Texture2D<float4> sourceInput;

struct VideoDistortionPC
{
    float4 params;      // x = amount, y = seed, z = line density, w = offset mul
    float4 offsetBend;  // xy = screen offset, zw = bend amount
};

[vk::push_constant]
VideoDistortionPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct PSIn
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
};

static float Hash1D(float p)
{
    return frac(sin(127.1f * p) * 43758.5453123f);
}

// Retail GL uv (origin bottom-left) to this target's uv (origin top-left).
static float4 SampleGL(float2 glUv)
{
    return sourceInput.Sample(inputSampler, float2(glUv.x, 1.0f - glUv.y));
}

[shader("fragment")]
float4 psMain(PSIn pin) : SV_Target
{
    const float fAmount = gPushConstants.params.x;
    const float fSeed = gPushConstants.params.y;
    const float fLineDensity = gPushConstants.params.z;
    const float fOffsetMul = gPushConstants.params.w;

    float2 vCoords = float2(pin.v_uv.x, 1.0f - pin.v_uv.y);
    vCoords += gPushConstants.offsetBend.xy;
    const float2 vNormalCoords = vCoords * 2.0f - 1.0f;
    const float2 vCoordBendAdd = float2(
        cos((3.142f / 2.0f) * vNormalCoords.y) * vNormalCoords.x - vNormalCoords.x * 1.5f,
        cos((3.142f / 2.0f) * vNormalCoords.x) * vNormalCoords.y - vNormalCoords.y * 1.5f);
    vCoords += vCoordBendAdd * gPushConstants.offsetBend.zw;

    const float4 vColor = SampleGL(vCoords);
    const float2 vVirtualCoords = vCoords * 100.0f;

    // Rows
    const float fRowRand = Hash1D(fSeed + floor(vVirtualCoords.y * 0.1f));
    const float fYMul = lerp(0.05f, 0.8f, fRowRand * fRowRand);
    const float fRandStrength = Hash1D(floor(vVirtualCoords.y * fYMul) + 100.0f + fRowRand);

    float fFinalAmount = 0.0f;
    float fCoordAdd = 0.0f;
    if (fRandStrength > (1.0f - fLineDensity))
    {
        const float fDistortAmount = 0.15f;
        fFinalAmount = fAmount * (0.5f + (Hash1D(floor(vVirtualCoords.y * fYMul) + 1273.0f + floor(fAmount * 4.0f)) * 2.0f - 1.0f) * 0.5f);
        const float fRA = Hash1D(floor(vVirtualCoords.y)) * 2.0f - 1.0f;
        fCoordAdd = fRA * fDistortAmount * fFinalAmount;
        fCoordAdd += (Hash1D(floor(vVirtualCoords.x * 0.25f)) * 2.0f - 1.0f) * fDistortAmount * 0.4f;
        fCoordAdd *= fOffsetMul;
    }

    // Intensity
    const float fIntensity = saturate(dot(vColor.xyz * kRetailSceneBufferScale, float3(0.3f, 0.58f, 0.12f)));
    float fDualIntensity = abs(fIntensity * 2.0f - 1.0f);
    fDualIntensity *= fDualIntensity;

    // Distortion colour
    const float4 vSamp1 = SampleGL(vCoords + float2(fCoordAdd * -0.65f * fDualIntensity, 0.0f));
    const float4 vSamp2 = SampleGL(vCoords + float2(fCoordAdd * fDualIntensity, 0.0f));
    const float4 vDistortColor = vSamp1 * 0.5f + vSamp2 * 0.5f;

    const float fMixAmount = fDualIntensity * fFinalAmount;
    float4 vOut = lerp(vColor, vDistortColor, fMixAmount);
    vOut.rgb += fIntensity * fFinalAmount * 0.05f / kRetailSceneBufferScale;
    return vOut;
}
