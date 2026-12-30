#pragma once
import Standard.StandardRaster;
import MaterialRaster;
import LightExclude;
import ILight;
import bindless;

// Rays use the raster UV transform and dissolve test.
bool rcHole(UniformObject obj, StandardRasterVertex a, StandardRasterVertex b,
            StandardRasterVertex c, float2 bary)
{
    VertexData v = {};
    float2 uv = a.uv + bary.x * (b.uv - a.uv) + bary.y * (c.uv - a.uv);
    v.texC = mul(obj.uvMat, float4(uv, 0, 1)).xy;
    return materialAlphaTest(v, obj.materialID, obj.dissolveAmount);
}

// Cut-out plants a map marks as casting no shadow don't block a ray this close
// (m) to its start. SOMA's water lily needs it: its leaves are modelled inside
// out, so the culled sheet 3 cm above the visible one would keep it black.
// Farther off they still shade: tree canopies are marked the same way.
static const float kRcCutoutContact = 0.08f;

struct RcHit { uint slot; uint primitive; float2 bary; };

// `probe`: a light probe's ray, which passes the models the player holds.
bool rcTraceGeometry(float3 origin, float3 dir, inout float end, bool shadow, out RcHit hit,
                     uint exclude = 0u, bool probe = false)
{
    hit = {};
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0001f;
    ray.TMax = end;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    // Shadow rays respect the mesh's own culling, like Material.slang
    // traceShadowRay: only a face the camera would see occludes, so an
    // interior shell (single-sided, facing into the room) blocks every light
    // outside it. The TLAS adds a cull-free twin for two-sided casters.
    // `exclude` (the light's excludeList, shadow rays only): hits inside its
    // kLightExcludeShadow boxes don't occlude. Forcing non-opaque sends opaque
    // instances through the candidate loop, so only such lights pay for it.
    bool excluding = shadow && exclude != 0u && lightExcludeAny(exclude, kLightExcludeShadow);
    q.TraceRayInline(gRtAccel, shadow ? (RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH |
                                         RAY_FLAG_CULL_BACK_FACING_TRIANGLES |
                                         (excluding ? RAY_FLAG_FORCE_NON_OPAQUE : 0u)) : 0u,
                     shadow ? (probe ? kRayMaskProbeShadow : kRayMaskShadow)
                            : (probe ? kRayMaskProbeOpaque : kRayMaskOpaque), ray);
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
        if (excluding && lightExcluded(exclude, origin + dir * q.CandidateTriangleRayT(),
                                       kLightExcludeShadow))
            continue;
        UniformObject obj = BINDLESS_SCENE_OBJECTS(q.CandidateInstanceID());
        // (`excluding` sends solid instances through here too: those block.)
        if (!excluding && q.CandidateTriangleRayT() < kRcCutoutContact &&
            (obj.renderFlags & kObjectFlagShadowCaster) == 0u) continue;
        uint i = q.CandidatePrimitiveIndex() * 3u;
        if (!rcHole(obj, fetchStandardRasterVertex(obj,i), fetchStandardRasterVertex(obj,i+1),
                    fetchStandardRasterVertex(obj,i+2), q.CandidateTriangleBarycentrics()))
            q.CommitNonOpaqueTriangleHit();
    }
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return false;
    hit.slot = q.CommittedInstanceID();
    hit.primitive = q.CommittedPrimitiveIndex();
    hit.bary = q.CommittedTriangleBarycentrics();
    end = q.CommittedRayT();
    return true;
}

