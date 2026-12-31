/// Copyright 2023 Michael Pollind
/// SPDX-License-Identifier: GPL-3.0
//
// SOMA (HPL3) deferred_gbuffer_decal_frag for the box-projected world decals,
// used by Standard.decal.3d.
//
//   diffuse  = texel (display space, as HPL3's G-buffer holds it)
//   diffuse *= lerp(1, detail * 2, DetailWeight * distance fade)
//   alpha    = texel.a * color.a; discarded at <= 0.01
//   out      = diffuse * color          (blended by the material BlendMode)
//   Alpha decals also blend their normal map (weighted by alpha) and, when
//   they have one, their specular map into the G-buffer.
//
// Standard samples with gradients in its own loop (Standard.decal.3d) and
// shares the per-decal helpers; the ray-traced passes call
// decalApplyToShading (ray-cone LOD) from prepareDiffuseShading.

import SceneTypes;
import BlendModes;
import NormalMap;
import bindless;   // gDecals / gObjectDecalIndices (world set), sampleBindless2DCone
import RayCone;    // decalTexLodBase
import Utils.Color.ColorHelpers;

// Reject receivers nearly perpendicular to the decal's projection axis (a box
// catching side walls), in box-local space.
static const float kDecalFacingCos = 0.25f;

// Box clip; localPosition is the receiver in decal-local space, facing the
// cosine between its normal and the projection axis (local +Y).
bool decalBoxClip(GpuDecal d, float3 positionW, float3 normalW,
                  out float3 localPosition, out float facing)
{
    facing = 0.0f;
    localPosition = mul(d.invModelMat, float4(positionW, 1.0f)).xyz;
    if (any(abs(localPosition) > 0.5f))
        return false;
    float3 localNormal = mul((float3x3)d.invModelMat, normalW);
    float normalLength = length(localNormal);
    if (normalLength < 1.0e-6f)
        return false;
    facing = localNormal.y / normalLength;
    return true;
}

// Box clip and facing cull. One-sided: the retail <DecalMesh> bakes hold only
// surfaces facing local +Y, so a box deeper than a thin wall does not mark the
// wall's far side.
public bool decalBoxHit(GpuDecal d, float3 positionW, float3 normalW,
                        out float3 localPosition)
{
    float facing;
    return decalBoxClip(d, positionW, normalW, localPosition, facing) &&
           facing > kDecalFacingCos;
}

// For receivers whose normal has no reliable sign (glass panes); the caller
// picks the side.
bool decalBoxHitTwoSided(GpuDecal d, float3 positionW, float3 normalW,
                         out float3 localPosition)
{
    float facing;
    return decalBoxClip(d, positionW, normalW, localPosition, facing) &&
           abs(facing) > kDecalFacingCos;
}

// Unclamped atlas UV of the selected cell: projection along local Y, both U
// and V flipped, as in SOMA's baked decal meshes
//   u = 1 - (cellX + x + 0.5) / sx,  v = 1 - (cellY + z + 0.5) / sy
// (checked against the retail <DecalMesh> UVs). Callers saturate.
public float2 decalAtlasUVRaw(GpuDecal d, float3 localPosition)
{
    uint sx = max(d.subDivX, 1u);
    uint sy = max(d.subDivY, 1u);
    float cellX = float(d.subDivIndex % sx);
    float cellY = float(d.subDivIndex / sx);
    return float2(1.0f - (cellX + localPosition.x + 0.5f) / float(sx),
                  1.0f - (cellY + localPosition.z + 0.5f) / float(sy));
}

// Material UV animation on the (saturated) atlas UV, as HPL3 applied the
// material UV matrix to the decal mesh texcoords. Identity for static decals.
public float2 decalApplyUvMatrix(GpuDecal d, float2 uv)
{
    return float2(dot(d.uvMatRow0, uv), dot(d.uvMatRow1, uv)) + d.uvMatOffset;
}

