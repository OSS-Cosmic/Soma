#pragma once
#include "../HostDefinitions.h"
#ifdef __cplusplus
#include <cmath>
#include <cstring>
#endif
HOST_NAMESPACE_BEGIN

// The hash table is partitioned by cascade. Every slot owns a contiguous
// octahedral direction block. Cap angular growth for the outer intervals.
SHARED_CONST uint kRcMaxCascades = 6u;
SHARED_CONST uint kRcGroupSize = 8u;
// Base (cascade-0) probe slots, chosen per quality at runtime and passed as
// RcConstants::baseSlots. A power of two; at most kRcMaxBaseSlots so the
// per-probe dispatches stay under the 65535 workgroup limit.
SHARED_CONST uint kRcMinBaseSlots = 16384u;
SHARED_CONST uint kRcMaxBaseSlots = 32768u;
// Probe lifetime: rcLifetime(pixelStride), below.
SHARED_CONST uint kRcMaxRays = 16u;
SHARED_CONST uint kRcRequestGroupsX = 4096u;
// Light lists per world cell (RcPrepare.cs.slang rcLightGrid), two levels of
// 16^3 cells around the camera: 2 m cells (a 32 m cube), then 8 m cells
// (128 m) for the surfaces of a large room. A cell stores its count, then up
// to its level's capacity of light indices. A surface takes the finest level
// that holds it and did not overflow; if both did, it takes every light. Outside
// both, a visible surface takes every light and a ray hit none (RcSplit.h
// rcShadeHit).
// Taking every light is exact but very slow, so the capacities hold the densest
// room known: Omicron's containment hub (03_02), about 59 lights in a 2 m cell
// and 142 in an 8 m one with its lockdown lights on.
SHARED_CONST uint kRcLightCapacity = 64u;
SHARED_CONST uint kRcLightCapacity1 = 160u;
SHARED_CONST uint kRcLightCells = 4096u; // per level
SHARED_CONST uint kRcLightLevels = 2u;
SLANG_PUBLIC inline uint rcLightLevelCapacity(uint level) { return level == 0u ? kRcLightCapacity : kRcLightCapacity1; }
SLANG_PUBLIC inline float rcLightCellSize(uint level) { return level == 0u ? 2.0f : 8.0f; }
// First word of a level in the lists, and their size in words.
SLANG_PUBLIC inline uint rcLightLevelStart(uint level) { return level == 0u ? 0u : kRcLightCells * (kRcLightCapacity + 1u); }
SLANG_PUBLIC inline uint rcLightWords() { return kRcLightCells * (kRcLightCapacity + 1u + kRcLightCapacity1 + 1u); }
// First word of cell (x, y, z), each 0..15, of a level.
SLANG_PUBLIC inline uint rcLightCellOffset(uint x, uint y, uint z, uint level)
{
    return rcLightLevelStart(level) + (x + 16u * (y + 16u * z)) * (rcLightLevelCapacity(level) + 1u);
}
// Cell coordinate along one axis of a level for world coordinate `p`, the
// camera at `camera`: 0..15 inside the level.
SLANG_PUBLIC inline int rcLightCellAxis(float p, float camera, uint level)
{
    float size = rcLightCellSize(level);
    float a = p / size, b = camera / size;
    int ia = int(a), ib = int(b);
    if (float(ia) > a) --ia;
    if (float(ib) > b) --ib;
    return ia - ib + 8;
}
SHARED_CONST float kRcPi = 3.14159265358979f;

// ---- Work lists of a frame (RcPrepare.cs.slang rcCompact) -------------------
// Passes over probes run on lists, so that no thread group starts for a probe
// with nothing to do. gRcDispatch holds a record of four words per list:
// indirect arguments (x, y, z), then the number of entries. The active base
// probes are listed in the cache (RcCache.h rcActive), those without a pixel in
// gRcRayCount, after its counter per base slot.
SHARED_CONST uint kRcListActive = 0u;    // base probes, one group each (rcGather)
SHARED_CONST uint kRcListSecondary = 1u; // base probes no pixel sees (rcDepositRays)
SHARED_CONST uint kRcLists = 2u;
SHARED_CONST uint kRcSecondaryRays = 2u; // rays per probe of kRcListSecondary
SHARED_CONST uint kRcDepositGroup = 128u; // threads of rcDepositRays, one per ray
SLANG_PUBLIC inline uint rcListArgs(uint list) { return 4u * list; }
SLANG_PUBLIC inline uint rcSecondaryList(uint base) { return base; }
SLANG_PUBLIC inline uint rcRayCountWords(uint base) { return 2u * base; }
// Groups that cover `entries` of a list.
SLANG_PUBLIC inline uint rcDepositGroups(uint entries) { return (entries * kRcSecondaryRays + kRcDepositGroup - 1u) / kRcDepositGroup; }

// One ray a pixel traces for a probe (RcSplit.h rcPixelRayClaimBody). Item x:
// the request pixel. Item y: base slot (16 bits) | ray index << 16 (4) |
// LOD << 20 (3) | `shares` << 23 (5). All rays of one pixel for one probe leave
// from the same surface, so its light visibility is traced once, by the first
// of them, and counts `shares` times; the others carry 0.
SLANG_PUBLIC inline uint rcRayItem(uint slot, uint ray, uint lod, uint shares)
{
    return slot | (ray << 16u) | (lod << 20u) | (shares << 23u);
}
SLANG_PUBLIC inline uint rcRayItemSlot(uint item) { return item & 0xffffu; }
SLANG_PUBLIC inline uint rcRayItemRay(uint item) { return (item >> 16u) & 15u; }
SLANG_PUBLIC inline uint rcRayItemLod(uint item) { return (item >> 20u) & 7u; }
SLANG_PUBLIC inline uint rcRayItemShares(uint item) { return (item >> 23u) & 31u; }
// What `times` equal answers add to a visibility bin: a light's share of the
// surface's light in the high half, the visible part of it in the low half.
SLANG_PUBLIC inline uint rcVisStep(float share, bool visible, uint times)
{
    float s = share < 0.0f ? 0.0f : (share > 1.0f ? 1.0f : share);
    uint lit = uint(s * 255.0f + 0.5f);
    return ((lit << 16u) | (visible ? lit : 0u)) * times;
}

