#pragma once
// Vertices that move with the current: SOMA material sway plus force fields
// (helper_sway_offset.hpsl, four-field path).
// Fields carry world position/phase and falloff-start/falloff-length/force.
// forceFieldConfig: max force, time, field count, time of the previous frame.
#include "Sway.h"

float3 forceFieldWorldOffset(UniformObject obj, float3 worldPosition, float time)
{
    float total = 0.0;
    float angle = time;
    for (uint i=0; i<uint(obj.forceFieldConfig.z); ++i)
    {
        float4 prop = obj.forceFieldProperties[i];
        float distanceToField = distance(worldPosition, obj.forceFieldPositions[i].xyz);
        float attenuation = prop.y != 0.0 ? 1.0-(distanceToField-prop.x)/prop.y
                                         : (distanceToField <= prop.x ? 1.0 : 0.0);
        total += max(attenuation*prop.z, 0.0)*sin(obj.forceFieldPositions[i].w+angle);
    }
    total = clamp(total,-obj.forceFieldConfig.x,obj.forceFieldConfig.x);
    return float3(sin(angle)*total,0.0,cos(angle)*total);
}

bool hasVertexMotion(UniformObject obj)
{
    return obj.swayOctaves.w > 0.0f || obj.forceFieldConfig.z > 0.0f;
}

float3 swayWorldOffset(UniformObject obj, float3 worldPosition, float time)
{
    if (obj.swayOctaves.w <= 0.0f) return float3(0.0f);
    return obj.swayOctaves.w > 1.5f
        ? swaySingleDirection(time, worldPosition, obj.swayProperties, obj.swayOctaves.xyz,
                              obj.swayDirection.xyz, obj.swaySampleDirection.xyz)
        : swayAllDirections(time, worldPosition, obj.swayProperties, obj.swayOctaves.xyz);
}

// Offset to add to a local position. uv is the authored one: the sway map's
// alpha weights the whole movement. previousFrame picks last frame's time.
float3 vertexMotionOffset(UniformObject obj, float3 localPosition, float2 uv, bool previousFrame)
{
    if (!hasVertexMotion(obj)) return float3(0.0f);
    float time = previousFrame ? obj.forceFieldConfig.w : obj.forceFieldConfig.y;
    float4x4 model = previousFrame ? obj.prevModelMat : obj.modelMat;
    float3 worldPosition = mul(model, float4(localPosition, 1.0f)).xyz;
    float3 offset = swayWorldOffset(obj, worldPosition, time) + forceFieldWorldOffset(obj, worldPosition, time);
    if (obj.swayOctaves.w > 0.0f)
    {
        // Diffuse and translucent materials share the header and tex[8].
        DiffuseMaterial material = reinterpret<DiffuseMaterial, MaterialDataBlob>(BINDLESS_MATERIALS(obj.materialID));
        if ((material.materialConfig & kMaterialFlagSwayMap) != 0u && material.tex[4] != kInvalidTextureIndex)
        {
            // 8-bit maps are uploaded as R8, where alpha always reads 1.
            float4 weight = sampleBindless2DLevel(material.tex[4], uv, 0.0f);
            offset *= (material.materialConfig & kMaterialFlagIsHeightMapSingleChannel) != 0u ? weight.x : weight.w;
        }
    }
    return mul((float3x3)obj.invModelMat, offset);
}
