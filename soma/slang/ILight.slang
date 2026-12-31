#pragma once

// Slang-side ILight interface over the host/device-shared light structs declared
// in SceneTypes.slang. Conformances are added via `extension` so the shared
// header stays a pure data-layout file (consumed by both C++ and shader).
//
// Light type is determined by which SSBO an entry lives in (point/spot/area) and
// the per-type count boundaries in gPerFrame — see Scene.slang getLight() — so
// the structs carry no explicit type discriminator.
//
// Usage example:
//   void shadeAny<L : ILight>(L light, float3 worldPos) {
//       LightSample ls;
//       if (light.sample(worldPos, surfaceFootprintW, ls)) { ... }
//   }

#include "BindlessAccess.h"
#include "HostDefinitions.h"
#include "AreaLightBeam.h"
import SceneTypes;
import Underwater;            // light struct fields + kInvalidTextureIndex sentinel
import bindless;             // gTextures2D, gTexturesCube, gMaterialSampler
import Random;               // concentricDiskSample (soft-shadow source sampling)
import RayCone;              // projected-light texture footprint helpers
import PerFrame.resource;    // gPerFrame.physicalLights (retail vs physical falloff)

// -----------------------------------------------------------------------------
// ILight — common shape for the point/spot/box bindless light SSBO entries.
// `sample()` is the entry point of every lighting pass. `surfaceFootprintW` is the
// world-space footprint DIAMETER at the shading point. Lights with projected
// textures need it because their UVs are not the surface triangle's UV
// parametrisation. PointLight uses it for the angular footprint of its cube gobo.
// -----------------------------------------------------------------------------
public interface ILight
{
    // Legacy per-light specular amount (authored diffuse alpha); scales only
    // the specular lobe of shading that honours it (the Standard resolve).
    public float getSpecularScale();
    public bool sample(float3 shadingPosW, float surfaceFootprintW, out LightSample ls);

    // Jittered point on the emitter for soft-shadow rays. `dirToLight` is the unit
    // direction from the shading point to the light (used to orient a perpendicular
    // disk for spherical point/spot sources; area lights ignore it and sample their
    // own plane). `shadingPosW` is the point being shaded — area lights need it to
    // re-derive the barn-door clipped source region, spherical sources ignore it.
    // `u` is a uniform float2 in [0,1). Returns the light center when the source is
    // degenerate (point/spot with sourceRadius 0) => hard shadow.
    public float3 sampleSourcePoint(float3 shadingPosW, float3 dirToLight, float2 u);
};

// Reach window: UE-style (1 - (d/r)^4)^2, reaching EXACTLY zero at `radius` and
// C1 there, so nothing pops when a light leaves a grid cell.
//
// This is what makes `radius` (the light-grid bin reach) a real quantity rather
// than a bookkeeping number. Shading and LightGridBuildPass now cut off at the
// same distance.
//
// radius <= 0 means "no reach authored"; the window is then a no-op, matching
// the old unwindowed behaviour.
// Point/spot radial term, the retail SOMA (HPL3) model (deferred_light_frag):
// pow(1 - d/R, falloff), zero at R, scaled to scene radiance
// (kLegacyLightRadianceScale). intensity is R * Brightness (the promoted retail
// radius, which the gameplay light probe reads), so this also divides by R:
// color * intensity * atten = color * Brightness * pow(1 - d/R, falloff) * scale.
// Gobos are loaded as raw gamma values, and retail decodes them before use
// (deferred_light_frag GammaToLinearCorrection). Not for baked emission profiles
// or an area light's source texture (live screens): those are linear already.
float3 goboToLinear(float3 gobo) { return pow(max(gobo, 0.0), 2.2); }

// Retail SOMA light mask (LightMaskBox): the light reaches only shading points
// inside a world axis-aligned box (shadersource BoxMask:
// atten *= step(max(abs(P - c) * 2 / extent), 1)). halfExtent.x <= 0 => no mask.
public float lightMaskFactor(float3 shadingPosW, float3 maskCenter, float3 maskHalfExtent)
{
    if (maskHalfExtent.x <= 0.0) return 1.0;
    float3 d = abs(shadingPosW - maskCenter) / maskHalfExtent;
    return step(max(max(d.x, d.y), d.z), 1.0);
}

// Does a world AABB (centre, half size) overlap the light's mask box? Grid culling.
public bool lightMaskOverlapsBox(float3 boxCenter, float3 boxHalf, float3 maskCenter, float3 maskHalfExtent)
{
    if (maskHalfExtent.x <= 0.0) return true;
    float3 gap = abs(boxCenter - maskCenter) - (boxHalf + maskHalfExtent);
    return max(max(gap.x, gap.y), gap.z) <= 0.0;
}

public float pointLightAtten(float dist, float radius, float falloff)
{
    if (radius <= 0.0 || dist >= radius) return 0.0;
    float t = 1.0 - dist / radius;
    return (falloff > 0.0 ? pow(t, falloff) : 1.0) * (kLegacyLightRadianceScale / radius);
}

// Retail -> physical intensity scale, power-matched over the reach sphere:
//   retail   P = 4 pi I k R^2 * 2 / ((f+1)(f+2)(f+3))   (k = kLegacyLightRadianceScale)
//   physical P = 4 pi J R * kPhysicalReachWindowIntegral
// so J = I * k R * 2 / ((f+1)(f+2)(f+3)) / kPhysicalReachWindowIntegral. A
// retail light keeps its total light in the room; physical shading only moves
// it toward the source (inverse square). Lamp I 20, R 8.885, f 2.6: J ~ 6.8.
public float physicalIntensityScale(float reach, float falloff)
{
    if (reach <= 0.0) return 0.0;
    float f = max(falloff, 0.0);
    return kLegacyLightRadianceScale * reach * 2.0 / ((f + 1.0) * (f + 2.0) * (f + 3.0))
         / kPhysicalReachWindowIntegral;
}

