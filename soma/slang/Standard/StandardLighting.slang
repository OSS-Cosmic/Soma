#pragma once
#include "BindlessAccess.h"

// Shared raster lighting helpers.
#include "../HostDefinitions.h"
#include "../Constants.h"
import SceneTypes;
import MaterialRaster;
import PerFrame.resource;
import bindless;
import Utils.Color.ColorHelpers;


// StandardLightCounts.useLightGrid (StandardLightData.h eStandardLightGrid).
public static const uint kStandardLightGridNone = 0u;     // none: walk every light
public static const uint kStandardLightGridWorld = 1u;    // LightGridBuildPass
public static const uint kStandardLightGridCascades = 2u; // the radiance cascades' lists (RC/RcLightList.h)

// The opaque resolve's constant block. Light counts live in gPerFrame.
public struct StandardLightCounts
{
    public float specularIntensity;   // global scale on the resolve's specular
    public uint decalSurface;         // 1 = standardDecalSpecularInput holds this frame's decal specular
    public uint useLightGrid;         // kStandardLightGrid*: which grid lists the lights of a cell
    public uint meshDecalMask;       // bit 0 = multiply, bit 1 = additive
};

public struct StandardLightSurface
{
    public float3 color;       // material color before lighting (AO identity lives here)
    public float3 normal;
    public float3 position;
    public float2 uv;
    public float2 specular;    // legacy spec map: intensity, gloss
    public float specularScale;
};

public float3 standardSafeNormalize(float3 value, float3 fallback)
{
    float squaredLength = dot(value, value);
    return isfinite(squaredLength) && squaredLength > 1.0e-12f
        ? value * rsqrt(squaredLength) : fallback;
}

public float3 standardOrthoTangent(float3 normal)
{
    float3 axis = abs(normal.z) < 0.999f
        ? float3(0.0f, 0.0f, 1.0f) : float3(0.0f, 1.0f, 0.0f);
    return standardSafeNormalize(cross(axis, normal), float3(1.0f, 0.0f, 0.0f));
}

public float3 standardPointGoboDirection(float4x4 lightRotation, float3 worldLightDirection)
{
    return mul((float3x3)lightRotation, worldLightDirection);
}
