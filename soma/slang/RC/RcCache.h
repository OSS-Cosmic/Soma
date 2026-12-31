#pragma once
import RC.RcCommon;
import PerFrame.resource;

#ifdef RC_WRITE
[vk::binding(42,2)] RWStructuredBuffer<uint> gRcCache;
#else
[vk::binding(42,2)] StructuredBuffer<uint> gRcCache;
#endif

// A slot stores claim, key.xy, last use, representative, demand, quality,
// and the preceding frame's occupancy. The last four words of the cache
// count active probes, failed inserts, light list overflow and traced rays.
uint rcIrr(uint slot) { return 8u*gRc.slots + slot*32u; }
uint rcSecondary(uint slot,uint parity) { return rcIrr(gRc.baseSlots) + (parity*gRc.baseSlots+slot)*4u; }
uint rcActive(uint i) { return rcSecondary(0,2) + i; }
uint rcStats() { return rcActive(gRc.baseSlots); }
// Light visibility of a base probe (RcTypes.h kRcVisWords).
uint rcVis(uint slot) { return rcStats() + 4u + slot*kRcVisWords; }

uint rcHash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

uint2 rcKey(int3 cell,uint lod)
{
    return uint2(rcKeyLow(uint(cell.x),uint(cell.y)), rcKeyHigh(uint(cell.y),uint(cell.z),lod));
}
int3 rcCell(uint2 key)
{
    uint3 bits = uint3(key.x,(key.x >> 19) | (key.y << 13),key.y >> 6);
    return int3(bits << 13) >> 13;
}
uint rcTag(uint2 key) { return rcHash(key.x ^ rcHash(key.y)) | 1u; }
uint rcAddress(uint tag,uint c,uint i)
{
    return rcSlotStart(c,gRc.baseSlots) + (((tag >> 1u)+i) & (rcSlots(c,gRc.baseSlots)-1u));
}
bool rcMatches(uint slot,uint2 key)
{
    return gRcCache[slot*8+1] == key.x && gRcCache[slot*8+2] == key.y;
}
static const uint rcMissing = 0xffffffffu;
static const uint rcAttempts = 12u;
uint rcFind(uint2 key,uint c)
{
    uint tag = rcTag(key);
    for (uint i = 0; i < rcAttempts; ++i)
    {
        uint slot = rcAddress(tag,c,i);
        uint claim = gRcCache[slot*8];
        if (claim == tag && rcMatches(slot,key)) return slot;
        // Tombstones preserve the search chain until the next full reset.
        if (claim == 0u) break;
    }
    return rcMissing;
}

float rcLod(float3 pos)
{
    float3 d = abs(pos-gPerFrame.posW);
    return clamp(log2(max(max(d.x,d.y),max(d.z,4.0f))/4.0f),0.0f,7.0f);
}
float rcSpacing(uint lod) { return 2.0f*gRc.baseInterval*float(1u<<lod); }
float2 rcOct(float3 v)
{
    float2 p = v.xy / max(dot(abs(v),float3(1)),1e-8f);
    if (v.z < 0) p = (1.0f-abs(p.yx))*select(p < 0,float2(-1),float2(1));
    return p*0.5f+0.5f;
}
float3 rcDecode(float2 uv)
{
    float2 p = 2.0f*uv-1.0f;
    float3 v = float3(p,1.0f-dot(abs(p),float2(1)));
    v.xy += select(v.xy < 0,float2(1),float2(-1))*saturate(-v.z);
    return v;
}
uint2 rcPack(float4 value)
{
    // Radiance is bounded by 16, quality by 8. Square-root encoding
    // preserves dim light without requiring native 16-bit GPU arithmetic.
    // clamp() leaves NaN undefined in SPIR-V and MSL: zero it explicitly.
    value = select(isfinite(value), value, float4(0));
    uint4 h = uint4(round(sqrt(clamp(value,0.0f,16.0f))*16383.0f));
    return h.xz | (h.yw << 16);
}
float4 rcUnpack(uint2 h)
{
    float4 v = float4(h.x & 65535u,h.x >> 16,h.y & 65535u,h.y >> 16)/16383.0f;
    return v*v;
}

// Color, quality and known share of a merged record (RcTypes.h rcMergedEncode).
uint2 rcPackMerged(float3 color,float quality,float known)
{
    uint2 h = rcPack(float4(color,0));
    return uint2(h.x,(h.y & 65535u) | (rcMergedEncode(quality,known) << 16));
}
uint rcMergedBits(uint2 h) { return h.y >> 16; }

float4 rcReadIrradiance(uint slot,float2 uv)
{
    float2 grid = clamp(uv*4-0.5f,0.0f,3.0f);
    uint2 base = min(uint2(grid),2u);
    float2 f = grid-float2(base);
    float4 result = float4(0);
    [unroll]
    for (uint i = 0; i < 4; ++i)
    {
        uint2 corner = uint2(i&1u,i>>1u);
        uint2 p = base+corner;
        uint at = rcIrr(slot)+2*(p.y*4+p.x);
        float2 w = lerp(1-f,f,float2(corner));
        result += w.x*w.y*rcUnpack(uint2(gRcCache[at],gRcCache[at+1]));
    }
    return result;
}

