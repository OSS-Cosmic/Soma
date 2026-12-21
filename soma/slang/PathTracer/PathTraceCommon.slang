#pragma once
#include "BindlessAccess.h"

// Shared path continuation and hit shading, extracted from
// PathTracePass.rt.slang so a second, reduced-resolution producer can reuse the
// same estimator instead of forking it. Nothing here is stage-specific: the
// entry-point attributes, the stage intrinsics that build a TriangleHit, and
// the output descriptors all stay in the calling .rt.slang.
//
// The two knobs a non-opaque caller needs are parameters rather than constants:
// the trace's ray flags (the opaque tracer forces opaque intersections; a
// reflection producer wants alpha-tested visibility) and the path-vertex budget
// Russian roulette measures against. `enableAnalyticLights` exists so a caller
// carrying its own direct-lighting toggle can drop the light-grid NEE sample
// without a second copy of this function.

#include "../HostDefinitions.h"
#include "../Constants.h"

import SceneTypes;
import Scene;
import RayCone;
import Material;             // load*Material / materialAlphaTest / traceShadowRay / traceReflectionHit
import bindless;             // gSceneObjects, gRtAccel, lights, grid
import Brdf;                 // SurfaceBRDF / prepareSurface / evalBrdf / sampleBrdf
import HitInfo;
import ILight;
import LightExclude;
import PerFrame.resource;
import Fog;                  // computeFogSegment — fog along each traced path segment
import Grid;                 // gridCellPos / gridFlattenCellIndex / gridCellValid (light grid lookup)
import Random;
import DiffuseShading;       // shared DiffuseShading + prepareDiffuseShading
import PathTracer.Transmission; // glass / water specular transmission

// Plane-offset epsilon for the shadow / scatter ray origin.
public static const float kRayEps = 1.0e-3f;

// ScatterPayload.status bit: the path is finished and must not be traced again.
public static const uint kPathTraceStatusTerminated = 0x0002u;

// Flags the opaque path tracer traces with. Kept here so the value stays with
// the trace helper, but passed explicitly by the caller — a reflection producer
// needs alpha-tested (non-FORCE_OPAQUE) visibility instead.
// Procedural primitives are traced: they are the light emitters.
public static const uint kPathTraceOpaqueRayFlags = RAY_FLAG_FORCE_OPAQUE
                                                 | RAY_FLAG_CULL_BACK_FACING_TRIANGLES;

// [status]
// kPathTraceStatusTerminated : terminated
public struct ScatterPayload
{
    public float3 radiance;
    public float3 thp;
    public float3 origin;
    public float3 direction;
    public float firstRayLength;
    public float coneWidth;
    public float coneSpreadAngle;
    public uint currStep;
    public uint transmitCount; // glass/water crossings; capped by kPathTraceMaxTransmissions
    public uint status;
    public uint rngHi;     // RNG state carried in the payload so sampling is consistent across recursion steps
    public uint rngLo;
    // MIS state of the vertex this ray left (the ray origin), where NEE ran:
    // the BSDF pdf of this ray's direction (0 = no NEE vertex behind it, so
    // emitter hits are not counted: the primary vertex's direct light is
    // ReSTIR's, and glass bends the ray off the NEE geometry), and that
    // vertex's NEE candidate set: its light-grid cell (flat index) and packed
    // counts (cell lights | candidates incl. directional << 8).
    public float misBsdfPdf;
    public uint  misCellFlat;
    public uint  misCounts;

    public __init(uint2 rngState)
    {
        this.radiance = float3(0, 0, 0);
        this.thp = float3(1, 1, 1);
        this.origin = float3(0, 0, 0);
        this.direction = float3(0, 0, 0);
        this.firstRayLength = 0.f;
        this.coneWidth = 0.f;
        this.coneSpreadAngle = 0.f;
        this.currStep = 1u;
        this.transmitCount = 0u;
        this.status = 0x0000;
        this.rngHi = rngState.x;
        this.rngLo = rngState.y;
        this.misBsdfPdf = 0.f;
        this.misCellFlat = 0u;
        this.misCounts = 0u;
    }
}

