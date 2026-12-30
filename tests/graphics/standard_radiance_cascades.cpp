#include <algorithm>
// Shared world-space probe addressing, interval merge, visibility and BVH math.
#include "../../soma/slang/RC/RcTypes.h"
#include "graphics/RadianceCascadeQuality.h"
#include "utest.h"

#include <cmath>
#include <initializer_list>

using namespace hpl;

namespace {
float Dot(float3 a, float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
} // namespace

UTEST(StandardRadianceCascades, SpatialKeyPreservesSignedCoordinatesAndLod) {
  for (int x : {-262144, -1, 0, 262143})
    for (int y : {-262144, -8193, -1, 0, 8192, 262143})
      for (int z : {-262144, -1, 0, 262143})
        for (uint lod = 0; lod < 8; ++lod) {
          const uint lo = rcKeyLow(x, y), hi = rcKeyHigh(y, z, lod);
          EXPECT_EQ(lo & 0x7ffffu, uint(x) & 0x7ffffu);
          EXPECT_EQ(((lo >> 19) | (hi << 13)) & 0x7ffffu, uint(y) & 0x7ffffu);
          EXPECT_EQ((hi >> 6) & 0x7ffffu, uint(z) & 0x7ffffu);
          EXPECT_EQ(hi >> 25, lod);
        }
}

UTEST(StandardRadianceCascades, ProbePartitionsAreContiguousAndBounded) {
  for (uint base : {kRcMinBaseSlots, kRcMaxBaseSlots}) {
    uint probes = 0, directions = 0;
    for (uint c = 0; c < kRcMaxCascades; ++c) {
      EXPECT_EQ(rcSlotStart(c, base), probes);
      EXPECT_EQ(rcDirectionStart(c, base), directions);
      EXPECT_EQ(rcSlots(c, base) & (rcSlots(c, base) - 1u), 0u);
      EXPECT_TRUE(rcSide(c) == 4 || rcSide(c) == 8 || rcSide(c) == 16);
      probes += rcSlots(c, base);
      directions += rcSlots(c, base) * rcSide(c) * rcSide(c);
      EXPECT_EQ(rcCacheLightStart(probes, base),
                probes * 8u + base * (32u + 8u + 1u) + 4u + base * kRcVisWords);
      // The light lists end the cache.
      EXPECT_EQ(rcCacheWords(probes, base), rcCacheLightStart(probes, base) + rcLightWords());
    }
    EXPECT_EQ(rcDirectionStart(kRcMaxCascades, base), directions);
    // Direction records stay within a 128 MiB storage range at the largest table.
    EXPECT_TRUE(uint64_t(directions) * 32u <= 128ull * 1024u * 1024u);
  }
  // One workgroup per base probe: the dispatch must stay under 65535 groups.
  EXPECT_TRUE(kRcMaxBaseSlots < 65535u);
  EXPECT_TRUE(kRcMaxRays * kRcMaxBaseSlots <= 524288u);
}

UTEST(StandardRadianceCascades, RayItemKeepsEveryField) {
  for (uint slot : {0u, 1u, kRcMaxBaseSlots - 1u})
    for (uint ray : {0u, 7u, kRcMaxRays - 1u})
      for (uint lod : {0u, 7u})
        for (uint shares : {0u, 1u, kRcMaxRays}) {
          const uint item = rcRayItem(slot, ray, lod, shares);
          EXPECT_EQ(rcRayItemSlot(item), slot);
          EXPECT_EQ(rcRayItemRay(item), ray);
          EXPECT_EQ(rcRayItemLod(item), lod);
          EXPECT_EQ(rcRayItemShares(item), shares);
        }
}

UTEST(StandardRadianceCascades, WorkListsStayApart) {
  // The argument records do not overlap, and the ray counters end where the
  // list of probes without a pixel begins, which has room for every probe.
  ASSERT_GE(rcListArgs(kRcListSecondary), rcListArgs(kRcListActive) + 4u);
  ASSERT_GE(rcListArgs(kRcLists), rcListArgs(kRcListSecondary) + 4u);
  for (uint32_t base : {uint32_t(kRcMinBaseSlots), uint32_t(kRcMaxBaseSlots)}) {
    ASSERT_EQ(rcSecondaryList(base), base);
    ASSERT_EQ(rcRayCountWords(base), rcSecondaryList(base) + base);
  }
}

UTEST(StandardRadianceCascades, WorkListGroupsCoverEveryEntry) {
  for (uint32_t n : {0u, 1u, 7u, 8u, 9u, 63u, 64u, 65u, 6008u, uint32_t(kRcMaxBaseSlots)}) {
    const uint32_t rays = n * kRcSecondaryRays, deposit = rcDepositGroups(n) * kRcDepositGroup;
    ASSERT_GE(deposit, rays);
    ASSERT_LT(deposit, rays + kRcDepositGroup);
    ASSERT_LE(rcDepositGroups(n), 65535u);
  }
}

UTEST(StandardRadianceCascades, SharedVisibilityCountsLikeSeparateRays) {
  const float3 n(0.6f, -0.8f, 0.0f);
  for (float share : {0.0f, 0.001f, 0.37f, 1.0f, 1.5f})
    for (bool visible : {false, true})
      for (uint times : {1u, 3u, kRcMaxRays}) {
        uint one = 0u, normals = 0u;
        for (uint i = 0; i < times; ++i) {
          one += rcVisStep(share, visible, 1u);
          normals += rcVisNormalStep(n);
        }
        EXPECT_EQ(rcVisStep(share, visible, times), one);
        EXPECT_EQ(rcVisNormalStep(n) * times, normals);
      }
  EXPECT_EQ(rcVisStep(1.0f, true, 1u), 0x00ff00ffu);
  EXPECT_EQ(rcVisStep(1.0f, false, 1u), 0x00ff0000u);
}

UTEST(StandardRadianceCascades, PackedFluenceCannotOverflow) {
  const uint64_t maxSum = uint64_t(65535) * 16 * 2048;
  EXPECT_TRUE(maxSum < uint64_t(1) << 32);
  EXPECT_EQ(65535u * 65537u, 0xffffffffu);
}

UTEST(StandardRadianceCascades, MergeOccludesFarRadiance) {
  const float4 far(1.0f, 2.0f, 3.0f, 1.0f);
  const float4 blocked = rcMergeInterval(float4(0.1f, 0.1f, 0.1f, 0.0f), far);
  ASSERT_NEAR(blocked.x, 0.1f, 1e-6f);
  ASSERT_EQ(blocked.w, 0.0f);
  const float4 clear = rcMergeInterval(float4(0.0f, 0.0f, 0.0f, 1.0f), far);
  ASSERT_NEAR(clear.z, 3.0f, 1e-6f);
  ASSERT_EQ(clear.w, 1.0f);
}

UTEST(StandardRadianceCascades, ShadowNearMatchesRetiredCube) {
  // Same clamp as StandardPointShadowNear: 1% of reach within [1 cm, 5 cm].
  EXPECT_NEAR(rcPointShadowNear(0.5f), 0.01f, 1e-6f);
  EXPECT_NEAR(rcPointShadowNear(3.0f), 0.03f, 1e-6f);
  EXPECT_NEAR(rcPointShadowNear(22.0f), 0.05f, 1e-6f);
}

UTEST(StandardRadianceCascades, FilterRejectsSilhouettes) {
  EXPECT_EQ(rcEdgeWeight(0.f, .01f), 1.f);
  EXPECT_EQ(rcEdgeWeight(.005f, .01f), .25f);
  EXPECT_EQ(rcEdgeWeight(-.02f, .01f), 0.f);
}

UTEST(StandardRadianceCascades, HistoryRejectsDisocclusionAndLightingChanges) {
  EXPECT_EQ(rcHistoryConfidence(0.f, 3.f, 1.f, 0.f), 1.f);
  EXPECT_EQ(rcHistoryConfidence(.1f, 3.f, 1.f, 0.f), 0.f);
  EXPECT_EQ(rcHistoryConfidence(0.f, 3.f, .5f, 0.f), 0.f);
  EXPECT_EQ(rcHistoryConfidence(0.f, 3.f, 1.f, .5f), 0.f);
  EXPECT_NEAR(rcHistoryConfidence(0.f, 3.f, 1.f, .225f), .25f, 1e-6f);
}

UTEST(StandardRadianceCascades, SplitHitBelongsToOneInterval) {
  for (unsigned count = 1; count <= kRcMaxCascades; ++count) {
    EXPECT_EQ(rcHitLevel(0.f, .05f, count), 0u);
    for (unsigned c = 0; c < count; ++c) {
      float end = rcIntervalEnd(c, .05f);
      EXPECT_EQ(rcHitLevel(end, .05f, count), c);
      EXPECT_EQ(rcHitLevel(end + .001f, .05f, count), c + 1 < count ? c + 1 : c);
    }
  }
}

UTEST(StandardRadianceCascades, RepresentativeRequestRoundTrips) {
  for (uint index : {0u, 1u, 123456u, kRcRequestIndexMask - 1u})
    for (uint hash : {0u, 0x7fffffffu, 0x80000000u, 0xfff00000u, 0x12345678u}) {
      const uint r = rcPackRequest(index, hash);
      EXPECT_EQ(rcRequestIndex(r), index);
      EXPECT_EQ(r & ~kRcRequestIndexMask, hash & ~kRcRequestIndexMask);
      EXPECT_NE(r, 0xffffffffu); // reserved as "no request"
    }
}

UTEST(StandardRadianceCascades, StrideFitsRequestIndexField) {
  for (uint base : {kRcMinBaseSlots, kRcMaxBaseSlots})
    for (uint w : {1280u, 1920u, 2560u, 3840u, 7680u}) {
      const uint h = w * 9u / 16u;
      const uint s = rcFitStride(w, h, 2u, base);
      EXPECT_GE(s, 2u);
      EXPECT_LT(rcRequestCount(w, h, s) + base, kRcRequestIndexMask);
      if (s > 2u) // and it is the smallest such stride
        EXPECT_GE(rcRequestCount(w, h, s - 1u) + base, kRcRequestIndexMask);
    }
  EXPECT_EQ(rcFitStride(1920u, 1080u, 4u, kRcMaxBaseSlots), 4u);
}

UTEST(StandardRadianceCascades, StrideJitterCoversTheCell) {
  for (uint stride : {2u, 4u, 8u}) {
    bool seen[8][8] = {};
    for (uint tick = 0; tick < 256u; ++tick) {
      const uint2 j = rcStrideJitter(tick, stride);
      ASSERT_LT(j.x, stride);
      ASSERT_LT(j.y, stride);
      seen[j.y][j.x] = true;
    }
    uint covered = 0;
    for (uint y = 0; y < stride; ++y)
      for (uint x = 0; x < stride; ++x)
        covered += seen[y][x];
    EXPECT_EQ(covered, stride * stride);
  }
}

UTEST(StandardRadianceCascades, EnvBrdfIsBoundedAndFresnelLike) {
  for (float alpha : {0.0f, 0.05f, 0.3f, 1.0f})
    for (float noV : {0.0f, 0.1f, 0.5f, 1.0f})
      for (float f0 : {0.0f, 0.04f, 1.0f}) {
        const float v = rcEnvBrdf(f0, noV, alpha);
        EXPECT_GE(v, 0.0f);
        EXPECT_LE(v, 1.0f);
      }
  // Smooth dielectric: ~F0 head-on, rising toward 1 at grazing incidence.
  EXPECT_NEAR(rcEnvBrdf(0.04f, 1.0f, 0.0f), 0.04f, 0.02f);
  EXPECT_GT(rcEnvBrdf(0.04f, 0.0f, 0.0f), 0.9f);
  // A perfect mirror reflects everything at every angle.
  EXPECT_NEAR(rcEnvBrdf(1.0f, 0.7f, 0.0f), 1.0f, 0.05f);
  // Rough surfaces lose the grazing peak.
  EXPECT_LT(rcEnvBrdf(0.04f, 0.0f, 1.0f), rcEnvBrdf(0.04f, 0.0f, 0.0f));
}

UTEST(StandardRadianceCascades, SpecularCascadeFollowsRoughness) {
  uint prev = rcSpecularCascade(0.0f, kRcMaxCascades);
  EXPECT_EQ(prev, 1u); // capped: coarser cascades span walls
  for (float alpha = 0.0f; alpha <= 1.0f; alpha += 0.01f) {
    const uint c = rcSpecularCascade(alpha, kRcMaxCascades);
    EXPECT_LE(c, prev); // rougher never picks a finer angular cascade
    prev = c;
  }
  EXPECT_EQ(rcSpecularCascade(1.0f, kRcMaxCascades), 0u);
  EXPECT_EQ(rcSpecularCascade(0.0f, 2u), 1u); // clamped to the last cascade
  EXPECT_EQ(rcSpecularCascade(0.0f, 1u), 0u);
}

UTEST(StandardRadianceCascades, VoxelCacheFreshness) {
  // Too few samples: always reshade, however recent.
  EXPECT_FALSE(rcVoxelFresh(kRcVoxelMinCount - 1u, 0u, 0u));
  EXPECT_TRUE(rcVoxelFresh(kRcVoxelMinCount, 0u, 0u));
  // Every entry refreshes within [kRcVoxelRefresh, 2 * kRcVoxelRefresh) frames,
  // staggered by entry so a filled region does not reshade all at once.
  for (uint entry = 0; entry < 16u; ++entry) {
    EXPECT_TRUE(rcVoxelFresh(kRcVoxelMaxCount, kRcVoxelRefresh - 1u, entry));
    EXPECT_FALSE(rcVoxelFresh(kRcVoxelMaxCount, 2u * kRcVoxelRefresh, entry));
  }
  EXPECT_NE(rcVoxelFresh(kRcVoxelMaxCount, kRcVoxelRefresh, 0u),
            rcVoxelFresh(kRcVoxelMaxCount, kRcVoxelRefresh, kRcVoxelRefresh - 1u));
  // Entry index arithmetic masks with kRcVoxelEntries - 1.
  EXPECT_EQ(kRcVoxelEntries & (kRcVoxelEntries - 1u), 0u);
  EXPECT_EQ(kRcVoxelRefresh & (kRcVoxelRefresh - 1u), 0u);
}

UTEST(StandardRadianceCascades, DiskSamplesStayOnTheEmitter) {
  double sx = 0.0, sy = 0.0, inner = 0.0;
  const int n = 64;
  for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i) {
      const float2 d = rcDiskSample((i + 0.5f) / n, (j + 0.5f) / n);
      const float r2 = d.x * d.x + d.y * d.y;
      EXPECT_LE(r2, 1.0f + 1e-5f);
      sx += d.x;
      sy += d.y;
      inner += r2 < 0.25f; // inside radius 1/2: a quarter of the area
    }
  EXPECT_NEAR(sx / (n * n), 0.0, 1e-3);
  EXPECT_NEAR(sy / (n * n), 0.0, 1e-3);
  EXPECT_NEAR(inner / (n * n), 0.25, 0.02); // area preserving
}