SLANG_PUBLIC struct RcConstants {
    SLANG_PUBLIC uint cascadeCount;
    SLANG_PUBLIC uint screenWidth;
    SLANG_PUBLIC uint screenHeight;
    SLANG_PUBLIC uint indirectEnabled;
    SLANG_PUBLIC float baseInterval;
    SLANG_PUBLIC uint tick;
    SLANG_PUBLIC uint visibilityEnabled; // 1: probes carry light visibility this frame
    SLANG_PUBLIC uint emissionEnabled; // 0: probe hits ignore emissive surfaces (HPL_RC_EMISSION=0)
    SLANG_PUBLIC float screenThickness;
    SLANG_PUBLIC float historyWeight;
    SLANG_PUBLIC uint baseSlots;   // cascade-0 slots, power of two
    SLANG_PUBLIC uint shadowDebug;
    SLANG_PUBLIC uint4 geometry; // xyz unused; w: reuse cache
    SLANG_PUBLIC uint rays;
    SLANG_PUBLIC uint pixelStride;
    SLANG_PUBLIC uint slots;
    SLANG_PUBLIC uint secondary;
    SLANG_PUBLIC uint voxelCache; // 1: bounce hits on static geometry use RC/RcVoxel.h (HPL_RC_VOXEL=0 disables)
    SLANG_PUBLIC uint adaptive; // 1: settled probes trace fewer rays (HPL_RC_ADAPTIVE=0 disables)
    SLANG_PUBLIC uint directEnabled; // 1: per-pixel traced visibility this frame (RcDirect.cs.slang; HPL_RC_DIRECT=0 disables)
    SLANG_PUBLIC uint directRestEnabled; // 1: one more ray per pixel for the lights past the two strongest (HPL_RC_DIRECT_REST=0 disables)
    SLANG_PUBLIC uint directSettle; // 1: a light's settled answer is re-traced every kRcDirectSettlePeriod frames (needs last frame's history; HPL_RC_DIRECT_SETTLE=0 disables)
    // Linear scale of the sky's bounce light (cWorld::GetSkyBoxLightScale); 0: open sky adds none.
    SLANG_PUBLIC float skyLightR;
    SLANG_PUBLIC float skyLightG;
    SLANG_PUBLIC float skyLightB;
};

// ---- Static-surface voxel radiance cache (RC/RcVoxel.h) ---------------------
// Open-addressed table of lit radiance per (voxel, facing axis) of static
// geometry, filled by bounce hits. An entry is reused until it is
// kRcVoxelRefresh..2*kRcVoxelRefresh-1 frames old, then reshaded and blended
// in with weight 1/count (count capped at kRcVoxelMaxCount).
SHARED_CONST uint kRcVoxelEntries = 1u << 18;   // power of two
SHARED_CONST uint kRcVoxelWords = 8u;           // claim, check, rgb (f16), count, last shade, last use
SHARED_CONST uint kRcVoxelProbes = 8u;          // linear probe attempts
SHARED_CONST uint kRcVoxelMinCount = 4u;        // samples before an entry is trusted
SHARED_CONST uint kRcVoxelMaxCount = 8u;
SHARED_CONST uint kRcVoxelRefresh = 4u;
SHARED_CONST uint kRcVoxelLifetime = 120u;      // frames unused before an entry is freed
SHARED_CONST float kRcVoxelScale = 0.5f;        // voxel edge, in probe spacings (rcSpacing) of its LOD

SLANG_PUBLIC inline bool rcVoxelFresh(uint count, uint age, uint entry)
{
    return count >= kRcVoxelMinCount && age < kRcVoxelRefresh + (entry & (kRcVoxelRefresh - 1u));
}

SLANG_PUBLIC inline uint rcSlots(uint c, uint base) {
    return base >> (c < 2u ? 2u*c : c+1u);
}
SLANG_PUBLIC inline uint rcSide(uint c) { return c < 2u ? 4u << c : 16u; }
SLANG_PUBLIC inline uint rcSlotStart(uint c, uint base) {
    uint n = 0;
    for (uint i = 0; i < c; ++i) n += rcSlots(i, base);
    return n;
}
SLANG_PUBLIC inline uint rcDirectionStart(uint c, uint base) {
    uint n = 0;
    for (uint i = 0; i < c; ++i) n += rcSlots(i, base)*rcSide(i)*rcSide(i);
    return n;
}
// ---- Light visibility (direct light shadows) -------------------------------
// Each base probe keeps how much of the light arriving from each of 4x4
// octahedral directions is unshadowed, plus one value per directional light.
// Fed by shadow rays from the pixels that register with the probe
// (RcSplit.h rcDepositLightVisibility), averaged over frames by rcGather, and
// interpolated per pixel into a lobe (RcSample.slang rcLightLobe) the light
// resolve multiplies its analytic lights with.
SHARED_CONST uint kRcVisSide = 4u;
SHARED_CONST uint kRcVisBins = 16u;
SHARED_CONST uint kRcVisSuns = 2u;
// Words per base probe: 18 frame accumulators (unshadowed << 16 | visible,
// in 1/255 of a ray's light), 8 history words (two bins each), 1 for the
// suns, then the mean normal of the surfaces that fed the probe: sum (three
// 10-bit fields, each surface adds rcVisNormalStep), count, history.
SHARED_CONST uint kRcVisWords = 30u;
SHARED_CONST uint kRcVisNormalAt = 27u;
// Surfaces per frame that add their normal: keeps the 10-bit sums in range.
SHARED_CONST uint kRcVisNormalRays = 32u;
SHARED_CONST uint kRcVisHistoryAt = 18u;
SHARED_CONST uint kRcVisSunHistoryAt = 26u;
// The a-trous passes of the indirect image also smooth the light lobe, up to
// this tap spacing (half-resolution pixels): enough to hide the probes' cell
// structure, short of washing the shadows out.
SHARED_CONST uint kRcLobeFilterStep = 2u;
// Rays' worth of light a bin's average remembers.
SHARED_CONST float kRcVisHistory = 12.0f;

