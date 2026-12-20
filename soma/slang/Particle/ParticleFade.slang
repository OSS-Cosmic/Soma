import GeometryStream;
import SceneTypes;
import MaterialRaster;
import TranslucentFade;

float3 particlePosition(UniformObject obj, uint vertex)
{
    uint index = obj.indexHandle != 0ull ? geometryLoad(obj.indexHandle, vertex * 4u) : vertex;
    return asfloat(geometryLoad4(obj.posHandle, index * 16u)).xyz;
}

// HPL3 fades vertex alpha before interpolation. On large glow planes the
// corners can be nearly edge-on even when the centre faces the camera.
// The particle stream has no normals, so recover the plane from the other
// two vertices of this triangle (also works for world-space emitters).
public float particleAngleFade(UniformObject obj, uint vertex, float3 position,
                               float4x4 modelView, float3 viewPosition)
{
    if (obj.posHandle == 0ull || !translucentHasAngleFade(loadTranslucentMaterial(obj.materialID)))
        return 1.0f;
    uint corner = vertex % 3u;
    uint first = vertex - corner;
    float3 a = particlePosition(obj, first + (corner + 1u) % 3u) - position;
    float3 b = particlePosition(obj, first + (corner + 2u) % 3u) - position;
    float3 normal = cross(mul(modelView, float4(a, 0.0f)).xyz,
                          mul(modelView, float4(b, 0.0f)).xyz);
    return translucentAngleFade(normal, -viewPosition);
}

// The retail transparent pass rejects negligible changes to the framebuffer.
// Additive and multiplicative textures can carry visible RGB at zero alpha.
public bool particleContributes(uint mode, float4 source, float opacity, float lightLevel)
{
    const float epsilon = 1.0e-4f;
    if (mode == kBlendModeAdd)
        return max(source.r, max(source.g, source.b)) * opacity * lightLevel >= epsilon;
    if (mode == kBlendModeMul || mode == kBlendModeMulX2)
    {
        float3 delta = abs(source.rgb - (mode == kBlendModeMul ? 1.0f : 0.5f));
        float weight = mode == kBlendModeMul ? opacity : opacity * lightLevel;
        return weight >= epsilon && max(delta.r, max(delta.g, delta.b)) >= epsilon;
    }
    return (mode == kBlendModeAlpha ? source.a * opacity : opacity) >= epsilon;
}