UTEST(StandardRadianceCascades, ReservoirPickIsProportionalToWeight) {
  const float weights[4] = {1.0f, 3.0f, 0.0f, 6.0f};
  int hits[4] = {};
  const int trials = 20000;
  for (int t = 0; t < trials; ++t) {
    RcPick pick = rcPickStart((t + 0.5f) / trials);
    int chosen = -1;
    for (int i = 0; i < 4; ++i) {
      pick = rcPickAdd(pick, weights[i]);
      if (pick.taken)
        chosen = i;
    }
    ASSERT_GE(chosen, 0);
    hits[chosen]++;
    EXPECT_NEAR(pick.total, 10.0f, 1e-4f);
  }
  EXPECT_EQ(hits[2], 0);
  for (int i = 0; i < 4; ++i)
    EXPECT_NEAR(hits[i] / float(trials), weights[i] / 10.0f, 0.01f);
}

UTEST(StandardRadianceCascades, SampledShadowEstimatorIsUnbiased) {
  // Strongest light traced always, one of the rest picked by power and
  // weighted by 1/probability: the average must equal the exact ratio.
  const float power[4] = {5.0f, 2.0f, 1.0f, 1.0f};
  const float vis[4] = {1.0f, 0.0f, 1.0f, 0.0f};
  float exact = 0.0f, total = 0.0f;
  for (int i = 0; i < 4; ++i) {
    exact += power[i] * vis[i];
    total += power[i];
  }
  const int trials = 40000;
  double mean = 0.0;
  for (int t = 0; t < trials; ++t) {
    RcPick pick = rcPickStart((t + 0.5f) / trials);
    int chosen = -1;
    for (int i = 1; i < 4; ++i) {
      pick = rcPickAdd(pick, power[i]);
      if (pick.taken)
        chosen = i;
    }
    float visible = power[0] * vis[0] + power[chosen] * (pick.total / power[chosen]) * vis[chosen];
    mean += visible / total;
  }
  EXPECT_NEAR(mean / trials, exact / total, 0.005);
}

