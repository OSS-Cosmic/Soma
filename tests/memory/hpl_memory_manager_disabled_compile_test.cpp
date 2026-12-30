#include "utest.h"
#include "system/MemoryManager.h"

#include <cstdio>
#include <cstring>

extern bool hplTestLogContains(const char *);

UTEST(HplMemoryManagerDisabled, StatisticsAndValidity) {
    const hpl::sMemoryStatistics stats = hpl::cMemoryManager::GetMemoryStatistics();
    EXPECT_FALSE(stats.enabled);
    EXPECT_EQ(0, stats.totalReportedMemory);
    EXPECT_EQ(0, stats.totalActualMemory);
    EXPECT_EQ(0, stats.peakReportedMemory);
    EXPECT_EQ(0, stats.peakActualMemory);
    EXPECT_EQ(0, stats.accumulatedReportedMemory);
    EXPECT_EQ(0, stats.accumulatedActualMemory);
    EXPECT_EQ(0, stats.accumulatedAllocUnitCount);
    EXPECT_EQ(0, stats.totalAllocUnitCount);
    EXPECT_EQ(0, stats.peakAllocUnitCount);
    EXPECT_FALSE(hpl::cMemoryManager::IsValid(nullptr));
    int live = 7;
    EXPECT_FALSE(hpl::cMemoryManager::IsValid(&live));
}

UTEST(HplMemoryManagerDisabled, AllocationsAreInert) {
    char *buffer = new char[17];
    EXPECT_TRUE(buffer != nullptr);
    EXPECT_FALSE(hpl::cMemoryManager::IsValid(buffer));
    delete[] buffer;
    int *object = new int(9);
    EXPECT_TRUE(object != nullptr);
    EXPECT_FALSE(hpl::cMemoryManager::IsValid(object));
    if (object) {
        EXPECT_EQ(9, *object);
        delete object;
    }
}

UTEST(HplMemoryManagerDisabled, ReportIsNoOp) {
    const char *path = "disabled-memory-report-sentinel.txt";
    const char sentinel[] = "sentinel remains unchanged\n";
    std::FILE *file = std::fopen(path, "wbx");
    EXPECT_TRUE(file != nullptr);
    if (!file) return;
    EXPECT_EQ(sizeof(sentinel) - 1, std::fwrite(sentinel, 1, sizeof(sentinel) - 1, file));
    std::fclose(file);
    hpl::cMemoryManager::SetReportPath(path);
    hpl::cMemoryManager::LogResults();
    EXPECT_TRUE(hplTestLogContains("Memory tracking disabled; no memory report was written."));
    file = std::fopen(path, "rb");
    EXPECT_TRUE(file != nullptr);
    if (file) {
        char contents[sizeof(sentinel)] = {};
        EXPECT_EQ(sizeof(sentinel) - 1, std::fread(contents, 1, sizeof(contents) - 1, file));
        EXPECT_TRUE(std::strcmp(contents, sentinel) == 0);
        std::fclose(file);
    }
    std::remove(path);
}

UTEST_MAIN();
