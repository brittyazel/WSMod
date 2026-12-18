// test_ring_plan.c - host unit tests of `parallel_draws`' `ring_plan`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_draws/ring_plan.h"

/// Whether placing `bytes` after `used` constants of buffer `buffer` gives the spot expected.
static bool places(const uint32_t buffer, const uint32_t used, const uint64_t bytes, const uint32_t want_buffer,
                   const uint32_t want_first, const uint32_t want_count, const bool want_new) {
    WSModRingSpot spot;
    return wsmod_ring_place(buffer, used, bytes, &spot) && spot.buffer == want_buffer && spot.first == want_first &&
        spot.count == want_count && spot.new_buffer == want_new;
}

static void test_rounding() {
    CHECK(places(0, 0, 1, 0, 0, 16, false));        // one byte: one constant, rounded to 16
    CHECK(places(0, 0, 256, 0, 0, 16, false));      // exactly 16 constants
    CHECK(places(0, 0, 257, 0, 0, 32, false));      // one byte more: 32
    CHECK(places(0, 0, 0x90, 0, 0, 16, false));     // the terrain's 144 bytes
    CHECK(places(2, 48, 400, 2, 48, 32, false));    // after what is used, in the same buffer
}

static void test_next_buffer() {
    CHECK(places(0, 4080, 256, 0, 4080, 16, false));  // just fits
    CHECK(places(0, 4080, 257, 1, 0, 32, true));      // does not: the next buffer, from its start
    CHECK(places(3, 4096, 16, 4, 0, 16, true));       // the buffer is full
    CHECK(places(0, 0, 65536, 0, 0, 4096, false));    // a whole buffer
}

static void test_refused() {
    WSModRingSpot spot;
    CHECK(!wsmod_ring_place(0, 0, 0, &spot));          // nothing asked
    CHECK(!wsmod_ring_place(0, 0, 65537, &spot));      // more than one buffer holds
}

int main() {
    test_rounding();
    test_next_buffer();
    test_refused();
    return check_report();
}