// Linear part only, for UV derivatives.
public float2 decalApplyUvMatrixLinear(GpuDecal d, float2 duv)
{
    return float2(dot(d.uvMatRow0, duv), dot(d.uvMatRow1, duv));
}

// Detail weight at a positive view depth (meters); 0 without a detail map.
public float decalDetailWeight(GpuDecal d, float viewDepth)
{
    if (d.detailTexIndex == kInvalidTextureIndex || !(d.detailWeight > 0.0f))
        return 0.0f;
    float fade = d.detailFadeLength > 1.0e-4f
                     ? saturate(1.0f - (viewDepth - d.detailFadeStart) / d.detailFadeLength)
                     : (viewDepth <= d.detailFadeStart ? 1.0f : 0.0f);
    return d.detailWeight * fade;
}

// Log2 LOD offset for the detail UV (uv * detailUvMul).
public float decalDetailLodOffset(GpuDecal d)
{
    float2 m = abs(d.detailUvMul);
    return log2(max(max(m.x, m.y), 1.0e-4f));
}

// The decal colour in authored display space. `texelLinear` is the sRGB-decoded
// diffuse sample, `detailTexel` the raw detail sample (ignored at weight 0).
public float4 decalSourceDisplay(GpuDecal d, float4 texelLinear,
                                 float3 detailTexel, float detailWeight)
{
    float3 rgb = linearToSRGB(max(texelLinear.rgb, 0.0f));
    if (detailWeight > 0.0f)
        rgb *= lerp(float3(1.0f), detailTexel * 2.0f, detailWeight);
    return float4(rgb, texelLinear.a) * d.color;
}

// HPL3: if (texel.a * color.a <= 0.01) discard.
public bool decalRejected(float4 sourceDisplay)
{
    return !(sourceDisplay.a > kDecalAlphaReject);
}

// Blend the decal into the linear albedo, through display space as the HPL3
// G-buffer did (0.5 stays neutral for MulX2).
public float3 decalBlendAlbedo(uint blendMode, float3 albedoLinear, float4 sourceDisplay)
{
    return sRGBToLinear(blendDisplaySpaceExact(blendMode,
                                               linearToSRGB(max(albedoLinear, 0.0f)),
                                               sourceDisplay));
}

// Only alpha-blended decals write the normal and specular G-buffer.
public bool decalWritesSurface(uint blendMode)
{
    return blendMode == kMaterialBlendModeAlpha || blendMode == kMaterialBlendModePremulAlpha;
}

// World-space tangent frame of the decal's projected UV on a receiver with
// normal N: T along +u (decal-local -X), B along +v (decal-local -Z), both in
// the receiver plane.
public void decalTangentFrame(GpuDecal d, float3 N, out float3 T, out float3 B)
{
    float3 du = -d.invModelMat[0].xyz;  // u = 1 - local x
    float3 dv = -d.invModelMat[2].xyz;  // v = 1 - local z
    T = du - N * dot(N, du);
    B = dv - N * dot(N, dv);
    float tl = dot(T, T), bl = dot(B, B);
    T = tl > 1.0e-12f ? T * rsqrt(tl) : normalize(cross(N, abs(N.y) < 0.99f ? float3(0, 1, 0) : float3(1, 0, 0)));
    B = bl > 1.0e-12f ? B * rsqrt(bl) : cross(N, T);
}

// The decal's world normal from its normal-map texel on the receiver frame.
public float3 decalNormal(GpuDecal d, float4 normalTexel, float3 N, float3 T, float3 B)
{
    float3 nTS = decodeNormalMap(normalTexel, d.decalConfig);
    // Normal map Y points along -v, as with mesh tangents (cross(T, N) * w) and
    // the tangents of the retail <DecalMesh> bakes.
    float3 n = nTS.x * T - nTS.y * B + nTS.z * N;
    float l = dot(n, n);
    return l > 1.0e-12f ? n * rsqrt(l) : N;
}

