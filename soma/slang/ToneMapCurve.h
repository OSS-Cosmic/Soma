#pragma once

// SOMA (HPL3) tone curve, shared by the tone map pass
// (PostEffects/posteffect_tonemap.frag.slang) and the host
// (PostEffect_ToneMap.cpp, ToneMappingState.cpp and its unit tests).
// Reference: posteffect_tonemapping_frag.hpsl. See kToneMapRadianceScale in
// Constants.h for the scene units.

#include "HostDefinitions.h"
#ifdef __cplusplus
#include "Constants.h"
#include <cmath>
#endif
// Slang: the includer imports SceneTypes first, which emits Constants.h.

HOST_NAMESPACE_BEGIN

// Uncharted 2 filmic curve with HPL3's constants (A=0.15 B=0.5 C=0.1 D=0.2
// E=0.02 F=0.3). U(0) = 0, rising toward 0.933 at infinity.
SLANG_PUBLIC inline float toneMapUncharted(float x)
{
    return (x * (0.15f * x + 0.1f * 0.5f) + 0.2f * 0.02f) /
               (x * (0.15f * x + 0.5f) + 0.2f * 0.3f) -
           0.02f / 0.3f;
}

// Inverse of toneMapUncharted for y in [0, 0.933): the positive root of
//   0.15(1-q)x^2 + (0.05-0.5q)x + (0.004-0.06q) = 0,  q = y + 0.02/0.3,
// written as 2c / (-b - sqrt(b^2 - 4ac)) so the toe (c -> 0) stays exact.
SLANG_PUBLIC inline float toneMapUnchartedInverse(float y)
{
    float q = y + 0.02f / 0.3f;
    q = q < 0.02f / 0.3f ? 0.02f / 0.3f : q;
    q = q > 0.9999f ? 0.9999f : q;
    const float a = 0.15f * (1.0f - q);
    const float b = 0.05f - 0.5f * q;
    const float c = 0.004f - 0.06f * q;
    float disc = b * b - 4.0f * a * c;
    disc = disc > 0.0f ? disc : 0.0f;
#ifdef __cplusplus
    const float denom = -b - std::sqrt(disc);
#else
    const float denom = -b - sqrt(disc);
#endif
    return denom < 0.0f ? 2.0f * c / denom : 0.0f;
}

// Retail HPL3 scene buffer per unit of our scene radiance: HPL3 writes an
// unlit colour c as 8c and feeds the curve 1.5/8 of it; we write
// c / kSceneRadianceUnit and feed it kToneMapRadianceScale = 1.5 *
// kSceneRadianceUnit. The tone map bloom (BrightPass, tint) runs in retail
// units so authored values behave as in HPL3.
SHARED_CONST float kRetailSceneBufferScale = 8.0f * kSceneRadianceUnit;

// Scene radiance -> curve input: kToneMapRadianceScale * Key * 2^Exposure.
// Exposure is in stops (maps use 0 for "unchanged").
SLANG_PUBLIC inline float toneMapInputScale(float exposureStops, float key)
{
#ifdef __cplusplus
    if (!std::isfinite(exposureStops)) exposureStops = 0.0f;
    if (!(key > 0.0f) || !std::isfinite(key)) key = kDefaultToneMapKey;
    return kToneMapRadianceScale * key * std::exp2(exposureStops);
#else
    if (!isfinite(exposureStops)) exposureStops = 0.0f;
    if (!(key > 0.0f) || !isfinite(key)) key = kDefaultToneMapKey;
    return kToneMapRadianceScale * key * exp2(exposureStops);
#endif
}

// 2 / U(2 * WhiteCut * Key): the curve output at the white cut becomes 1.
SLANG_PUBLIC inline float toneMapWhiteNorm(float whiteCut, float key)
{
#ifdef __cplusplus
    if (!(whiteCut > 0.0f) || !std::isfinite(whiteCut)) whiteCut = kDefaultToneMapWhiteCut;
    if (!(key > 0.0f) || !std::isfinite(key)) key = kDefaultToneMapKey;
#else
    if (!(whiteCut > 0.0f) || !isfinite(whiteCut)) whiteCut = kDefaultToneMapWhiteCut;
    if (!(key > 0.0f) || !isfinite(key)) key = kDefaultToneMapKey;
#endif
    const float white = toneMapUncharted(2.0f * whiteCut * key);
    return white > 1.0e-6f ? 2.0f / white : 1.0f;
}

// Radiance -> linear display (before the sRGB encode), not clamped.
SLANG_PUBLIC inline float toneMapCurve(float radiance, float inputScale, float whiteNorm)
{
    const float x = radiance > 0.0f ? radiance * inputScale : 0.0f;
    return toneMapUncharted(x) * whiteNorm;
}

// Linear display -> radiance; the inverse of toneMapCurve below white.
SLANG_PUBLIC inline float toneMapCurveInverse(float display, float inputScale, float whiteNorm)
{
    if (!(inputScale > 0.0f) || !(whiteNorm > 0.0f)) return 0.0f;
    return toneMapUnchartedInverse(display / whiteNorm) / inputScale;
}

HOST_NAMESPACE_END