UTEST(StandardRadianceCascades, LodBandOnlyBlendsNearTheNextLevel) {
  EXPECT_EQ(rcLodBlend(2.0f).x, 2.0f);
  EXPECT_EQ(rcLodBlend(2.0f).y, 0.0f);
  EXPECT_EQ(rcLodBlend(2.5f).y, 0.0f);
  EXPECT_EQ(rcLodBlend(2.75f).y, 0.0f);
  EXPECT_NEAR(rcLodBlend(2.875f).y, 0.5f, 1e-5f);
  EXPECT_NEAR(rcLodBlend(2.9999f).y, 1.0f, 1e-3f);
  EXPECT_EQ(rcLodBlend(-1.0f).x, 0.0f);
  EXPECT_EQ(rcLodBlend(7.0f).x, 7.0f);
  EXPECT_EQ(rcLodBlend(7.0f).y, 0.0f);
  // Continuous across the boundary: the weight of level 3 just below 3.0
  // matches level 3 alone just above it.
  for (float level = 0.0f; level < 6.9f; level += 0.01f) {
    float2 a = rcLodBlend(level), b = rcLodBlend(level + 0.001f);
    float wa = a.x + a.y, wb = b.x + b.y; // effective level
    EXPECT_LT(std::abs(wb - wa), 0.02f);
  }
}

UTEST(StandardRadianceCascades, DebugViewParsing) {
  EXPECT_EQ(rcParseDebugView(nullptr), 0u);
  EXPECT_EQ(rcParseDebugView(""), 0u);
  EXPECT_EQ(rcParseDebugView("7"), 7u);
  EXPECT_EQ(rcParseDebugView("9"), 9u);
  EXPECT_EQ(rcParseDebugView("10"), 10u);
  EXPECT_EQ(rcParseDebugView("11"), 11u);
  EXPECT_EQ(rcParseDebugView("12"), 12u);
  EXPECT_EQ(rcParseDebugView("13"), 13u);
  EXPECT_EQ(rcParseDebugView("14"), 14u);
  EXPECT_EQ(rcParseDebugView("15"), 0u);
  EXPECT_EQ(rcParseDebugView("100"), 0u);
  EXPECT_EQ(rcParseDebugView("x"), 0u);
  EXPECT_EQ(rcParseDebugView("8a"), 0u);
}