public float lightReachWindow(float dist, float radius)
{
    if (radius <= 0.0) return 1.0;
    float x  = dist / radius;
    float x4 = (x * x) * (x * x);
    float w  = saturate(1.0 - x4);
    return w * w;
}

// Jittered point on a spherical source of `radius` at `center`, on a disk facing
// the shading point (perpendicular to `dirToLight`). radius <= 0 => the center
// (hard shadow). Shared by point and spot.
float3 diskSourcePoint(float3 center, float radius, float3 dirToLight, float2 u)
{
    if (radius <= 0.0) return center;
    float3 t = normalize(abs(dirToLight.y) < 0.99f
                         ? cross(float3(0.f, 1.f, 0.f), dirToLight)
                         : cross(float3(1.f, 0.f, 0.f), dirToLight));
    float3 b = cross(dirToLight, t);
    float2 d = concentricDiskSample(u) * radius;
    return center + d.x * t + d.y * b;
}

// Barn-door clipped view of the emitter rectangle, in rect-local tangential
// coordinates (x along `right`, y along `up`). `valid` is false when the flaps
// hide the source completely from the shading point.
struct BarnRect
{
    float2 lo;
    float2 hi;
    bool   valid;
};

// One tangential axis of the barn-door clip. The flap hinges on the rect edge at
// +halfExt, tilts from the emission normal by θ (sinA/cosA) and runs L world units,
// so its tip sits at (halfExt + L·sinθ, L·cosθ) in (lateral, depth). From a shading
// point at (coord, lz) the tip occludes the far part of the emitter: the ray through
// the tip, extended back to the emitter plane, is the clip boundary. Returns the
// visible (lo, hi) span on that axis; lo >= hi means nothing is visible.
float2 barnClipAxis(float coord, float halfExt, float lz, float sinA, float cosA, float L)
{
    float h   = L * cosA;              // flap tip depth
    float tip = halfExt + L * sinA;    // flap tip lateral offset

    if (lz > h)
    {
        float inv = 1.0 / (lz - h);
        float hi = min( halfExt, ( tip * lz - coord * h) * inv);
        float lo = max(-halfExt, (-tip * lz - coord * h) * inv);
        return float2(lo, hi);
    }

    // Level with the flaps (between the emitter plane and the tip depth): the point
    // is either inside the channel and sees the whole emitter, or outside a flap,
    // which blocks that side entirely.
    float channel = halfExt + lz * (sinA / cosA);
    if (abs(coord) > channel) return float2(1.0, -1.0);   // empty
    return float2(-halfExt, halfExt);
}

// Both axes of the clip. `dLocal` is the shading point in the rect frame
// (x = right, y = up, z = emission normal, z > 0). L = 0 or θ → 90° (cosA → 0)
// means the flaps are open, so the full rect stays visible.
BarnRect barnClipRect(float3 dLocal, float hw, float hh, float barnDoorAngle, float barnDoorLength)
{
    BarnRect br;
    br.lo    = float2(-hw, -hh);
    br.hi    = float2( hw,  hh);
    br.valid = true;

    float sinA, cosA;
    sincos(barnDoorAngle, sinA, cosA);
    if (barnDoorLength <= 0.0 || cosA <= 1.0e-4) return br;   // open / disabled

    float2 cx = barnClipAxis(dLocal.x, hw, dLocal.z, sinA, cosA, barnDoorLength);
    float2 cy = barnClipAxis(dLocal.y, hh, dLocal.z, sinA, cosA, barnDoorLength);
    br.lo    = float2(cx.x, cy.x);
    br.hi    = float2(cx.y, cy.y);
    br.valid = (br.hi.x > br.lo.x) && (br.hi.y > br.lo.y);
    return br;
}

// Cylinder (tube) light emitter: the closest point to `p` on the segment
// center ± axis·length/2. length <= 0 ⇒ the center (an ordinary point light).
public float3 tubeClosestPoint(float3 center, float3 axis, float length, float3 p)
{
    if (length <= 0.0) return center;
    float h = 0.5 * length;
    float t = clamp(dot(p - center, axis), -h, h);
    return center + axis * t;
}

// Capped tube: only its side emits, not its end discs. A Lambertian cylinder side
// seen at angle θ to its axis shows projected area ∝ sinθ, so scale by
// |cross(L, axis)|: 1 beside the tube, fading to 0 on the axis past either end.
// L = unit direction from the shading point to the emitter point.
// Mirrors CappedTubeFactor (LightParameters.h).
public float tubeCapFactor(float3 L, float3 axis, float tubeLength, uint capEnds)
{
    if (capEnds == 0u || tubeLength <= 0.0) return 1.0;
    return length(cross(L, axis));
}

static const float kBrdfPiL = 3.14159265f;

