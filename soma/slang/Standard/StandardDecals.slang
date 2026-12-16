#pragma once

// Standard's fullscreen decal projection math.  The object decal list is the
// receiver association prepared by World::Compile; this module deliberately
// does not discover decals spatially or reinterpret the packed surface ID.
import SceneTypes;
import Decal.DecalSurface;

public bool standardDecalBoxHit(GpuDecal decal, float3 positionW,
                                float3 normalW, out float3 localPosition)
{
    return decalBoxHit(decal, positionW, normalW, localPosition);
}

// Propagate the receiver footprint captured before divergent control flow
// through this decal's box projection. Once an atlas coordinate
// is saturated, retaining the old derivative would make an edge sample pull
// in unrelated atlas cells, so the saturated component has no footprint.
public void standardDecalAtlasUVGrad(GpuDecal decal, float3 localPosition,
                                     float3 localPositionDx,
                                     float3 localPositionDy,
                                     out float2 uv, out float2 uvDx,
                                     out float2 uvDy)
{
    uint sx = max(decal.subDivX, 1u);
    uint sy = max(decal.subDivY, 1u);
    float2 raw = decalAtlasUVRaw(decal, localPosition);
    uv = saturate(raw);
    uvDx = float2(-localPositionDx.x / float(sx),
                  -localPositionDx.z / float(sy));
    uvDy = float2(-localPositionDy.x / float(sx),
                  -localPositionDy.z / float(sy));
    if (raw.x <= 0.0f || raw.x >= 1.0f)
    {
        uvDx.x = 0.0f;
        uvDy.x = 0.0f;
    }
    if (raw.y <= 0.0f || raw.y >= 1.0f)
    {
        uvDx.y = 0.0f;
        uvDy.y = 0.0f;
    }
    uv = decalApplyUvMatrix(decal, uv);
    uvDx = decalApplyUvMatrixLinear(decal, uvDx);
    uvDy = decalApplyUvMatrixLinear(decal, uvDy);
}