UTEST(StandardRadianceCascades, ThreeTapKernelIsNormalized) {
  float sum = 0.0f;
  for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
      sum += rcAtrousTap3(x) * rcAtrousTap3(y);
  EXPECT_NEAR(sum, 1.0f, 1e-6f);
  EXPECT_EQ(rcAtrousTap3(2), 0.0f);
}

UTEST(StandardRadianceCascades, ProbeHistoryConvergesToCascadeCap) {
  EXPECT_NEAR(rcMergeCap(0), kRcMergeCap, 1e-5f);
  EXPECT_NEAR(rcMergeCap(1), kRcMergeCapMax, 1e-5f); // side 8: 4x cells
  EXPECT_NEAR(rcMergeCap(4), kRcMergeCapMax, 1e-5f);
  // Steady rays: quality saturates at the cap, never above.
  float q = 0.0f;
  for (int f = 0; f < 400; ++f)
    q = rcMergeHistory(q, rcMergeCap(0)) + 2.0f;
  EXPECT_LE(q, rcMergeCap(0) + 2.0f + 1e-4f);
  EXPECT_GE(q, rcMergeCap(0));
  // A sparse cell (one ray every 4th frame) keeps ~1/(1-decay)/4 samples,
  // far more than the old 0.9 decay's ~2.5.
  q = 0.0f;
  for (int f = 0; f < 2000; ++f)
    q = rcMergeHistory(q, rcMergeCap(0)) + ((f & 3) == 0 ? 1.0f : 0.0f);
  EXPECT_GT(q, 6.0f);
}

UTEST(StandardRadianceCascades, ProbeHistoryResetsOnLightChangeOnly) {
  EXPECT_TRUE(rcMergeChanged(1.0f, 7.0f, 4.0f, 30.0f));  // light on
  EXPECT_FALSE(rcMergeChanged(1.0f, 5.0f, 4.0f, 30.0f)); // noise near a bright light
  EXPECT_TRUE(rcMergeChanged(1.0f, 0.1f, 4.0f, 30.0f));  // light off
  EXPECT_FALSE(rcMergeChanged(1.0f, 2.0f, 4.0f, 30.0f)); // noise
  EXPECT_FALSE(rcMergeChanged(1.0f, 9.0f, 1.0f, 30.0f)); // one ray
  EXPECT_FALSE(rcMergeChanged(1.0f, 9.0f, 4.0f, 2.0f));  // thin history
  EXPECT_FALSE(rcMergeChanged(0.0f, 0.03f, 4.0f, 30.0f)); // dim floor
}

// Low once traced 4 rays from every 8th pixel over 4 cascades: patchy, dark
// and slow to follow a light.
UTEST(StandardRadianceCascades, EveryQualityLevelCanFollowALight) {
  for (int level : {0, 1, 2}) {
    const RadianceCascadeQuality q = RadianceCascadeQualityFor(level);
    // Even a settled probe gets the rays the change test asks for.
    const uint settled = rcAdaptiveBudget(q.rays, kRcProbeSettled);
    EXPECT_TRUE(rcMergeChanged(1.0f, 9.0f, float(settled), 30.0f));
    EXPECT_LE(q.rays, kRcMaxRays);
    EXPECT_GE(q.cascadeCount, 5u);
    EXPECT_LE(q.cascadeCount, kRcMaxCascades);
  }
}

UTEST(StandardRadianceCascades, QualityLevelsNeverGetCheaperUpwards) {
  for (int level : {1, 2}) {
    const RadianceCascadeQuality a = RadianceCascadeQualityFor(level - 1);
    const RadianceCascadeQuality b = RadianceCascadeQualityFor(level);
    EXPECT_LT(b.pixelStride, a.pixelStride);
    EXPECT_GE(b.rays, a.rays);
    EXPECT_GE(b.cascadeCount, a.cascadeCount);
    EXPECT_GE(b.baseSlots, a.baseSlots);
  }
}

UTEST(StandardRadianceCascades, MergedRecordKeepsQualityAndKnownShare) {
  for (float q : {0.05f, 0.5f, 1.0f, 8.0f, 37.0f, kRcMergeCapMax})
    for (float known : {0.0f, 0.25f, 0.5f, 1.0f}) {
      const uint bits = rcMergedEncode(q, known);
      EXPECT_LE(bits, 0xffffu);
      EXPECT_NEAR(rcMergedQuality(bits), q, 0.004f + 0.012f * q);
      EXPECT_NEAR(rcMergedKnown(bits), known, 0.5f / 31.0f + 1e-5f);
      EXPECT_NEAR(rcMergedWeight(bits), std::min(q, 1.0f) * known, 0.03f);
    }
  EXPECT_EQ(rcMergedWeight(rcMergedEncode(0.0f, 1.0f)), 0.0f);
  EXPECT_EQ(rcMergedEncode(1000.0f, 2.0f), rcMergedEncode(kRcMergeCapMax, 1.0f));
}

UTEST(StandardRadianceCascades, UnfedCellForgetsDespiteRounding) {
  // rcMergeProbes empties a cell under 0.05: decay must get there from any
  // quality, not stick where a step rounds back to the same code.
  float q = kRcMergeCapMax;
  int frames = 0;
  while (q >= 0.05f && frames < 1000) {
    q = rcMergedQuality(rcMergedEncode(rcMergeHistory(q, kRcMergeCapMax), 1.0f));
    ++frames;
  }
  EXPECT_LT(frames, 400);
}

UTEST(StandardRadianceCascades, UnknownFarLightIsNotDarkness) {
  // Nothing beyond: a clear cell knows nothing, a blocked one everything.
  EXPECT_NEAR(rcMergedShare(1.0f, 0.0f), 0.0f, 1e-6f);
  EXPECT_NEAR(rcMergedShare(0.0f, 0.0f), 1.0f, 1e-6f);
  EXPECT_NEAR(rcMergedShare(0.25f, 0.0f), 0.75f, 1e-6f);
  // Farther probes filled: the record is what it always was.
  EXPECT_NEAR(rcMergedShare(0.7f, 1.0f), 1.0f, 1e-6f);
}

UTEST(StandardRadianceCascades, OnlyUnusedProbesAreReplaced) {
  for (uint stride : {2u, 4u, 8u}) {
    // Never one registered this frame or the last; long unused ones first.
    EXPECT_GT(rcEvictAge(kRcEvictPasses - 1u, stride), 1u);
    EXPECT_GE(rcEvictAge(0u, stride), rcEvictAge(1u, stride));
    EXPECT_LT(rcEvictAge(0u, stride), rcLifetime(stride));
  }
}