// Cylinder light emission profile coordinates: a 2D capsule map indexed by the
// closest point on the tube and the azimuth around it. `axial` is the
// receiver's offset along the tube from its centre, `yz` its offset along the
// light's local Y and Z, `tubeLength` the segment length.
//   v = atan2(z, y) / 2pi + 0.5 (wraps)
//   u = [0, 1/8] past the -X end (0 on the axis), [1/8, 7/8] along the body,
//       [7/8, 1] past the +X end.
// Mirrors TubeProfileUV (LightParameters.h) and tube_profile_uv
// (scripts/bake_fixture_profile.py).
public float2 tubeProfileUV(float axial, float2 yz, float tubeLength)
{
    float rho  = length(yz);
    float over = abs(axial) - 0.5 * tubeLength;
    float u;
    if (over > 0.0)
    {
        float end = 0.125 * (1.0 - atan2(over, rho) / (0.5 * kBrdfPiL));
        u = axial < 0.0 ? end : 1.0 - end;
    }
    else
    {
        u = 0.125 + 0.75 * (tubeLength > 0.0 ? axial / tubeLength + 0.5 : 0.5);
    }
    float v = rho > 0.0 ? atan2(yz.y, yz.x) / (2.0 * kBrdfPiL) + 0.5 : 0.5;
    return float2(u, v);
}

// -----------------------------------------------------------------------------
// Box emitter (oriented box, every face shining). Axes X (PointLight.shapeAxisX), Y
// (shapeAxisY), Z = cross(X, Y); h = half extents along them.
// -----------------------------------------------------------------------------

public float3 obbClosestPoint(float3 c, float3 X, float3 Y, float3 h, float3 p)
{
    float3 Z = cross(X, Y);
    float3 r = p - c;
    return c + X * clamp(dot(r, X), -h.x, h.x)
             + Y * clamp(dot(r, Y), -h.y, h.y)
             + Z * clamp(dot(r, Z), -h.z, h.z);
}

// Box area seen from direction L: each face pair shows (face area) * |n . L|.
public float obbProjectedArea(float3 L, float3 X, float3 Y, float3 h)
{
    float3 Z = cross(X, Y);
    return 4.0 * (h.y * h.z * abs(dot(L, X)) + h.x * h.z * abs(dot(L, Y)) + h.x * h.y * abs(dot(L, Z)));
}

// Mean projected area (surface / 4): what `intensity` is normalised to, so the
// box's total power does not depend on its orientation.
public float obbNormArea(float3 h)
{
    return max(2.0 * (h.x * h.y + h.y * h.z + h.x * h.z), 1e-8);
}

// Box radial term (see pointLightRadial): physical inverse square from the
// closest point, capped on-source at the smallest half extent; retail falloff
// otherwise.
public float boxLightRadial(float dist, float3 L, float reach, float falloff, float3 X, float3 Y, float3 h)
{
    if (gPerFrame.physicalLights == 0u)
        return pointLightAtten(dist, reach, falloff);
    float rEq = min(h.x, min(h.y, h.z));
    float d2  = max(dist * dist, rEq * rEq);
    return physicalIntensityScale(reach, falloff) * lightReachWindow(dist, reach)
         * obbProjectedArea(L, X, Y, h) / (obbNormArea(h) * d2);
}

// Total area of the faces x sees (x outside); 0 when x is inside the box.
float obbVisibleArea(float3 c, float3 X, float3 Y, float3 h, float3 x, out float3 q, out float3 w)
{
    float3 Z = cross(X, Y);
    float3 r = x - c;
    q = float3(dot(r, X), dot(r, Y), dot(r, Z));
    w = float3(abs(q.x) > h.x ? 4.0 * h.y * h.z : 0.0,
               abs(q.y) > h.y ? 4.0 * h.x * h.z : 0.0,
               abs(q.z) > h.z ? 4.0 * h.x * h.y : 0.0);
    return w.x + w.y + w.z;
}

// Uniform point over the faces visible from x (area-weighted face choice by
// u.z, uniform on the face by u.xy). Out: point y, outward normal n, the
// visible area aVis (pdfA = 1 / aVis).
public bool obbSampleVisibleFace(float3 c, float3 X, float3 Y, float3 h, float3 x, float3 u,
                          out float3 y, out float3 n, out float aVis)
{
    y = c; n = X;
    float3 q, w;
    aVis = obbVisibleArea(c, X, Y, h, x, q, w);
    if (aVis <= 0.0) return false;
    float3 Z = cross(X, Y);
    float  s = u.z * aVis;
    float2 v = u.xy * 2.0 - 1.0;
    if (s < w.x)
    {
        float sx = q.x > 0.0 ? 1.0 : -1.0;
        n = X * sx;
        y = c + n * h.x + Y * (v.x * h.y) + Z * (v.y * h.z);
    }
    else if (s < w.x + w.y)
    {
        float sy = q.y > 0.0 ? 1.0 : -1.0;
        n = Y * sy;
        y = c + n * h.y + X * (v.x * h.x) + Z * (v.y * h.z);
    }
    else
    {
        float sz = q.z > 0.0 ? 1.0 : -1.0;
        n = Z * sz;
        y = c + n * h.z + X * (v.x * h.x) + Y * (v.y * h.y);
    }
    return true;
}

// Emitter area of a sphere / capsule seen from direction L (unit, receiver ->
// emitter): the round ends show pi r^2 (none when capped), the side 2 r len sin.
public float emitterProjectedArea(float3 L, float r, float3 axis, float len, uint capEnds)
{
    float ends = (capEnds != 0u && len > 0.0) ? 0.0 : kBrdfPiL * r * r;
    return ends + (len > 0.0 ? 2.0 * r * len * length(cross(L, axis)) : 0.0);
}
// Broadside projected area: what `intensity` is normalised to, so a sphere and a
// tube of the same intensity read equally bright face-on.
public float emitterNormArea(float r, float len, uint capEnds)
{
    float ends = (capEnds != 0u && len > 0.0) ? 0.0 : kBrdfPiL * r * r;
    return max(ends + (len > 0.0 ? 2.0 * r * len : 0.0), 1e-8);
}

