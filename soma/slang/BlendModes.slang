#pragma once
// Forward materials blend linear RGB into RGBA16F. Opacity is linear data;
// exposure, tone mapping and user gamma are applied after compositing.
import SceneTypes;
import Utils.Color.ColorHelpers;

// Continuous replacement for the BC1 white halo: fit in authored color space
// (peak, radius, exponent), then decode before HDR blending. Smoothly reach
// zero at the billboard boundary; neither texture quantization nor a hard
// alpha cutoff should introduce contours as the halo is enlarged near camera.
public float4 smoothHaloLinearSample(float2 uv, float4 tint)
{
    float radius = length(uv * 2.0f - 1.0f);
    float falloff = 0.46002168f * exp(-pow(radius / 0.58290833f, 2.67673404f));
    falloff *= 1.0f - smoothstep(0.8f, 1.0f, radius);
    // Only drawn additively: vertex alpha scales the emission (SOMA Add rule,
    // see translucentLinearSample). The falloff is an authored grey ramp.
    return float4(sRGBToLinear(float3(falloff)) * tint.rgb * saturate(tint.a), tint.a);
}

// SOMA (HPL3) deferred_transparent_frag diffuse: the linear (sRGB-decoded)
// texel times the raw vertex colour, all four channels, in every blend mode.
// Add additionally scales the emission by vertex alpha (texture alpha is not
// an emission mask). DiffuseIsMask (an HPL2 material option) takes the red
// channel as a grey value.
public float4 translucentLinearSample(float4 sample, float4 tint,
                                     uint blendMode, bool diffuseIsMask)
{
    float3 rgb = diffuseIsMask ? sample.rrr : sample.rgb;
    float4 color = float4(rgb, sample.a) * tint;
    if (blendMode == kBlendModeAdd)
        color.rgb *= saturate(tint.a);
    return color;
}

public float4 applyBlendModulation(uint blendMode, float4 color,
                                   float opacity, float lightLevel)
{
    opacity = saturate(opacity);
    color.a = saturate(color.a);
    switch (blendMode)
    {
        case kBlendModeAdd:
            // Add stores emission in RGB; vertex alpha was already folded in
            // by translucentLinearSample, texture alpha is not a mask. Scene
            // and soft fades enter through opacity.
            color.rgb *= opacity * lightLevel;
            break;
        case kBlendModeMul:
            color.rgb = lerp(float3(1.0f), color.rgb, opacity);
            break;
        case kBlendModeMulX2:
            color.rgb = lerp(float3(0.5f), color.rgb,
                             saturate(opacity * lightLevel));
            break;
        case kBlendModeAlpha:
            color.rgb *= lightLevel;
            color.a *= opacity;
            break;
        case kBlendModePremulAlpha:
            color.rgb *= opacity * lightLevel;
            color.a *= opacity;
            break;
    }
    return color;
}

// ONE / ONE_MINUS_SRC_ALPHA: premultiply straight-alpha sources exactly once.
// Additive sources retain ONE / ONE and never attenuate the destination.
public float4 encodeBlendOutputLinear(uint blendMode, float4 color)
{
    if (blendMode == kBlendModeAlpha)
        color.rgb *= color.a;
    return color;
}

// Linear scene target convention, shared by both backends and every forward
// pass (HPL3 blends translucents straight into its HDR buffer the same way).
// Radiance sources (Add, Alpha, PremulAlpha) carry linear authored colour and
// divide once by kSceneRadianceUnit to reach scene radiance; the tone map
// (posteffect_tonemap.frag.slang) runs once at the end. Mul/MulX2 colours are
// linear multipliers (1 / 0.5 neutral) and multiply the HDR target as is, as
// in HPL3. Apply after applyBlendModulation and before encodeBlendOutputLinear.
public float4 encodeStandardBlendSource(uint blendMode, float4 color)
{
    if (blendMode != kBlendModeMul && blendMode != kBlendModeMulX2)
        color.rgb /= kSceneRadianceUnit;
    return color;
}