UTEST(StandardRadianceCascades, BounceStrongestPlusPickIsUnbiased) {
  // rcShadeHit: the strongest light is traced exactly, the rest through one
  // weighted pick divided by its probability. Expected occluded energy must
  // equal the true occluded sum.
  const float w[5] = {0.9f, 0.3f, 0.05f, 0.4f, 0.15f};
  const bool blocked[5] = {true, false, true, true, false};
  float truth = 0.0f;
  for (int i = 0; i < 5; ++i)
    truth += blocked[i] ? w[i] : 0.0f;
  const int samples = 20000;
  double mean = 0.0;
  for (int k = 0; k < samples; ++k) {
    RcPick pick = rcPickStart((k + 0.5f) / samples);
    int strongest = -1, chosen = -1;
    float chosenW = 0.0f;
    auto toPick = [&](int i) {
      pick = rcPickAdd(pick, w[i]);
      if (pick.taken) { chosen = i; chosenW = w[i]; }
    };
    for (int i = 0; i < 5; ++i) {
      if (strongest < 0 || w[i] > w[strongest]) {
        if (strongest >= 0) toPick(strongest);
        strongest = i;
      } else
        toPick(i);
    }
    float occluded = blocked[strongest] ? w[strongest] : 0.0f;
    if (chosen >= 0 && blocked[chosen])
      occluded += w[chosen] * (pick.total / chosenW);
    mean += occluded;
  }
  EXPECT_NEAR(float(mean / samples), truth, 0.01f);
}

UTEST(StandardRadianceCascades, ProbeLifetimeOutlivesJitterCycle) {
  // A probe reached by one sub-pixel of its stride cell is revisited about
  // every stride^2 frames; it must not expire in between.
  for (uint stride = 2u; stride <= 7u; ++stride)
    EXPECT_GE(rcLifetime(stride), 2u * stride * stride);
  EXPECT_LE(rcLifetime(16u), 240u);
  // Full weight until the last quarter, then fading to 0 at expiry.
  const float life = float(rcLifetime(4u));
  EXPECT_NEAR(rcAgeWeight(0.0f, life), 1.0f, 1e-6f);
  EXPECT_NEAR(rcAgeWeight(0.75f * life, life), 1.0f, 1e-5f);
  EXPECT_LT(rcAgeWeight(0.9f * life, life), 1.0f);
  EXPECT_NEAR(rcAgeWeight(life, life), 0.0f, 1e-6f);
}

UTEST(StandardRadianceCascades, ViewsKeepTheirCacheBetweenRenders) {
  EXPECT_FALSE(rcReuseGap(~0ull, 0u)); // never recorded
  EXPECT_FALSE(rcReuseGap(~0ull, 50u));
  EXPECT_TRUE(rcReuseGap(0u, 1u));
  EXPECT_TRUE(rcReuseGap(1000u, 1024u)); // 10 pictures a second at 240 fps
  EXPECT_TRUE(rcReuseGap(1000u, 1000u + kRcMaxReuseGap));
  EXPECT_FALSE(rcReuseGap(1000u, 1001u + kRcMaxReuseGap));
}

UTEST(StandardRadianceCascades, ProbeHistoryResetIgnoresSparseNoise) {
  EXPECT_FALSE(rcMergeChanged(1.0f, 9.0f, 2.0f, 30.0f)); // two rays disagree
  EXPECT_FALSE(rcMergeChanged(1.0f, 9.0f, 4.0f, 6.0f));  // unsettled history
  EXPECT_FALSE(rcMergeChanged(0.0f, 0.15f, 4.0f, 30.0f)); // under the floor
  EXPECT_TRUE(rcMergeChanged(0.0f, 1.0f, 4.0f, 30.0f));   // light switched on
  // A trip keeps half the history (never less than this frame's rays).
  EXPECT_NEAR(rcMergeChangedHistory(30.0f, 4.0f), 15.0f, 1e-6f);
  EXPECT_NEAR(rcMergeChangedHistory(6.0f, 4.0f), 4.0f, 1e-6f);
}

UTEST(StandardRadianceCascades, SettledProbesTraceHalfWithHysteresis) {
  const float cap = rcMergeCap(0u);
  // Unseen and settling probes keep the whole budget.
  EXPECT_EQ(rcAdaptiveBudget(16u, 0u), 16u);
  EXPECT_EQ(rcAdaptiveBudget(16u, kRcProbeSettling), 16u);
  EXPECT_EQ(rcAdaptiveBudget(16u, kRcProbeSettled), 8u);
  EXPECT_EQ(rcAdaptiveBudget(16u, kRcProbeSettled | kRcProbeChanged), 8u);
  EXPECT_EQ(rcAdaptiveBudget(3u, kRcProbeSettled), 2u);
  EXPECT_EQ(rcAdaptiveBudget(1u, kRcProbeSettled), 1u);

  EXPECT_EQ(rcProbeClass(0u, 0.0f, cap, true), kRcProbeSettling);
  EXPECT_EQ(rcProbeClass(kRcProbeSettling, 0.8f * cap, cap, false), kRcProbeSettled);
  // Between the thresholds a probe keeps its class.
  EXPECT_EQ(rcProbeClass(kRcProbeSettling, 0.5f * cap, cap, false), kRcProbeSettling);
  EXPECT_EQ(rcProbeClass(kRcProbeSettled, 0.5f * cap, cap, false), kRcProbeSettled);
  EXPECT_EQ(rcProbeClass(0u, 0.5f * cap, cap, false), kRcProbeSettling);
  EXPECT_EQ(rcProbeClass(kRcProbeSettled, 0.2f * cap, cap, false), kRcProbeSettling);
  // A new slot or a light change returns it to the full budget at once.
  EXPECT_EQ(rcProbeClass(kRcProbeSettled, cap, cap, true), kRcProbeSettling);
  // The class never reads as "no irradiance" (0) and never keeps the flag.
  for (uint previous : {0u, 1u, 2u, 5u, 6u})
    for (float q : {0.0f, 0.5f * cap, cap}) {
      const uint k = rcProbeClass(previous, q, cap, false);
      EXPECT_TRUE(k == kRcProbeSettling || k == kRcProbeSettled);
    }
}

UTEST(StandardRadianceCascades, LightVisibilityLayoutFitsItsWords) {
  // 16 bins and the suns as accumulators, then two bins per history word.
  EXPECT_EQ(kRcVisBins, kRcVisSide * kRcVisSide);
  EXPECT_EQ(kRcVisHistoryAt, kRcVisBins + kRcVisSuns);
  EXPECT_EQ(kRcVisSunHistoryAt, kRcVisHistoryAt + kRcVisBins / 2u);
  EXPECT_TRUE(kRcVisSunHistoryAt < kRcVisWords);
  EXPECT_TRUE(kRcVisSuns <= 2u); // one history word, top bytes of two lobe words
}

