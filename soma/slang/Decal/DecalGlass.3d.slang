#include "BindlessAccess.h"
// Type="Decal" world decals on translucent receivers (window glass, screens).
//
// HPL3 drew its baked decal meshes, the parts on glass included, in
// RenderDecals: after the G-buffer, before the lights, depth tested without
// depth writes. The pane is not in the G-buffer, so such a decal blends into
// the albedo of the opaque surface behind it and is lit with that surface.
//
// This pass draws the receivers themselves, depth tested against the opaque
// scene, into the mesh-decal accumulators that the light resolve applies as
//   albedo = albedo * decalMul + decalAdd      (display space)
// Blend state: MakeDecalGlassPipelineDesc.

import bindless;
import SceneTypes;
import PerFrame.resource;
import Decal.DecalSurface;

struct V
{
    float3 posW : TEXCOORD0;
    nointerpolation uint objectId : TEXCOORD1;
    float4 posH : SV_POSITION;
};

struct DecalGlassOut
{
    float4 mulTarget : SV_TARGET0; // dst * rgb
    float4 addTarget : SV_TARGET1; // rgb + dst * (1 - a)
};

[shader("vertex")]
V vsMain(float3 position : POSITION, uint drawInst : SV_InstanceID,
         uint baseInst : SV_StartInstanceLocation)
{
    V v;
    v.objectId = drawInst + baseInst;
    UniformObject object = BINDLESS_SCENE_OBJECTS(v.objectId);
    v.posW = mul(object.modelMat, float4(position, 1.0f)).xyz;
    v.posH = mul(gPerFrame.projMat, mul(gPerFrame.viewMat, float4(v.posW, 1.0f)));
    return v;
}

[shader("pixel")]
DecalGlassOut psMain(V v)
{
    // Derivatives precede any divergent control flow.
    float3 dx = ddx(v.posW);
    float3 dy = ddy(v.posW);
    float footprint = max(length(dx), length(dy));
    if (!isfinite(footprint))
        footprint = 0.0f;
    // The facing test is two sided, so the winding of the cross is irrelevant.
    float3 n = cross(dx, dy);
    float nl = dot(n, n);
    if (!(nl > 0.0f))
        discard;
    n *= rsqrt(nl);

    UniformObject object = BINDLESS_SCENE_OBJECTS(v.objectId);
    float viewDepth = -mul(gPerFrame.viewMat, float4(v.posW, 1.0f)).z;
    float3 mulDisplay, addDisplay;
    if (!decalGatherReceiverAlbedo(object.decalList, v.posW, n, gPerFrame.posW,
                                   footprint, viewDepth, mulDisplay, addDisplay))
        discard;

    DecalGlassOut o;
    o.mulTarget = float4(mulDisplay, 1.0f);
    // One factor for what is already accumulated: exact for Alpha,
    // PremulAlpha and Add, whose mul is grey.
    o.addTarget = float4(addDisplay,
                         1.0f - saturate(dot(mulDisplay, float3(1.0f / 3.0f))));
    return o;
}