// Parallax (helper_parallax.hpsl GetParallaxUV_Relief and its use in
// deferred_gbuffer_decal_frag): eight steps down, six halvings back, then less
// of it where the decal fades out. `eyeToSurface`: world, any length.
public float2 decalParallaxUV(GpuDecal d, float2 uv, float2 uvDx, float2 uvDy,
                              float3 eyeToSurface, float3 N)
{
    if (d.heightTexIndex == kInvalidTextureIndex || d.heightScale == 0.0f)
        return uv;
    float3 T, B;
    decalTangentFrame(d, N, T, B);
    float down = abs(dot(eyeToSurface, N));
    if (!(down > 1.0e-3f * length(eyeToSurface)))
        return uv;
    float3 delta = float3(float2(dot(eyeToSurface, T), dot(eyeToSurface, B)) / down * d.heightScale, 1.0f) / 8.0f;
    float3 at = float3(uv, 0.0f);
    for (uint i = 0u; i < 13u; ++i)
    {
        float4 texel = sampleBindless2DGrad(d.heightTexIndex, at.xy, uvDx, uvDy);
        if (at.z < ((d.decalConfig & kDecalConfigHeightInRed) != 0u ? texel.r : texel.a))
            at += delta;
        if (i >= 7u)
        {
            delta *= 0.5f;
            at -= delta;
        }
    }
    return lerp(uv, at.xy, sampleBindless2DGrad(d.diffuseTexIndex, at.xy, uvDx, uvDy).a);
}

// Premultiplied decal specular accumulation (xy = spec, w = coverage).
public void decalAccumulateSpecular(inout float4 acc, float2 spec, float alpha)
{
    acc.xy = spec * alpha + acc.xy * (1.0f - alpha);
    acc.w = alpha + acc.w * (1.0f - alpha);
}

// Resolve accumulated decal specular over the receiver's (intensity, gloss).
// Returns false when no decal specular covers the point.
public bool decalResolveSpecular(float4 acc, bool receiverHasSpec, inout float2 spec)
{
    if (!(acc.w > 1.0e-4f))
        return false;
    float2 decalValue = acc.xy / acc.w;
    float2 base = receiverHasSpec ? spec : float2(0.0f, decalValue.y);
    spec = lerp(base, decalValue, saturate(acc.w));
    return true;
}

// World-space decal query for the ray-traced passes: every decal on the
// receiver's list (UniformObject.decalList) blended into the linear albedo,
// the shading normal and the premultiplied decal specular, sampling through
// the ray cone. Returns true if any decal touched the albedo.
public bool decalApplyToShading(uint decalList, float3 posW, float3 vertexNormalW,
                                float surfaceFootprintW, float viewDepth,
                                inout float3 albedo, inout float3 shadingNormalW,
                                inout float4 specularAcc)
{
    uint count = decalList & 0xFFu;
    uint offset = decalList >> 8;
    bool touched = false;
    for (uint k = 0u; k < count; ++k)
    {
        GpuDecal d = gDecals[gObjectDecalIndices[offset + k]];
        float3 lp;
        if (d.diffuseTexIndex == kInvalidTextureIndex ||
            !decalBoxHit(d, posW, vertexNormalW, lp))
            continue;
        float2 uv = decalApplyUvMatrix(d, saturate(decalAtlasUVRaw(d, lp)));
        float lodBase = decalTexLodBase(d.invModelMat, d.subDivX, d.subDivY,
                                        surfaceFootprintW);
        float4 texel = sampleBindless2DCone(d.diffuseTexIndex, uv, lodBase);
        float detailWeight = decalDetailWeight(d, viewDepth);
        float3 detail = float3(0.5f);
        if (detailWeight > 0.0f)
            detail = sampleBindless2DCone(d.detailTexIndex, uv * d.detailUvMul,
                                          lodBase + decalDetailLodOffset(d)).rgb;
        float4 source = decalSourceDisplay(d, texel, detail, detailWeight);
        if (decalRejected(source))
            continue;
        albedo = decalBlendAlbedo(d.blendMode, albedo, source);
        touched = true;

        if (!decalWritesSurface(d.blendMode))
            continue;
        float alpha = saturate(source.a);
        if (d.normalTexIndex != kInvalidTextureIndex)
        {
            float3 T, B;
            decalTangentFrame(d, vertexNormalW, T, B);
            float3 n = decalNormal(d, sampleBindless2DCone(d.normalTexIndex, uv, lodBase),
                                   vertexNormalW, T, B);
            shadingNormalW = normalize(lerp(shadingNormalW, n, alpha));
        }
        if (d.specularTexIndex != kInvalidTextureIndex)
            decalAccumulateSpecular(specularAcc,
                sampleBindless2DCone(d.specularTexIndex, uv, lodBase).xy, alpha);
    }
    return touched;
}