// History of one bin in 16 bits: visibility (8) and rays' worth of light
// behind it in sixteenths (8), rounded up: a bin fed a little every frame
// (a weaker light, the rim of a splat) must still add up, or it flips
// between "no data" and "shadowed" with the number of pixels that fed it.
SLANG_PUBLIC inline uint rcVisPack(float visibility, float rays)
{
    float v = visibility < 0.0f ? 0.0f : (visibility > 1.0f ? 1.0f : visibility);
    float scaled = rays * 16.0f;
    uint n = uint(scaled);
    if (float(n) + 1e-3f < scaled) ++n;
    return uint(v * 255.0f + 0.5f) | ((n > 255u ? 255u : n) << 8u);
}
SLANG_PUBLIC inline float rcVisValue(uint packed) { return float(packed & 255u) / 255.0f; }
SLANG_PUBLIC inline float rcVisRays(uint packed) { return float((packed >> 8u) & 255u) * 0.0625f; }
// How far a bin's value is believed over "unshadowed": fully from an eighth
// of a ray's light on.
SLANG_PUBLIC inline float rcVisTrust(uint packed)
{
    float t = rcVisRays(packed) * 8.0f;
    return t > 1.0f ? 1.0f : t;
}

// One surface normal as an increment of the packed sum: 1..15 per axis.
SLANG_PUBLIC inline uint rcVisNormalStep(float3 n)
{
    uint x = uint(n.x * 7.0f + 8.5f), y = uint(n.y * 7.0f + 8.5f), z = uint(n.z * 7.0f + 8.5f);
    return x | (y << 10u) | (z << 20u);
}
// Mean of `count` steps. Shorter than unit when the surfaces disagree.
SLANG_PUBLIC inline float3 rcVisNormalMean(uint sum, uint count)
{
    float scale = 1.0f / (7.0f * float(count > 0u ? count : 1u));
    float bias = 8.0f * float(count);
    return float3((float(sum & 1023u) - bias) * scale, (float((sum >> 10u) & 1023u) - bias) * scale,
                  (float(sum >> 20u) - bias) * scale);
}
// The remembered mean normal; 0 is "none yet".
SLANG_PUBLIC inline uint rcVisNormalPack(float3 n)
{
    uint x = uint(n.x * 511.0f + 512.5f), y = uint(n.y * 511.0f + 512.5f), z = uint(n.z * 511.0f + 512.5f);
    return x | (y << 10u) | (z << 20u);
}
SLANG_PUBLIC inline float3 rcVisNormalUnpack(uint packed)
{
    return float3((float(packed & 1023u) - 512.0f) / 511.0f, (float((packed >> 10u) & 1023u) - 512.0f) / 511.0f,
                  (float(packed >> 20u) - 512.0f) / 511.0f);
}
// How much a probe fed by surfaces of mean normal `probe` says about a
// surface facing `normal`: a probe of another surface in the same cell (the
// wall at the foot of this floor) holds that surface's shadows. Never zero,
// so a pixel with only such probes still gets an answer.
SLANG_PUBLIC inline float rcVisAgreement(uint packed, float3 normal)
{
    if (packed == 0u) return 0.25f;
    float3 probe = rcVisNormalUnpack(packed);
    float d = probe.x * normal.x + probe.y * normal.y + probe.z * normal.z;
    d = d < 0.0f ? 0.0f : (d > 1.0f ? 1.0f : d);
    return 0.02f + 0.98f * d * d;
}

// A frame's accumulator folded into a bin's history. `fresh`: the probe's
// slot was claimed this frame, its history belongs to another place.
SLANG_PUBLIC inline uint rcVisBlend(uint history, uint accumulated, bool fresh)
{
    float value = rcVisValue(history);
    float rays = fresh ? 0.0f : rcVisRays(history);
    float lit = float(accumulated >> 16u) / 255.0f;
    float visible = float(accumulated & 65535u) / 255.0f;
    if (lit > 0.0f)
    {
        float total = rays + lit;
        value = (value * rays + visible) / total;
        rays = total < kRcVisHistory ? total : kRcVisHistory;
    }
    return rcVisPack(value, rays);
}

// The per-pixel lobe in one RGBA32_UINT texel: four 6-bit bins per word, and
// a directional light's visibility in the top byte of words 0 and 1.
SLANG_PUBLIC inline uint rcLobeEncode(float visibility, uint steps)
{
    float v = visibility < 0.0f ? 0.0f : (visibility > 1.0f ? 1.0f : visibility);
    return uint(v * float(steps) + 0.5f);
}
SLANG_PUBLIC inline float rcLobeBin(uint word, uint k) { return float((word >> (6u * k)) & 63u) / 63.0f; }
SLANG_PUBLIC inline float rcLobeSun(uint word) { return float(word >> 24u) / 255.0f; }

// 8 words per slot. Base probes additionally own 16 packed irradiance
// samples, two secondary hit records, one entry in the active list and
// their light visibility (kRcVisWords, after the four statistics words).
// The probe records, then the light lists (rcLightWords).
SLANG_PUBLIC inline uint rcCacheLightStart(uint slots, uint base) {
    return slots*8u + base*41u + 4u + base*kRcVisWords;
}
SLANG_PUBLIC inline uint rcCacheWords(uint slots, uint base) {
    return rcCacheLightStart(slots, base) + rcLightWords();
}
// 19 signed bits per world coordinate, plus three bits of spatial LOD.
// Cascade identity is implicit in the table partition.
SLANG_PUBLIC inline uint rcKeyLow(uint x, uint y) {
    return (x & 0x7ffffu) | (y << 19u);
}
SLANG_PUBLIC inline uint rcKeyHigh(uint y, uint z, uint lod) {
    return ((y >> 13u) & 63u) | ((z & 0x7ffffu) << 6u) | (lod << 25u);
}
SLANG_PUBLIC inline float rcAbs(float v) { return v < 0.0f ? -v : v; }

