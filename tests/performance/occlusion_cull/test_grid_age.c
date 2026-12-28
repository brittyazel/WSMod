// test_grid_age.c - host unit tests of `occlusion_cull`'s `grid_age`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/occlusion_cull/grid_age.h"

/// The limit is a time, and holds up to its last millisecond.
static void test_lately() {
    CHECK(wsmod_seen_lately(1000, 1000) && wsmod_seen_lately(1200, 1000));
    CHECK(!wsmod_seen_lately(1201, 1000));
}

/// Runs frames, `good` or not, one every 10 ms.
///
/// @param watch    The watch.
/// @param now_ms   The time, moved on.
/// @param frames   How many.
/// @param good     Whether they have a grid.
/// @param stopped  Added to: how often culling was said to have stopped.
/// @param back     Added to: how often it was said to be back.
static void run(WSModGridWatch* watch, uint64_t* now_ms, const int frames, const bool good, int* stopped, int* back) {
    for (int i = 0; i < frames; i++) {
        *now_ms += 10;
        const WSModGridNews news = wsmod_grid_watch_step(watch, *now_ms, good);
        *stopped += news == WSMOD_GRID_STOPPED ? 1 : 0;
        *back += news == WSMOD_GRID_BACK ? 1 : 0;
    }
}

/// A few frames without a grid say nothing; seconds of them do, once, and so does the first good one after; one good
/// frame starts the wait again.
static void test_watch() {
    WSModGridWatch watch = {};
    uint64_t now_ms = 500000;
    int stopped = 0;
    int back = 0;
    run(&watch, &now_ms, 3, false, &stopped, &back); // the first frames in the world
    run(&watch, &now_ms, 100, true, &stopped, &back);
    run(&watch, &now_ms, 499, false, &stopped, &back);
    run(&watch, &now_ms, 1, true, &stopped, &back);
    run(&watch, &now_ms, 499, false, &stopped, &back);
    CHECK(stopped == 0 && back == 0);
    run(&watch, &now_ms, 2000, false, &stopped, &back);
    CHECK(stopped == 1 && back == 0);
    run(&watch, &now_ms, 100, true, &stopped, &back);
    CHECK(stopped == 1 && back == 1);
    run(&watch, &now_ms, 600, false, &stopped, &back);
    CHECK(stopped == 2);
}

/// A loading screen is no wait: the frames after it start afresh.
static void test_pause() {
    WSModGridWatch watch = {};
    uint64_t now_ms = 500000;
    int stopped = 0;
    int back = 0;
    run(&watch, &now_ms, 2, false, &stopped, &back);
    now_ms += 20000;
    run(&watch, &now_ms, 300, false, &stopped, &back);
    CHECK(stopped == 0);
    run(&watch, &now_ms, 300, false, &stopped, &back);
    CHECK(stopped == 1);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed.
int main() {
    test_lately();
    test_watch();
    test_pause();
    return check_report();
}
