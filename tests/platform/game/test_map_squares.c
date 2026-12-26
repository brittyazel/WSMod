// test_map_squares.c - host test of the threads of `game/map_squares`
//
// A few help at any time with what a reader left for later, and all of them only while a loading screen is up. What
// there is to do here never ends, and each thread that is at it is counted. The squares themselves are not tested.
//
// Built with ThreadSanitizer, on what tests/support/windows has of Windows. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/game_file.h"
#include "platform/game/image.h"
#include "platform/game/map_squares.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <stdatomic.h>
#include <threads.h>
#include <time.h>

/// How many threads there are to be, and how many of them help at any time.
#define THREADS 7
#define USUAL 3

static atomic_ullong g_now_ms = 100000;
static atomic_bool g_any_work;
static atomic_int g_at_it; ///< How many threads are.

uint64_t GetTickCount64() {
    return atomic_load(&g_now_ms);
}

bool wsmod_memory_read([[maybe_unused]] uint64_t address, [[maybe_unused]] void* out, [[maybe_unused]] size_t size) {
    return false;
}

void* wsmod_game_image_rva_to_ptr([[maybe_unused]] uint32_t rva, [[maybe_unused]] size_t size) {
    return nullptr;
}

WSModGameFile wsmod_game_file_open([[maybe_unused]] const uint16_t* name) {
    const WSModGameFile none = {};
    return none;
}

void wsmod_game_file_close([[maybe_unused]] const WSModGameFile* file) {
}

void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// Waits.
static void rest(const long ms) {
    const struct timespec time = {.tv_nsec = ms * 1000000};
    (void)thrd_sleep(&time, nullptr);
}

/// Can always start.
static bool start([[maybe_unused]] ID3D11DeviceContext* context) {
    return true;
}

/// Takes a few milliseconds, and there is always more.
static bool read_more() {
    if (!atomic_load(&g_any_work)) {
        return false;
    }
    atomic_fetch_add(&g_at_it, 1);
    rest(5);
    atomic_fetch_sub(&g_at_it, 1);
    return true;
}

/// Counts the most threads that are at it at once within a tenth of a second.
static int most_at_it() {
    int most = 0;
    for (int i = 0; i < 100; i++) {
        const int now = atomic_load(&g_at_it);
        most = now > most ? now : most;
        rest(1);
    }
    return most;
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static const WSModSquareReader reader = {.start = start, .read_more = read_more};
    CHECK(wsmod_map_squares_read_for(&reader));
    wsmod_map_squares_threads(THREADS);
    wsmod_map_squares_hurry(); // before there are any
    atomic_fetch_add(&g_now_ms, 10000);
    wsmod_map_squares_update(nullptr, nullptr);
    CHECK(most_at_it() == 0);
    atomic_store(&g_any_work, true);
    wsmod_map_squares_more();
    CHECK(most_at_it() == USUAL);
    wsmod_map_squares_hurry(); // wakes the others, though there is nothing new to do
    CHECK(most_at_it() == THREADS);
    atomic_fetch_add(&g_now_ms, 1500);
    wsmod_map_squares_hurry(); // the next frame of a loading screen
    atomic_fetch_add(&g_now_ms, 1500);
    rest(20); // those that would stop have
    CHECK(most_at_it() == THREADS);
    atomic_fetch_add(&g_now_ms, 1000); // the screen is gone
    rest(20);
    CHECK(most_at_it() == USUAL);
    wsmod_map_squares_hurry(); // and there is another
    CHECK(most_at_it() == THREADS);
    atomic_store(&g_any_work, false);
    rest(20);
    CHECK(most_at_it() == 0);
    return check_report();
}
