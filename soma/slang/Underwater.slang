// Pure attenuation, separate from the fog-area buffer and camera scattering.
// Light paths use the unsmoothed distance ramp from deferred_light_frag.
import PerFrame.resource;

public float fogRamp(float distance, float start, float span, float exponent, bool smoothNear)
{
    if (distance <= start || span <= 0.0f) return 0.0f;
    float x = saturate((distance - start) / span);
    if (smoothNear && x < 0.5f)
        x = lerp(x*x*x*(x*(x*6.0f - 15.0f) + 10.0f), x, 2.0f*x);
    return pow(x, max(exponent, 0.0f));
}

public float3 waterAbsorption(float3 tint, float amount)
{
    if (amount <= 0.0f) return float3(1.0f);
    return pow(saturate(tint), float3(amount * 1.2f));
}

public float3 underwaterLightTransmission(float distance)
{
    // Standard volumetric fog: the light path crosses the same physical
    // medium the froxel volume integrates (VolumetricMedium.h), so attenuate
    // with its extinction instead of the legacy distance ramp.
    if (gPerFrame.volumetricFog != 0u && gPerFrame.fogEnabled != 0u)
        return exp(-(gPerFrame.fogSigmaT + gPerFrame.fogSigmaA) * max(distance, 0.0f));
    if ((gPerFrame.fogFlags & 1u) == 0u) return float3(1.0f);
    return waterAbsorption(gPerFrame.fogAbsorption,
        fogRamp(distance, gPerFrame.worldFogStart, gPerFrame.worldFogLength,
                gPerFrame.fogFalloffExp, false));
}

public float3 underwaterDirectionalTransmission()
{
    return (gPerFrame.fogFlags & 1u) != 0u ? gPerFrame.fogAbsorption : float3(1.0f);
}