UTEST(StandardRadianceCascades, LightVisibilityPackRoundTrips) {
  for (float v : {0.0f, 0.25f, 0.5f, 1.0f})
    for (float rays : {0.0f, 0.25f, 1.0f, 12.0f}) {
      const uint packed = rcVisPack(v, rays);
      EXPECT_TRUE(packed < 65536u);
      EXPECT_NEAR(rcVisValue(packed), v, 1.0f / 255.0f);
      EXPECT_NEAR(rcVisRays(packed), rays, 1e-6f);
    }
  // Out of range inputs clamp instead of spilling into the other field.
  EXPECT_NEAR(rcVisValue(rcVisPack(2.0f, 100.0f)), 1.0f, 1e-6f);
  EXPECT_NEAR(rcVisRays(rcVisPack(-1.0f, 100.0f)), 15.9375f, 1e-6f);
  // A sliver of light still counts, and trust grows with it.
  EXPECT_TRUE(rcVisRays(rcVisPack(0.0f, 0.01f)) > 0.0f);
  EXPECT_EQ(rcVisTrust(rcVisPack(0.0f, 0.0f)), 0.0f);
  EXPECT_TRUE(rcVisTrust(rcVisPack(0.0f, 0.0625f)) > 0.0f);
  EXPECT_EQ(rcVisTrust(rcVisPack(0.0f, 1.0f)), 1.0f);
  // Slivers add up over the frames instead of rounding away.
  uint weak = 0u;
  for (uint i = 0; i < 40u; ++i)
    weak = rcVisBlend(weak, 4u << 16u, false);
  EXPECT_EQ(rcVisTrust(weak), 1.0f);
  EXPECT_NEAR(rcVisValue(weak), 0.0f, 1e-6f);
  EXPECT_EQ(rcVisValue(rcVisPack(-1.0f, 0.0f)), 0.0f);
}

UTEST(StandardRadianceCascades, LightVisibilityBlendConvergesAndResets) {
  const uint lit = 255u << 16u;         // one ray's worth of light, all blocked
  const uint open = (255u << 16u) | 255u; // one ray's worth, all visible
  // Nothing deposited: history is kept as it is.
  const uint start = rcVisPack(0.75f, 4.0f);
  EXPECT_EQ(rcVisBlend(start, 0u, false), start);
  // First data sets the value outright.
  EXPECT_NEAR(rcVisValue(rcVisBlend(0u, open, false)), 1.0f, 5e-3f);
  EXPECT_NEAR(rcVisValue(rcVisBlend(0u, lit, false)), 0.0f, 1e-3f);
  // A shadow arriving on an open bin wins over the frames, and the memory
  // never exceeds kRcVisHistory rays.
  uint h = rcVisPack(1.0f, kRcVisHistory);
  float previous = 1.0f;
  for (uint i = 0; i < 80u; ++i) {
    h = rcVisBlend(h, lit, false);
    EXPECT_TRUE(rcVisValue(h) <= previous);
    previous = rcVisValue(h);
    EXPECT_TRUE(rcVisRays(h) <= kRcVisHistory);
  }
  EXPECT_TRUE(previous < 0.05f);
  // A slot claimed this frame forgets the place it served before.
  EXPECT_NEAR(rcVisValue(rcVisBlend(rcVisPack(0.0f, kRcVisHistory), open, true)), 1.0f, 1e-3f);
  EXPECT_EQ(rcVisRays(rcVisBlend(rcVisPack(0.0f, kRcVisHistory), 0u, true)), 0.0f);
}

UTEST(StandardRadianceCascades, LightLobeWordsKeepBinsAndSunApart) {
  uint word = 0u;
  const float bins[4] = {0.0f, 1.0f, 0.5f, 0.25f};
  for (uint k = 0; k < 4u; ++k)
    word |= rcLobeEncode(bins[k], 63u) << (6u * k);
  word |= rcLobeEncode(0.3f, 255u) << 24u;
  for (uint k = 0; k < 4u; ++k)
    EXPECT_NEAR(rcLobeBin(word, k), bins[k], 0.5f / 63.0f + 1e-6f);
  EXPECT_NEAR(rcLobeSun(word), 0.3f, 0.5f / 255.0f + 1e-6f);
  // "No surface" texels read as unshadowed.
  EXPECT_EQ(rcLobeBin(0xffffffffu, 2u), 1.0f);
  EXPECT_EQ(rcLobeSun(0xffffffffu), 1.0f);
}

UTEST(StandardRadianceCascades, ProbeNormalMeanAndAgreement) {
  EXPECT_EQ(kRcVisNormalAt, kRcVisSunHistoryAt + 1u);
  EXPECT_EQ(kRcVisNormalAt + 3u, kRcVisWords);
  // The fullest sum stays inside its 10-bit field.
  EXPECT_TRUE(kRcVisNormalRays * 15u < 1024u);
  const float3 up(0.0f, 1.0f, 0.0f), side(1.0f, 0.0f, 0.0f);
  uint sum = 0u;
  for (uint i = 0; i < kRcVisNormalRays; ++i)
    sum += rcVisNormalStep(up);
  const float3 mean = rcVisNormalMean(sum, kRcVisNormalRays);
  EXPECT_NEAR(mean.x, 0.0f, 1e-5f);
  EXPECT_NEAR(mean.y, 1.0f, 1e-5f);
  EXPECT_NEAR(mean.z, 0.0f, 1e-5f);
  // Two surfaces at right angles: a shorter mean, between them.
  const float3 mixed = rcVisNormalMean(rcVisNormalStep(up) + rcVisNormalStep(side), 2u);
  EXPECT_NEAR(mixed.x, 0.5f, 1e-5f);
  EXPECT_NEAR(mixed.y, 0.5f, 1e-5f);
  const uint packed = rcVisNormalPack(up);
  EXPECT_TRUE(packed != 0u);
  EXPECT_NEAR(rcVisNormalUnpack(packed).y, 1.0f, 2e-3f);
  EXPECT_TRUE(rcVisNormalPack(float3(-1.0f, -1.0f, -1.0f)) != 0u);
  // Same surface counts fully, another surface almost not, never zero.
  EXPECT_NEAR(rcVisAgreement(packed, up), 1.0f, 1e-2f);
  EXPECT_TRUE(rcVisAgreement(packed, side) < 0.05f);
  EXPECT_TRUE(rcVisAgreement(packed, float3(0.0f, -1.0f, 0.0f)) > 0.0f);
  EXPECT_TRUE(rcVisAgreement(rcVisNormalPack(mixed), up) < rcVisAgreement(packed, up));
  EXPECT_EQ(rcVisAgreement(0u, up), 0.25f);
}