// The first surface of anything along the segment, either face: opaque,
// translucent or shadow-only. For the short stretch inside a light's fixture
// box (RcShadowCommon.h rcFixtureLight).
bool rcTraceFirstSurface(float3 origin, float3 dir, inout float end, out RcHit hit)
{
    hit = {};
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0f;
    ray.TMax = end;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(gRtAccel, RAY_FLAG_FORCE_NON_OPAQUE,
                     kRayMaskOpaque | kRayMaskTranslucent | kRayMaskShadow, ray);
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
        UniformObject obj = BINDLESS_SCENE_OBJECTS(q.CandidateInstanceID());
        uint i = q.CandidatePrimitiveIndex() * 3u;
        if (!rcHole(obj, fetchStandardRasterVertex(obj,i), fetchStandardRasterVertex(obj,i+1),
                    fetchStandardRasterVertex(obj,i+2), q.CandidateTriangleBarycentrics()))
            q.CommitNonOpaqueTriangleHit();
    }
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return false;
    hit.slot = q.CommittedInstanceID();
    hit.primitive = q.CommittedPrimitiveIndex();
    hit.bary = q.CommittedTriangleBarycentrics();
    end = q.CommittedRayT();
    return true;
}
// 0 when geometry blocks the segment from s along `dir` (unit) for `distance`,
// 1 otherwise. The shared end of every shadow ray: the receiver's offset and
// the stretch near the emitter that casts nothing.
float rcTriangleVisibilityTo(RcSurface s, float3 dir, float distance, float reach, uint exclude = 0u,
                             bool probe = false)
{
    // G-buffer positions lose precision with distance. Back faces are culled,
    // so the offset alone keeps the receiver and its neighbours from catching
    // the ray.
    float viewDepth = abs(mul(gPerFrame.viewMat, float4(s.position, 1)).z);
    float bias = max(max(0.0005f, viewDepth * 2e-4f),
                     max(abs(s.position.x),max(abs(s.position.y),abs(s.position.z))) * 1e-6f);
    // Slope-scaled: s.normal is the interpolated vertex normal, so near the
    // terminator the flat triangles around the receiver can face away from
    // the light while it still faces it. Grazing rays then clip neighbouring
    // faces and band per triangle. Up to 8x the base offset at grazing.
    float cosine = saturate(dot(s.normal, dir));
    float slope = cosine > 0.125f ? sqrt(max(1.0f - cosine * cosine, 0.0f)) / cosine : 7.0f;
    bias *= 1.0f + min(slope, 7.0f);
    float3 segment = rcBiasedSegment(dir, distance, s.normal, bias);
    float len = length(segment);
    float end = len - rcPointShadowNear(reach);
    if (end <= bias || dot(segment,dir) <= 0) return 1;
    RcHit hit;
    return rcTraceGeometry(s.position + bias*s.normal, segment / len, end, true, hit, exclude, probe) ? 0.0f : 1.0f;
}

// Shadow ray from the surface to the emitter. With `radius` > 0 it aims at a
// point of the emitter's disk (facing the receiver) chosen by `u`, so the
// filtered result is a penumbra; radius 0 aims at the centre. `exclude` is the
// light's excludeList: geometry in its kLightExcludeShadow boxes doesn't occlude.
float rcTriangleVisibility(RcSurface s, LightSample ls, float reach, float radius = 0.0f,
                           float2 u = float2(0.5f), uint exclude = 0u, bool probe = false)
{
    float3 dir = ls.dir;
    float distance = ls.distance;
    if (radius > 0.0f && radius < distance && isfinite(distance))
    {
        float3 axis = abs(dir.z) < 0.999f ? float3(0,0,1) : float3(0,1,0);
        float3 t = normalize(cross(axis, dir));
        float3 b = cross(dir, t);
        float2 d = rcDiskSample(u.x, u.y) * radius;
        float3 toPoint = dir * distance + t * d.x + b * d.y;
        distance = length(toPoint);
        dir = toPoint / distance;
    }
    return rcTriangleVisibilityTo(s, dir, distance, reach, exclude, probe);
}

// Bounce lighting uses each light's recent peak (SceneTypes bounce*,
// iLight::GetSteadyLight): a flickering lamp's direct light animates, its
// indirect light stays steady instead of every probe trailing the flicker at
// its own rate.
PointLight rcSteady(PointLight l) { l.color = l.bounceColor; l.intensity = l.bounceIntensity; l.radius = l.bounceRadius; return l; }
SpotLight rcSteady(SpotLight l) { l.color = l.bounceColor; l.intensity = l.bounceIntensity; l.radius = l.bounceRadius; return l; }
RectLight rcSteady(RectLight l) { l.color = l.bounceColor; l.intensity = l.bounceIntensity; l.radius = l.bounceRadius; return l; }
