// Volumetric fog, pass 2: front-to-back integral along each froxel column.
// Texel z of the outputs holds the in-scatter (scene units) and the
// transmittance from the camera to the far edge of slice z, so
// VolumetricFog.slang composites scene * T + inscatter.
#include "VolumetricCommon.h"
import SceneTypes;
import PerFrame.resource;

[vk::binding(83, 2)] Texture3D<float4> gVolumetricScatterIn;     // inject output
[vk::binding(86, 2)] Texture3D<float4> gVolumetricExtinctionIn;
[vk::binding(87, 2)] RWTexture3D<float4> gVolumetricInscatterOut;
[vk::binding(88, 2)] RWTexture3D<float4> gVolumetricTransmittanceOut;

[shader("compute")]
[numthreads(8, 8, 1)]
void volumetricIntegrate(uint3 id : SV_DispatchThreadID)
{
    uint3 grid = gVolumetric.grid;
    if (any(id.xy >= grid.xy)) return;
    float far = gPerFrame.volumetricFar;
    // Slice lengths are measured along the column's ray, not in view depth.
    float2 uv = (float2(id.xy) + 0.5f) / float2(grid.xy);
    float3 dir;
    float3 p1 = volumetricWorldPos(uv, gPerFrame.zNear, dir);
    float rayScale = length(p1 - gPerFrame.posW) / gPerFrame.zNear;
    float3 inscatter = 0.0f;
    float3 transmittance = 1.0f;
    float prevDepth = 0.0f; // the camera: the first slice starts at the eye
    for (uint z = 0u; z < grid.z; ++z)
    {
        float depth = volumetricSliceDepth(float(z + 1u) / float(grid.z), gPerFrame.zNear, far);
        float len = (depth - prevDepth) * rayScale;
        prevDepth = depth;
        float3 S = gVolumetricScatterIn.Load(int4(id.xy, z, 0)).rgb;
        float3 sigmaE = gVolumetricExtinctionIn.Load(int4(id.xy, z, 0)).rgb;
        float3 slab = float3(volumetricSlabScatter(S.r, sigmaE.r, len),
                             volumetricSlabScatter(S.g, sigmaE.g, len),
                             volumetricSlabScatter(S.b, sigmaE.b, len));
        inscatter += transmittance * slab;
        transmittance *= exp(-sigmaE * len);
        gVolumetricInscatterOut[uint3(id.xy, z)] = float4(inscatter, 1.0f);
        gVolumetricTransmittanceOut[uint3(id.xy, z)] = float4(transmittance, 1.0f);
    }
}
