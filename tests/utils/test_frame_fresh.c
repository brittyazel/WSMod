// test_frame_fresh.c - host unit tests of utils' frame_fresh
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/frame_fresh.h"

/// A zeroed result is neither fresh nor followed, and never stale.
static void test_start() {
    WSModFrameFresh f = {};
    CHECK(!f.fresh);
    CHECK(!wsmod_frame_fresh_followed(&f));
    CHECK(!wsmod_frame_fresh_take_stale(&f));
}

/// A result made and reused in the same frame is never stale; one the frame's end cleared is stale once, at its next
/// use, and not again.
static void test_frame_end() {
    WSModFrameFresh f = {};
    wsmod_frame_fresh_made(&f);
    CHECK(f.fresh && wsmod_frame_fresh_followed(&f));
    CHECK(!wsmod_frame_fresh_take_stale(&f)); // fresh: reused, as it should be
    CHECK(f.fresh);

    wsmod_frame_fresh_frame_end(&f);
    CHECK(!f.fresh);
    CHECK(wsmod_frame_fresh_followed(&f)); // carried: draws still matter
    CHECK(wsmod_frame_fresh_take_stale(&f)); // only the frame's end made it stale
    CHECK(!wsmod_frame_fresh_followed(&f));
    CHECK(!wsmod_frame_fresh_take_stale(&f)); // taken: once only

    wsmod_frame_fresh_frame_end(&f); // a frame's end with nothing fresh carries nothing
    CHECK(!wsmod_frame_fresh_take_stale(&f));
}

/// A change to the scene clears what is carried as well: working the result out again then is not the frame's end's
/// doing. Made again, nothing is carried from before.
static void test_lost() {
    WSModFrameFresh f = {};
    wsmod_frame_fresh_made(&f);
    wsmod_frame_fresh_frame_end(&f);
    wsmod_frame_fresh_lost(&f);
    CHECK(!f.fresh);
    CHECK(!wsmod_frame_fresh_followed(&f));
    CHECK(!wsmod_frame_fresh_take_stale(&f));

    wsmod_frame_fresh_made(&f);
    wsmod_frame_fresh_frame_end(&f);
    wsmod_frame_fresh_made(&f); // made again after the frame's end, before any use
    CHECK(!wsmod_frame_fresh_take_stale(&f));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_start();
    test_frame_end();
    test_lost();
    return check_report();
}
