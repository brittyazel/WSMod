// test_memory.c - host unit test of `platform/memory`'s reading as much as there is, on a stand-in for reading at all
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/memory.h"

#include <string.h>

enum { PAGE = 4096, PAGES = 3 };

alignas(PAGE) static uint8_t g_memory[PAGES * PAGE];
static int g_there; ///< How many of the pages, from the first on, can be read.
static int g_reads;

/// As ReadProcessMemory: all of it, or nothing.
bool wsmod_memory_read(const uint64_t address, void* out, const size_t size) {
    g_reads++;
    const uint64_t start = (uint64_t)(uintptr_t)g_memory;
    if (address < start || address + size > start + (uint64_t)(g_there * PAGE)) {
        return false;
    }
    memcpy(out, (const void*)(uintptr_t)address, size);
    return true;
}

/// Reads from a place, and checks that what was read is right and that nothing was written behind it.
///
/// @param from  Where, in the pages.
/// @param size  How much is asked for.
/// @return How much was read.
static size_t read_from(const size_t from, const size_t size) {
    static uint8_t out[PAGES * PAGE + 1];
    memset(out, 0xee, sizeof out);
    const size_t have = wsmod_memory_read_most((uint64_t)(uintptr_t)g_memory + from, out, size);
    CHECK(have <= size && memcmp(out, g_memory + from, have) == 0 && out[have] == 0xee);
    return have;
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    for (size_t i = 0; i < sizeof g_memory; i++) {
        g_memory[i] = (uint8_t)(i * 7 % 251 % 200); // never 0xee
    }
    g_there = PAGES;
    CHECK(read_from(0, 100) == 100 && read_from(PAGE - 10, 20) == 20 && read_from(5, 2 * PAGE) == 2 * PAGE);
    g_reads = 0;
    CHECK(read_from(8, 0) == 0 && g_reads == 0);
    CHECK(read_from(8, 100) == 100 && g_reads == 1); // one piece within a page
    g_there = 2; // the last page is gone: up to there, and no less
    CHECK(read_from(2 * PAGE - 10, 100) == 10 && read_from(PAGE - 1, 2 * PAGE) == PAGE + 1);
    CHECK(read_from(2 * PAGE, 8) == 0);
    g_there = 0;
    CHECK(read_from(0, 8) == 0);
    return check_report();
}
