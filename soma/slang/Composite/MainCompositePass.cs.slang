#include "BindlessAccess.h"
// Final composite pass.
//
// Evaluates hard gobo spotlight diffuse lighting after denoising. Reads the
// V-buffer, independently filtered ReSTIR direct irradiance, and REBLUR's two
// indirect outputs. Only the REBLUR outputs are YCoCg-packed and require
// REBLUR_BackEnd_UnpackRadianceAndNormHitDist; direct lighting is linear RGB.
// The diffuse terms are albedo-demodulated, while indirect GGX is already
// outgoing radiance. Hard gobo lights keep their deterministic evaluation here.
// The pass either:
//   * misses → no environment-map eval today, so emits black
//   * hits   → recovers world-space vertex data + diffuse albedo,
//              composites decals onto that albedo, multiplies the summed
//              demodulated diffuse terms by it (they store incoming
//              radiance with the cosθ factor baked in, so the composite
//              weight is just albedo / π · π = albedo), adds the specular
//              channel on top of that product, adds primary-hit emission
//              and applies fog
//
// Runs as a compute pass: one thread per pixel writes the composited result
// into the post-effect pogo buffer bound as a storage image (gOutput). The
// renderer transitions the pogo attach to GENERAL around the dispatch and back
// to COLOR_ATTACHMENT_OPTIMAL afterwards, so the downstream pogo toggle and the
// translucent/particle raster passes are unaffected.

#include "../HostDefinitions.h"
#include "../Constants.h"
// Vendored NRD back end, included the same way NrdPack.cs.slang pulls in the
// front end, so the YCoCg encoding stays authoritative on both sides.
#include "../../../HPL2/extern/NRD/Shaders/NRD.hlsli"

import SceneTypes;
import Scene;
import RayCone;
import bindless;
import HitInfo;
import PerFrame.resource;
import Fog;
import Shading;                     // DiffuseShading / prepareDiffuseShading (re-exported from DiffuseShading.slang)
import Material;                    // loadMaterialHeader (shadow-flag overlay's translucent test)
import Grid;                         // gridCellPos / gridFlattenCellIndex / gridCellValid (decal grid lookup)
import Utils.Color.ColorHelpers;     // linearToSRGB / sRGBToLinear
import BlendModes;                   // blendDisplaySpaceExact (raw eMaterialBlendMode numbering)

struct MainCompositePushConstants
{
    uint overlayMode;
    uint hasTlas;
};

[vk::push_constant]
ConstantBuffer<MainCompositePushConstants> gPushConstants HPL_PUSH_CONSTANT_REGISTER;

// REBLUR's denoised indirect diffuse: albedo-demodulated, YCoCg-packed
// with normalized hit distance in .w.
[vk::binding(0, 2)]
Texture2D<float4> gIndirectLighting;

// RELAX-filtered ReSTIR DI, linear demodulated irradiance.
[vk::binding(3, 2)]
Texture2D<float4> gDirectLighting;

// RELAX-filtered ReSTIR DI specular: outgoing radiance (Standard's per-light
// GGX highlight), added after the albedo multiply.
[vk::binding(1, 2)]
Texture2D<float4> gDirectSpecular;

// Output: the post-effect pogo HDR target, bound as a storage image. The
// renderer puts it in GENERAL for the dispatch and back to COLOR afterwards.
[vk::binding(2, 2)]
RWTexture2D<float4> gOutput;

// Per-viewport decal accumulators: Type="Decal" meshes (Mul/MulX2/Add, no alpha)
// rasterized this frame. decalMul holds the multiplicative factor (white where
// no decal), decalAdd the additive term (black where no decal). Applied to the
// base albedo before lighting: albedo = albedo*decalMul + decalAdd, so the mesh
// decals are lit + fogged by the composite (the V-buffer renderer has no albedo
// G-buffer to write them into). Set-2 slots 6,7 (4,5 are free).
[vk::binding(6, 2)]
Texture2D<float4> gDecalMul;
[vk::binding(7, 2)]
Texture2D<float4> gDecalAdd;

// REBLUR's OUT_SPEC_RADIANCE_HITDIST: the denoised specular lobe, also
// YCoCg-packed. NOT demodulated — there is no single
// albedo to divide out (F0 and roughness vary per texel), so this channel is
// already outgoing radiance and is added AFTER the albedo multiply, not folded
// into it. Set-2 slot 8, the first free one after the decal accumulators.
[vk::binding(8, 2)]
Texture2D<float4> gIndirectSpecular;