// Depth of field splits a translucent into a part drawn before the blur (scale
// > 0) and a part drawn after it (scale < 0). The two weights sum to one;
// scale 0 means no split. viewDistance and focusEnd are in meters.
public float translucentFocusWeight(float viewDistance, float focusEnd, float focusScale)
{
    if (focusScale == 0.0f)
        return 1.0f;
    float farWeight = saturate((viewDistance - focusEnd) * abs(focusScale));
    return focusScale > 0.0f ? farWeight : 1.0f - farWeight;
}

// Scales the coverage of an encoded blend source (encodeBlendOutputLinear):
// toward zero for the additive and premultiplied modes, toward the neutral
// factor for the multiplying ones.
public float4 translucentFadeEncoded(uint blendMode, float4 color, float weight)
{
    if (blendMode == kBlendModeMul)
        return float4(lerp(float3(1.0f), color.rgb, weight), color.a);
    if (blendMode == kBlendModeMulX2)
        return float4(lerp(float3(0.5f), color.rgb, weight), color.a);
    return color * weight;
}

// EXACT display-space software blend — composite-time clustered decals, where
// dst is in hand so the legacy hardware blend is replicated bit-for-bit (no
// powered-weight approximation). NOTE: takes the RAW eMaterialBlendMode
// numbering (kMaterialBlendModeNone = 0 … PremulAlpha = 5) as stored in
// GpuDecal.blendMode — NOT the push-constant kBlendMode* scheme above.
public float3 blendDisplaySpaceExact(uint materialBlendMode,
                                     float3 dstDisplay, float4 srcDisplay)
{
    switch (materialBlendMode)
    {
        case kMaterialBlendModeAdd:         return dstDisplay + srcDisplay.rgb;
        case kMaterialBlendModeMul:         return dstDisplay * srcDisplay.rgb;
        case kMaterialBlendModeMulX2:       return 2.0f * dstDisplay * srcDisplay.rgb;
        case kMaterialBlendModeAlpha:       return lerp(dstDisplay, srcDisplay.rgb, srcDisplay.a);
        case kMaterialBlendModePremulAlpha: return srcDisplay.rgb + dstDisplay * (1.0f - srcDisplay.a);
        default:                            return dstDisplay;   // None
    }
}

// Refraction without a fresh scene copy per surface. Hardware blending
// (ONE, SRC1_COLOR) supplies the live background; the copy only says how
// bending changes it. `base` is the copy at this pixel, `refracted` the copy at
// the bent UV:
//   add      = source + T * max(refracted - base, 0)
//   transmit = T * min(refracted / base, 1)
// where T is the blend mode's background factor. If the target still equals
// `base` this is exactly source + T * refracted. If something was drawn since
// the copy it stays visible, unbent, and the result is never negative. Over
// another refractive surface drawn since, the bend would count twice: the host
// refreshes the copy first (RefractionCopyTracker).
// Mirrored by tests/graphics/refraction_copy_tracker.cpp.
public void composeRefraction(uint blendMode, float4 source, float3 base, float3 refracted,
                              out float3 add, out float3 transmit)
{
    float3 t = float3(1.0f);
    add = float3(0.0f);
    switch (blendMode)
    {
        case kBlendModeAdd:
            add = source.rgb;
            break;
        case kBlendModeMul:
            t = source.rgb;
            break;
        case kBlendModeMulX2:
            t = 2.0f * source.rgb;
            break;
        case kBlendModeAlpha:
        case kBlendModePremulAlpha:
            add = source.rgb;
            t = float3(1.0f - source.a);
            break;
    }
    base = max(base, 0.0f);
    refracted = max(refracted, 0.0f);
    add += t * max(refracted - base, 0.0f);
    transmit = t * select(refracted < base, refracted / max(base, 1.0e-20f), float3(1.0f));
}

// For draws that overlap themselves (particle emitters), same hardware blend:
// the front surface replaces the target by `weight`, as HPL3's blend-disabled
// refraction did, so layers never stack. Needs an up-to-date copy.
public void composeRefractionReplace(uint blendMode, float4 source, float3 refracted, float weight,
                                     out float3 add, out float3 transmit)
{
    float3 over, t;
    composeRefraction(blendMode, source, refracted, refracted, over, t);
    add = (over + t * max(refracted, 0.0f)) * weight;
    transmit = float3(1.0f - weight);
}
