// test_world_clock.c - host unit tests of `time_of_day`'s `world_clock`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/time_of_day/world_clock.h"

#include <string.h>

/// The world's clock as the game has it: the time now, its start, the season, the rate, and when it started.
typedef struct {
    float now;
    float base;
    int32_t season;
    float rate;
    int32_t since;
} Clock;

/// Whether a text is read as a time.
///
/// @param text     The text.
/// @param seconds  The time.
/// @return True if so.
static bool reads(const char* text, const float seconds) {
    float read = -1.0f;
    return wsmod_time_read(text, &read) && read == seconds;
}

/// The words, hours with and without minutes, and what is none of them.
static void test_read() {
    CHECK(reads("day", 43200.0f));
    CHECK(reads(" night\r\n", 0.0f));
    CHECK(reads("22\n", 79200.0f));
    CHECK(reads("6:05", 21900.0f));
    CHECK(reads("23:59", 86340.0f));
    static const char* const wrong[] = {"", " ", "24", "12:60", "-1", "+1", "12:", ":30", "123", "nights", "day 2",
                                        "12:3:4", "noon"};
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        float read = 0.0f;
        CHECK(!wsmod_time_read(wrong[i], &read));
    }
}

/// A day that runs: from its start, past midnight, and around again.
static void test_running() {
    float start = 0.0f;
    float day = 0.0f;
    CHECK(wsmod_running_day_read("6:00 120\n", &start, &day) && start == 21600.0f && day == 120.0f);
    static const char* const wrong[] = {"", "6:00", "120", "6:00 9", "6:00 120 x", "25:00 120", "6:00 nan", "6:00 inf"};
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        CHECK(!wsmod_running_day_read(wrong[i], &start, &day));
    }
    CHECK(near(wsmod_running_day_time(21600.0f, 120.0f, 0.0f), 21600.0f, 0.1f));
    CHECK(near(wsmod_running_day_time(21600.0f, 120.0f, 60.0f), 64800.0f, 0.1f));
    CHECK(near(wsmod_running_day_time(21600.0f, 120.0f, 100.0f), 7200.0f, 0.1f));
    CHECK(near(wsmod_running_day_time(21600.0f, 120.0f, 1260.0f), 64800.0f, 0.1f));
}

/// Held, moved to another hour, and let go: the world has its own numbers again, and the rest was never touched.
static void test_hold() {
    const Clock before = {.now = 500.0f, .base = 400.0f, .season = 3, .rate = 6.86f, .since = 77};
    Clock world = before;
    WSModWorldClock clock = {};
    wsmod_world_clock_hold(&clock, (uint8_t*)&world, 0.0f);
    wsmod_world_clock_hold(&clock, (uint8_t*)&world, 0.0f);
    CHECK(clock.held && world.base == 0.0f && world.rate == 0.0f);
    wsmod_world_clock_hold(&clock, (uint8_t*)&world, 43200.0f);
    CHECK(world.base == 43200.0f && world.rate == 0.0f && world.season == 3 && world.since == 77);
    wsmod_world_clock_release(&clock, (uint8_t*)&world);
    CHECK(!clock.held && memcmp(&world, &before, sizeof world) == 0);
    wsmod_world_clock_release(&clock, (uint8_t*)&world);
    CHECK(memcmp(&world, &before, sizeof world) == 0);
}

/// The server sets the time while it is held: it is held all the same, and let go into the server's new time.
static void test_server_sets_it() {
    Clock world = {.base = 400.0f, .rate = 6.86f};
    WSModWorldClock clock = {};
    wsmod_world_clock_hold(&clock, (uint8_t*)&world, 3600.0f);
    world.base = 900.0f;
    world.rate = 2.0f;
    wsmod_world_clock_hold(&clock, (uint8_t*)&world, 3600.0f);
    CHECK(world.base == 3600.0f && world.rate == 0.0f);
    wsmod_world_clock_release(&clock, (uint8_t*)&world);
    CHECK(world.base == 900.0f && world.rate == 2.0f);

    wsmod_world_clock_hold(&clock, (uint8_t*)&world, 3600.0f);
    world.base = 1000.0f;
    world.rate = 3.0f;
    wsmod_world_clock_release(&clock, (uint8_t*)&world);
    CHECK(world.base == 1000.0f && world.rate == 3.0f);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_read();
    test_running();
    test_hold();
    test_server_sets_it();
    return check_report();
}