[shader("compute")]
[numthreads(16, 16, 1)]
void csMain(uint3 tid : SV_DispatchThreadID)
{
    const uint overlayMode = gPushConstants.overlayMode;
    
    uint2 pixelPos = tid.xy;
    uint  outW, outH;
    gOutput.GetDimensions(outW, outH);
    // Camera-jitter audit (a): composite runs over the full output extent,
    // matching the packed V-buffer and every denoised input. `pixelPos` is the
    // primary raster sample in that common grid; no camera ray is reconstructed
    // and no half-resolution or extra jitter conversion is appropriate.
    if (pixelPos.x >= outW || pixelPos.y >= outH)
        return;   // edge threads of the rounded-up dispatch

    // The hit and v.posW below come from the full-resolution V-buffer (only the
    // barycentrics are POM-perturbed), not from reconstructing a camera ray from
    // pixelPos. They already represent the primary raster sample and need no
    // second jitter term.
    // NOTE: HitInfo.isValid() passes as long as the fields aren't all zero,
    // so the instance-0 / prim-0 / barys-(0,0,0) corner case reads as
    // invalid. Same edge case that already exists for any consumer of the
    // raster V-buffer; not addressed here.
    HitInfo hitInfo = HitInfo(gPackedHitInfo[pixelPos]);

    if (!hitInfo.isValid())
    {
        // Miss pixel — no env-map binding today, emit black.
        // When env map gets wired into the bindless set, this is
        // where the lookup goes:
        //   `float3 envColor = gEnvMap.SampleLevel(..., ray, 0).rgb;`
        gOutput[pixelPos] = float4(0.f, 0.f, 0.f, 1.f);
        return;
    }

    TriangleHit triangleHit = hitInfo.getTriangleHit();
    UniformObject obj = BINDLESS_SCENE_OBJECTS(triangleHit.instanceID);

    if (overlayMode == kOverlayModeShadowFlag)
    {
        // Report what actually blocks shadow rays, not just the authored bit.
        // Mirrors the TLAS mask rule in World.cpp: an instance joins the shadow
        // mask when it is not translucent AND (allLightsCastShadows || authored).
        // Yellow calls out the gap — opaque geometry the artist did NOT flag,
        // occluding anyway because the all-lights policy is on; flipping the
        // authored bit there changes nothing until the policy is off.
        const bool authored    = (obj.renderFlags & kObjectFlagShadowCaster) != 0u;
        const bool translucent = loadMaterialHeader(obj.materialID).type == MATERIAL_TYPE_TRANSLUCENT;
        const bool effective   = !translucent && (gPerFrame.allLightsCastShadows != 0u || authored);

        float3 overlayColor = float3(1.f, 0.f, 0.f);          // not an occluder
        if (effective)
            overlayColor = authored ? float3(0.f, 1.f, 0.f)   // authored caster
                                    : float3(1.f, 1.f, 0.f);  // caster via policy only

        gOutput[pixelPos] = float4(overlayColor, 1.f);
        return;
    }

    uint materialID = obj.materialID;

    // No refraction re-trace happens anywhere: the primary hit read above is the
    // plain rasterized front surface, so at water/glass pixels this shades the
    // translucent surface's own front face. The water surface (tint + reflection)
    // and the glass surface are then drawn on top in their raster passes.
    // Refracted-background support is currently MISSING: the legacy bend-behind
    // was removed and the RT V-buffer meant to replace it was retired without
    // ever running. Known gap, not working behaviour.

    float triLod;
    VertexData v = getVertexDataAndLodConstant(triangleHit, triLod);
    // The primary cone derives its spread from the render extent, so a
    // reduced temporal-upscaling extent widens the footprint automatically.
    float3 toHit  = v.posW - gPerFrame.posW;
    float  hitT   = length(toHit);
    RayCone cone  = rayConePropagate(rayConePrimary(), hitT);
    // Use the geometric interpolated normal: cone-to-surface projection must
    // not be changed by a normal map applied later during shading.
    float texLodBase = rayConeTexLodBase(cone, triLod, v.normalW,
                                         toHit / max(hitT, 1e-6f));
    float surfaceFootprintW = rayConeSurfaceFootprint(cone, v.normalW,
                                                      toHit / max(hitT, 1e-6f));
    DiffuseShading sd = prepareDiffuseShading(v, materialID, obj,
                                              texLodBase, surfaceFootprintW,
                                              /*decodeRoughness=*/false,
                                              /*applyNormalMap=*/true);

    // The world (box) decals are already in sd: prepareDiffuseShading queries
    // them, so direct, indirect and this composite all see the same surface.

    // Rasterized Type="Decal" mesh decals (Mul/MulX2/Add): apply the multiply
    // factor then the additive term (same place + reason as the clustered decals
    // above). Done in DISPLAY (gamma) space — matching the legacy gamma diffuse
    // G-buffer — so MulX2's 0.5-gray neutral stays neutral (2×0.5=1) instead of
    // darkening; saturate matches the legacy UNORM [0,1] clamp. White/black
    // identities leave non-decal pixels unchanged. Lit + fogged below.
    // Category (a): these decal buffers are full-resolution raster outputs, so
    // direct `pixelPos` indexing keeps their primary sample aligned without a
    // UV conversion or an extra jitter term.
    float3 albedoG = linearToSRGB(sd.albedo);
    albedoG = saturate(albedoG * gDecalMul[pixelPos].rgb + gDecalAdd[pixelPos].rgb);
    sd.albedo = sRGBToLinear(albedoG);

    // Legacy cube-map reflection (e.g. AMFP's opaque soliddiffuse sewer water),
    // folded into the albedo like Standard so it is lit the same way.
    sd.albedo = rtCubeMapFold(materialID, sd.albedo, sd.posW, sd.normalW,
                              v.texC, texLodBase);

    bool wantDirect = kDefaultRenderDirectLighting != 0u;
    float3 direct = wantDirect
        ? RELAX_BackEnd_UnpackRadiance(gDirectLighting[pixelPos]).rgb : float3(0.f);
    bool wantIndirect = kDefaultRenderIndirectLighting != 0u;

    // Both REBLUR outputs are YCoCg-packed; unpack before any arithmetic. The
    // .w each carries is the normalized hit distance and is not needed here.
    float3 diffuse = wantIndirect
        ? REBLUR_BackEnd_UnpackRadianceAndNormHitDist(gIndirectLighting[pixelPos]).xyz
        : float3(0.f);
    float3 indirectSpecular = wantIndirect
        ? REBLUR_BackEnd_UnpackRadianceAndNormHitDist(gIndirectSpecular[pixelPos]).xyz
        : float3(0.f);

    // Direct and indirect diffuse are added after their independent filters.
    // Apply albedo exactly once, decals included, to both terms.
    //
    // `indirectSpecular` is NOT demodulated: the path tracer already evaluated
    // its GGX lobe (F0, roughness, NdotV all vary per texel, so there is no one
    // albedo to pull out), making it outgoing radiance already. It is added
    // OUTSIDE the albedo factor. Consequence: projected decals modulate the
    // diffuse channel, but NOT the specular term.
    // Hard gobo lights are excluded from primary ReSTIR DI. Evaluate each
    // deterministically here so NRD cannot blur their projected pattern.
    float3 goboDiffuse = float3(0.f);
    float3 directSpecular = wantDirect
        ? RELAX_BackEnd_UnpackRadiance(gDirectSpecular[pixelPos]).rgb : float3(0.f);
    if (wantDirect && gPushConstants.hasTlas != 0u)
    {
        DirectShade gobo = evaluateDirectGoboShade(sd);
        goboDiffuse = gobo.diffuse;
        directSpecular += gobo.specular;
    }
    // Physical diffuse (linear albedo x irradiance), as HPL3's light buffer;
    // specular, emission and fog are composed independently below.
    float3 finalGather = max(sd.albedo, 0.0f) * max(direct + diffuse + goboDiffuse, 0.0f)
                       + indirectSpecular + max(directSpecular, 0.0f);

    // Emissive (illumination-map) surfaces glow regardless of the indirect
    // toggle — added on top so glowing textures aren't dark. Primary-hit
    // emission stays HERE rather than in the path tracer on purpose: the
    // path tracer's output is denoised downstream by REBLUR, which would blur
    // these sharp emissive texels across the surface.
    finalGather += sd.emission;

    // Per-pixel fog: world fog + each fog-area bounding box from gFogAreas.
    // Replaces the legacy per-object visibility table (which only existed
    // for translucents) — applies uniformly to the opaque composite here.
    // Fog receives V-buffer-derived world position, so it does not reconstruct
    // a camera ray from pixelPos and requires no additional projection jitter.
    finalGather = applyFog(finalGather, v.posW, gPerFrame.posW);

    gOutput[pixelPos] = float4(finalGather, 1.f);
}