UTEST(StandardRadianceCascades, DirectShareIsContinuousAcrossRanks) {
  EXPECT_EQ(rcDirectShare(1.0f, 0.0f), 1.0f); // nothing competes
  EXPECT_EQ(rcDirectShare(2.0f, 2.0f), 0.0f); // about to swap: nothing is its own
  EXPECT_EQ(rcDirectShare(10.0f, 1.0f), 1.0f);
  // Lights a and b cross for the last slot. The shadowed sum (own part + rest
  // pool) stays the true one, and a's visibility does not jump at the crossing.
  const float va = 0.1f, vb = 0.9f, b = 1.0f;
  float previous = -1.0f;
  for (int i = 0; i <= 8000; ++i) {
    const float a = 0.5f + 0.00025f * float(i); // fine enough that only a jump exceeds the bound
    const bool slotA = a > b;
    const float top = slotA ? a : b, next = slotA ? b : a;
    const float own = slotA ? va : vb, other = slotA ? vb : va;
    const float share = rcDirectShare(top, next);
    const float pool = (1.0f - share) * top + next;
    const float rest = ((1.0f - share) * top * own + next * other) / pool;
    const float seenTop = share * own + (1.0f - share) * rest;
    EXPECT_NEAR(top * seenTop + next * rest, a * va + b * vb, 1e-4f);
    const float seenA = slotA ? seenTop : rest;
    if (previous >= 0.0f)
      EXPECT_NEAR(seenA, previous, 0.005f);
    previous = seenA;
  }
}

UTEST(StandardRadianceCascades, DirectVisibilityWordRoundTrips) {
  const uint word = rcDirectPack(5u, 8000u, 0b01010u);
  EXPECT_EQ(rcDirectId(word, 0u), 5u);
  EXPECT_EQ(rcDirectId(word, 1u), 8000u);
  EXPECT_EQ(rcDirectBit(word, 0u), 0.0f);
  EXPECT_EQ(rcDirectBit(word, 1u), 1.0f);
  EXPECT_EQ(rcDirectBit(word, 2u), 0.0f);
  EXPECT_EQ(rcDirectBit(word, 3u), 1.0f);
  EXPECT_EQ(rcDirectBit(word, kRcDirectRestBit), 0.0f);
  EXPECT_EQ(rcDirectBit(rcDirectPack(5u, 8000u, 0b10000u), kRcDirectRestBit), 1.0f);
  EXPECT_EQ(rcDirectBit(rcDirectPack(5u, 8000u, 0b10000u), 3u), 0.0f);
  // A light keeps its data whichever slot holds it.
  EXPECT_EQ(rcDirectSlot(word, 5u), 0u);
  EXPECT_EQ(rcDirectSlot(word, 8000u), 1u);
  EXPECT_EQ(rcDirectSlot(rcDirectPack(8000u, 5u, 0u), 5u), 1u);
  EXPECT_EQ(rcDirectSlot(word, 6u), kRcDirectLights);
  // Indices past the field are "no light" and never match, an empty slot included.
  const uint none = rcDirectPack(kRcDirectNone, 70000u, kRcDirectBitMask);
  EXPECT_EQ(rcDirectId(none, 0u), kRcDirectNone);
  EXPECT_EQ(rcDirectId(none, 1u), kRcDirectNone);
  EXPECT_EQ(rcDirectSlot(none, kRcDirectNone), kRcDirectLights);
  EXPECT_EQ(rcDirectSlot(none, 70000u), kRcDirectLights);
  EXPECT_EQ(rcDirectSlot(none, kRcDirectSunId), kRcDirectLights);
  // Ids do not spill into the ray bits, nor the ray bits out of the word.
  EXPECT_EQ(rcDirectBit(rcDirectPack(kRcDirectNone, kRcDirectNone, 0u), 0u), 0.0f);
  EXPECT_TRUE(2u * kRcDirectIdBits + kRcDirectRestBit < 32u);
  EXPECT_EQ(kRcDirectNone, (1u << kRcDirectIdBits) - 1u);
  // The facing-away flag is free in every packed word, and changes no field.
  const uint full = rcDirectPack(kRcDirectNone, kRcDirectNone, kRcDirectBitMask);
  EXPECT_EQ(full & kRcDirectSunAway, 0u);
  const uint away = word | kRcDirectSunAway;
  EXPECT_EQ(rcDirectId(away, 0u), 5u);
  EXPECT_EQ(rcDirectId(away, 1u), 8000u);
  for (uint k = 0; k <= kRcDirectRestBit; ++k)
    EXPECT_EQ(rcDirectBit(away, k), rcDirectBit(word, k));
  EXPECT_TRUE((rcDirectClear(away, kRcDirectBitMask) & kRcDirectSunAway) != 0u);
}

// The light the rest ray goes to (RcLightRank.h rcDirectRank): drawn from a
// stream of weights with one random number, each with probability
// weight / sum.
UTEST(StandardRadianceCascades, DirectRestReservoirPicksByWeight) {
  const float weights[] = {0.5f, 0.0f, 3.0f, 1.0f, 0.25f, 2.25f};
  const uint count = sizeof(weights) / sizeof(weights[0]);
  float total = 0.0f;
  for (float w : weights)
    total += w;
  uint picks[count] = {};
  const uint samples = 200000u;
  for (uint n = 0; n < samples; ++n) {
    float u = (float(n) + 0.5f) / float(samples);
    float sum = 0.0f;
    uint held = count;
    for (uint i = 0; i < count; ++i) {
      sum += weights[i];
      if (rcReservoirTake(sum, u, weights[i]))
        held = i;
      u = rcReservoirNext(sum, u, weights[i]);
      EXPECT_TRUE(u >= 0.0f && u < 1.0f);
    }
    ASSERT_TRUE(held < count);
    ++picks[held];
  }
  for (uint i = 0; i < count; ++i)
    EXPECT_NEAR(float(picks[i]) / float(samples), weights[i] / total, 2e-3f);
  // A light with no weight is never held; one light alone always is.
  EXPECT_EQ(picks[1], 0u);
  EXPECT_TRUE(rcReservoirTake(2.0f, 0.999f, 2.0f));
  EXPECT_FALSE(rcReservoirTake(0.0f, 0.0f, 0.0f));
}