// ---------------------------------------------------------------------------
// Decals on translucent receivers (window glass, GUI screens). HPL3 baked each
// decal as a mesh on whatever it hit, glass included, and drew it with the
// pass of its material type:
//   Type="Decal": into the G-buffer albedo before lighting, depth tested but
//   not written. The pane is not in the G-buffer, so the decal tints the opaque
//   surface behind it and takes that surface's light
//   (decalGatherReceiverAlbedo, Decal/DecalGlass.3d.slang).
//   Other types: their own geometry on the pane. The forward translucent
//   shaders gather those and fold them into their premultiplied output
//   (decalGatherTranslucent).

// One decal of a translucent receiver's list, sampled at posW. Returns false
// if it does not cover the point.
bool decalSampleTranslucentReceiver(GpuDecal d, float3 posW, float3 normalW,
                                    float3 cameraW, float surfaceFootprintW,
                                    float viewDepth, out float4 texel,
                                    out float4 source)
{
    texel = float4(0.0f);
    source = float4(0.0f);
    float3 lp;
    if (d.diffuseTexIndex == kInvalidTextureIndex ||
        !decalBoxHitTwoSided(d, posW, normalW, lp))
        return false;
    // A pane is seen from both sides and carries one decal per side (the
    // second mirrored). The baked meshes were single sided: keep the decal
    // only for a camera in front of it along the projection axis.
    if (mul(d.invModelMat, float4(cameraW, 1.0f)).y <= lp.y)
        return false;
    float2 uv = decalApplyUvMatrix(d, saturate(decalAtlasUVRaw(d, lp)));
    float lodBase = decalTexLodBase(d.invModelMat, d.subDivX, d.subDivY,
                                    surfaceFootprintW);
    texel = sampleBindless2DCone(d.diffuseTexIndex, uv, lodBase);
    float detailWeight = decalDetailWeight(d, viewDepth);
    float3 detail = float3(0.5f);
    if (detailWeight > 0.0f)
        detail = sampleBindless2DCone(d.detailTexIndex, uv * d.detailUvMul,
                                      lodBase + decalDetailLodOffset(d)).rgb;
    source = decalSourceDisplay(d, texel, detail, detailWeight);
    return !decalRejected(source);
}

// The receiver's Type="Decal" decals as a display-space transform of the
// albedo behind the pane: albedo = albedo * mul + add, the contract of the
// decalMul / decalAdd accumulators. Returns false if none covers the point.
public bool decalGatherReceiverAlbedo(uint decalList, float3 posW, float3 normalW,
                                      float3 cameraW, float surfaceFootprintW,
                                      float viewDepth, out float3 mulDisplay,
                                      out float3 addDisplay)
{
    mulDisplay = float3(1.0f);
    addDisplay = float3(0.0f);
    bool touched = false;
    uint count = decalList & 0xFFu;
    uint offset = decalList >> 8;
    for (uint k = 0u; k < count; ++k)
    {
        GpuDecal d = gDecals[gObjectDecalIndices[offset + k]];
        if ((d.decalConfig & kDecalConfigGBuffer) == 0u)
            continue;
        float4 texel, source;
        if (!decalSampleTranslucentReceiver(d, posW, normalW, cameraW,
                                            surfaceFootprintW, viewDepth, texel, source))
            continue;
        // Every blend mode is affine in the destination: f(0) is the additive
        // term and f(1) - f(0) the factor.
        float3 add = blendDisplaySpaceExact(d.blendMode, float3(0.0f), source);
        float3 keep = blendDisplaySpaceExact(d.blendMode, float3(1.0f), source) - add;
        mulDisplay *= keep;
        addDisplay = addDisplay * keep + add;
        touched = true;
    }
    return touched;
}

