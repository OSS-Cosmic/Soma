// Applies the Standard renderer's integrated froxel fog (Volumetric/*.slang).
// Standard consumers call computeStandardFog / applyStandardFog; they fall back
// to the legacy Fog.slang result when the volume is not valid this frame (Hybrid
// renderer, reflection captures, volumetric fog off).
#include "../Constants.h"
#include "../VolumetricMedium.h"
import SceneTypes;
import PerFrame.resource;
__exported import Fog;

// Integrated in-scatter (rgb, scene units) and transmittance (rgb) up to the
// far edge of each slice. Bound by every Standard pass that fogs; a 1x1x1
// placeholder when volumetric fog is off.
[vk::binding(84, 2)] Texture3D<float4> gVolumetricInscatter;
[vk::binding(85, 2)] Texture3D<float4> gVolumetricTransmittance;

struct VolumetricSample
{
    float3 inscatter;
    float3 transmittance;
};

void volumetricLoad(int3 c, int3 size, inout float3 inscatter, inout float3 transmittance, float w)
{
    if (c.z < 0) { transmittance += w; return; } // camera side: nothing yet
    c = clamp(c, int3(0), size - 1);
    inscatter += w * gVolumetricInscatter.Load(int4(c, 0)).rgb;
    transmittance += w * gVolumetricTransmittance.Load(int4(c, 0)).rgb;
}

VolumetricSample sampleVolumetric(float3 posW)
{
    uint3 grid = uint3(gPerFrame.volumetricGridX, gPerFrame.volumetricGridY, gPerFrame.volumetricGridZ);
    float4 v = mul(gPerFrame.viewMat, float4(posW, 1.0f));
    float4 clip = mul(gPerFrame.projMat, v);
    float2 uv = clip.xy / max(clip.w, 1.0e-6f) * float2(0.5f, -0.5f) + 0.5f;
    float depth = abs(v.z);
    float far = gPerFrame.volumetricFar;
    float slice = volumetricDepthToSlice(min(depth, far), gPerFrame.zNear, far) * float(grid.z);
    // Texel i holds the integral up to the far edge of slice i, so the
    // coordinate of depth d is slice(d) - 1; below 0 it fades to "clear".
    float3 c = float3(uv * float2(grid.xy) - 0.5f, slice - 1.0f);
    int3 i0 = int3(floor(c));
    float3 f = c - float3(i0);
    int3 size = int3(grid);
    VolumetricSample s;
    s.inscatter = 0.0f;
    s.transmittance = 0.0f;
    [unroll] for (int k = 0; k < 8; ++k)
    {
        int3 o = int3(k & 1, (k >> 1) & 1, (k >> 2) & 1);
        float3 w3 = lerp(1.0f - f, f, float3(o));
        volumetricLoad(i0 + o, size, s.inscatter, s.transmittance, w3.x * w3.y * w3.z);
    }
    // Past the last slice, extend the homogeneous world medium analytically
    // (no light in-scatter): sky and far geometry keep fogging.
    if (depth > far && gPerFrame.fogEnabled != 0u)
    {
        float len = length(posW - gPerFrame.posW) * (1.0f - far / depth);
        float3 sigmaE = gPerFrame.fogSigmaT + gPerFrame.fogSigmaA;
        float3 t = exp(-sigmaE * len);
        float3 farField = any(gPerFrame.fogAmbient > 0.0f) ? gPerFrame.fogAmbient
                                                            : gPerFrame.worldFogColor.rgb / kSceneRadianceUnit;
        float3 S = sigmaE * farField;
        float3 add = select(sigmaE > 1.0e-7f, S * (1.0f - t) / max(sigmaE, 1.0e-7f), S * len);
        s.inscatter += s.transmittance * add;
        s.transmittance *= t;
    }
    return s;
}

// FogResult whose legacy compositing (scene * absorption * visibility +
// color / kSceneRadianceUnit) equals scene * T + inscatter.
FogResult volumetricFogResult(float3 posW)
{
    VolumetricSample s = sampleVolumetric(posW);
    FogResult r;
    float3 t = saturate(s.transmittance);
    r.visibility = saturate(max(t.r, max(t.g, t.b)));
    r.absorption = r.visibility > 1.0e-4f ? t / r.visibility : float3(1.0f);
    r.color = max(s.inscatter, 0.0f) * kSceneRadianceUnit;
    return r;
}

public FogResult computeStandardFog(float3 surfacePosW, float3 cameraPosW, bool transparent = false)
{
    if (gPerFrame.volumetricFog != 0u)
        return volumetricFogResult(surfacePosW);
    return computeFog(surfacePosW, cameraPosW, transparent);
}

public float3 applyStandardFog(float3 sceneColor, float3 surfacePosW, float3 cameraPosW)
{
    if (gPerFrame.volumetricFog == 0u)
        return applyFog(sceneColor, surfacePosW, cameraPosW);
    VolumetricSample s = sampleVolumetric(surfacePosW);
    return max(sceneColor, 0.0f) * saturate(s.transmittance) + max(s.inscatter, 0.0f);
}