// Shadow rays use inline RayQuery (no shadow-specific miss/anyhit entry
// points needed). RIProgram's RT pipeline layout is single-miss +
// single-hit-group, so keeping shadow off the SBT lets the whole
// pipeline build with one ray type.

// `rayMask` defaults to opaque-only; the path tracer adds kRayMaskTranslucent so
// its paths continue through glass and water (see pathTraceHandleHit).
public void traceScatterRay(inout ScatterPayload scatterPayload, uint rayFlags,
                            uint rayMask = kRayMaskOpaque)
{
    RayDesc ray;
    ray.Origin    = scatterPayload.origin;
    ray.TMin      = 0.f;
    ray.TMax      = 1e30f;
    ray.Direction = scatterPayload.direction;

    TraceRay(
        gRtAccel,
        rayFlags,
        rayMask,
        0, /* hitIdx */
        1, /* rayTypeCount (scatter only — shadow uses inline RayQuery) */
        0, /* missIdx */
        ray,
        scatterPayload
    );
}

// Power heuristic (beta 2).
float misPowerWeight(float pA, float pB)
{
    float a = pA * pA;
    float b = pB * pB;
    return (a + b) > 0.f ? a / (a + b) : 0.f;
}

// BSDF-sampled half of the light estimator. Emitter shapes are procedural
// instances in the TLAS (kRayMaskEmitter), so the traversal itself finds the
// nearest emitter along a bounce ray: emitterIntersect reports it, and the
// closest-hit hands it to pathTraceHandleEmitterHit. The radiance is MIS-
// weighted against the NEE that ran at the ray's origin vertex, and lights are
// opaque, so the path ends there.

// Packed light id of an emitter instance (custom index, see World.cpp).
public uint emitterInstanceLightId(uint customIndex)
{
    return packLightId(customIndex >> kEmitterInstanceTypeShift,
                       customIndex & ((1u << kEmitterInstanceTypeShift) - 1u));
}

// Body of every scatter pipeline's intersection shader: the exact analytic
// shape inside the instance's AABB. A dark emitter (outside its reach seen from
// this origin, masked) reports nothing, so the ray passes through.
public void emitterIntersect()
{
    ILight light = getLight(emitterInstanceLightId(InstanceID()));
    float  t, pdfW;
    float3 Le;
    if (light.hitEmitter(WorldRayOrigin(), WorldRayDirection(), RayTCurrent(), t, Le, pdfW)
        && t >= RayTMin())
    {
        BuiltInTriangleIntersectionAttributes attribs;
        attribs.barycentrics = float2(0.f, 0.f);
        ReportHit(t, kEmitterHitKind, attribs);
    }
}

// Light the bounce ray reached: thp * Le * w_bsdf, then terminate.
void addEmitterRadiance(inout ScatterPayload scatterPayload, float3 Le, float pdfW)
{
    const uint estimator = gPerFrame.ptLightEstimator;
    const uint nCandidates = scatterPayload.misCounts >> 8;
    if (scatterPayload.misBsdfPdf > 0.f && estimator != kPtLightEstimatorNee && nCandidates != 0u)
    {
        float w = 1.f;
        if (estimator == kPtLightEstimatorMis && pdfW > 0.f)
            w = misPowerWeight(scatterPayload.misBsdfPdf, pdfW / float(nCandidates));
        scatterPayload.radiance += scatterPayload.thp * Le * w;
    }
    scatterPayload.status |= kPathTraceStatusTerminated;
}

