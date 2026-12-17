// SOMA (HPL3) depth of field for the Standard renderer.
//
// Ported from the retail deferred renderer (cRendererDeferred::RenderDOF with
// deferred_dof_focus_frag / deferred_dof_blur_frag, 16 samples). It runs on
// the HDR scene after the opaque pass and before translucents and tone
// mapping, at render resolution:
//
//   dofCoc   scene + depth -> gDofTarget: rgb, signed circle of confusion in
//            alpha (negative = in front of the focus band, positive = behind)
//   dofBlur  gDofSource -> gDofTarget: one axis of a 16-tap (+-8) gather blur,
//            weighted by a Gaussian of the centre CoC and a scatter-as-gather
//            rule (a tap blurrier than the centre counts fully, a sharper one
//            by its CoC ratio). Run once horizontally, once vertically.
//
// The vertical blur keeps the scene alpha (gDofScene) in its output, so the
// result can be copied back over the scene as is.
//
// Resources (set 2; names resolved by host reflection):
//   gDofScene   in   HDR scene colour (sampled)
//   gDofDepth   in   scene depth, standard-Z [0, 1]
//   gDofSource  in   previous pass's output (storage)
//   gDofTarget  out  this pass's output (storage)

#include "../HostDefinitions.h"

[vk::binding(0, 2)] Texture2D<float4>   gDofScene;
[vk::binding(1, 2)] Texture2D<float>    gDofDepth;
[vk::binding(2, 2)] RWTexture2D<float4> gDofSource;
[vk::binding(3, 2)] RWTexture2D<float4> gDofTarget;

struct StandardDofPC {
    float4 focusStartEnd;  // retail avFocusStartEnd (view distance, metres)
    uint2  extent;
    int2   axis;           // (1,0) horizontal, (0,1) vertical
    float  zNear;
    float  zFar;
    uint   keepSceneAlpha; // vertical blur: write the scene alpha
    uint   pad0;
};

[vk::push_constant]
StandardDofPC gPushConstants HPL_PUSH_CONSTANT_REGISTER;

static const int kSamples = 16;
static const int kHalfSamples = kSamples / 2;

[shader("compute")]
[numthreads(8, 8, 1)]
void dofCoc(uint3 dtid : SV_DispatchThreadID)
{
    if (any(dtid.xy >= gPushConstants.extent))
        return;
    const int3 coord = int3(int2(dtid.xy), 0);
    float4 color = gDofScene.Load(coord);
    const float deviceDepth = gDofDepth.Load(coord);
    const float zNear = gPushConstants.zNear;
    const float zFar = gPushConstants.zFar;
    // Standard-Z perspective depth to view distance (as translucentLinearDepth).
    const float depth = zNear * zFar / (zFar - deviceDepth * (zFar - zNear));

    const float4 f = gPushConstants.focusStartEnd;
    const float fNear = max((f.y - depth) / (f.y - f.x), 0.0f);
    const float fFar = max((depth - f.z) / (f.w - f.z), 0.0f);
    color.a = clamp(fFar - fNear, -1.0f, 1.0f);
    gDofTarget[dtid.xy] = color;
}

// Retail Gaussian lookup table (cRendererDeferred::CreateDOF):
// exp(-k^2 / ((CoC)^2 * kSamples * sqrt(2))) for tap distance k.
static float gaussian(float distance, float coc)
{
    const float c = max(coc, 1.0f / 64.0f);
    return exp(-(distance * distance) / (c * c * float(kSamples) * 1.41421356f));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void dofBlur(uint3 dtid : SV_DispatchThreadID)
{
    const uint2 extent = gPushConstants.extent;
    if (any(dtid.xy >= extent))
        return;
    const int2 pixel = int2(dtid.xy);
    const int2 maxPixel = int2(extent) - int2(1, 1);

    const float4 core = gDofSource[uint2(pixel)];
    float4 color = core;
    if (core.a * core.a > 1e-4f)
    {
        // Retail: vSign = sign(core) / (core +- 1e-5), so a sharper tap is
        // weighted tapCoC / |coreCoC| (negative ratios clamp to zero).
        const float invCore = (core.a < 0.0f ? -1.0f : 1.0f) / (core.a + (core.a < 0.0f ? -0.00001f : 0.00001f));
        const float absCore = abs(core.a);
        float totalWeight = 1.0f;
        [unroll]
        for (int i = 1; i <= kHalfSamples; ++i)
        {
            const float g = gaussian(float(i), absCore);
            [unroll]
            for (int s = -1; s <= 1; s += 2)
            {
                const int2 tapPixel = clamp(pixel + gPushConstants.axis * (s * i), int2(0, 0), maxPixel);
                const float4 tap = gDofSource[uint2(tapPixel)];
                const float w = max((tap.a >= core.a ? 1.0f : invCore * tap.a) * g, 0.0f);
                color += tap * w;
                totalWeight += w;
            }
        }
        color /= totalWeight;
    }

    float alpha = core.a;
    if (gPushConstants.keepSceneAlpha != 0u)
        alpha = gDofScene.Load(int3(pixel, 0)).a;
    gDofTarget[dtid.xy] = float4(color.rgb, alpha);
}
