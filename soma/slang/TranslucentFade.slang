// SOMA (HPL3) translucent opacity fades shared by the Standard
// translucent mesh and particle passes. Ported from the retail
// deferred_transparent_frag (SoftParticle) and deferred_base_vtx (AngleFade).
// FogWeight scales the fog amount (translucentApplyFog); the retail engine fed
// it into the fog colour alpha on the CPU.

import SceneTypes;

// Device depth to positive view distance (meters). Vulkan-style [0, 1] range.
public float translucentLinearDepth(float deviceDepth, float zNear, float zFar, bool orthographic)
{
    if (orthographic)
        return lerp(zNear, zFar, deviceDepth);
    return zNear * zFar / (zFar - deviceDepth * (zFar - zNear));
}

public bool translucentHasSoftFade(TranslucentMaterial m)
{
    return (m.materialConfig & kMaterialFlagSoftParticle) != 0u;
}

public bool translucentHasAngleFade(TranslucentMaterial m)
{
    return (m.materialConfig & kMaterialFlagAngleFade) != 0u;
}

// Retail soft particle:
//   thickness = SoftPartThickness + alpha * SoftPartAlphaBasedThickness
//   fade      = smoothstep(d, d + thickness, sceneDepth - SoftPartDepthBias)
//             * smoothstep(d, d - thickness / 2, nearPlane)
// surfaceDepth / sceneDepth / zNear are view distances in meters; alpha is
// the source texel alpha times the opacity so far.
public float translucentSoftFade(TranslucentMaterial m, float surfaceDepth, float sceneDepth,
                                 float alpha, float zNear)
{
    float thickness = m.softThickness + saturate(alpha) * m.softAlphaThickness;
    float scene = sceneDepth - m.softDepthBias;
    if (!(thickness > 1.0e-5f))
        return scene > surfaceDepth ? 1.0f : 0.0f;
    float behind = smoothstep(surfaceDepth, surfaceDepth + thickness, scene);
    float nearFade = smoothstep(0.0f, 1.0f, saturate((surfaceDepth - zNear) / (0.5f * thickness)));
    return behind * nearFade;
}

// Retail angle fade: alpha *= saturate((|N.V| - 0.15) * 1.5).
public float translucentAngleFade(float3 normal, float3 toEye)
{
    float nn = dot(normal, normal);
    float ee = dot(toEye, toEye);
    if (!(nn > 1.0e-12f) || !(ee > 1.0e-12f))
        return 1.0f;
    float c = abs(dot(normal, toEye)) * rsqrt(nn * ee);
    return saturate((c - 0.15f) * 1.5f);
}

// SOMA ApplyFogColor (deferred_transparent_frag.hpsl): fog tints the prepared
// source per blend mode instead of fading it; the destination behind it is
// already fogged. Apply in scene units, after encodeStandardBlendSource and
// before encodeBlendOutputLinear. visibility / premulFogColor come from
// computeFog (authored linear colour premultiplied by its weight); FogWeight
// scales the amount (0 ignores fog).
// fogActive: the world has fog, even if none lies in front of this surface.
// Retail's Mul formula is neutral at amount 0, so a black Mul surface (the
// water sheets outside Lambda's windows) only refracts there.
public float3 translucentApplyFog(uint blendMode, float3 rgb, float visibility,
                                  float3 premulFogColor, float fogWeight, bool fogActive)
{
    float coverage = saturate(1.0f - visibility);
    float amount = saturate(coverage * max(fogWeight, 0.0f));
    if (amount <= 0.0f && !fogActive)
        return rgb;
    float3 fogColor = coverage > 0.0f ? max(premulFogColor, 0.0f) / coverage : float3(0.0f);
    switch (blendMode)
    {
        case kBlendModeAdd:
            return lerp(rgb, rgb * fogColor, amount);
        case kBlendModeMul:
            return rgb + (1.0f - rgb) * lerp(float3(1.0f), fogColor, amount);
        case kBlendModeMulX2:
        {
            float3 m = lerp(float3(1.0f), fogColor, amount);
            return rgb * m + 0.5f * (1.0f - min(m, float3(1.0f)));
        }
        default: // Alpha, PremulAlpha: toward the fog colour, in scene units
            return lerp(rgb, fogColor / kSceneRadianceUnit, amount);
    }
}

// SOMA env-map reflection fog: the reflection is tinted toward rgb * fog.
public float3 translucentApplyReflectionFog(float3 rgb, float visibility,
                                            float3 premulFogColor, float fogWeight)
{
    return translucentApplyFog(kBlendModeAdd, rgb, visibility, premulFogColor, fogWeight, false);
}
