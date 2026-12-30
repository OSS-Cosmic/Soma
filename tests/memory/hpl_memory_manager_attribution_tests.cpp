#include "system/MemoryManager.h"
#include "hpl_memory_manager_fixture.h"
#include "utest.h"
#include "mmgr.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

namespace {
struct Row {
    bool found = false;
    char owner[256] = {};
    unsigned frames = 0;
};

// Finds the report row for a live allocation and counts the backtrace lines
// under it. Row lines start with the allocation number; frames follow until the
// next row or a blank/summary line.
Row findRow(const char *path, const void *pointer) {
    Row row;
    std::FILE *file = std::fopen(path, "rb");
    if (!file) return row;
    char line[4096];
    while (std::fgets(line, sizeof(line), file)) {
        std::size_t number = 0; unsigned long long address = 0; char owner[256] = {};
        const int fields = std::sscanf(line, " %zu 0x%llx %*s %*s %*s %*s %*s %*c %*c %255[^\r\n]", &number, &address, owner);
        if (fields == 3) {
            if (row.found) break;
            if (static_cast<std::uintptr_t>(address) == reinterpret_cast<std::uintptr_t>(pointer)) {
                row.found = true;
                std::memcpy(row.owner, owner, sizeof(owner));
            }
        } else if (row.found) {
            // "\t<module>(+offset) [address]" with execinfo, "    at <symbol>..." on Windows.
            if (line[0] == '\t' || std::strncmp(line, "    at ", 7) == 0) ++row.frames;
            else break;
        }
    }
    std::fclose(file);
    return row;
}

void expectTracked(int *utest_result, const void *pointer) {
    const Row row = findRow(hpl_memory_test::reportPath(), pointer);
    HPL_EXPECT(row.found, "live allocation is missing from the report");
    HPL_EXPECT(std::strcmp(row.owner, "?" "?(00000)::?" "?") == 0, "operator new reported an owner it cannot know");
#if MMGR_BACKTRACE
    HPL_EXPECT(row.frames > 0, "live allocation has no stack frames");
#else
    HPL_EXPECT(row.frames == 0, "stack frames were reported with backtraces disabled");
#endif
}
}

// Global operator new has no source location: the call stack identifies the
// allocation in the report instead.
UTEST(HplMemoryManager, Attribution) {
    hpl_memory_test::CaseScope scope(utest_result);
    std::unique_ptr<int> object(new int(1));
    std::unique_ptr<int[]> array(new int[3]);
    hpl::cMemoryManager::SetReportPath(hpl_memory_test::reportPath());
    hpl::cMemoryManager::LogResults();
    expectTracked(utest_result, object.get());
    expectTracked(utest_result, array.get());
}
