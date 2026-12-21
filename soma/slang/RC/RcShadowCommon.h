#include "../BindlessAccess.h"
#include "../HostDefinitions.h"
#include "../Constants.h"
import SceneTypes;
import bindless;
import PerFrame.resource;
import ILight;
import RC.RcCommon;
#include "RcTriangles.h"

// Layer 0: diffuse visibility ratio (rgb) of the local lights, a = shadowed
//          light (local or directional) present.
// Layer 1: specular visibility ratio (rgb), a = directional (sun) visibility.
// Directional lights are kept out of the local ratio: pooled with a lamp, an
// occluded sun would leak by the lamp's share of the power.
[vk::binding(57, 2)] RWTexture2DArray<float4> gRcVisibilityRW;
[vk::binding(59, 2)] Texture2D<uint4> gRcSurface;
// Temporal light reservoir (chandra algorithm/ris.rs): last frame's choice per
// pixel, reprojected with the motion vectors and validated against last
// frame's filtered depth/normal (the denoiser's display image).
[vk::binding(60, 2)] Texture2D<float2> gRcMotion;
[vk::binding(66, 2)] Texture2DArray<float4> gRcPrevGeometry;
[vk::binding(67, 2)] Texture2D<uint2> gRcReservoirPrev;
[vk::binding(68, 2)] RWTexture2D<uint2> gRcReservoirOut;

// Project a sample on the biased segment. Negative values are in front.
bool rcDepth(float3 p, out uint2 pixel, out float delta, out float3 scene)
{
    pixel = uint2(0); delta = 0; scene = float3(0);
    float4 v = mul(gPerFrame.viewMat, float4(p, 1));
    float4 clip = mul(gPerFrame.projMat, v);
    if (clip.w <= 0.0f || any(abs(clip.xy) >= clip.w)) return false;
    float2 uv = clip.xy / clip.w * float2(0.5f,-0.5f) + 0.5f;
    uint2 size = uint2(gRc.screenWidth, gRc.screenHeight);
    pixel = min(uint2(uv * float2(size)), size - 1u);
    float4 hit = gRcPosition.Load(int3(pixel,0));
    scene = hit.xyz;
    delta = abs(v.z) - abs(mul(gPerFrame.viewMat, float4(scene,1)).z);
    return hit.w > 0.0f;
}

// `jitter` in [0,1) offsets the march per pixel so the fixed step pattern
// becomes noise the filter removes instead of regular bands.
float rcContact(RcSurface s, LightSample ls, float radius, float reach, float jitter)
{
    float bias = gRc.baseInterval * 0.25f;
    float3 origin = s.position + s.normal * bias;
    float3 segment = rcBiasedSegment(ls.dir, ls.distance, s.normal, bias);
    float len = length(segment);
    float limit = min(rcShadowSegment(len, rcEmitterTrim(radius,reach)), 32.0f);
    if (limit <= bias || dot(segment, ls.dir) <= 0) return 1;
    float3 dir = segment / len;
    uint count = 24u;
    float prev = bias;
    for (uint i = 1; i <= count; ++i)
    {
        float t = lerp(bias, limit, (float(i) - jitter) / float(count));
        uint2 pixel;
        float delta;
        float3 hit;
        if (rcDepth(origin + t * dir, pixel, delta, hit) && delta > 0 && delta < gRc.screenThickness + t - prev)
        {
            float lo = prev, hi = t;
            [unroll]
            for (int j = 0; j < 3; ++j)
            {
                float mid = (lo + hi) * 0.5f;
                if (rcDepth(origin + mid * dir, pixel, delta, hit) && delta > 0) hi = mid;
                else lo = mid;
            }
            if (rcDepth(origin + hi * dir, pixel, delta, hit) && delta > 0 &&
                dot(hit - s.position, s.normal) > bias)
            {
                float z = abs(mul(gPerFrame.viewMat, float4(hit,1)).z);
                float footprint = 2.0f * z * tan(gPerFrame.cameraFov * 0.5f) / float(gRc.screenHeight);
                float thickness = min(gRc.screenThickness, max(0.025f, footprint * 3.0f));
                if (delta <= thickness)
                {
                    uint slot = gRcSurface.Load(int3(pixel,0)).x;
                    if ((BINDLESS_SCENE_OBJECTS(slot).renderFlags & kObjectFlagShadowCaster) != 0u)
                    {
                        uint2 edge = min(pixel, uint2(gRc.screenWidth,gRc.screenHeight) - 1u - pixel);
                        float confidence = smoothstep(0.0f, 12.0f, float(min(edge.x,edge.y)));
                        return 1.0f - confidence * (1.0f - smoothstep(0.8f,1.0f,hi/limit));
                    }
                }
            }
        }
        prev = t;
    }
    return 1;
}

