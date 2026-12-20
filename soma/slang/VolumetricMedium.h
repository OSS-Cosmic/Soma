#pragma once
// Participating-medium model for the Standard renderer's volumetric fog
// (soma/slang/Volumetric/*). Shared with C++ so the host fills SceneConstants /
// FogAreaParams with the same conversions the unit tests check
// (tests/graphics/volumetric_medium).
//
// SOMA authors fog as a colour, an alpha reached at the fog end distance, a
// start distance and (underwater) a colour used as an absorption tint. The
// volumetric path turns that into physical coefficients per world unit:
//
//   extinction  sigma_t = -ln(1 - alpha) / (end - start)
//               so transmittance over the authored span is exactly 1 - alpha.
//               Density is 0 nearer than `start` (the authored clear zone).
//   absorption  sigma_a = -1.2 ln(tint) / (end - start)   (water only)
//               matching waterAbsorption(): tint^(1.2 * amount) at amount 1.
//   scattering  sigma_s = albedo * sigma_t with a fixed single-scattering
//               albedo (kVolumetricDefaultAlbedo). SOMA's fog colours are
//               the fog's *appearance* (often near black underwater), not an
//               albedo: used as one, lamps would barely light the medium.
//   far field   the authored colour becomes the radiance the medium reaches
//               where it is optically thick and unlit by local lights: each
//               medium adds sigma_e * L_far of in-scatter, so far fog still
//               matches the authored look while lights scatter on top.
//   phase       Henyey-Greenstein with anisotropy g.

#include "HostDefinitions.h"

#ifdef __cplusplus
#include <cmath>
#endif

HOST_NAMESPACE_BEGIN

#ifdef __cplusplus
using std::exp;
using std::log;
using std::pow;
using std::sqrt;
#endif

// Grid layout. Each froxel column covers kVolumetricTile x kVolumetricTile
// render pixels; slices are exponentially distributed in view depth.
SHARED_CONST uint kVolumetricTile = 8u;
SHARED_CONST uint kVolumetricGroup = 4u;     // 4x4x4 threads per inject group
SHARED_CONST uint kVolumetricLightCapacity = 32u;
SHARED_CONST float kVolumetricMaxAlpha = 0.99f;
SHARED_CONST float kVolumetricMaxAlbedo = 0.95f;
SHARED_CONST float kVolumetricDefaultAlbedo = 0.8f;
SHARED_CONST float kVolumetricDefaultGWater = 0.85f;
SHARED_CONST float kVolumetricDefaultGAir = 0.3f;
SHARED_CONST float kVolumetricPi = 3.14159265358979f;

// Scalar extinction that leaves 1 - alpha transmittance after `span` units.
SLANG_PUBLIC inline float volumetricExtinction(float alpha, float span)
{
    if (span <= 0.0f || alpha <= 0.0f) return 0.0f;
    float a = alpha < kVolumetricMaxAlpha ? alpha : kVolumetricMaxAlpha;
    return -log(1.0f - a) / span;
}

// Per-channel absorption from the underwater tint (one colour channel).
SLANG_PUBLIC inline float volumetricAbsorption(float tint, float span)
{
    if (span <= 0.0f) return 0.0f;
    float t = tint < 1.0e-4f ? 1.0e-4f : (tint > 1.0f ? 1.0f : tint);
    return -1.2f * log(t) / span;
}

// Single-scattering albedo for one channel of the authored linear colour.
SLANG_PUBLIC inline float volumetricAlbedo(float linearColor)
{
    float c = linearColor > 0.0f ? linearColor : 0.0f;
    return c < kVolumetricMaxAlbedo ? c : kVolumetricMaxAlbedo;
}

// Henyey-Greenstein phase function, normalised over the sphere (1/sr).
// cosTheta is the cosine between the light's propagation direction and the
// direction toward the viewer.
SLANG_PUBLIC inline float volumetricPhaseHG(float cosTheta, float g)
{
    float g2 = g * g;
    float denom = 1.0f + g2 - 2.0f * g * cosTheta;
    denom = denom > 1.0e-6f ? denom : 1.0e-6f;
    return (1.0f - g2) / (4.0f * kVolumetricPi * denom * sqrt(denom));
}

// View depth of a normalised slice coordinate t in [0, 1].
SLANG_PUBLIC inline float volumetricSliceDepth(float t, float zNear, float zFar)
{
    return zNear * pow(zFar / zNear, t);
}

// Inverse of volumetricSliceDepth.
SLANG_PUBLIC inline float volumetricDepthToSlice(float depth, float zNear, float zFar)
{
    float d = depth > zNear ? depth : zNear;
    return log(d / zNear) / log(zFar / zNear);
}

// Energy-conserving integral of constant in-scatter S over a slab of optical
// depth sigmaT * length (Hillaire 2015): S * (1 - e^{-sigmaT L}) / sigmaT.
SLANG_PUBLIC inline float volumetricSlabScatter(float scatter, float sigmaT, float length)
{
    if (sigmaT < 1.0e-7f) return scatter * length;
    return scatter * (1.0f - exp(-sigmaT * length)) / sigmaT;
}

HOST_NAMESPACE_END
