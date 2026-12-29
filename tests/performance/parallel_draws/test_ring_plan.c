// test_ring_plan.c - host unit tests of `parallel_draws`' `ring_plan`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_draws/ring_plan.h"

/// Whether placing `bytes` after `used` constants of buffer `buffer` gives the spot expected.
///
/// @param buffer       The buffer being filled.
/// @param used         Constants already used in it.
/// @param bytes        The size asked for, in bytes.
/// @param want_buffer  The buffer expected.
/// @param want_first   The first constant expected.
/// @param want_count   The constant count expected.
/// @param want_new     Whether a new buffer is expected.
/// @return True if wsmod_ring_place accepts the request and places it there.
static bool places(const uint32_t buffer, const uint32_t used, const uint64_t bytes, const uint32_t want_buffer,
                   const uint32_t want_first, const uint32_t want_count, const bool want_new) {
    WSModRingSpot spot;
    return wsmod_ring_place(buffer, used, bytes, &spot) && spot.buffer == want_buffer && spot.first == want_first &&
        spot.count == want_count && spot.new_buffer == want_new;
}

/// A request is rounded up to a multiple of 16 constants and placed right after what the buffer used.
static void test_rounding() {
    CHECK(places(0, 0, 1, 0, 0, 16, false)); // one byte: one constant, rounded to 16
    CHECK(places(0, 0, 256, 0, 0, 16, false)); // exactly 16 constants
    CHECK(places(0, 0, 257, 0, 0, 32, false)); // one byte more: 32
    CHECK(places(0, 0, 0x90, 0, 0, 16, false)); // the terrain's 144 bytes
    CHECK(places(2, 48, 400, 2, 48, 32, false)); // after what is used, in the same buffer
}

/// A request that does not fit in the rest of the buffer starts the next one at constant 0, and a whole 64 KB buffer
/// fits.
static void test_next_buffer() {
    CHECK(places(0, 4080, 256, 0, 4080, 16, false)); // just fits
    CHECK(places(0, 4080, 257, 1, 0, 32, true)); // does not: the next buffer, from its start
    CHECK(places(3, 4096, 16, 4, 0, 16, true)); // the buffer is full
    CHECK(places(0, 0, 65536, 0, 0, 4096, false)); // a whole buffer
}

/// 0 bytes, and more bytes than one buffer holds, are refused.
static void test_refused() {
    WSModRingSpot spot;
    CHECK(!wsmod_ring_place(0, 0, 0, &spot)); // nothing asked
    CHECK(!wsmod_ring_place(0, 0, 65537, &spot)); // more than one buffer holds
}

/// Runs test_rounding, test_next_buffer, and test_refused.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_rounding();
    test_next_buffer();
    test_refused();
    return check_report();
}