// Point/spot/tube radial term. Physical (gPerFrame.physicalLights): the emitter
// is a uniform-radiance sphere/capsule of sourceRadius, so a receiver at `dist`
// from its closest point gets intensity * projectedArea / (normArea * dist^2),
// capped at the source surface (dist < r reads as on-source). Windowed to 0 at
// the reach radius, as the grid bins. Retail: pointLightAtten x the cap factor.
public float pointLightRadial(float dist, float3 L, float reach, float falloff,
                              float r, float3 axis, float len, uint capEnds)
{
    if (gPerFrame.physicalLights == 0u)
        return pointLightAtten(dist, reach, falloff) * tubeCapFactor(L, axis, len, capEnds);
    float d2 = max(dist * dist, r * r);
    return physicalIntensityScale(reach, falloff) * lightReachWindow(dist, reach)
         * emitterProjectedArea(L, r, axis, len, capEnds) / (emitterNormArea(r, len, capEnds) * d2);
}

public extension PointLight : ILight
{
    // Emitter shape: a tag (shape & kPointShapeKindMask) plus shared shape data
    // (shapeAxisX / shapeAxisY / shapeExtent) whose meaning depends on the tag.
    public uint shapeKind() { return shape & kPointShapeKindMask; }
    // Oriented box, every face shining: axes shapeAxisX / shapeAxisY /
    // cross(X, Y), half extents shapeExtent.
    public bool isBox() { return shapeKind() == kPointShapeBox; }
    // Capsule (tube): segment along shapeAxisX, half length shapeExtent.x.
    public bool isCapsule() { return shapeKind() == kPointShapeCapsule; }
    // Capsule segment length; 0 for every other shape.
    public float tubeLength() { return isCapsule() ? 2.0 * shapeExtent.x : 0.0; }
    // Capsule only: 1 ⇒ unlit beyond the planes through its ends.
    public uint capEndsFlag() { return (isCapsule() && (shape & kPointShapeCapEnds) != 0u) ? 1u : 0u; }
    // Capsule only: the emission profile is a 2D capsule map, not a cube.
    public bool hasTubeProfile() { return isCapsule() && (shape & kPointShapeProfile2D) != 0u; }
    // Fixture transmission toward `shadingPosW` from the capsule map. `dist` is
    // the distance to the closest point on the tube.
    public float3 tubeProfileAt(float3 shadingPosW, float dist, float surfaceFootprintW)
    {
        float3 d      = shadingPosW - position;
        float  len    = tubeLength();
        float  axial  = dot(d, shapeAxisX);
        // Azimuth in the housing's frame: the light's local Y and Z axes are
        // the second and third columns of the world rotation.
        float2 yz     = mul(d, float3x3(worldToLightX, worldToLightY, worldToLightZ)).yz;
        float  rho    = length(d - shapeAxisX * axial);
        float2 uv     = tubeProfileUV(axial, yz, len);
        // Surface footprint in map space: along the body the map spans the
        // tube's length over 3/4 of u; past an end, a quarter turn over 1/8.
        // Azimuth spans a full turn at radius rho.
        float  f      = (surfaceFootprintW > 0.0 && isfinite(surfaceFootprintW)) ? surfaceFootprintW : 0.0;
        bool   onBody = abs(axial) <= 0.5 * len;
        float  du     = onBody ? 0.75 * f / max(len, 1.0e-6)
                               : 0.125 * f / (max(dist, 1.0e-6) * 0.5 * kBrdfPiL);
        float  dv     = f / (2.0 * kBrdfPiL * max(rho, 1.0e-6));
        // Far field: the receiver sees a longer stretch of the tube.
        float  duFar  = 0.75 * kTubeProfileFarBlur * dist / max(len, 1.0e-6);
        return sampleBindlessTubeProfile(emissionProfileIndex, uv, float2(du, dv), duFar).rgb;
    }
    // How far the shape reaches from `position`, sourceRadius aside: box half
    // diagonal, capsule half length, 0 for a sphere.
    public float shapeHalfSpan()
    {
        switch (shapeKind())
        {
        case kPointShapeBox:     return length(shapeExtent);
        case kPointShapeCapsule: return shapeExtent.x;
        default:                 return 0.0;
        }
    }

    // Where the light is shaded from for `p`: the point itself, for a tube the
    // closest point on its segment, for a box the closest point in the box (the
    // reach and falloff are measured from there).
    public float3 emitterPoint(float3 p)
    {
        if (isBox()) return obbClosestPoint(position, shapeAxisX, shapeAxisY, shapeExtent, p);
        return tubeClosestPoint(position, shapeAxisX, tubeLength(), p);
    }

    public float getSpecularScale() { return specularScale; }
    public float3 sampleSourcePoint(float3 shadingPosW, float3 dirToLight, float2 u)
    {
        if (isBox())
        {
            // A uniform point on the faces the receiver sees; the face choice
            // reuses u.x's low bits.
            float3 y, n;
            float  aVis;
            if (obbSampleVisibleFace(position, shapeAxisX, shapeAxisY, shapeExtent, shadingPosW,
                                     float3(u, frac(u.x * 64.0)), y, n, aVis))
                return y;
            return emitterPoint(shadingPosW);
        }
        if (tubeLength() <= 0.0)
            return diskSourcePoint(position, sourceRadius, dirToLight, u);
        // Tube: a uniform point along the segment (u.x), then the tube's radial
        // jitter on a disk facing the receiver. The disk reuses u.x's low bits so
        // both stay uniform without a third random number.
        float3 center = position + shapeAxisX * ((u.x - 0.5) * tubeLength());
        return diskSourcePoint(center, sourceRadius, dirToLight, float2(frac(u.x * 64.0), u.y));
    }

