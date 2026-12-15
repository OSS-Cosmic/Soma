/// Copyright 2023 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// Output-encode pass, the SOMA (HPL3) tone map (posteffect_tonemapping_frag.hpsl).
// Runs after every HDR-domain effect in the chain and writes display values,
// clamped to [0,1]: display-space effects after it (the image trail's fp16
// EMA accumulator) rely on that, and the tail blit copies straight to the
// UNORM swapchain with no hardware OETF, so the encode MUST happen here.
//
// Shared by both backends:
//   v       = radiance * inputScale            (kToneMapRadianceScale * Key * 2^Exposure)
//   linear  = U(v) * whiteNorm                 (Uncharted 2; 2 / U(2 * WhiteCut * Key))
//   display = sRGB(linear), then user gamma, then the colour grading LUT(s).
// Scene units are described at kSceneRadianceUnit / kToneMapRadianceScale in
// Constants.h; the curve itself lives in ToneMapCurve.h (shared with the host).
//
// Bindings (set 0):
//   binding 0 : SamplerState inputSampler
//   binding 1 : Texture2D<float4> sourceInput
//   binding 2 : Texture3D<float4> gradingLut        (16^3, display in and out)
//   binding 3 : Texture3D<float4> targetGradingLut  (FadeGradingTexture target)
// The host binds a generated identity table to any slot without a LUT.

#include "../HostDefinitions.h"
import SceneTypes;                 // shared constants (Constants.h)
import Utils.Color.ColorHelpers;   // piecewise linearToSRGB()
#include "../ToneMapCurve.h"

[vk::binding(0, 0)]
SamplerState inputSampler;

[vk::binding(1, 0)]
Texture2D<float4> sourceInput;

[vk::binding(2, 0)]
Texture3D<float4> gradingLut;

[vk::binding(3, 0)]
Texture3D<float4> targetGradingLut;

struct ToneMapPC
{
    float inputScale;    // toneMapInputScale(exposure, key)
    float whiteNorm;     // toneMapWhiteNorm(whiteCut, key)
    float gamma;         // user display-gamma (1.0 = identity)
    float gradingWeight; // 0 = no grading, 1 = graded
    float gradingBlend;  // 0 = gradingLut, 1 = targetGradingLut
    float useSRGB;       // 1 = sRGB curve, 0 = pow(1 / gammaCorrection) (HPL3 SetSRGBGamma(false))
    float gammaCorrection;
    float pad0;
};

[vk::push_constant]
ToneMapPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct PSIn
{
    [vk::location(0)] float2 v_uv : TEXCOORD0;
};

[shader("fragment")]
float4 psMain(PSIn pin) : SV_Target
{
    const float3 hdr = sourceInput.Sample(inputSampler, pin.v_uv).rgb;
    float3 linear;
    [unroll]
    for (int i = 0; i < 3; ++i)
        linear[i] = toneMapCurve(hdr[i], gPushConstants.inputScale, gPushConstants.whiteNorm);

    float3 display = gPushConstants.useSRGB > 0.5f
        ? linearToSRGB(saturate(linear))
        : pow(saturate(linear), (1.0f / max(gPushConstants.gammaCorrection, 1e-4f)).xxx);
    display = pow(display, (1.0f / max(gPushConstants.gamma, 1e-4f)).xxx);

    // Grading after the encode and gamma, with HPL3's table coordinates.
    if (gPushConstants.gradingWeight > 0.0f)
    {
        const float3 coords = saturate((saturate(display) + (0.5f / 16.0f).xxx) / (1.0f + 0.5f / 16.0f));
        float3 graded = gradingLut.SampleLevel(inputSampler, coords, 0.0f).rgb;
        if (gPushConstants.gradingBlend > 0.0f)
            graded = lerp(graded, targetGradingLut.SampleLevel(inputSampler, coords, 0.0f).rgb,
                          saturate(gPushConstants.gradingBlend));
        display = lerp(display, graded, saturate(gPushConstants.gradingWeight));
    }
    return float4(saturate(display), 1.0f);
}