// Closest-hit body for an emitter instance (HitKind() == kEmitterHitKind).
public void pathTraceHandleEmitterHit(inout ScatterPayload scatterPayload, uint customIndex, float tHit)
{
    float3 hitPos = scatterPayload.origin + scatterPayload.direction * tHit;
    FogResult segFog = computeFogSegment(scatterPayload.origin, hitPos);
    scatterPayload.radiance += scatterPayload.thp * segFog.color / kSceneRadianceUnit;
    scatterPayload.thp      *= segFog.visibility * segFog.absorption;
    if (scatterPayload.currStep == 1u)
        scatterPayload.firstRayLength += tHit;

    // The origin vertex ran no NEE (misBsdfPdf 0: the primary vertex, whose
    // direct light is ReSTIR's, or a ray bent by glass, whose light NEE took
    // through the glass): the emitter is not this path's light source. Step
    // through it; the caller's trace loop re-traces from just past the hit.
    if (scatterPayload.misBsdfPdf <= 0.f)
    {
        scatterPayload.origin = hitPos + scatterPayload.direction * kRayEps;
        return;
    }

    ILight light = getLight(emitterInstanceLightId(customIndex));
    float  t, pdfW;
    float3 Le;
    if (!light.hitEmitter(scatterPayload.origin, scatterPayload.direction, 1e30f, t, Le, pdfW))
    {
        Le = float3(0.f); pdfW = 0.f;
    }
    addEmitterRadiance(scatterPayload, Le, pdfW);
}

// A lamp's emitter sits inside its own mesh, which the traversal hits first.
// "Mesh hit = light hit": on a hit of a mesh that owns lights (emitterOwnerId),
// continue the ray analytically to those lights' emitters behind it. Searched
// in the origin vertex's NEE cell (the lights its NEE could pick).
public bool accumulateOwnedEmitterHit(inout ScatterPayload scatterPayload, uint hitOwnerId, uint hitSubMesh, uint primitive)
{
    if (hitOwnerId == 0u || scatterPayload.misBsdfPdf <= 0.f) return false;
    CellLights cl;
    cl.flat   = scatterPayload.misCellFlat;
    cl.count  = scatterPayload.misCounts & 0xFFu;
    cl.change = 0.f;
    cl.valid  = cl.count != 0u;

    float  bestT   = 1e30f;
    float3 bestLe  = float3(0.f);
    float  bestPdf = 0.f;
    for (uint k = 0u; k < cl.count; ++k)
    {
        ILight light = getLight(cellLightAt(cl, k));
        if (light.getOwnerId() != hitOwnerId) continue;
        // A painted light belongs only to its emitting surface. A hit on
        // another part of the prop must still shade that part normally.
        LightExcludeBox box;
        if (lightFixtureBox(light.getExcludeList(), box) &&
            (box.flags & kLightExcludeEmissivePatch) != 0u &&
            (box.subMesh != hitSubMesh || paintedFaceStrength(box, primitive) <= 0.0f))
            continue;
        float  t, pdfW;
        float3 Le;
        if (light.hitEmitter(scatterPayload.origin, scatterPayload.direction, bestT, t, Le, pdfW))
        {
            bestT = t; bestLe = Le; bestPdf = pdfW;
        }
    }
    if (bestT >= 1e30f) return false;
    addEmitterRadiance(scatterPayload, bestLe, bestPdf);
    return true;
}