// One shadowed light as seen from the receiver: its sample, emitter size,
// reach and unshadowed power.
struct RcCandidate
{
    LightSample ls;
    float radius;
    float reach;
    // Reservoir identity reach: the steady (flicker held on) reach, so a
    // flicker that animates the radius does not reject temporal reuse.
    float steadyReach;
    float3 power;
    float weight; // luminance of power
    float3 spec;  // power * GGX D at kRcShadowSpecAlpha: specular ranking
    uint index;   // world light index, decorrelates the disk sample
    uint type;    // 0 point, 1 spot, 2 area, 3 directional
    uint exclude; // the light's excludeList (LightExclude shadow boxes)
    // The light's fixture glass is the emitter (rcFixtureLight); scale is what
    // its maps are multiplied by here.
    bool fixture;
    float3 scale;
    bool valid;
};

RcCandidate rcNoCandidate()
{
    RcCandidate c = {};
    c.valid = false;
    return c;
}

// Evaluates world light `i` (points, spots, areas, then directionals) at s.
RcCandidate rcEvaluateLight(uint i, RcSurface s)
{
    RcCandidate c = rcNoCandidate();
    c.index = i;
    LightSample ls;
    bool ok = false;
    if (i < gPerFrame.pointLightCount)
    {
        PointLight l = gPointLights[i];
        ok = l.sample(s.position,0,ls);
        c.exclude = l.excludeList;
        LightExcludeBox fixtureBox;
        if (lightFixtureBox(l.excludeList, fixtureBox))
        {
            c.fixture = true;
            c.scale = l.fixtureScale(s.position);
        }
        // A box emitter's soft visibility uses its bounding sphere.
        c.radius = max(l.isBox() ? l.shapeHalfSpan() : l.sourceRadius, gRc.minEmitterRadius); c.reach = l.radius; c.steadyReach = l.bounceRadius; c.type = 0;
    }
    else if ((i -= gPerFrame.pointLightCount) < gPerFrame.spotLightCount)
    {
        SpotLight l = gSpotLights[i];
        ok = l.sample(s.position,0,ls);
        c.exclude = l.excludeList;
        c.radius = max(l.sourceRadius,gRc.minEmitterRadius); c.reach = l.radius; c.steadyReach = l.bounceRadius; c.type = 1;
    }
    else if ((i -= gPerFrame.spotLightCount) < gPerFrame.areaLightCount)
    {
        RectLight l = gAreaLights[i];
        ok = l.sample(s.position,0,ls);
        c.exclude = l.excludeList;
        c.radius = max(0.5f*length(float2(l.width,l.height)),gRc.minEmitterRadius); c.reach = l.radius; c.steadyReach = l.bounceRadius; c.type = 2;
    }
    else
    {
        DirectionalLight l = gDirectionalLights[i - gPerFrame.areaLightCount];
        ok = l.sample(s.position,0,ls);
        c.exclude = l.excludeList;
        // Sun disk kDirectionalLightReach away subtending the angular radius
        // (ILight sampleSourcePoint): soft shadows, 0 when cosAngularRadius 1.
        float cr = clamp(l.cosAngularRadius, 1.0e-3f, 1.0f);
        c.radius = kDirectionalLightReach * sqrt(max(1.0f - cr * cr, 0.0f)) / cr;
        c.reach = 0; c.steadyReach = 0; c.type = 3;
    }
    if (!ok) return c;
    c.ls = ls;
    float3 li = select(isfinite(ls.Li), max(ls.Li,0.0f), float3(0));
    c.power = li * saturate(dot(s.normal, ls.dir));
    c.weight = rcShadowLuminance(c.power.x, c.power.y, c.power.z);
    float3 V = rcSafeNormalize(gPerFrame.posW - s.position, s.normal);
    float3 H = rcSafeNormalize(V + ls.dir, s.normal);
    c.spec = c.power * rcSpecularWeight(dot(s.normal, H), kRcShadowSpecAlpha);
    c.valid = c.weight > 0.0f;
    return c;
}