// The stack of decals over the receiver is kept as a lit colour (to be scaled
// by the receiver's irradiance), an unlit colour (authored linear) and the
// transmission left for what is underneath.
public struct DecalTranslucentLayer
{
    public float3 lit;
    public float3 unlit;
    public float3 transmission;
    public bool touched;
    public bool needsLighting() { return any(lit > 0.0f); }
};

public DecalTranslucentLayer decalGatherTranslucent(uint decalList, float3 posW,
                                                    float3 normalW, float3 cameraW,
                                                    float surfaceFootprintW,
                                                    float viewDepth)
{
    DecalTranslucentLayer layer;
    layer.lit = float3(0.0f);
    layer.unlit = float3(0.0f);
    layer.transmission = float3(1.0f);
    layer.touched = false;
    uint count = decalList & 0xFFu;
    uint offset = decalList >> 8;
    for (uint k = 0u; k < count; ++k)
    {
        GpuDecal d = gDecals[gObjectDecalIndices[offset + k]];
        // Already in the albedo behind the pane (decalGatherReceiverAlbedo).
        if ((d.decalConfig & kDecalConfigGBuffer) != 0u)
            continue;
        float4 texel, source;
        if (!decalSampleTranslucentReceiver(d, posW, normalW, cameraW,
                                            surfaceFootprintW, viewDepth, texel, source))
            continue;
        float3 c = sRGBToLinear(saturate(source.rgb));
        float a = saturate(source.a);
        // A translucent-type decal went through HPL3's translucent shader:
        // linear texel times the raw decal colour, no display-space product.
        if ((d.decalConfig & kDecalConfigUnlit) != 0u)
            c = max(texel.rgb, 0.0f) * d.color.rgb;
        float3 keep = float3(1.0f);
        float3 add = float3(0.0f);
        switch (d.blendMode)
        {
            case kMaterialBlendModeAdd:         add = c; break;
            case kMaterialBlendModeMul:         keep = c; break;
            case kMaterialBlendModeMulX2:       keep = sRGBToLinear(saturate(2.0f * source.rgb)); break;
            case kMaterialBlendModeAlpha:       keep = float3(1.0f - a); add = c * a; break;
            case kMaterialBlendModePremulAlpha: keep = float3(1.0f - a); add = c; break;
            default:                            continue;
        }
        layer.lit *= keep;
        layer.unlit *= keep;
        layer.transmission *= keep;
        // An additive decal on glass is a light source, not a painted surface:
        // retail shows the 01_02 control room window graphics at full strength
        // over a dark hall. Lit by the pane's irradiance they all but vanish.
        if ((d.decalConfig & kDecalConfigUnlit) != 0u ||
            d.blendMode == kMaterialBlendModeAdd)
            layer.unlit += add;
        else
            layer.lit += add;
        layer.touched = true;
    }
    return layer;
}

// Put the decal stack over a premultiplied (rgb, coverage) translucent output.
// `irradiance` is the receiver's albedo-demodulated irradiance on the scene
// scale; unlit colour goes to scene units like any unlit translucent.
public float4 decalComposeTranslucent(DecalTranslucentLayer layer, float4 premultiplied,
                                      float3 irradiance, float3 absorption)
{
    float3 colour = (layer.unlit / kSceneRadianceUnit + layer.lit * irradiance) * absorption;
    float t = dot(layer.transmission, float3(1.0f / 3.0f));
    return float4(premultiplied.rgb * layer.transmission + colour,
                  1.0f - (1.0f - saturate(premultiplied.a)) * t);
}