    // Radiance = color · intensity · windowed softened inverse-square. Still HDR
    // (>1) near the source so lights cross the bloom white point, but now cut off
    // at exactly `radius` — the same distance LightGridBuildPass bins to, so
    // shading and culling agree (see lightReachWindow).
    public bool sample(float3 shadingPosW, float surfaceFootprintW, out LightSample ls)
    {
        ls.Li = float3(0.0); ls.pdf = 1.0; ls.dir = float3(0,0,1); ls.distance = 0.0;
        // Tube lights shade from the closest point on their segment; for a point
        // light emitterPoint is just `position`.
        float3 toLight = emitterPoint(shadingPosW) - shadingPosW;
        float  dist    = length(toLight);
        if (dist <= 0.0) return false;
        float3 L      = toLight / dist;
        if ((shape & kPointShapeEmissivePatch) != 0u)
        {
            // Each patch is oriented with its emitting side along local +Z.
            float facing = dot(cross(shapeAxisX, shapeAxisY), -L);
            if (facing <= 0.0f || dist >= radius || emissionProfileIndex == kInvalidTextureIndex) return false;
            float rootArea = BINDLESS_TEX2D(NonUniformResourceIndex(emissionProfileIndex)).Load(int3(0,0,0)).g;
            float areaOverPi = rootArea * rootArea / 3.14159265f;
            // Cap the solid angle using geometry only. Changing strength
            // must remain linear even right beside the emitter.
            float d2 = dist * dist + 4.0f * shapeExtent.x * shapeExtent.y / 3.14159265f;
            ls.Li = fixtureScale(shadingPosW) * (areaOverPi * facing / max(d2, 1e-8f));
            ls.dir = L;
            ls.distance = dist;
            return true;
        }
        float  radial = isBox()
                      ? boxLightRadial(dist, L, radius, falloff, shapeAxisX, shapeAxisY, shapeExtent)
                      : pointLightRadial(dist, L, radius, falloff,         // zero at the reach radius
                                         sourceRadius, shapeAxisX, tubeLength(), capEndsFlag());
        float  atten  = radial * lightMaskFactor(shadingPosW, maskCenter, maskHalfExtent);
        if (atten <= 0.0) return false;                                    // past the reach — nothing to shade or shadow

        float3 gobo = float3(1.0);
        if (goboTextureIndex != kInvalidTextureIndex)
        {
            // The cube gobo is centred on the light origin, not the tube/box point.
            // float3x3(rows) holds R itself (the rows of the world rotation),
            // so mul(wToL, d) = R d is the inverse of world-to-light. Tube and
            // box lights take R^T d = mul(d, wToL): the cube's +X face then
            // looks along the tube axis (local X), +Y/+Z along local Y/Z.
            // Point lights keep R d, the orientation retail cube gobos were
            // authored against.
            float3x3 wToL = float3x3(worldToLightX, worldToLightY, worldToLightZ);
            bool shaped = tubeLength() > 0.0 || isBox();
            float3 fromLight = shaped ? normalize(shadingPosW - position - L * 1.0e-6) : -L;
            float3 lightLocalDir = shaped ? mul(fromLight, wToL) : mul(wToL, fromLight);
            // The surface triangle's cone LOD base describes its own UVs, not
            // this cube direction; apply the angular cube-map footprint.
            float lodBase = cubeGoboTexLodBase(surfaceFootprintW, dist, lightLocalDir);
            gobo = goboToLinear(sampleBindlessCubeCone(goboTextureIndex, lightLocalDir, lodBase).rgb);
        }

        // A fixture rotates with its housing. Unlike legacy point gobos,
        // profile directions always use the inverse rotation.
        if (emissionProfileIndex != kInvalidTextureIndex && hasTubeProfile())
        {
            gobo *= tubeProfileAt(shadingPosW, dist, surfaceFootprintW);
        }
        else if (emissionProfileIndex != kInvalidTextureIndex)
        {
            float3 d = shadingPosW - position;
            float3 localDir = mul(d, float3x3(worldToLightX, worldToLightY, worldToLightZ));
            if (dot(localDir, localDir) <= 1.0e-12f) return false;
            localDir = normalize(localDir);
            float lod = cubeGoboTexLodBase(surfaceFootprintW, length(d), localDir);
            gobo *= sampleBindlessCubeCone(emissionProfileIndex, localDir, lod).rgb;
        }
        ls.Li       = color * intensity * gobo * atten * underwaterLightTransmission(dist);
        ls.dir      = L;
        ls.distance = dist;
        return true;
    }

    // Scale of an emissive patch's painted face strengths at x: the physical
    // intensity, windowed to the reach and masked. sample() applies the falloff.
    public float3 fixtureScale(float3 x)
    {
        float dist = length(emitterPoint(x) - x);
        return color * (intensity * physicalIntensityScale(radius, falloff) * lightReachWindow(dist, radius)
                        * lightMaskFactor(x, maskCenter, maskHalfExtent)) * underwaterLightTransmission(dist);
    }
};

// Least near clip term of the handheld flashlight, which a surface 0.4 m away
// reaches by itself. By eye; 0 = retail, what the player holds stays black.
static const float kHandheldNearLight = 0.5;

public extension SpotLight : ILight
{
    public float getSpecularScale() { return specularScale; }
    // The source is the disk at the origin, but the shadow segment ends where
    // it crosses the near clip plane: like retail's shadow map, occluders
    // between the origin and the near plane cast nothing.
    public float3 sampleSourcePoint(float3 shadingPosW, float3 dirToLight, float2 u)
    {
        float3 target = diskSourcePoint(position, sourceRadius, dirToLight, u);
        float depthP = dot(shadingPosW - position, direction);
        float denom  = dot(shadingPosW - target, direction);
        if (nearClip <= 0.0 || denom <= 0.0) return target;
        float t = saturate((depthP - nearClip) / denom);
        return shadingPosW + (target - shadingPosW) * t;
    }