SLANG_PUBLIC inline uint rcProbeCount(uint pixels, uint spacing)
{
    return spacing == 0u ? 0u : (pixels + spacing - 1u) / spacing;
}

// ---- Probe representatives ---------------------------------------------
// Registration visits one pixel per stride cell (grid index i < count) and
// then the secondary hit records (index count + j). A probe's representative,
// the surface its rays leave from, is the registrant with the smallest
// request word: a per-frame hash in the top 12 bits makes it a random pick,
// so over frames every registrant (and its normal) is traced, as chandra
// traces from every pixel.
SHARED_CONST uint kRcRequestIndexBits = 20u;
SHARED_CONST uint kRcRequestIndexMask = (1u << kRcRequestIndexBits) - 1u;

SLANG_PUBLIC inline uint rcRequestCount(uint width, uint height, uint stride)
{
    return rcProbeCount(width, stride) * rcProbeCount(height, stride);
}

// Smallest stride (>= the requested one) whose grid plus the secondary
// records fits the index field; the all-ones index is reserved.
SLANG_PUBLIC inline uint rcFitStride(uint width, uint height, uint stride, uint baseSlots)
{
    uint s = stride < 1u ? 1u : stride;
    while (rcRequestCount(width, height, s) + baseSlots >= kRcRequestIndexMask) ++s;
    return s;
}

SLANG_PUBLIC inline uint rcPackRequest(uint index, uint hash)
{
    return (hash & ~kRcRequestIndexMask) | (index & kRcRequestIndexMask);
}

SLANG_PUBLIC inline uint rcRequestIndex(uint request) { return request & kRcRequestIndexMask; }

// Pixel offset inside a stride cell for a frame: an R2 sequence, so every
// position in the cell is visited at a low-discrepancy rate.
SLANG_PUBLIC inline uint2 rcStrideJitter(uint tick, uint stride)
{
    float fx = 0.5f + float(tick & 65535u) * 0.7548776662f;
    float fy = 0.5f + float(tick & 65535u) * 0.5698402910f;
    fx -= float(int(fx));
    fy -= float(int(fy));
    uint x = uint(fx * float(stride));
    uint y = uint(fy * float(stride));
    return uint2(x < stride ? x : stride - 1u, y < stride ? y : stride - 1u);
}

SLANG_PUBLIC inline float rcIntervalEnd(uint cascade, float r0)
{
    float end = r0;
    for (uint i = 0u; i < cascade; ++i) end *= 4.0f;
    return end;
}

SLANG_PUBLIC inline uint rcHitLevel(float distance, float end, uint count)
{
    uint level = 0u;
    while (level + 1u < count && distance > end) { end *= 4.0f; ++level; }
    return level;
}

// Near interval in front of the far one: radiance gathered nearer occludes
// everything behind it in proportion to its transmittance.
SLANG_PUBLIC inline float4 rcMergeInterval(float4 nearRadiance, float4 farRadiance)
{
    return float4(nearRadiance.x + nearRadiance.w * farRadiance.x,
                  nearRadiance.y + nearRadiance.w * farRadiance.y,
                  nearRadiance.z + nearRadiance.w * farRadiance.z,
                  nearRadiance.w * farRadiance.w);
}

SLANG_PUBLIC inline float rcEdgeWeight(float error, float tolerance)
{
    float t = rcAbs(error) / tolerance;
    return t < 1.0f ? (1.0f - t) * (1.0f - t) : 0.0f;
}

SLANG_PUBLIC inline float rcHistoryConfidence(float depthError, float depth, float alignment, float change)
{
    float tolerance = depth * 0.01f + 0.015f;
    return rcEdgeWeight(depthError, tolerance) * rcEdgeWeight(1.0f - alignment, 0.15f)
         * rcEdgeWeight(change, 0.45f);
}

SLANG_PUBLIC inline float3 rcBiasedSegment(float3 dir, float distance, float3 normal, float bias)
{
    return float3(dir.x * distance - normal.x * bias,
                  dir.y * distance - normal.y * bias,
                  dir.z * distance - normal.z * bias);
}

// ---- Indirect specular -----------------------------------------------------

#ifdef __cplusplus
SLANG_PUBLIC inline float rcExp2(float v) { return std::exp2(v); }
SLANG_PUBLIC inline float rcSqrt(float v) { return std::sqrt(v); }
#else
SLANG_PUBLIC inline float rcExp2(float v) { return exp2(v); }
SLANG_PUBLIC inline float rcSqrt(float v) { return sqrt(v); }
#endif

// Split-sum environment BRDF, Karis' analytic fit ("Physically Based Shading
// on Mobile"): reflectance of a GGX lobe under uniform radiance, so
// specular = L(R) * (F0 * scale + bias). `alpha` is GGX alpha; the fit takes the
// perceptual roughness sqrt(alpha).
SLANG_PUBLIC inline float2 rcEnvBrdfScaleBias(float noV, float alpha)
{
    float r = rcSqrt(alpha < 0.0f ? 0.0f : (alpha > 1.0f ? 1.0f : alpha));
    float rx = r * -1.0f + 1.0f;
    float ry = r * -0.0275f + 0.0425f;
    float rz = r * -0.572f + 1.04f;
    float rw = r * 0.022f - 0.04f;
    float n = noV < 0.0f ? 0.0f : (noV > 1.0f ? 1.0f : noV);
    float e = rcExp2(-9.28f * n);
    float a004 = (rx * rx < e ? rx * rx : e) * rx + ry;
    return float2(-1.04f * a004 + rz, 1.04f * a004 + rw);
}

