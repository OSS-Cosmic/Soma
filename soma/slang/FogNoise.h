#pragma once
// SOMA fog noise (deferred_fog_frag.hpsl, UseNoise). Retail samples a tiling
// 16^3 random RGB texture, core_value_noise.dds; this makes the same kind of
// noise from a hash. Included by Fog.slang.

static const float kFogNoiseCells = 16.0f;
static const float kFogNoiseMean = 0.516f; // of core_value_noise.dds

float fogNoiseCell(int3 cell)
{
    uint3 c = uint3(cell & 15);
    uint h = (c.x | (c.y << 4) | (c.z << 8)) * 0x9E3779B1u;
    h = (h ^ (h >> 15)) * 0x85EBCA6Bu;
    h ^= h >> 13;
    // The mean of three channels, each mostly 0 or 1.
    float3 rgb = saturate((float3(uint3(h, h >> 8, h >> 16) & 255u) / 255.0f - 0.49f) * 3.0f + 0.5f);
    return dot(rgb, float3(1.0f / 3.0f));
}

// `position` in texture units, `footprint` the pixel's size in cells there.
float fogNoiseSample(float3 position, float footprint)
{
    // Averaging 2^n cells per axis, as the texture's mips do.
    float keep = footprint > 1.0f ? pow(footprint, -1.5f) : 1.0f;
    if (keep < 0.02f) return kFogNoiseMean;
    float3 p = position * kFogNoiseCells - 0.5f;
    float3 base = floor(p), f = p - base;
    int3 c = int3(base);
    float4 low = float4(fogNoiseCell(c), fogNoiseCell(c + int3(1, 0, 0)), fogNoiseCell(c + int3(0, 1, 0)), fogNoiseCell(c + int3(1, 1, 0)));
    float4 high = float4(fogNoiseCell(c + int3(0, 0, 1)), fogNoiseCell(c + int3(1, 0, 1)), fogNoiseCell(c + int3(0, 1, 1)), fogNoiseCell(c + int3(1, 1, 1)));
    float4 z = lerp(low, high, f.z);
    float2 y = lerp(z.xy, z.zw, f.y);
    return lerp(kFogNoiseMean, lerp(y.x, y.y, f.x), keep);
}

// Added to the 0..1 fog amount before its falloff. `noise`: xyz drift,
// w strength. `pixelSize`: width of a pixel one unit away.
float fogNoise(float3 originW, float3 rayDir, float start, float span, float depth,
               float4 noise, float inverseSize, float pixelSize)
{
    if (noise.w <= 0.0f) return 0.0f;
    float4 dist = start + min(8.0f, span) * float4(1.0f, 0.7f, 0.4f, 0.1f);
    // Samples behind the surface fade out over one unit.
    float4 weight = saturate(depth + 0.5f - dist) * float4(1.0f, 1.0f, 0.8f, 0.4f) * noise.w;
    float3 origin = (originW + noise.xyz) * inverseSize;
    float amount = 0.0f;
    for (uint i = 0u; i < 4u; ++i)
    {
        if (weight[i] <= 0.0f) continue;
        float value = fogNoiseSample(origin + rayDir * (dist[i] * inverseSize),
                                     dist[i] * pixelSize * inverseSize * kFogNoiseCells);
        amount = lerp(amount, value, saturate(weight[i] * value));
    }
    return amount;
}