    // Retail SOMA spot (deferred_light_frag, LightType_Spot): the point-light
    // falloff from the origin, times the cone (projected gobo; else retail's
    // pow(1 - 2|uv - 0.5|, spotFalloffPow) when authored; else the analytic
    // smoothstep from the FOV edge to the center), times
    // the near clip term max(0, z) * saturate((1 - z) * 128) on the light's
    // projected depth z (0 at NearClipPlane, 1 at the reach): nothing in front
    // of the near plane is lit, except by the handheld flashlight. ls.distance ends at the near plane, so every
    // shadow ray / screen-space shadow march stops there (see sampleSourcePoint).
    public bool sample(float3 shadingPosW, float surfaceFootprintW, out LightSample ls)
    {
        ls.Li = float3(0.0); ls.pdf = 1.0; ls.dir = float3(0,0,1); ls.distance = 0.0;
        float3 toLight = position - shadingPosW;
        float  dist    = length(toLight);
        if (dist <= 0.0) return false;
        float3 L      = toLight / dist;
        float  atten  = pointLightRadial(dist, L, radius, falloff,         // zero at the reach radius
                                         sourceRadius, float3(1, 0, 0), 0.0, 0u);
        // The flashlight sits at the eye, so whatever the player looks at up
        // close would get the steep end of the inverse square: 6x retail at 1 m
        // and 20x at 0.5 m. Past about 3 m this changes nothing.
        if (handheld != 0u) atten = min(atten, pointLightAtten(dist, radius, falloff));
        atten *= lightMaskFactor(shadingPosW, maskCenter, maskHalfExtent);
        if (atten <= 0.0) return false;                                    // past the reach — nothing to shade or shadow

        float4 lc = mul(viewProjection, float4(shadingPosW, 1.0));
        if (lc.w <= 0.0) return false;
        // viewProjection = textureFix(0.5x+0.5 on xyz) · VK projection (z in
        // [0,1], near → far = reach), so undo the bias to get retail's depth.
        float z = 2.0 * (lc.z / lc.w) - 1.0;
        // Hands, tools and documents are drawn within the flashlight's near
        // clip plane: they get what a surface just beyond it gets, not nothing.
        if (handheld != 0u) z = max(z, kHandheldNearLight);
        atten *= max(0.0, z) * saturate((1.0 - z) * 128.0);
        if (atten <= 0.0) return false;                                    // in front of the near plane

        float3 gobo = float3(1.0);
        float  cone = 1.0;
        if (goboTextureIndex != kInvalidTextureIndex)
        {
            float2 uv = lc.xy / lc.w;
            // Before its near clip plane the handheld beam keeps the width it
            // has there, as from a lens: a cone from the eye would be too thin
            // to reach the hands. The light grids allow for it (spotNearTouchesBox).
            if (handheld != 0u && lc.w < nearClip)
                uv = float2(0.5) + (uv - float2(0.5)) * (lc.w / nearClip);
            if (any(uv < float2(0.0)) || any(uv > float2(1.0))) return false;
            // The surface triangle's cone LOD base describes its own UVs, not
            // these projected light coordinates; apply the projective footprint.
            float lodBase = projectedTexLodBase(viewProjection, lc, surfaceFootprintW);
            gobo = goboToLinear(sampleBindless2DCone(goboTextureIndex, uv, lodBase, goboAnimStart).rgb);
        }
        else if (spotFalloffPow > 0.0)
        {
            // Retail SOMA: radial falloff over the projected spot (honours Aspect).
            float2 uv = lc.xy / lc.w;
            cone = pow(max(0.0, 1.0 - distance(uv, float2(0.5)) * 2.0), spotFalloffPow);
            if (cone <= 0.0) return false;
        }
        else
        {
            float cosTheta = dot(-L, direction);
            if (cosTheta < cosOuterAngle) return false;
            cone = smoothstep(cosOuterAngle, 1.0, cosTheta);
        }

        if (emissionProfileIndex != kInvalidTextureIndex)
        {
            float2 uv = lc.xy / lc.w;
            if (any(uv < float2(0)) || any(uv > float2(1))) return false;
            float lod = projectedTexLodBase(viewProjection, lc, surfaceFootprintW);
            gobo *= sampleBindless2DCone(emissionProfileIndex, uv, lod).rgb;
        }
        ls.Li       = color * intensity * gobo * cone * atten * underwaterLightTransmission(dist);
        ls.dir      = L;
        // Shadow segment: receiver to the near plane along L. Only a handheld
        // light reaches a receiver in front of that plane; nothing shadows it.
        float depthP = dot(shadingPosW - position, direction);
        ls.distance = nearClip > 0.0
                    ? dist * max(1.0 - nearClip / max(depthP, 1.0e-6), 1.0e-4) : dist;
        return true;
    }

};

public extension RectLight : ILight
{
    public float getSpecularScale() { return specularScale; }
    // How far the panel reaches from `position` (half its diagonal). The reach is
    // measured from the nearest point of the panel, so culls add this.
    public float shapeHalfSpan()   { return 0.5 * length(float2(width, height)); }
    // Rect-local frame of a shading point: (x along right, y along up, z along the
    // emission normal). Shared by sample() and sampleSourcePoint() so both see the
    // same barn-door clip.
    public float3 toLightLocal(float3 shadingPosW)
    {
        float3 d = shadingPosW - position;
        return float3(dot(d, right), dot(d, up), dot(d, normal));
    }