// Light reaching s from a light's fixture, per unit of the light's
// fixtureScale: the glass of the lamp is the emitter (scripts/fixture_profiles.md).
// One ray is aimed at the glass: half of them at a point of the box around the
// glass (the light's own box emitter, glassCenter / glassHalf), half at the
// box around the baked bulb, where clear glass shows most of its light. The
// two are weighed by their densities, so either alone would give the same
// mean. The scene before the fixture box shadows the ray as any shadow ray;
// inside the box the first surface decides: the lamp's own mesh (ownerId)
// where its glow map has coverage sends the baked emission, anything else
// nothing. Returns radiance * cos / pdf, so the mean over u is the irradiance.
float3 rcFixtureLight(RcSurface s, LightExcludeBox box, float3 glassCenter, float3 glassHalf,
                      uint exclude, float reach, float3 u)
{
    bool bulb = all(box.bulbHalfSize > 0.0f);
    bool atBulb = bulb && u.z >= 0.5f;
    float3 face = float3(u.xy, frac(u.z * 2.0f));
    float3 y, n;
    float aVis;
    bool ok;
    if (atBulb) ok = obbSampleVisibleFace(box.bulbCenter, box.axisX, box.axisY, box.bulbHalfSize, s.position, face, y, n, aVis);
    else ok = obbSampleVisibleFace(glassCenter, box.axisX, box.axisY, glassHalf, s.position, face, y, n, aVis);
    if (!ok) return float3(0);
    float3 dir = rcSafeNormalize(y - s.position, s.normal);
    float cosSurface = dot(s.normal, dir);
    if (cosSurface <= 0.0f) return float3(0);
    float pdf = obbFacePdf(glassCenter, box.axisX, box.axisY, glassHalf, s.position, dir);
    if (bulb)
        pdf = 0.5f * (pdf + obbFacePdf(box.bulbCenter, box.axisX, box.axisY, box.bulbHalfSize, s.position, dir));
    if (!(pdf > 1e-8f)) return float3(0);

    // Where the ray enters and leaves the fixture box (a receiver inside it
    // starts there).
    float3 axisZ = cross(box.axisX, box.axisY);
    float3 r = s.position - box.center;
    float3 o = float3(dot(r, box.axisX), dot(r, box.axisY), dot(r, axisZ));
    float3 l = float3(dot(dir, box.axisX), dot(dir, box.axisY), dot(dir, axisZ));
    l = select(abs(l) > 1e-9f, l, float3(1e-9f));
    float3 t0 = (-box.halfSize - o) / l, t1 = (box.halfSize - o) / l;
    float3 tn = min(t0, t1), tf = max(t0, t1);
    float enter = max(max(tn.x, max(tn.y, tn.z)), 0.0f);
    float leave = min(tf.x, min(tf.y, tf.z));
    if (leave <= enter) return float3(0);

    if (enter > 1e-3f)
    {
        LightSample toBox;
        toBox.Li = float3(0); toBox.pdf = 1; toBox.dir = dir; toBox.distance = enter;
        if (rcTriangleVisibility(s, toBox, reach, 0.0f, float2(0.5f), exclude) == 0.0f) return float3(0);
    }
    // Cover the near plane trimmed by rcTriangleVisibility. A thin lip on
    // the same mesh can sit immediately in front of a painted face.
    float trim = (box.flags & kLightExcludeEmissivePatch) != 0u ? rcPointShadowNear(reach) : 0.0f;
    float start = max(enter - trim - 1e-3f, 1e-3f);
    float end = leave - start + 2e-3f;
    RcHit hit;
    if (!rcTraceFirstSurface(s.position + dir * start, dir, end, hit)) return float3(0);
    UniformObject obj = BINDLESS_SCENE_OBJECTS(hit.slot);
    if (obj.emitterOwnerId != box.ownerId) return float3(0);
    // Glass of another sub mesh is another baked light's.
    if (box.subMesh != 0u && obj.emitterSubMesh != box.subMesh) return float3(0);

    uint i = hit.primitive * 3u;
    StandardRasterVertex a = fetchStandardRasterVertex(obj,i);
    StandardRasterVertex b = fetchStandardRasterVertex(obj,i+1);
    StandardRasterVertex c = fetchStandardRasterVertex(obj,i+2);
    // Glass maps use raw mesh UVs.
    float2 uv = a.uv + (b.uv - a.uv) * hit.bary.x + (c.uv - a.uv) * hit.bary.y;
    // The face's frame as the bake builds it (EmissionBakeCore TriangleFrame):
    // tangent along +U, bitangent along the bake's +V (V up, so -V here).
    float3 e1 = mul((float3x3)obj.modelMat, b.position - a.position);
    float3 e2 = mul((float3x3)obj.modelMat, c.position - a.position);
    float3 normal = rcSafeNormalize(cross(e1, e2), -dir);
    if ((box.flags & kLightExcludeEmissivePatch) != 0u)
    {
        float strength = paintedFaceStrength(box, hit.primitive);
        float3 outward = dot(normal, axisZ) < 0.0f ? -normal : normal;
        if (dot(outward,dir) >= 0.0f) return float3(0);
        return float3(strength * cosSurface / (kRcPi * pdf));
    }
    float4 glow = sampleBindless2DLevel(box.glowIndex, uv, 0);
    if (glow.a < 0.5f) return float3(0);
    float4 lobe = sampleBindless2DLevel(box.lobeIndex, uv, 0);

    float2 du = float2(b.uv.x - a.uv.x, a.uv.y - b.uv.y);
    float2 dv = float2(c.uv.x - a.uv.x, a.uv.y - c.uv.y);
    float det = du.x * dv.y - du.y * dv.x;
    float3 tangent, bitangent;
    if (det != 0.0f)
    {
        float flip = det > 0.0f ? 1.0f : -1.0f;
        tangent = rcSafeNormalize((e1 * dv.y - e2 * du.y) * flip, box.axisX);
        bitangent = rcSafeNormalize((e2 * du.x - e1 * dv.x) * flip, box.axisY);
        bitangent = rcSafeNormalize(bitangent - tangent * dot(tangent, bitangent), box.axisY);
    }
    else
    {
        float3 m = abs(normal);
        float3 e = m.x <= m.y ? (m.x <= m.z ? float3(1,0,0) : float3(0,0,1)) : (m.y <= m.z ? float3(0,1,0) : float3(0,0,1));
        tangent = normalize(cross(normal, e));
        bitangent = cross(normal, tangent);
    }
    // Toward the receiver, with Z on the receiver's side.
    float3 w = float3(dot(-dir, tangent), dot(-dir, bitangent), abs(dot(-dir, normal)));

    // EmissionBakeCore GlassLobeRadiance: a von Mises-Fisher lobe about the
    // baked mean direction plus a cosine lobe, both keeping the exitance.
    float2 p = lobe.rg * 2.0f - 1.0f;
    float3 axis = float3(p, 1.0f - abs(p.x) - abs(p.y));
    if (axis.z < 0.0f) axis.xy = (1.0f - abs(axis.yx)) * select(axis.xy < 0, float2(-1), float2(1));
    axis = normalize(axis);
    float k = 0.5f * exp2(lobe.b * 13.0f);
    float vmf = k / (2.0f * kRcPi * (1.0f - exp(-2.0f * k))) * exp(k * (dot(axis, w) - 1.0f));
    float meanCosine = 1.0f / tanh(k) - 1.0f / k;
    float radiance = lobe.a * vmf / (meanCosine * max(axis.z, 0.1f)) + (1.0f - lobe.a) / kRcPi;

    return glow.rgb * (box.glowScale * radiance * cosSurface / pdf);
}

