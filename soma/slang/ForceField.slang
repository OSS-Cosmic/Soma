#pragma once
// Retail material sway consumer: helper_sway_offset.hpsl, four-field path.
// Fields carry world position/phase and falloff-start/falloff-length/force.
float3 forceFieldOffset(UniformObject obj, float3 worldPosition)
{
    float total = 0.0;
    float angle = obj.forceFieldConfig.y;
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
