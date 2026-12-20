// Headless coverage for cLightProbeSlotTable, the bookkeeping behind
// cLightProbeQuery: which caller owns which GPU light probe.
//
// The readback is a few frames late, so the cases that matter are the ones
// where the table changed while an answer was in flight: the answer must reach
// the sensor it was packed for, and nobody else.

#include "graphics/LightProbeSlotTable.h"
#include "utest.h"

namespace {

using hpl::cLightProbeSlotTable;
typedef cLightProbeSlotTable Table;

const float kOrigin[3] = {0.0f, 0.0f, 0.0f};

struct Frame {
  Table::cRequest requests[Table::kCapacity];
  Table::cPacked packed[Table::kCapacity];
  int count = 0;
};

} // namespace

UTEST(LightProbeSlotTable, SameKeyKeepsItsSlotAndTakesTheNewPosition) {
  Table table;
  const float moved[3] = {1.0f, 2.0f, 3.0f};
  const int slot = table.Touch(7, kOrigin, Table::kNoExclude, 0);
  ASSERT_GE(slot, 0);
  EXPECT_EQ(slot, table.Touch(7, moved, 5u, 10));

  Frame frame;
  frame.count = table.Pack(10, frame.requests, frame.packed);
  ASSERT_EQ(1, frame.count);
  EXPECT_EQ(2.0f, frame.requests[0].mvPos[1]);
  EXPECT_EQ(5u, frame.requests[0].mlExcludeId);
}

UTEST(LightProbeSlotTable, NoResultUntilAnAnswerLands) {
  Table table;
  const int slot = table.Touch(7, kOrigin, Table::kNoExclude, 0);
  float out[3];
  EXPECT_FALSE(table.GetResult(slot, out));
  EXPECT_FALSE(table.GetResult(-1, out));

  Frame frame;
  frame.count = table.Pack(0, frame.requests, frame.packed);
  const float answer[3] = {0.25f, 0.5f, 0.75f};
  table.Store(frame.packed[0], answer);
  ASSERT_TRUE(table.GetResult(slot, out));
  EXPECT_EQ(0.5f, out[1]);
}

UTEST(LightProbeSlotTable, AnswersFollowTheirSensorThroughPacking) {
  Table table;
  const int a = table.Touch(1, kOrigin, Table::kNoExclude, 0);
  const int b = table.Touch(2, kOrigin, Table::kNoExclude, 0);
  const int c = table.Touch(3, kOrigin, Table::kNoExclude, 0);
  // Only `a` and `c` stay alive, so `c` packs at index 1, not 2.
  table.Touch(1, kOrigin, Table::kNoExclude, Table::kIdleMs + 1);
  table.Touch(3, kOrigin, Table::kNoExclude, Table::kIdleMs + 1);

  Frame frame;
  frame.count = table.Pack(Table::kIdleMs + 1, frame.requests, frame.packed);
  ASSERT_EQ(2, frame.count);
  const float first[3] = {1.0f, 1.0f, 1.0f}, second[3] = {2.0f, 2.0f, 2.0f};
  table.Store(frame.packed[0], first);
  table.Store(frame.packed[1], second);

  float out[3];
  ASSERT_TRUE(table.GetResult(a, out));
  EXPECT_EQ(1.0f, out[0]);
  ASSERT_TRUE(table.GetResult(c, out));
  EXPECT_EQ(2.0f, out[0]);
  EXPECT_FALSE(table.GetResult(b, out));
}

UTEST(LightProbeSlotTable, LateAnswerDoesNotReachTheSlotsNextOwner) {
  Table table;
  table.Touch(1, kOrigin, Table::kNoExclude, 0);
  Frame inFlight;
  inFlight.count = table.Pack(0, inFlight.requests, inFlight.packed);
  ASSERT_EQ(1, inFlight.count);

  // The first sensor idles out and another caller takes its slot before the
  // GPU's answer for the first one is harvested.
  Frame later;
  const uint64_t now = Table::kIdleMs + 1;
  EXPECT_EQ(0, table.Pack(now, later.requests, later.packed));
  const int reused = table.Touch(2, kOrigin, Table::kNoExclude, now);
  EXPECT_EQ((int)inFlight.packed[0].mlSlot, reused);

  const float stale[3] = {9.0f, 9.0f, 9.0f};
  table.Store(inFlight.packed[0], stale);
  float out[3];
  EXPECT_FALSE(table.GetResult(reused, out));
}

UTEST(LightProbeSlotTable, ClearDropsSensorsAndInFlightAnswers) {
  Table table;
  table.Touch(1, kOrigin, Table::kNoExclude, 0);
  Frame inFlight;
  inFlight.count = table.Pack(0, inFlight.requests, inFlight.packed);
  table.Clear();
  EXPECT_TRUE(table.Empty());

  // Same key, same slot, new map: the old world's answer must not land.
  const int slot = table.Touch(1, kOrigin, Table::kNoExclude, 1);
  const float stale[3] = {9.0f, 9.0f, 9.0f};
  table.Store(inFlight.packed[0], stale);
  float out[3];
  EXPECT_FALSE(table.GetResult(slot, out));
}

UTEST(LightProbeSlotTable, FullTableRefusesNewSensorsButKeepsOldOnes) {
  Table table;
  for (int i = 0; i < Table::kCapacity; ++i)
    ASSERT_GE(table.Touch(100 + i, kOrigin, Table::kNoExclude, 0), 0);
  EXPECT_EQ(-1, table.Touch(1, kOrigin, Table::kNoExclude, 0));
  EXPECT_GE(table.Touch(100, kOrigin, Table::kNoExclude, 0), 0);
}