// 0..1 of the light that arrives; for a light whose fixture glass is the
// emitter, what the glass sends over the analytic estimate (not bound by 1).
float3 rcCandidateVisibility(RcSurface s, RcCandidate c, uint2 pixel)
{
    float2 u = rcShadowSample(pixel.x, pixel.y, gRc.tick, c.index);
    // Screen-space contact only reaches 32 units: without the triangle
    // tracer a directional light is shadowed by nearby on-screen geometry only.
    if (gRc.geometry.z == 0u || gRc.shadowDebug == 1u)
        return float3(rcContact(s, c.ls, c.radius, c.reach, u.x));
    LightExcludeBox box;
    if (c.fixture && lightFixtureBox(c.exclude, box))
    {
        PointLight l = gPointLights[c.index];
        // Most rays at the glass bring nothing and a few a lot: several a
        // pixel before the ratio is bounded, shifted by a Hammersley set
        // (an R2 step would repeat the next frames' rays).
        float3 light = float3(0);
        for (uint k = 0; k < kRcFixtureRays; ++k)
        {
            float2 uk = frac(u + float2(float(k) / float(kRcFixtureRays), float(reversebits(k)) * 2.3283064365386963e-10f));
            light += rcFixtureLight(s, box, l.boxCenter(), l.boxHalfSize(), c.exclude, c.reach,
                                    float3(uk, frac(uk.x * 64.0f)));
        }
        light *= c.scale / float(kRcFixtureRays);
        return min(select(c.power > 1e-8f, light / max(c.power, 1e-8f), float3(0)), float3(kRcVisibilityMax * 4.0f));
    }
    return float3(rcTriangleVisibility(s, c.ls, c.reach, c.radius, u, c.exclude));
}

