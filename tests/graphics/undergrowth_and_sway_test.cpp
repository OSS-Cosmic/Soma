// Plant placement (scene/UndergrowthScatter.h) and vertex sway (slang/Sway.h).
#include <cmath>
#include <cstdio>
#include <vector>

struct float3 { float x, y, z; float3(float a, float b, float c) : x(a), y(b), z(c) {} };
struct float4 { float x, y, z, w; float4(float a, float b, float c, float d) : x(a), y(b), z(c), w(d) {} };
using std::sin;
using std::sqrt;
#define SLANG_PUBLIC
#include "Sway.h"
#include "scene/UndergrowthScatter.h"

static int gFailures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); ++gFailures; } } while (0)
static bool near(float a, float b, float eps = 1e-5f) { return std::fabs(a - b) <= eps; }

using namespace hpl;

static std::vector<cUndergrowthScatterPlant> Scatter(const std::vector<const cUndergrowthAreaShape *> &areas,
                                                     int cx = 0, int cz = 0) {
  cUndergrowthPlantRules rules;
  rules.mfMaxDensity = 2;
  rules.mlSubDivisions = 4;
  rules.mvMinSizeMul[0] = 0.5f; rules.mvMaxSizeMul[0] = 2.0f;
  std::vector<cUndergrowthScatterPlant> out;
  ScatterUndergrowthCell(cx, cz, cx * 8.0f, cz * 8.0f, 8.0f, rules, areas, out);
  return out;
}

int main() {
  // Circle influence: full inside, ramps over the border, nothing outside.
  cUndergrowthAreaShape circle;
  circle.mfCenterX = circle.mfCenterZ = 4; circle.mfRadius = 3; circle.mfFadeBorder = 2;
  circle.UpdateBounds();
  CHECK(near(circle.Influence(4, 4), 1));
  CHECK(near(circle.Influence(6, 4), 0.5f));
  CHECK(circle.Influence(7.5f, 4) == 0);

  // A polygon counts the same whichever way it is wound.
  cUndergrowthAreaShape cw, ccw;
  cw.mvPoints = {0, 0, 0, 8, 8, 8, 8, 0};
  ccw.mvPoints = {0, 0, 8, 0, 8, 8, 0, 8};
  cw.UpdateBounds(); ccw.UpdateBounds();
  for (float x : {-1.0f, 0.5f, 4.0f, 7.75f, 9.0f}) CHECK(near(cw.Influence(x, 4), ccw.Influence(x, 4)));
  CHECK(near(cw.Influence(0.5f, 4), 0.5f));
  CHECK(cw.Influence(-1, 4) == 0);

  // A covering area fills the 16x16 grid but for its faded edge, the same way every time.
  const auto full = Scatter({&cw});
  // The inner 13x13 are past the one metre border and always grow.
  CHECK(full.size() >= 169 && full.size() < 256);
  const auto again = Scatter({&cw});
  CHECK(again.size() == full.size() && near(again.back().mfX, full.back().mfX, 0));
  for (const auto &p : full) {
    CHECK(p.mfX >= -0.25f && p.mfX <= 8.25f && p.mfZ >= -0.25f && p.mfZ <= 8.25f);
    CHECK(p.mvSize[0] >= 0.5f && p.mvSize[0] <= 2.0f);
    CHECK(p.mlSubDivision >= 0 && p.mlSubDivision < 4);
  }
  // Fewer in the circle, none of them outside it (jitter: a quarter metre per axis).
  const auto round = Scatter({&circle});
  CHECK(!round.empty() && round.size() < full.size());
  for (const auto &p : round) CHECK(std::hypot(p.mfX - 4, p.mfZ - 4) < 3.0f + 0.36f);
  // Subtracting the same area leaves nothing; another cell has nothing either.
  cUndergrowthAreaShape hole = cw;
  hole.mbSubtract = true;
  CHECK(Scatter({&cw, &hole}).empty());
  CHECK(Scatter({&cw}, 3, 3).empty());

  // Sway: no amplitude, no motion; never past the amplitude times the octaves.
  const float3 octaves(0.125f, 0.25f, 1.0f);
  bool moved = false;
  for (int i = 0; i < 400; ++i) {
    const float t = i * 0.37f;
    const float3 pos(i * 0.13f, i * 0.07f, -i * 0.21f);
    const float3 still = swayAllDirections(t, pos, float4(1, 0, 1, 1), octaves);
    CHECK(still.x == 0 && still.y == 0 && still.z == 0);
    const float3 all = swayAllDirections(t, pos, float4(0.5f, 0.2f, 1, 1), octaves);
    CHECK(std::fabs(all.x) <= 0.2f * 1.375f + 1e-5f && std::fabs(all.z) <= 0.2f * 1.375f + 1e-5f && all.y == 0);
    moved = moved || std::fabs(all.x) > 0.05f;
    const float3 one = swaySingleDirection(t, pos, float4(0.5f, 0.2f, 1, 1), octaves, float3(1, 0, 0), float3(0, 0, 1));
    CHECK(one.y == 0 && one.z == 0);
  }
  CHECK(moved);
  // Speed 0 stands still over time.
  CHECK(near(swayAllDirections(0, float3(1, 2, 3), float4(1, 1, 0, 1), octaves).x,
             swayAllDirections(99, float3(1, 2, 3), float4(1, 1, 0, 1), octaves).x));
  return gFailures ? 1 : 0;
}