    // Angular transmission is independent of the source's spatial texture
    // and shadow visibility. The bake uses +X forward, +Y right, +Z up.
    float3 profileAt(float3 local, float surfaceFootprintForProfile)
    {
        if (emissionProfileIndex == kInvalidTextureIndex) return float3(1);
        float3 dir = normalize(local.zxy);
        return sampleBindlessCubeCone(emissionProfileIndex, dir,
            cubeGoboTexLodBase(surfaceFootprintForProfile, length(local), dir)).rgb;
    }

    float areaScale() { return disk != 0u ? kBrdfPiL * 0.25f : 1.0f; }

    // An animated source is one of retail's gobos (water caustics), decoded as on
    // a spot light. A still one tints the panel as stored.
    float3 sourceTexel(float2 uv, float lodBase)
    {
        float3 texel = sampleBindless2DCone(sourceTextureIndex, uv, lodBase).rgb;
        return (sourceTextureIndex & kAnimatedTextureBit) != 0u ? goboToLinear(texel) : texel;
    }

    // The part of the panel `l` (toLightLocal) sees up the beam (AreaLightBeam.h).
    AreaBeam beamAt(float3 l)
    {
        float2 q = l.xy * 2.0f / max(float2(width, height), float2(1.0e-6f));
        return areaBeamAt(l.x, l.y, l.z, length(q), width, height, beamTan, disk != 0u);
    }

    // sample() for a panel with a Beam Spread: a sun seen through a window. The
    // intensity is still spread over the panel, but does not fall off with 1/d².
    bool sampleBeam(float3 shadingPosW, float3 l, float surfaceFootprintW, inout LightSample ls)
    {
        AreaBeam beam = beamAt(l);
        if (!(beam.coverage > 0.0f)) return false;
        float2 c       = float2(beam.centerX, beam.centerY);
        float3 toLight = position + right * c.x + up * c.y - shadingPosW;
        float  dist    = length(toLight);
        if (dist <= 0.0) return false;
        float window = lightReachWindow(dist, radius)
                     * lightMaskFactor(shadingPosW, maskCenter, maskHalfExtent);
        if (window <= 0.0) return false;
        float3 srcTex = float3(1.0);
        if (sourceTextureIndex != kInvalidTextureIndex)
        {
            // Projected along the beam, blurred by the part of the panel seen.
            float2 uv = float2(c.x / width + 0.5, 0.5 - c.y / height);
            float lodBase = areaLightSourceTexLodBase(surfaceFootprintW,
                                2.0f * max(beam.halfX, beam.halfY), width, height);
            if (patternTan > 0.0f)
            {
                // Pattern Blur: stretched over the widening beam, with its own blur.
                float2 edge = disk != 0u ? float2(0.5f * max(width, height))
                                         : float2(0.5f * width, 0.5f * height);
                float2 size = float2(areaBeamPatternExtent(width, edge.x, l.z, beamTan),
                                     areaBeamPatternExtent(height, edge.y, l.z, beamTan));
                uv      = saturate(float2(l.x / size.x + 0.5, 0.5 - l.y / size.y));
                lodBase = areaLightSourceTexLodBase(surfaceFootprintW, 2.0f * l.z * patternTan,
                                                    size.x, size.y);
            }
            srcTex = sourceTexel(uv, lodBase);
        }
        float area  = max(width * height * areaScale(), 1.0e-4);
        ls.Li       = color * (intensity / area) * srcTex * (window * beam.coverage);
        ls.dir      = toLight / dist;
        ls.distance = dist;
        return true;
    }

    float2 samplePlane(BarnRect br, float2 u)
    {
        if (disk != 0u) return concentricDiskSample(u) * float2(width, height) * 0.5f;
        return lerp(br.lo, br.hi, u);
    }

    // Soft shadows sample the actual rectangle: a uniform point across the visible
    // (barn-door clipped) part of the width×height plane. The area itself IS the
    // source, so there is no disk radius — a larger source rectangle casts a softer
    // penumbra — and clipping here is what keeps the penumbra inside the shaped beam.
    public float3 sampleSourcePoint(float3 shadingPosW, float3 dirToLight, float2 u)
    {
        float3 l = toLightLocal(shadingPosW);
        if (l.z <= 0.0) return position;
        if (beamTan > 0.0f)
        {
            // Only the part up the beam, so the penumbra has the spread's width.
            AreaBeam beam = beamAt(l);
            float2 o = disk != 0u ? concentricDiskSample(u) : 2.0f * u - 1.0f;
            return position + right * (beam.centerX + o.x * beam.halfX)
                            + up    * (beam.centerY + o.y * beam.halfY);
        }
        BarnRect br = barnClipRect(l, width * 0.5, height * 0.5, barnDoorAngle, barnDoorLength);
        if (!br.valid) return position;                    // fully occluded: aim at the centre
        float2 p = samplePlane(br, u);
        return position + p.x * right + p.y * up;
    }

