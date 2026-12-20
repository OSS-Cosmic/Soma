#pragma once

// RT-free bindless declarations used only by the Standard environment pass.
// Do not import bindless.slang here: that module also declares the shared TLAS
// and would make this otherwise raster-only shader advertise ray tracing.
#include "Constants.h"
#include "BindlessAccess.h"
import SceneTypes;
import PerFrame.resource;

#if defined(METAL)
import bindless;
#else
import CubeBindings;
#endif

public float4 sampleEnvironmentCube(uint idx, float3 dir, float lodBase)
{
    if (idx == kInvalidTextureIndex)
        return float4(0.0f, 0.0f, 0.0f, 1.0f);
    // This is an explicit mip level, not a ray-cone footprint. A zero sky
    // level must not become log2(textureSize), which selects the blurriest mip.
    return BINDLESS_TEXCUBE(NonUniformResourceIndex(idx)).SampleLevel(
        BINDLESS_MATERIAL_SAMPLER, dir, lodBase);
}