public void pathTraceHandleHit(TriangleHit triangleHit, inout ScatterPayload scatterPayload,
                               uint maxPathVertices, bool enableAnalyticLights,
                               bool keepLampGlowOnFirstHit = false)
{
    float triLod;
    VertexData v = getVertexDataAndLodConstant(triangleHit, triLod);
    // This is a secondary traced hit, not a camera pixel or a V-buffer lookup;
    // its position and every subsequent ray origin are world-space geometry, so
    // camera projection jitter has no term to apply.
    // Capture the geometric normal before prepareDiffuseShading overwrites
    // sd.normalW with the normal-mapped normal: cone projection is a geometry
    // term, not a shading-normal term.
    float3 geometricNormalW = v.normalW;
    float hitT = distance(scatterPayload.origin, v.posW);

    // Fog along the segment this ray just travelled (origin -> hit). Light from
    // the hit reaches the origin as `L * visibility + color`, so the in-scatter
    // joins the path radiance at the current throughput and the throughput is
    // then attenuated before anything at the hit is shaded. The primary
    // eye -> surface segment is fogged separately by MainCompositePass, so no
    // segment is fogged twice. In-scatter rides `thp` like emission does: on the
    // diffuse channel `thp` carries the primary 1/albedo, which the composite's
    // `albedo *` cancels exactly as it does for any other radiance.
    FogResult segFog = computeFogSegment(scatterPayload.origin, v.posW);
    scatterPayload.radiance += scatterPayload.thp * segFog.color / kSceneRadianceUnit;
    scatterPayload.thp      *= segFog.visibility * segFog.absorption;
    // Summed so a first segment broken up by glass crossings (which keep
    // currStep at 1) reports the full distance to the first shaded vertex.
    if (scatterPayload.currStep == 1u)
        scatterPayload.firstRayLength += hitT;

    // A lamp mesh hides its own emitter from the traversal: continue to it.
    const UniformObject hitObj = BINDLESS_SCENE_OBJECTS(triangleHit.instanceID);
    if (accumulateOwnedEmitterHit(scatterPayload, hitObj.emitterOwnerId, hitObj.emitterSubMesh, triangleHit.primitiveIndex))
        return;

    RayCone cone;
    cone.width       = scatterPayload.coneWidth;
    cone.spreadAngle = scatterPayload.coneSpreadAngle;
    // Accumulate the width with the incoming spread and use that spread for
    // this hit's LOD and surface footprint. The spread is widened for the
    // next bounce only after its lobe is chosen, so this bounce's material
    // lookup is not blurred by the surface that produced it.
    cone = rayConePropagate(cone, hitT);
    // The payload direction is still the incoming ray here; use it for the
    // cone-to-surface projection before it is overwritten for the next bounce.
    float texLodBase = rayConeTexLodBase(cone, triLod,
                                         geometricNormalW,
                                         scatterPayload.direction);
    float surfaceFootprintW = rayConeSurfaceFootprint(cone, geometricNormalW,
                                                      scatterPayload.direction);
    // Carry the propagated footprint into the next ray's payload.
    scatterPayload.coneWidth       = cone.width;
    scatterPayload.coneSpreadAngle = cone.spreadAngle;

    uint materialID = BINDLESS_SCENE_OBJECTS(triangleHit.instanceID).materialID;

    // Refractive glass / water: a delta interface, not a shaded vertex. Bend or
    // reflect the ray and continue without NEE, BSDF evaluation or Russian
    // roulette, and without spending a bounce from maxPathVertices. NEE at the
    // next opaque vertex still sees lights through the glass, because shadow
    // rays ignore kRayMaskTranslucent (untinted, as glass casts no RT shadow).
    if (isTransmissiveMaterial(materialID))
    {
        RNG trng;
        trng.s = uint2(scatterPayload.rngHi, scatterPayload.rngLo);
        TransmissionSample ts = sampleTransmission(v, materialID, scatterPayload.direction,
                                                   texLodBase, trng);
        scatterPayload.rngHi = trng.s.x;
        scatterPayload.rngLo = trng.s.y;

        scatterPayload.transmitCount++;
        scatterPayload.thp *= ts.tint;
        // The bent ray no longer leaves the NEE vertex in a straight line, so
        // its emitter hits cannot be MIS-paired with that vertex's NEE.
        scatterPayload.misBsdfPdf = 0.f;
        if (scatterPayload.transmitCount > kPathTraceMaxTransmissions || all(scatterPayload.thp <= 0.f))
        {
            scatterPayload.status |= kPathTraceStatusTerminated;
            return;
        }
        // Offset to the side of the geometric surface the new ray travels into.
        float3 Ng = normalize(geometricNormalW);
        scatterPayload.origin    = v.posW + (dot(ts.dir, Ng) > 0.f ? Ng : -Ng) * kRayEps;
        scatterPayload.direction = ts.dir;
        scatterPayload.coneSpreadAngle =
            rayConeWiden(cone, rayConeSurfaceSpreadAngle(0.f, true)).spreadAngle;
        return;
    }

    DiffuseShading sd = prepareDiffuseShading(v, materialID,
                                              BINDLESS_SCENE_OBJECTS(triangleHit.instanceID),
                                              texLodBase, surfaceFootprintW,
                                              /*decodeRoughness=*/true,
                                              /*applyNormalMap=*/true);
    // Full PBR surface for the BSDF (albedo / F0 / GGX alpha). prepareDiffuseShading
    // still supplies posW, the normal-mapped normalW (the BSDF shades with the
    // bumped normal, same as the direct pass) and emission.
    SurfaceBRDF s = prepareSurface(loadDiffuseMaterial(materialID), sd.normalW, v.texC,
                                   texLodBase, sd.detailWeights,
                                   sd.posW, sd.vertexNormalW, sd.surfaceFootprintW);
    diffuseShadingFinishBrdf(s, sd); // object tint + world decals

    // Emission — emissive (illumination-map) surfaces add radiance directly into
    // the path, so they bounce into the indirect term, scaled by the object's
    // giEmissionMul (IllumLightMul). A lamp whose light is counted by NEE and
    // the emitter hit above has 0: its glow is only the camera's picture of the
    // light (MainCompositePass). Water reflections keep the full glow on their
    // first vertex, the mirror picture of it, so a lamp still shows in the water.
    const bool mirrorGlow = keepLampGlowOnFirstHit && scatterPayload.currStep == 1u;
    scatterPayload.radiance += scatterPayload.thp * sd.emission
                             * (mirrorGlow ? 1.0f : hitObj.giEmissionMul);

    // Pull the RNG out of the payload, run NEE + bounce sample, push back.
    RNG rng;
    rng.s = uint2(scatterPayload.rngHi, scatterPayload.rngLo);

    // Direct lighting (one-sample NEE). scatterPayload.direction still holds
    // the incoming ray direction here (overwritten below for the next bounce),
    // so the outgoing/"view" direction ("V") at the hit is its negation; the
    // BSDF is view-dependent.
    //
    // Importance-sample lights from the world-space light grid plus the
    // directional lights (which reach everywhere and are not binned): pick
    // uniformly among the cell's lights and the directional slots
    // (pdf = 1/count). Empty / out-of-grid cell and no sun → no contribution.
    // NEE: one light picked uniformly among the cell's lights and the
    // directional slots (p_sel = 1/count), one point sampled on its emitter
    // shape (ILight.sampleEmitter), MIS-weighted against the BSDF sampling the
    // same shape (accumulateEmitterHit at the next vertex). Full BSDF (evalBrdf)
    // on both halves so they integrate the same function.
    float3 V = -scatterPayload.direction;
    CellLights neeCell = getCellLights(sd.posW);
    const uint nCandidates = enableAnalyticLights ? neeCell.count + getDirectionalLightCount() : 0u;
    const uint estimator = gPerFrame.ptLightEstimator;
    if (nCandidates != 0u)
    {
        uint   pick     = rng.next_uint(nCandidates);
        uint   lightIdx = pick < neeCell.count ? cellLightAt(neeCell, pick)
                                               : directionalLightId(pick - neeCell.count);
        ILight light    = getLight(lightIdx);
        float3 u        = float3(rng.next_float(), rng.next_float(), rng.next_float());
        EmitterSample es;
        if (light.sampleEmitter(sd.posW, sd.surfaceFootprintW, u, es))
        {
            const bool isArea = es.pdfW > 0.f;
            float NdotL = dot(sd.normalW, es.dir);
            // BSDF-only debug: area emitters are reached by bounce rays alone.
            bool skip = NdotL <= 0.f || (isArea && estimator == kPtLightEstimatorBsdf);
            float3 origin = sd.posW + sd.normalW * kRayEps;
            if (!skip && (gPerFrame.allLightsCastShadows != 0u || light.castsShadow()) &&
                !traceShadowRay(origin, es.dir, max(es.distance - kRayEps, 0.f)))
                skip = true;
            if (!skip)
            {
                float3 f = evalBrdf(s, V, es.dir);
                float  invSel = float(nCandidates);
                float3 contrib;
                if (isArea)
                {
                    float pLight = es.pdfW / invSel;          // p_sel * pdfW
                    float w = estimator == kPtLightEstimatorMis
                            ? misPowerWeight(pLight, pdfBrdf(s, V, es.dir)) : 1.f;
                    contrib = f * es.Le * NdotL * (w / pLight);
                }
                else
                {
                    contrib = f * es.Le * NdotL * invSel;     // delta light: NEE only
                }
                scatterPayload.radiance += scatterPayload.thp * contrib;
            }
        }
    }

    // Sample the next bounce from the full BSDF (diffuse or GGX lobe, picked
    // stochastically). `weight` is already f·N.L/pdf with the lobe-selection
    // probability folded in — no cosine / albedo / 1/pSpec on top. V is the
    // incoming ray negated, read BEFORE scatterPayload.direction is overwritten.
    // Category (b): the bounce sampler sees the same traced-ray-derived view
    // direction, entirely in world space; it is not reconstructed from a
    // camera pixel and receives no projection jitter.
    float3 Vb = -scatterPayload.direction;
    float3 bounceL;
    float3 bounceWeight;
    bool   bounceSpecular;
    if (!sampleBrdf(s, Vb, rng, bounceL, bounceWeight, bounceSpecular))
    {
        scatterPayload.status |= kPathTraceStatusTerminated;
        scatterPayload.rngHi = rng.s.x;
        scatterPayload.rngLo = rng.s.y;
        return;
    }

    scatterPayload.origin    = sd.posW + sd.normalW * kRayEps;
    scatterPayload.direction = bounceL;
    scatterPayload.thp      *= bounceWeight;
    // MIS state for the emitter hit the next vertex tests (accumulateEmitterHit).
    scatterPayload.misBsdfPdf  = nCandidates != 0u ? pdfBrdf(s, Vb, bounceL) : 0.f;
    scatterPayload.misCellFlat = neeCell.flat;
    scatterPayload.misCounts   = (enableAnalyticLights ? neeCell.count : 0u) | (nCandidates << 8);
    // `bounceSpecular` makes a near-mirror bounce barely widen while a diffuse
    // bounce widens to the hemisphere bound.
    scatterPayload.coneSpreadAngle =
        rayConeWiden(cone, rayConeSurfaceSpreadAngle(s.rough, bounceSpecular)).spreadAngle;

    // Russian roulette on luminance(thp). There is nothing to finalize into, so
    // the path just keeps going until the caller's bounce budget
    // (maxPathVertices — kPathTraceMaxBounces for the opaque tracer, enforced by
    // its rayGen loop) or RR kills it.
    uint rayStep = maxPathVertices;
    if (scatterPayload.currStep < rayStep)
    {
        float rrValue = dot(scatterPayload.thp, float3(0.2126f, 0.7152f, 0.0722f));
        float prob    = max(0.f, 1.f - rrValue);
        if (rng.next_float() >= prob)
        {
            scatterPayload.thp /= max(1e-12f, 1.f - prob);
            if (any(scatterPayload.thp > 0.f))
                scatterPayload.currStep++;
            else
                scatterPayload.status |= kPathTraceStatusTerminated;

            scatterPayload.rngHi = rng.s.x;
            scatterPayload.rngLo = rng.s.y;
            return;
        }
    }

    scatterPayload.currStep++;

    scatterPayload.rngHi = rng.s.x;
    scatterPayload.rngLo = rng.s.y;
}
