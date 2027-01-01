// test_loot_pace.c - when autoloot asks for loot (src/gameplay/autoloot/loot_pace.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "gameplay/autoloot/loot_pace.h"

static constexpr double FRAME_MS = 10.0;

/// Lets time go by with the same loot there.
///
/// @param pace     Where it stands.
/// @param now_ms   The time; receives the time after.
/// @param ms       How long.
/// @param offered  Whether there is loot to take.
/// @param count    How many pieces there are.
/// @return How often it asked.
static int asks(WSModLootPace* pace, double* now_ms, const double ms, const bool offered, const uint64_t count) {
    int times = 0;
    const double end = *now_ms + ms;
    while (*now_ms < end) {
        times += wsmod_loot_pace(pace, offered, count, *now_ms) ? 1 : 0;
        *now_ms += FRAME_MS;
    }
    return times;
}

/// It asks once, half a second after loot fell, and not when it is gone before.
static void test_first() {
    WSModLootPace pace = {};
    double now = 5000.0;
    CHECK(asks(&pace, &now, 1000.0, false, 0) == 0);
    CHECK(asks(&pace, &now, 490.0, true, 3) == 0);
    CHECK(asks(&pace, &now, 30.0, true, 3) == 1);
    CHECK(asks(&pace, &now, 100.0, true, 3) == 0);
    CHECK(asks(&pace, &now, 5000.0, false, 0) == 0);

    CHECK(asks(&pace, &now, 300.0, true, 1) == 0); // the next loot waits as long again
    CHECK(asks(&pace, &now, 300.0, false, 0) == 0);
    CHECK(asks(&pace, &now, 300.0, true, 1) == 0);
    CHECK(asks(&pace, &now, 300.0, true, 1) == 1);
}

/// For loot that stays it asks less and less often, but still does after a long time.
static void test_what_stays() {
    WSModLootPace pace = {};
    double now = 0.0;
    CHECK(asks(&pace, &now, 1600.0, true, 1) == 2); // at 0.5 and 1.5 s
    CHECK(wsmod_loot_pace_is_quick(&pace));
    CHECK(asks(&pace, &now, 2000.0, true, 1) == 1); // at 3.5 s
    CHECK(!wsmod_loot_pace_is_quick(&pace));
    const int in_ten_minutes = asks(&pace, &now, 600000.0, true, 1);
    CHECK(in_ten_minutes >= 19 && in_ten_minutes <= 24);
    CHECK(asks(&pace, &now, WSMOD_LOOT_LONGEST_MS + FRAME_MS, true, 1) >= 1);
}

/// New loot beside what stays is asked for as soon as any.
static void test_new_beside_old() {
    WSModLootPace pace = {};
    double now = 0.0;
    (void)asks(&pace, &now, 120000.0, true, 1);
    (void)asks(&pace, &now, WSMOD_LOOT_LONGEST_MS, true, 1);
    while (!wsmod_loot_pace(&pace, true, 1, now)) {
        // from right after it asked, with the longest wait ahead
        now += FRAME_MS;
    }
    now += FRAME_MS;
    CHECK(asks(&pace, &now, 480.0, true, 2) == 0);
    CHECK(asks(&pace, &now, 40.0, true, 2) == 1);
    CHECK(asks(&pace, &now, 1100.0, true, 2) == 1); // and the waits start short again
}

/// Loot that keeps falling does not put it off, nor has it ask more than twice a second.
static void test_steady_fall() {
    WSModLootPace pace = {};
    double now = 0.0;
    int times = 0;
    for (uint64_t count = 1; count <= 100; count++) {
        times += asks(&pace, &now, 100.0, true, count);
    }
    CHECK(times >= 15 && times <= 20); // in 10 s
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_first();
    test_what_stays();
    test_new_beside_old();
    test_steady_fall();
    return check_report();
}