// The eight probes of cascade c around pos (cascade 0: the base probes the
// irradiance reads), looked up once so several directions can share them.
struct RcCorners
{
    uint slot[8];
    float3 f;
};
RcCorners rcCorners(float3 pos,uint lod,uint c)
{
    RcCorners k;
    float3 grid = pos/(rcSpacing(lod)*float(1u<<c))-0.5f;
    int3 base = int3(floor(grid));
    k.f = grid-float3(base);
    [unroll]
    for (uint i = 0; i < 8; ++i)
        k.slot[i] = rcFind(rcKey(base+int3(i&1u,(i>>1u)&1u,i>>2u),lod),c);
    return k;
}

// Share of the interpolation at pos whose probes exist: 1 inside the cached
// cells, falling to 0 across the last one.
float rcCoverage(RcCorners k)
{
    float covered = 0;
    [unroll]
    for (uint i = 0; i < 8; ++i)
    {
        float3 w = lerp(1-k.f,k.f,float3(int3(i&1u,(i>>1u)&1u,i>>2u)));
        if (k.slot[i] != rcMissing) covered += w.x*w.y*w.z;
    }
    return saturate(covered);
}

float4 rcInterpolateAt(RcCorners k,float3 normal)
{
    float2 uv = rcOct(normal);
    float4 result = float4(0);
    [unroll]
    for (uint i = 0; i < 8; ++i)
    {
        uint slot = k.slot[i];
        if (slot == rcMissing || gRcCache[8*slot+6] == 0u) continue;
        float3 w = lerp(1-k.f,k.f,float3(int3(i&1u,(i>>1u)&1u,i>>2u)));
        float4 irr = rcReadIrradiance(slot,uv);
        float age = float(gRc.tick-gRcCache[8*slot+3]);
        float weight = w.x*w.y*w.z*irr.a*rcAgeWeight(age,float(rcLifetime(gRc.pixelStride)));
        result += weight*float4(irr.rgb,1);
    }
    return result;
}

// Adds the corners' light visibility to a lobe being built: per bin the sum
// of visibility and of probe weight, the directional lights after the bins.
// A probe that has seen no light in a bin counts as unshadowed there, at
// full weight: dropping it instead makes its neighbour's shadow end in a
// step at the cell face.
void rcVisAccumulate(RcCorners k,float3 normal,float scale,inout float sum[kRcVisBins+kRcVisSuns],
                     inout float weight[kRcVisBins+kRcVisSuns])
{
    [unroll]
    for (uint i = 0; i < 8; ++i)
    {
        uint slot = k.slot[i];
        if (slot == rcMissing) continue;
        float3 w = lerp(1-k.f,k.f,float3(int3(i&1u,(i>>1u)&1u,i>>2u)));
        uint at = rcVis(slot);
        float probe = w.x*w.y*w.z*scale*rcVisAgreement(gRcCache[at+kRcVisNormalAt+2u],normal);
        if (!(probe > 0)) continue;
        for (uint j = 0; j < kRcVisBins/2u+1u; ++j)
        {
            uint word = gRcCache[at+kRcVisHistoryAt+j];
            for (uint h = 0; h < 2u; ++h)
            {
                uint packed = (word >> (16u*h)) & 65535u;
                sum[2u*j+h] += probe*lerp(1.0f,rcVisValue(packed),rcVisTrust(packed));
                weight[2u*j+h] += probe;
            }
        }
    }
}

// rcVisAccumulate for a point off the surfaces: each bin of a probe counts as far
// as it has been measured. covered: the measured share of the interpolation.
void rcVisAccumulateMeasured(RcCorners k,float3 normal,float scale,inout float sum[kRcVisBins+kRcVisSuns],
                             inout float weight[kRcVisBins+kRcVisSuns],
                             inout float covered[kRcVisBins+kRcVisSuns])
{
    [unroll]
    for (uint i = 0; i < 8; ++i)
    {
        uint slot = k.slot[i];
        if (slot == rcMissing) continue;
        float3 w = lerp(1-k.f,k.f,float3(int3(i&1u,(i>>1u)&1u,i>>2u)));
        float share = w.x*w.y*w.z;
        uint at = rcVis(slot);
        float agree = rcVisAgreement(gRcCache[at+kRcVisNormalAt+2u],normal);
        if (!(share*agree > 0)) continue;
        for (uint j = 0; j < kRcVisBins/2u+1u; ++j)
        {
            uint word = gRcCache[at+kRcVisHistoryAt+j];
            for (uint h = 0; h < 2u; ++h)
            {
                uint packed = (word >> (16u*h)) & 65535u;
                float measured = share*rcVisTrust(packed);
                sum[2u*j+h] += scale*agree*measured*rcVisValue(packed);
                weight[2u*j+h] += scale*agree*measured;
                covered[2u*j+h] += measured;
            }
        }
    }
}

float4 rcInterpolate(float3 pos,float3 normal,uint lod)
{
    return rcInterpolateAt(rcCorners(pos,lod,0u),normal);
}
