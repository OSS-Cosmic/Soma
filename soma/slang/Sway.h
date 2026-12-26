#pragma once
// SOMA vertex sway, from helper_sway_offset.hpsl. Shared with the CPU tests, so
// it only uses what both Slang and tests/graphics/undergrowth_and_sway_test.cpp provide.

// props: x frequency, y amplitude, z speed, w y-frequency multiplier.
SLANG_PUBLIC inline float swayWave(float t, float phase, float3 octaves, float3 offsets)
{
    return sin(t * 1.13f + 7.0f * phase + offsets.x) * octaves.x +
           sin(t * 1.17f + 3.0f * phase + offsets.y) * octaves.y +
           sin(t + phase + offsets.z) * octaves.z;
}

// Sways along x and z.
SLANG_PUBLIC inline float3 swayAllDirections(float time, float3 pos, float4 props, float3 octaves)
{
    float t = time * props.z;
    float y = pos.y * props.w;
    float x = swayWave(t, (pos.z + y) * props.x, octaves, float3(13.0f, 17.0f, 103.0f));
    float z = swayWave(t, (pos.x + x + y) * props.x, octaves, float3(103.0f, 13.0f, 113.0f));
    return float3(x * props.y, 0.0f, z * props.y);
}

// Sways along one direction.
SLANG_PUBLIC inline float3 swaySingleDirection(float time, float3 pos, float4 props, float3 octaves,
                                               float3 direction, float3 sampleDirection)
{
    float3 p = float3(pos.x * sampleDirection.x, pos.y * sampleDirection.y, pos.z * sampleDirection.z);
    float phase = sqrt(p.x * p.x + p.y * p.y + p.z * p.z) * props.x;
    float wave = swayWave(time * props.z, phase, octaves, float3(13.0f, 17.0f, 103.0f)) * props.y;
    return float3(direction.x * wave, direction.y * wave, direction.z * wave);
}