SLANG_PUBLIC inline float rcEnvBrdf(float f0, float noV, float alpha)
{
    float2 sb = rcEnvBrdfScaleBias(noV, alpha);
    float v = f0 * sb.x + sb.y;
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

// Finest cascade whose direction cells (full-sphere octahedral, side
// rcSide(c), about 3.5 / side radians across) are no narrower than the GGX
// lobe. Narrow lobes read finer angular cascades, whose own intervals start
// further out; the nearer cascades' raw intervals are composited in front.
SLANG_PUBLIC inline uint rcSpecularCascade(float alpha, uint count)
{
    // Capped at cascade 1: coarser probes span walls, so they only enter
    // through the merge, behind the nearer intervals.
    uint c = alpha > 0.45f ? 0u : 1u;
    uint last = count > 0u ? count - 1u : 0u;
    return c < last ? c : last;
}

// Indirect specular may exceed the finest probes' irradiance around R by at
// most this factor (specular occlusion against coarse-cascade leaks).
SHARED_CONST float kRcSpecularLeak = 4.0f;

// ---- Emitters --------------------------------------------------------------

// Near plane of the retired point-light shadow cube (StandardPointShadowNear):
// it must not scale far with reach, or the walls of a hearth 0.15 m from the
// fire fall inside it and the light escapes.
SLANG_PUBLIC inline float rcPointShadowNear(float reach)
{
    float n = reach * 0.01f;
    return n < 0.01f ? 0.01f : (n > 0.05f ? 0.05f : n);
}

// Concentric (Shirley-Chiu) map of [0,1)^2 onto the unit disk: area
// preserving, so uniform u gives uniform points on the emitter's disk.
SLANG_PUBLIC inline float2 rcDiskSample(float ux, float uy)
{
    float a = 2.0f * ux - 1.0f;
    float b = 2.0f * uy - 1.0f;
    if (a == 0.0f && b == 0.0f) return float2(0.0f, 0.0f);
    float r, phi;
    if (a * a > b * b) { r = a; phi = (kRcPi * 0.25f) * (b / a); }
    else               { r = b; phi = (kRcPi * 0.5f) - (kRcPi * 0.25f) * (a / b); }
#ifdef __cplusplus
    return float2(r * std::cos(phi), r * std::sin(phi));
#else
    return float2(r * cos(phi), r * sin(phi));
#endif
}

// Interleaved gradient noise (Jimenez 2014): a cheap per-pixel blue-ish rank.
SLANG_PUBLIC inline float rcIgn(float px, float py)
{
    float v = 52.9829189f * (0.06711056f * px + 0.00583715f * py);
    return v - float(int(v));
}

// ---- Debug views (HPL_RC_DEBUG) ---------------------------------------------
// 7 least local visibility of the probes' lobe, 8 indirect diffuse, 9 direct
// specular, 10 indirect specular, 11 probe confidence (white) / age (red),
// 12 directional (sun) visibility of the lobe, 13 per-pixel traced visibility
// (r, g: the two local lights, b: first sun), 14 traced visibility of the
// remaining lights (r) and how far it has replaced the lobe (g); any other
// non-zero value: direct diffuse.
SHARED_CONST uint kRcDebugMax = 14u;
#ifdef __cplusplus
SLANG_PUBLIC inline uint rcParseDebugView(const char *v)
{
    if (!v || v[0] < '0' || v[0] > '9') return 0u;
    uint n = uint(v[0] - '0');
    if (v[1] >= '0' && v[1] <= '9') { n = n * 10u + uint(v[1] - '0'); if (v[2]) return 0u; }
    else if (v[1]) return 0u;
    return n <= kRcDebugMax ? n : 0u;
}
#endif

#ifdef __cplusplus
SLANG_PUBLIC inline uint rcFloatBits(float v) { uint u; std::memcpy(&u, &v, 4); return u; }
SLANG_PUBLIC inline float rcBitsFloat(uint u) { float v; std::memcpy(&v, &u, 4); return v; }
#else
SLANG_PUBLIC inline uint rcFloatBits(float v) { return asuint(v); }
SLANG_PUBLIC inline float rcBitsFloat(uint u) { return asfloat(u); }
#endif

// ---- LOD band (chandra cache.rs iter_lods) -------------------------------
// Probes of LOD floor(level) cover a position; only in the last kRcLodBand
// (log2 units) before the next level are LOD+1 probes registered and blended
// in too, so each level owns its range and transitions are narrow and fed.
SHARED_CONST float kRcLodBand = 0.25f;
SHARED_CONST uint kRcMaxLod = 7u;

// x = lower LOD, y = weight of LOD x+1 (0 outside the band).
SLANG_PUBLIC inline float2 rcLodBlend(float level)
{
    float l = level < 0.0f ? 0.0f : level;
    float lower = float(int(l));
    if (lower >= float(kRcMaxLod)) return float2(float(kRcMaxLod), 0.0f);
    float t = (l - lower - (1.0f - kRcLodBand)) / kRcLodBand;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return float2(lower, t);
}

// ---- Bounded shadow-ray budget ------------------------------------------
// Streaming weighted reservoir with one uniform: each candidate of weight w is
// taken with probability w / (running total), and u is rescaled so the same
// number keeps deciding later candidates. The survivor is distributed in
// proportion to weight, so a shadow ray traced only for it, divided by its
// pick probability w / total, estimates the whole set without bias.
SLANG_PUBLIC struct RcPick {
    SLANG_PUBLIC float u;      // in [0,1)
    SLANG_PUBLIC float total;  // sum of weights seen
    SLANG_PUBLIC uint taken;   // 1 when the last candidate replaced the pick
};

SLANG_PUBLIC inline RcPick rcPickStart(float u)
{
    RcPick r;
    r.u = u < 0.0f ? 0.0f : (u >= 1.0f ? 0.99999994f : u);
    r.total = 0.0f;
    r.taken = 0u;
    return r;
}

SLANG_PUBLIC inline RcPick rcPickAdd(RcPick r, float w)
{
    r.taken = 0u;
    if (!(w > 0.0f)) return r;
    r.total += w;
    float p = w / r.total;
    if (r.u < p) { r.u = r.u / p; r.taken = 1u; }
    else r.u = (r.u - p) / (1.0f - p);
    if (r.u >= 1.0f) r.u = 0.99999994f;
    return r;
}

SLANG_PUBLIC inline float rcShadowLuminance(float r, float g, float b)
{
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

// ---- Probe history ---------------------------------------------------------
// Each octahedral direction cell of a probe keeps a moving average of the
// rays deposited into it (rcMergeProbes). `quality` is its sample count:
// decayed per frame, capped. Few rays land in one cell per frame, so a short
// history shows as crawling, blotchy bounce light even with a still camera.
SHARED_CONST float kRcMergeDecay = 0.97f;   // sparse cells average ~33 frames
SHARED_CONST float kRcMergeCap = 64.0f;     // samples kept at cascade 0 (longer average: less blotchy)
SHARED_CONST float kRcMergeCapMax = 128.0f;
// A frame whose mean differs from the history by this factor (either way) is
// a light change, not noise: the history is cut so the cell follows at once.
SHARED_CONST float kRcMergeReset = 6.0f;  // 4 let noise near bright lights reset cells

// Higher cascades split a probe into more direction cells (rcSide), so each
// cell gets proportionally fewer rays and keeps proportionally more history.
SLANG_PUBLIC inline float rcMergeCap(uint c)
{
    float side = float(rcSide(c));
    float cap = kRcMergeCap * side * side / 16.0f;
    return cap > kRcMergeCapMax ? kRcMergeCapMax : cap;
}

// Weight of last frame's average before this frame's `count` rays are added.
SLANG_PUBLIC inline float rcMergeHistory(float previousQuality, float cap)
{
    float q = previousQuality * kRcMergeDecay;
    return q > cap ? cap : q;
}

// True when this frame's mean luminance (over `count` rays) and the history
// (worth `previous` samples) disagree by more than kRcMergeReset. Single rays
// and thin histories never trigger it; a dim floor keeps black noise out.
// Rays in one cell leave different pixels, so two of them disagreeing 4x is
// ordinary in a high-contrast room: demand 4 rays and a settled history.
SLANG_PUBLIC inline bool rcMergeChanged(float historyLum, float frameLum, float count, float previous)
{
    if (count < 4.0f || previous < 8.0f) return false;
    float lo = historyLum < frameLum ? historyLum : frameLum;
    float hi = historyLum < frameLum ? frameLum : historyLum;
    const float floorLum = 0.05f;
    return hi > kRcMergeReset * (lo > floorLum ? lo : floorLum);
}

// History kept on a light change: half, so one noisy trip cannot wipe a
// cell; a real switch trips every frame and converges within a few.
SLANG_PUBLIC inline float rcMergeChangedHistory(float previous, float count)
{
    float half = previous * 0.5f;
    return half > count ? half : count;
}

// ---- Convergence-adaptive ray budget ----------------------------------------
// A base probe whose direction cells hold a long history gains little from
// more rays, so it traces half of them; a new probe, or one whose light just
// changed, keeps the full budget. The class lives in slot word 6 (0: no
// irradiance gathered yet). Two thresholds, so a probe near one does not flip
// class every frame and pulse.
SHARED_CONST uint kRcProbeSettling = 1u;
SHARED_CONST uint kRcProbeSettled = 2u;
SHARED_CONST uint kRcProbeClassMask = 3u;
// Set by rcMergeProbes when this frame's rays disagree with the probe's
// history as a whole; consumed by rcGather.
SHARED_CONST uint kRcProbeChanged = 4u;
SHARED_CONST float kRcSettleQuality = 0.75f;   // of rcMergeCap(0): becomes settled
SHARED_CONST float kRcUnsettleQuality = 0.25f; // of rcMergeCap(0): settling again

// `quality`: mean sample count of the probe's fed direction cells.
// `disturbed`: the slot is new or its light changed this frame.
SLANG_PUBLIC inline uint rcProbeClass(uint previous, float quality, float cap, bool disturbed)
{
    if (disturbed || quality < kRcUnsettleQuality * cap) return kRcProbeSettling;
    if (quality >= kRcSettleQuality * cap) return kRcProbeSettled;
    return (previous & kRcProbeClassMask) == kRcProbeSettled ? kRcProbeSettled : kRcProbeSettling;
}

SLANG_PUBLIC inline uint rcAdaptiveBudget(uint budget, uint probeClass)
{
    if ((probeClass & kRcProbeClassMask) != kRcProbeSettled) return budget;
    uint half = budget / 2u;
    uint floorRays = budget < 2u ? budget : 2u;
    return half < floorRays ? floorRays : half;
}

// ---- Probe lifetime ---------------------------------------------------------
// Registration pixels jitter inside their stride cell (rcStrideJitter), so a
// probe only a few sub-pixels reach is revisited every ~stride^2 frames. It
// must outlive that gap, or it is deleted and rebuilt from empty -- patches of
// bounce light popping out and back.
SLANG_PUBLIC inline uint rcLifetime(uint stride)
{
    uint t = 4u * stride * stride;
    return t < 32u ? 32u : (t > 240u ? 240u : t);
}

// A new probe that finds no free slot takes over one that nothing registered
// with for this long: after a quick turn the last view's probes still fill the
// table, and the new ones would have to wait out their lifetime. Long unused
// probes go first, so the ones a few sub-pixels reach outlive their gap when
// there is a choice.
SHARED_CONST uint kRcEvictPasses = 2u;
SLANG_PUBLIC inline uint rcEvictAge(uint pass, uint stride)
{
    return pass == 0u ? rcLifetime(stride) / 4u : 3u;
}

// Interpolation weight of a probe last touched `age` frames ago: full until
// the last quarter of its lifetime, then fading out before deletion.
SLANG_PUBLIC inline float rcAgeWeight(float age, float lifetime)
{
    float w = 4.0f * (1.0f - age / lifetime);
    return w < 0.0f ? 0.0f : (w > 1.0f ? 1.0f : w);
}

#ifdef __cplusplus
// Frames a view may go without rendering and keep its cache and history: an
// in-game camera draws at 10 to 30 pictures a second. Past it, start clean.
constexpr unsigned long long kRcMaxReuseGap = 120u;
// `recorded`: the frame the view was last recorded in, all ones if never.
inline bool rcReuseGap(unsigned long long recorded, unsigned long long now)
{
    return recorded != ~0ull && now > recorded && now - recorded <= kRcMaxReuseGap;
}
#endif

// Below this interpolation confidence a level blends towards the next
// coarser one instead of reading dark.
SHARED_CONST float kRcMinConfidence = 0.25f;

// Merged record of a direction cell: its last 16 bits hold the quality (11
// bits, square root) and how much of the cell's light is known (5 bits). A ray
// that leaves the probe's interval where no farther probe has data brings no
// light yet, which is not the same as darkness: the color is the mean of the
// known part, and readers weigh the cell by it (rcMergedWeight).
SLANG_PUBLIC inline uint rcMergedEncode(float quality, float known)
{
    float q = quality / kRcMergeCapMax;
    q = q > 0.0f ? (q < 1.0f ? q : 1.0f) : 0.0f;
    float k = known > 0.0f ? (known < 1.0f ? known : 1.0f) : 0.0f;
    return uint(sqrt(q) * 2047.0f + 0.5f) | (uint(k * 31.0f + 0.5f) << 11u);
}
SLANG_PUBLIC inline float rcMergedQuality(uint bits)
{
    float q = float(bits & 2047u) / 2047.0f;
    return q * q * kRcMergeCapMax;
}
SLANG_PUBLIC inline float rcMergedKnown(uint bits) { return float((bits >> 11u) & 31u) / 31.0f; }
SLANG_PUBLIC inline float rcMergedWeight(uint bits)
{
    float q = rcMergedQuality(bits);
    return (q > 1.0f ? 1.0f : q) * rcMergedKnown(bits);
}
// Known share of a cell that lets `transmittance` through to farther probes
// which know `farKnown` of theirs (not `far`: a <windows.h> macro).
SLANG_PUBLIC inline float rcMergedShare(float transmittance, float farKnown)
{
    float t = transmittance < 0.0f ? 0.0f : (transmittance > 1.0f ? 1.0f : transmittance);
    return 1.0f - t * (1.0f - farKnown);
}

// 3-tap B-spline weights (1/4, 1/2, 1/4) of the 3x3 a-trous kernel.
SLANG_PUBLIC inline float rcAtrousTap3(int offset)
{
    return offset == 0 ? 0.5f : ((offset == 1 || offset == -1) ? 0.25f : 0.0f);
}

// Screen-space indirect diffuse denoise (RcFilter.cs.slang rcIndirect*):
// frames of temporal history, the factor the history may sit from this
// frame's value before it is pulled in (a light switched), and the a-trous
// passes (steps 1, 2, 4, ...) that smooth probe-sized blotches.
SHARED_CONST float kRcIndirectHistoryMax = 24.0f;
SHARED_CONST float kRcIndirectFollow = 2.0f;
SHARED_CONST uint kRcIndirectPasses = 4u;

// ---- Per-pixel traced light visibility (RcDirect.cs.slang) ------------------
// The probes' lobe resolves shadows at probe spacing, and lights from similar
// directions share its bins. The kRcDirectLights strongest local lights of a
// pixel (and the directional lights) get a shadow ray of their own instead,
// aimed at a point of the emitter's disk, accumulated over frames and smoothed
// per light. One word per pixel names the lights: two 13-bit light indices
// (points, spots, areas; the order of the light lists) and this frame's five ray
// answers (local 0, local 1, sun 0, sun 1, rest). The resolve takes a light's
// visibility from here when its index is stored.
//
// Every other shadow-casting light of the pixel (directional lights past
// kRcVisSuns included) shares the "rest" ray: each frame it goes to one of
// them, picked with probability proportional to its unshadowed diffuse light
// there (rcReservoirTake). Its answer averages over frames to
// sum(light * visibility) / sum(light) of those lights, which is the factor
// their summed diffuse light is dimmed by. The resolve gives it to each of
// them, in place of the lobe once it has history (kRcDirectRestTrust).
//
// A light that is about to lose its slot hands over gradually, or its shadow
// would jump where the ranking changes: rcDirectShare of its light keeps the
// slot's visibility, the remainder joins the lights of the rest ray.
SHARED_CONST uint kRcDirectLights = 2u;
// A slot's light is all its own from (1 + this) times the strongest light
// without a slot.
SHARED_CONST float kRcDirectHandover = 1.0f;
SLANG_PUBLIC inline float rcDirectShare(float weight, float next)
{
    if (!(next > 0.0f)) return 1.0f;
    float t = (weight / next - 1.0f) / kRcDirectHandover;
    return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
}
SHARED_CONST uint kRcDirectIdBits = 13u;
SHARED_CONST uint kRcDirectNone = 0x1fffu;
SHARED_CONST uint kRcDirectRestBit = 4u;  // rcDirectBit index of the rest ray
SHARED_CONST uint kRcDirectBitMask = 31u;
// Set beside the answers (rcDirectPack leaves it clear) when one of the
// kRcVisSuns directional lights cannot light the pixel: the surface faces away
// from it, or there is no surface. Its bit then reads lit without a ray and
// must not reach the pixels around it (rcDirectSunFaces).
SHARED_CONST uint kRcDirectSunAway = 0x80000000u;
// rcRankLightsDirect: the rest ray's light is directional light (id - this).
SHARED_CONST uint kRcDirectSunId = 0x8000u;
SHARED_CONST float kRcDirectHistoryMax = 16.0f;
// The rest ray answers for a different light each frame: a longer history.
SHARED_CONST float kRcDirectRestHistoryMax = 32.0f;
// Frames of rest history before it has fully replaced the lobe.
SHARED_CONST float kRcDirectRestTrust = 4.0f;
// The rest ray is skipped (lit) where its lights give less than this share of
// the pixel's unshadowed light: their shadows could change it by no more.
SHARED_CONST float kRcDirectRestMinShare = 0.03f;
// History may sit this far from the mean of this frame's rays around the
// pixel: a moved shadow is followed, a penumbra's average is kept.
SHARED_CONST float kRcDirectFollow = 0.35f;
SHARED_CONST uint kRcDirectPasses = 2u; // a-trous, steps 1 and 2
// Emitters smaller than this still get a (narrow) penumbra.
SHARED_CONST float kRcMinEmitterRadius = 0.01f;

// Settled answers. A light's ray is skipped, and last frame's answer reused,
// where that answer is fully lit or fully shadowed (within kRcDirectSettle),
// has a full history, and the four pixels around it agree. Such a pixel
// still traces every kRcDirectSettlePeriod frames (rcDirectSettleTraced), one
// pixel of each 2x2 block a frame, so a shadow that arrives is seen in the
// block at once; the answer it changes is no longer settled, which puts its
// neighbours back to a ray every frame.
SHARED_CONST float kRcDirectSettle = 0.02f;
SHARED_CONST uint kRcDirectSettlePeriod = 4u;
SLANG_PUBLIC inline bool rcDirectSettleTraced(uint x, uint y, uint tick)
{
    return ((x + 2u * y + tick) & (kRcDirectSettlePeriod - 1u)) == 0u;
}
// A settled value: 1 lit, 0 shadowed, -1 neither.
SLANG_PUBLIC inline int rcDirectSettledValue(float v)
{
    return v <= kRcDirectSettle ? 0 : (v >= 1.0f - kRcDirectSettle ? 1 : -1);
}

// The rays of a frame are traced from a list (RcDirect.cs.slang rcDirectRays),
// one item per pixel that has any: a skipped ray then costs nothing, where in
// the per-pixel pass it would wait for the pixels of its group that trace.
// Item x: pixel (x | y << 16). Item y: the rcDirectBit indices to trace
// (kRcDirectBitMask) | the rest ray's light << 8 (16 bits, kRcDirectSunId set
// for a directional light). The item pass runs kRcDirectRowItems items per
// dispatch row, so the row count stays inside the dispatch limit at any size.
SHARED_CONST uint kRcDirectRayGroup = 64u;
SHARED_CONST uint kRcDirectRowGroups = 1024u;
SHARED_CONST uint kRcDirectRowItems = 65536u; // kRcDirectRayGroup * kRcDirectRowGroups
SLANG_PUBLIC inline uint rcDirectItemRows(uint items) { return (items + kRcDirectRowItems - 1u) / kRcDirectRowItems; }
SLANG_PUBLIC inline uint rcDirectItemPixel(uint x, uint y) { return x | (y << 16u); }
SLANG_PUBLIC inline uint rcDirectItemRays(uint mask, uint restId) { return (mask & kRcDirectBitMask) | ((restId & 0xffffu) << 8u); }
SLANG_PUBLIC inline uint rcDirectItemMask(uint rays) { return rays & kRcDirectBitMask; }
SLANG_PUBLIC inline uint rcDirectItemRest(uint rays) { return (rays >> 8u) & 0xffffu; }
// The word with the answers in `shadowed` (rcDirectBit indices) cleared.
SLANG_PUBLIC inline uint rcDirectClear(uint word, uint shadowed)
{
    return word & ~((shadowed & kRcDirectBitMask) << (2u * kRcDirectIdBits));
}

SLANG_PUBLIC inline uint rcDirectPack(uint id0, uint id1, uint bits)
{
    uint a = id0 < kRcDirectNone ? id0 : kRcDirectNone;
    uint b = id1 < kRcDirectNone ? id1 : kRcDirectNone;
    return a | (b << kRcDirectIdBits) | ((bits & kRcDirectBitMask) << (2u * kRcDirectIdBits));
}
SLANG_PUBLIC inline uint rcDirectId(uint word, uint k) { return (word >> (kRcDirectIdBits * k)) & kRcDirectNone; }
SLANG_PUBLIC inline float rcDirectBit(uint word, uint k) { return float((word >> (2u * kRcDirectIdBits + k)) & 1u); }
// Slot holding light `id` in `word`; kRcDirectLights when it is not there.
SLANG_PUBLIC inline uint rcDirectSlot(uint word, uint id)
{
    if (id >= kRcDirectNone) return kRcDirectLights;
    for (uint k = 0u; k < kRcDirectLights; ++k)
        if (rcDirectId(word, k) == id) return k;
    return kRcDirectLights;
}
// The rest ray is traced on half the pixels each frame, the other half the
// next: true where pixel (x, y) has one in frame `tick`. The temporal pass
// keeps a pixel's history in the frames between.
SLANG_PUBLIC inline bool rcDirectRestTraced(uint x, uint y, uint tick) { return ((x + y + tick) & 1u) == 0u; }
// One-entry weighted reservoir over a stream of lights, from one random
// number. `sum`: the weights so far, this light's `w` included. True: this
// light replaces the held one. Each light ends up held with probability
// w / (final sum).
SLANG_PUBLIC inline bool rcReservoirTake(float sum, float u, float w) { return w > 0.0f && u * sum < w; }
// The random number for the next light of the stream: `u` rescaled within
// the side the test fell on, so it stays uniform and independent of the test.
SLANG_PUBLIC inline float rcReservoirNext(float sum, float u, float w)
{
    if (!(w > 0.0f)) return u;
    float x = u * sum;
    float others = sum - w > 1e-20f ? sum - w : 1e-20f;
    float next = x < w ? x / w : (x - w) / others;
    return next < 0.0f ? 0.0f : (next > 0.99999994f ? 0.99999994f : next);
}

HOST_NAMESPACE_END
