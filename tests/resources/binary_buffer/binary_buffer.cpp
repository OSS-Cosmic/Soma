// cBinaryBuffer storage: growth from the initial reservation, Reserve() and Clear().
#include "resources/BinaryBuffer.h"
#include "system/Platform.h"
#include "utest.h"

#include <cstring>

// The buffer never touches files here.
namespace hpl {
FILE *cPlatform::OpenFile(const tWString &, const tWString) { return nullptr; }
}

UTEST(BinaryBuffer, GrowthKeepsEarlierData) {
  hpl::cBinaryBuffer buffer;
  const size_t initial = buffer.GetReservedSize();
  const int count = 1000;
  for (int i = 0; i < count; ++i) buffer.AddInt32(i * 7);
  EXPECT_GT(buffer.GetReservedSize(), initial);
  ASSERT_EQ(buffer.GetSize(), count * sizeof(int));

  buffer.SetPos(0);
  for (int i = 0; i < count; ++i) ASSERT_EQ(buffer.GetInt32(), i * 7);
}

UTEST(BinaryBuffer, ReserveKeepsDataAndOnlyGrows) {
  hpl::cBinaryBuffer buffer;
  buffer.AddInt32(1234);
  EXPECT_TRUE(buffer.Reserve(4096));
  EXPECT_EQ(buffer.GetReservedSize(), (size_t)4096);
  EXPECT_FALSE(buffer.Reserve(16));
  EXPECT_EQ(buffer.GetReservedSize(), (size_t)4096);
  EXPECT_EQ(buffer.GetSize(), sizeof(int));
  buffer.SetPos(0);
  EXPECT_EQ(buffer.GetInt32(), 1234);
}

UTEST(BinaryBuffer, ReserveKeepsBytesWrittenPastSize) {
  hpl::cBinaryBuffer buffer;
  std::memset(buffer.GetDataPointer(), 0x5A, buffer.GetReservedSize());
  const size_t written = buffer.GetReservedSize();
  ASSERT_TRUE(buffer.Reserve(written * 2));
  for (size_t i = 0; i < written; ++i) ASSERT_EQ(buffer.GetDataPointer()[i], 0x5A);
}

UTEST(BinaryBuffer, ClearIsReusable) {
  hpl::cBinaryBuffer buffer;
  for (int i = 0; i < 500; ++i) buffer.AddInt32(i);
  buffer.Clear();
  EXPECT_EQ(buffer.GetSize(), (size_t)0);
  buffer.AddInt32(5);
  buffer.SetPos(0);
  EXPECT_EQ(buffer.GetInt32(), 5);
}

UTEST_MAIN();