// Light lists per world cell: two levels of 16^3 cells around the camera.
UTEST(StandardRadianceCascades, LightCellLevelsAddressDisjointLists) {
  // Level 0 ends where level 1 starts, and the last level-1 cell ends the buffer.
  EXPECT_EQ(rcLightCellOffset(0u, 0u, 0u, 0u), 0u);
  EXPECT_EQ(rcLightCellOffset(15u, 15u, 15u, 0u) + kRcLightCapacity + 1u, rcLightLevelStart(1u));
  EXPECT_EQ(rcLightCellOffset(0u, 0u, 0u, 1u), rcLightLevelStart(1u));
  EXPECT_EQ(rcLightCellOffset(15u, 15u, 15u, 1u) + kRcLightCapacity1 + 1u, rcLightWords());
  EXPECT_EQ(rcLightCellOffset(1u, 0u, 0u, 1u) - rcLightCellOffset(0u, 0u, 0u, 1u), kRcLightCapacity1 + 1u);
  EXPECT_EQ(rcLightCellOffset(0u, 1u, 0u, 0u) - rcLightCellOffset(0u, 0u, 0u, 0u), 16u * (kRcLightCapacity + 1u));

  // The camera's own cell is 8 on every level, also at negative coordinates.
  for (float camera : {-37.3f, -0.5f, 0.0f, 0.5f, 123.4f})
    for (uint level = 0; level < kRcLightLevels; ++level)
      EXPECT_EQ(rcLightCellAxis(camera, camera, level), 8);
  // Level 0 holds +-16 m around the camera's cell, level 1 +-64 m.
  const float camera = 1.0f; // cell [0, 2) on level 0, [0, 8) on level 1
  EXPECT_EQ(rcLightCellAxis(-16.0f, camera, 0u), 0);
  EXPECT_EQ(rcLightCellAxis(15.9f, camera, 0u), 15);
  EXPECT_EQ(rcLightCellAxis(16.0f, camera, 0u), 16);   // outside level 0
  EXPECT_EQ(rcLightCellAxis(-16.1f, camera, 0u), -1);  // outside level 0
  EXPECT_EQ(rcLightCellAxis(16.0f, camera, 1u), 10);   // inside level 1
  EXPECT_EQ(rcLightCellAxis(-64.0f, camera, 1u), 0);
  EXPECT_EQ(rcLightCellAxis(63.9f, camera, 1u), 15);
  EXPECT_EQ(rcLightCellAxis(64.0f, camera, 1u), 16);   // outside both
}

// A cell over its capacity makes every surface in it loop over all the world's
// lights. The densest cells known (Omicron's containment hub) must fit.
UTEST(StandardRadianceCascades, LightCellsHoldTheDensestRoom) {
  EXPECT_GE(rcLightLevelCapacity(0u), 59u);
  EXPECT_GE(rcLightLevelCapacity(1u), 142u);
}

// Settled answers: which pixels still trace, and what counts as settled.
UTEST(StandardRadianceCascades, DirectSettledAnswersAreRetracedEveryPeriod) {
  for (uint tick = 0; tick < 8; ++tick)
    for (uint y = 0; y < 6; y += 2)
      for (uint x = 0; x < 6; x += 2) {
        // One pixel of every 2x2 block a frame.
        uint traced = 0;
        for (uint i = 0; i < 4; ++i)
          traced += rcDirectSettleTraced(x + (i & 1u), y + (i >> 1u), tick) ? 1u : 0u;
        EXPECT_EQ(traced, 1u);
        // Every pixel once per period.
        uint times = 0;
        for (uint t = 0; t < kRcDirectSettlePeriod; ++t)
          times += rcDirectSettleTraced(x, y, tick + t) ? 1u : 0u;
        EXPECT_EQ(times, 1u);
      }
  EXPECT_EQ(rcDirectSettledValue(0.0f), 0);
  EXPECT_EQ(rcDirectSettledValue(1.0f), 1);
  EXPECT_EQ(rcDirectSettledValue(0.5f), -1);
  // One contrary ray in a full history (1 / kRcDirectHistoryMax) unsettles it.
  EXPECT_EQ(rcDirectSettledValue(1.0f / kRcDirectHistoryMax), -1);
  EXPECT_EQ(rcDirectSettledValue(1.0f - 1.0f / kRcDirectHistoryMax), -1);
}

// The list of a frame's per-pixel light rays (RcDirect.cs.slang rcDirectRays).
UTEST(StandardRadianceCascades, DirectRayItemsRoundTrip) {
  EXPECT_EQ(kRcDirectRowItems, kRcDirectRayGroup * kRcDirectRowGroups);
  EXPECT_EQ(rcDirectItemRows(0u), 0u);
  EXPECT_EQ(rcDirectItemRows(1u), 1u);
  EXPECT_EQ(rcDirectItemRows(kRcDirectRowItems), 1u);
  EXPECT_EQ(rcDirectItemRows(kRcDirectRowItems + 1u), 2u);
  // 8K: the rows stay under the 65535 groups a dispatch dimension allows.
  EXPECT_TRUE(rcDirectItemRows(7680u * 4320u) < 65535u);

  const uint pixel = rcDirectItemPixel(3839u, 2159u);
  EXPECT_EQ(pixel & 0xffffu, 3839u);
  EXPECT_EQ(pixel >> 16u, 2159u);
  // Every ray bit, with a local light and a directional light as the rest ray's.
  for (uint mask = 0; mask <= kRcDirectBitMask; ++mask)
    for (uint rest : {0u, 4095u, kRcDirectNone, kRcDirectSunId + 3u}) {
      const uint rays = rcDirectItemRays(mask, rest);
      EXPECT_EQ(rcDirectItemMask(rays), mask);
      EXPECT_EQ(rcDirectItemRest(rays), rest);
    }
  // Clearing an answer leaves the ids and the other answers.
  const uint word = rcDirectPack(17u, 4000u, kRcDirectBitMask);
  const uint cleared = rcDirectClear(word, (1u << 1u) | (1u << kRcDirectRestBit));
  EXPECT_EQ(rcDirectId(cleared, 0u), 17u);
  EXPECT_EQ(rcDirectId(cleared, 1u), 4000u);
  EXPECT_EQ(rcDirectBit(cleared, 0u), 1.0f);
  EXPECT_EQ(rcDirectBit(cleared, 1u), 0.0f);
  EXPECT_EQ(rcDirectBit(cleared, 2u), 1.0f);
  EXPECT_EQ(rcDirectBit(cleared, 3u), 1.0f);
  EXPECT_EQ(rcDirectBit(cleared, kRcDirectRestBit), 0.0f);
}