// Last frame's reservoir at the surface's previous pixel, if the surface was
// visible there. Empty otherwise.
RcReservoir rcPreviousReservoir(uint2 pixel, RcSurface s)
{
    RcReservoir none;
    none.light = kRcReservoirNone; none.hash = 0; none.m = 0; none.ratio = 0;
    if (gRc.historyWeight <= 0) return none;
    uint2 size = uint2(gRc.screenWidth, gRc.screenHeight);
    float2 uv = (float2(pixel) + 0.5f) / float2(size) - gRcMotion.Load(int3(pixel, 0))
              + float2(gPerFrame.jitterX - gPerFrame.prevJitterX, gPerFrame.jitterY - gPerFrame.prevJitterY);
    int2 q = int2(floor(uv * float2(size)));
    if (any(q < 0) || any(q >= int2(size))) return none;
    float4 geometry = gRcPrevGeometry.Load(int4(q, 0, 0));
    if (geometry.a <= 0) return none;
    float expected = abs(mul(gPerFrame.prevViewMat, float4(s.position, 1)).z);
    float3 normal = gRcPrevGeometry.Load(int4(q, 1, 0)).xyz;
    if (rcHistoryConfidence(geometry.a - expected, expected, dot(normal, s.normal), 0.0f) < 0.25f)
        return none;
    return rcReservoirClamp(rcReservoirUnpack(gRcReservoirPrev.Load(int3(q, 0))), kRcReservoirMaxM - 1.0f);
}

void rcPushCandidate(inout RcPick pick, inout RcCandidate chosen, RcCandidate c)
{
    pick = rcPickAdd(pick, c.weight);
    if (pick.taken != 0u) chosen = c;
}

// Tile bounds include every valid receiver, including depth discontinuities.
groupshared float3 tileMin[256];
groupshared float3 tileMax[256];
groupshared uint tileLights[kRcTileCapacity];
groupshared uint tileCount;

bool rcCandidate(uint index, float3 low, float3 high)
{
    float3 pos;
    float radius;
    uint enabled;
    if (index < gPerFrame.pointLightCount)
    {
        PointLight l = gPointLights[index];
        pos = l.position; radius = l.radius; enabled = l.shadowEnabled;
    }
    else if ((index -= gPerFrame.pointLightCount) < gPerFrame.spotLightCount)
    {
        SpotLight l = gSpotLights[index];
        pos = l.position; radius = l.radius; enabled = l.shadowEnabled;
    }
    else if ((index -= gPerFrame.spotLightCount) < gPerFrame.areaLightCount)
    {
        RectLight l = gAreaLights[index];
        pos = l.position; radius = l.radius; enabled = l.shadowEnabled;
    }
    else
    {
        DirectionalLight l = gDirectionalLights[index - gPerFrame.areaLightCount];
        return l.radius > 0 && (l.shadowEnabled != 0u || gPerFrame.allLightsCastShadows != 0u);
    }
    float3 d = pos - clamp(pos, low, high);
    return radius > 0 && (enabled != 0u || gPerFrame.allLightsCastShadows != 0u) &&
           dot(d,d) <= radius * radius;
}