    // Analytic closest-point-on-rectangle shading (UE Rect Light model). The
    // emitter is a width×height rect at `position`, framed by (right, up, normal).
    // We shade the closest point on the rect as a softened inverse-square source,
    // windowed to 0 at the attenuation `radius`. Intensity is the TOTAL energy
    // averaged over the surface (radiance = intensity / area), so a bigger rect is
    // dimmer per unit area. An optional `sourceTextureIndex` tints the emission
    // (rect-local UV; does NOT affect shadows — those sample the area in
    // sampleSourcePoint). One-sided: only the +normal hemisphere is lit. pdf = 1.
    // Barn doors (barnDoorAngle θ, barnDoorLength L) confine the beam: four flaps hinged on the
    // rect edges, tilted from the normal by θ and L units long, occlude part of the emitter as
    // seen from the shading point. barnClipRect turns that into a clipped source rectangle, which
    // both moves the closest point and scales the contribution by the visible area fraction, so
    // the beam narrows AND dims at its edge. θ → 90° or L = 0 ⇒ flaps open ⇒ no-op.
    public bool sample(float3 shadingPosW, float surfaceFootprintW, out LightSample ls)
    {
        ls.Li = float3(0.0); ls.pdf = 1.0; ls.dir = float3(0,0,1); ls.distance = 0.0;

        // Shading point in the rect's local frame.
        float3 l  = toLightLocal(shadingPosW);
        float  lx = l.x;
        float  ly = l.y;
        float  lz = l.z;
        if (lz <= 0.0) return false;                       // behind the emitter
        if (beamTan > 0.0f) return sampleBeam(shadingPosW, l, surfaceFootprintW, ls);

        float hw = width  * 0.5;
        float hh = height * 0.5;

        // Barn-door beam shaping: clip the emitter to the part this point can still
        // see past the flaps. Open/disabled flaps leave the full rect.
        BarnRect br = barnClipRect(l, hw, hh, barnDoorAngle, barnDoorLength);
        if (!br.valid) return false;                       // flaps hide the source

        // Closest point on the VISIBLE rect: clamp to the clipped span.
        float  cx = clamp(lx, br.lo.x, br.hi.x);
        float  cy = clamp(ly, br.lo.y, br.hi.y);
        if (disk != 0u)
        {
            float scale = max(1.0f, length(l.xy / max(float2(hw, hh), float2(1.0e-6f))));
            cx = lx / scale;
            cy = ly / scale;
        }
        float3 Q  = position + right * cx + up * cy;

        float3 toLight = Q - shadingPosW;
        float  dist    = length(toLight);
        if (dist <= 0.0) return false;
        float3 L     = toLight / dist;
        float  d2    = dist * dist;

        // Softened inverse-square, windowed to 0 at the attenuation radius.
        // Point and spot now share this window (lightReachWindow) — this light
        // had it first, which is why the shape is the house style.
        float window = lightReachWindow(dist, radius)
                     * lightMaskFactor(shadingPosW, maskCenter, maskHalfExtent);
        if (window <= 0.0) return false;                   // past the reach or outside its mask
        float atten = window / (d2 + kPointLightSourceRadiusSq);

        // Intensity is averaged over the emitter surface (UE semantics).
        float area = max(width * height * areaScale(), 1.0e-4);

        float3 srcTex = float3(1.0);
        if (sourceTextureIndex != kInvalidTextureIndex)
        {
            float2 uv = float2(cx / width + 0.5, 0.5 - cy / height);
            // The surface triangle's cone LOD base describes its own UVs, not
            // this rect-local emitter UV; average the closest-point source
            // texture over the competing surface/emitter footprint.
            float lodBase = areaLightSourceTexLodBase(surfaceFootprintW, dist,
                                                      width, height);
            srcTex = sourceTexel(uv, lodBase);
        }

        // Visible fraction of the emitter after clipping. The closest-point model has
        // no notion of a partly hidden source, so scale the contribution by the area
        // that survives the flaps — this is what dims the beam edge.
        float coverage = disk != 0u ? 1.0f : saturate(((br.hi.x - br.lo.x) * (br.hi.y - br.lo.y)) / area);

        ls.Li       = color * (intensity / area) * srcTex * profileAt(l, surfaceFootprintW) * atten * coverage;
        ls.dir      = L;
        ls.distance = dist;
        return true;
    }

};

// Directional (sun / moon) light: constant radiance from -direction, no falloff
// and no reach. Shadow rays run kDirectionalLightReach toward it, so a miss
// (open sky) counts as lit.
public extension DirectionalLight : ILight
{
    public float getSpecularScale() { return specularScale; }

    // Soft shadows aim into the source cone: a disk kDirectionalLightReach away
    // whose radius subtends the angular radius. cosAngularRadius 1 ⇒ hard ray.
    public float3 sampleSourcePoint(float3 shadingPosW, float3 dirToLight, float2 u)
    {
        float  c         = clamp(cosAngularRadius, 1.0e-3, 1.0);
        float  tanRadius = sqrt(max(1.0 - c * c, 0.0)) / c;
        float3 center    = shadingPosW + dirToLight * kDirectionalLightReach;
        return diskSourcePoint(center, kDirectionalLightReach * tanRadius, dirToLight, u);
    }

    public bool sample(float3 shadingPosW, float surfaceFootprintW, out LightSample ls)
    {
        ls.Li = float3(0.0); ls.pdf = 1.0; ls.dir = float3(0,0,1); ls.distance = 0.0;
        if (radius <= 0.0 || intensity <= 0.0) return false;
        if (lightMaskFactor(shadingPosW, maskCenter, maskHalfExtent) <= 0.0) return false;
        float3 gobo = float3(1.0);
        if (goboTextureIndex != kInvalidTextureIndex)
        {
            // Repeats across the world: gMaterialSampler wraps.
            float2 uv = float2(dot(shadingPosW, goboU) + goboOffsetU,
                               dot(shadingPosW, goboV) + goboOffsetV);
            gobo = goboToLinear(sampleBindless2DCone(goboTextureIndex, uv,
                                        parallelTexLodBase(goboU, goboV, surfaceFootprintW)).rgb);
        }
        ls.Li       = color * intensity * gobo * underwaterDirectionalTransmission();
        ls.dir      = -direction;
        ls.distance = kDirectionalLightReach;
        return true;
    }

};
