// test_loading_screen.c - host unit tests of `game/loading_screen`, on stand-ins for the game's functions and the clock
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "platform/clock.h"
#include "platform/game/image.h"
#include "platform/game/loading_screen.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <string.h>

typedef uint64_t Step(uint8_t* screen, float first, float second);

static Step* g_step; ///< The replacement.
static int64_t g_first_tick = 5000;
static int64_t g_now; ///< In ticks, a tenth of a millisecond each.
static bool g_known = true;
static bool g_loading[2];
static unsigned g_asked[2];
static alignas(8) uint8_t g_screen[0x80];
static bool g_would_close; ///< What the game's step found in this frame.
static unsigned g_logged;

/// A tenth of a millisecond.
int64_t wsmod_clock_ticks() {
    return g_now;
}

/// So many of them.
double wsmod_clock_ms(const int64_t ticks) {
    return (double)ticks / 10.0;
}

/// The only number that is asked for.
void* wsmod_game_image_rva_to_ptr([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const size_t size) {
    return &g_first_tick;
}

/// The build this knows, or not.
bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return g_known;
}

/// Counts.
void wsmod_log([[maybe_unused]] const char* format, ...) {
    g_logged++;
}

/// The game's step, with the world ready: the screen goes if its least time is over.
static uint64_t games_step(uint8_t* screen, const float first, const float second) {
    CHECK(first == 1.0f && second == 2.0f);
    uint32_t ms;
    int64_t from;
    memcpy(&ms, screen + 0x68, sizeof ms);
    memcpy(&from, screen + 0x70, sizeof from);
    const uint64_t gone = (uint64_t)(g_now - from - g_first_tick); // the game counts so: a time to come is long over
    g_would_close = ms == 0 || gone >= (uint64_t)ms * 10;
    return 7;
}

/// Hands out that.
bool wsmod_hook_install([[maybe_unused]] const uint32_t rva, void* detour, void** original) {
    g_step = (Step*)detour;
    *original = (void*)games_step;
    return true;
}

/// The first feature.
static bool first_still() {
    g_asked[0]++;
    return g_loading[0];
}

/// The second.
static bool second_still() {
    g_asked[1]++;
    return g_loading[1];
}

/// Has a frame go by.
///
/// @param ms  How long after the last.
/// @return Whether the screen would go.
static bool frame(const double ms) {
    g_now += (int64_t)(ms * 10.0);
    CHECK(g_step(g_screen, 1.0f, 2.0f) == 7);
    return g_would_close;
}

/// Begins a new screen.
///
/// @param least_ms  Its own least time.
static void new_screen(const uint32_t least_ms) {
    g_now += 100000; // ten seconds in the world
    memset(g_screen, 0, sizeof g_screen);
    const int64_t from = g_now - g_first_tick;
    memcpy(g_screen + 0x68, &least_ms, sizeof least_ms);
    memcpy(g_screen + 0x70, &from, sizeof from);
}

/// It stays while either feature is loading, both are asked each frame, and it goes at once after.
static void test_waits() {
    new_screen(0);
    g_loading[0] = true;
    g_loading[1] = true;
    g_asked[0] = g_asked[1] = 0;
    CHECK(!frame(10) && !frame(10) && !frame(900));
    CHECK(g_asked[0] == 3 && g_asked[1] == 3);
    g_loading[0] = false;
    CHECK(!frame(10));
    g_loading[0] = true;
    g_loading[1] = false;
    CHECK(!frame(10));
    g_loading[0] = false;
    CHECK(frame(10));
    g_loading[0] = true; // land that comes later is not waited for again
    CHECK(frame(10));
    g_loading[0] = false;
}

/// Without anything to load it is as the game has it.
static void test_as_before() {
    new_screen(1000);
    CHECK(!frame(500) && !frame(400) && frame(200));
}

/// Its own least time is given back.
static void test_own_time() {
    new_screen(3000);
    g_loading[0] = true;
    CHECK(!frame(500));
    g_loading[0] = false;
    CHECK(!frame(500) && !frame(1000) && !frame(900) && frame(200));
}

/// Not for ever; and the next screen, at the same place, is waited for again.
static void test_limit() {
    new_screen(0);
    g_loading[1] = true;
    double waited = 0.0;
    while (!frame(100) && waited < 60000.0) {
        waited += 100.0;
    }
    CHECK(waited > 19000.0 && waited < 21000.0);
    CHECK(frame(100));
    new_screen(0);
    CHECK(!frame(100));
    g_loading[1] = false;
    CHECK(frame(100));
}

/// A frame of a screen that is kept can take seconds: it is still the same screen, with the same limit, and gets its
/// own time back.
static void test_slow_frames() {
    new_screen(40000);
    g_loading[0] = true;
    CHECK(!frame(100) && !frame(3000) && !frame(3000));
    g_loading[0] = false;
    CHECK(!frame(100) && !frame(1500)); // of its 40 seconds 8 are gone
    new_screen(0);
    g_loading[0] = true;
    double waited = 0.0;
    while (!frame(5000) && waited < 60000.0) {
        waited += 5000.0;
    }
    CHECK(waited > 14000.0 && waited < 26000.0);
    g_loading[0] = false;
}

/// A screen that has gone over into the world is let be.
static void test_done() {
    new_screen(0);
    const int32_t done = 1;
    memcpy(g_screen + 0x50, &done, sizeof done);
    g_loading[0] = true;
    CHECK(frame(100));
    g_loading[0] = false;
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_known = false;
    CHECK(!wsmod_loading_screen_wait_for("first", first_still) && !g_step && g_logged == 1);
    g_known = true;
    CHECK(wsmod_loading_screen_wait_for("first", first_still) && wsmod_loading_screen_wait_for("second", second_still));
    test_waits();
    test_as_before();
    test_own_time();
    test_limit();
    test_slow_frames();
    test_done();
    return check_report();
}
