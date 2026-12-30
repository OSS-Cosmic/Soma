#pragma once
#include "../BindlessAccess.h"
import bindless;
import SceneTypes;
import PerFrame.resource;
import RC.RcCommon;
import Utils.Color.ColorHelpers;

// Radiance of the open sky behind all geometry, as the environment pass draws
// it, times the map's SkyBox LightColor and LightBrightness. `directions` is how many directions
// of the caller cover the sphere, so the cube is read at a matching mip.
float3 rcSkyRadiance(float3 dir, float directions)
{
    float3 scale = float3(gRc.skyLightR, gRc.skyLightG, gRc.skyLightB);
    if (all(scale <= 0.0f) || gPerFrame.skyBoxEnabled == 0u) return float3(0);
    float3 color = gPerFrame.skyBoxColor.rgb;
    uint cube = gPerFrame.skyBoxTextureIndex;
    if (cube != kInvalidTextureIndex)
    {
        uint w, h;
        BINDLESS_TEXCUBE(NonUniformResourceIndex(cube)).GetDimensions(w, h);
        float lod = 0.5f * log2(max(6.0f * float(w) * float(h) / directions, 1.0f));
        color *= sRGBToLinear(max(BINDLESS_TEXCUBE(NonUniformResourceIndex(cube)).SampleLevel(
            BINDLESS_MATERIAL_SAMPLER, dir, lod).rgb, 0.0f));
    }
    return color * scale / kSceneRadianceUnit;
}