void rcShadowBody(uint3 id, uint lane)
{
    uint2 size = uint2(gRc.screenWidth, gRc.screenHeight);
    // Half-width dispatch: this thread traces one pixel of this frame's
    // checkerboard (rcCheckerPixel), so no lane idles.
    uint2 pixel = rcCheckerPixel(id.x, id.y, gRc.tick);
    RcSurface s = rcLoadSurface(min(pixel, size-1u), gPerFrame.invViewRotationMat);
    tileMin[lane] = s.valid ? s.position : float3(1e30f);
    tileMax[lane] = s.valid ? s.position : float3(-1e30f);
    if (lane == 0u) tileCount = 0u;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = 128u; stride > 0; stride >>= 1u)
    {
        if (lane < stride)
        {
            tileMin[lane] = min(tileMin[lane],tileMin[lane+stride]);
            tileMax[lane] = max(tileMax[lane],tileMax[lane+stride]);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    uint count = gPerFrame.pointLightCount + gPerFrame.spotLightCount +
                 gPerFrame.areaLightCount + gPerFrame.directionalLightCount;
    for (uint i = lane; i < count; i += 256u)
    {
        if (rcCandidate(i, tileMin[0], tileMax[0]))
        {
            uint slot;
            InterlockedAdd(tileCount, 1u, slot);
            if (slot < kRcTileCapacity) tileLights[slot] = i;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(pixel >= size)) return;
    // The untraced neighbour keeps its reservoir alive: carry last frame's
    // choice over (reprojected) so reuse survives the alternating pattern.
    uint2 other = uint2(pixel.x ^ 1u, pixel.y);
    if (other.x < size.x)
    {
        RcSurface so = rcLoadSurface(other, gPerFrame.invViewRotationMat);
        RcReservoir carried = rcPreviousReservoir(other, so);
        if (!so.valid) carried.light = kRcReservoirNone;
        gRcReservoirOut[other] = rcReservoirPack(carried);
    }
    // At most three shadow rays per pixel, whatever the light count: the
    // strongest light by diffuse power and the strongest by specular weight
    // (often the same, then one ray), plus one of the rest from the temporal
    // reservoir. Diffuse and specular get separate visibility ratios, so an
    // occluded light's highlight is not kept alive by other lights' diffuse.
    float3 total = float3(0), visible = float3(0);
    float3 totalSpec = float3(0), visibleSpec = float3(0);
    bool overflow = tileCount > kRcTileCapacity;
    uint lightCount = overflow ? count : tileCount;
    // One pass: track the strongest-diffuse (S) and strongest-specular (G)
    // lights; a light joins the reservoir stream once it holds neither role.
    RcCandidate strongest = rcNoCandidate();
    RcCandidate glossiest = rcNoCandidate();
    float glossWeight = 0;
    RcCandidate chosen = rcNoCandidate();
    RcPick pick = rcPickStart(rcShadowPickSample(pixel.x, pixel.y, gRc.tick));
    // Directional lights: one ray each, every traced pixel, own visibility.
    float sunTotal = 0, sunVisible = 0;
    if (s.valid)
    for (uint j = 0; j < lightCount; ++j)
    {
        uint i = overflow ? j : tileLights[j];
        if (overflow && !rcCandidate(i,s.position,s.position)) continue;
        RcCandidate c = rcEvaluateLight(i, s);
        if (!c.valid) continue;
        if (c.type == 3u)
        {
            sunTotal += c.weight;
            sunVisible += c.weight * rcCandidateVisibility(s, c, pixel).x;
            continue;
        }
        total += c.power;
        totalSpec += c.spec;
        float g = rcShadowLuminance(c.spec.x, c.spec.y, c.spec.z);
        bool beatsS = !strongest.valid || c.weight > strongest.weight;
        bool beatsG = !glossiest.valid || g > glossWeight;
        RcCandidate oldS = strongest, oldG = glossiest;
        if (beatsS) strongest = c;
        if (beatsG) { glossiest = c; glossWeight = g; }
        // Every light ends in exactly one place: a role (S or G) or the
        // stream. Push whichever of {old S, old G, c} now holds no role.
        if (oldS.valid && oldS.index != strongest.index && oldS.index != glossiest.index)
            rcPushCandidate(pick, chosen, oldS);
        if (oldG.valid && oldG.index != oldS.index &&
            oldG.index != strongest.index && oldG.index != glossiest.index)
            rcPushCandidate(pick, chosen, oldG);
        if (c.index != strongest.index && c.index != glossiest.index)
            rcPushCandidate(pick, chosen, c);
    }
    bool twoStrong = glossiest.valid && strongest.valid && glossiest.index != strongest.index;
    float3 rest = max(total - strongest.power - (twoStrong ? glossiest.power : float3(0)), 0.0f);
    float3 restSpec = max(totalSpec - strongest.spec - (twoStrong ? glossiest.spec : float3(0)), 0.0f);
    RcReservoir stored;
    stored.light = kRcReservoirNone; stored.hash = 0; stored.m = 0; stored.ratio = 0;
    if (strongest.valid)
    {
        float3 v0 = rcCandidateVisibility(s, strongest, pixel);
        visible += strongest.power * v0;
        visibleSpec += strongest.spec * v0;
        if (twoStrong)
        {
            float3 v1 = rcCandidateVisibility(s, glossiest, pixel);
            visible += glossiest.power * v1;
            visibleSpec += glossiest.spec * v1;
        }
        float sum = rcShadowLuminance(total.x, total.y, total.z);
        if (chosen.valid && pick.total > kRcShadowMinShare * sum)
        {
            // Fresh reservoir {chosen, weightSum = sum of the rest, M = 1},
            // merged with last frame's (ReSTIR temporal reuse, 1/M weights).
            float weightSum = pick.total, m = 1.0f;
            RcReservoir previous = rcPreviousReservoir(pixel, s);
            if (previous.light != kRcReservoirNone && previous.light != strongest.index &&
                !(twoStrong && previous.light == glossiest.index) && previous.light < count)
            {
                RcCandidate z = rcEvaluateLight(previous.light, s);
                if (z.valid && z.type != 3u && rcLightHash(z.type, z.radius, z.steadyReach) == previous.hash)
                {
                    float w = z.weight * previous.ratio;
                    weightSum += w;
                    m += previous.m;
                    // pick.u is still uniform after the stream; reuse it.
                    if (w > 0 && pick.u * weightSum < w) chosen = z;
                }
            }
            float W = weightSum / (m * chosen.weight);
            float3 v = rcCandidateVisibility(s, chosen, pixel);
            visible += chosen.power * W * v;
            visibleSpec += chosen.spec * W * v;
            // Keep the choice only while it is lit: occluded picks are not
            // reused, so pixels settle on the lights that reach them.
            if (any(v > 0))
            {
                stored.light = chosen.index;
                stored.hash = rcLightHash(chosen.type, chosen.radius, chosen.steadyReach);
                stored.m = m;
                stored.ratio = weightSum / chosen.weight;
            }
        }
        else
        {
            visible += rest; // negligible remainder: unoccluded
            visibleSpec += restSpec;
        }
    }
    gRcReservoirOut[pixel] = rcReservoirPack(stored);
    float3 v = float3(rcVisibilityRatio(visible.x,total.x),rcVisibilityRatio(visible.y,total.y),
                      rcVisibilityRatio(visible.z,total.z));
    if (gRc.shadowDebug == 5u)
        v = gRc.geometry.z == 2u ? float3(0,1,0) : gRc.geometry.z == 1u ? float3(0,0,1) : float3(1,0,0);
    if (gRc.shadowDebug == 6u) v = float3(saturate(float(tileCount)/float(kRcTileCapacity)));
    float3 vs = float3(rcVisibilityRatio(visibleSpec.x,totalSpec.x),rcVisibilityRatio(visibleSpec.y,totalSpec.y),
                       rcVisibilityRatio(visibleSpec.z,totalSpec.z));
    if (gRc.shadowDebug == 5u || gRc.shadowDebug == 6u) vs = v;
    float sun = rcVisibilityRatio(sunVisible, sunTotal);
    bool present = any(total > 1e-6f) || sunTotal > 1e-6f;
    gRcVisibilityRW[uint3(pixel, 0)] = float4(v, present ? 1.0f : 0.0f);
    gRcVisibilityRW[uint3(pixel, 1)] = float4(vs, sun);
}

