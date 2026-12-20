// test_atomics.c - host unit tests of utils' atomics
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/atomics.h"

/// A larger value raises the maximum, a smaller or equal one leaves it, and negative values compare as signed.
static void test_raise_i64() {
    atomic_llong maximum = -5;
    wsmod_atomics_raise_i64(&maximum, -7);
    CHECK(atomic_load(&maximum) == -5);
    wsmod_atomics_raise_i64(&maximum, 3);
    CHECK(atomic_load(&maximum) == 3);
    wsmod_atomics_raise_i64(&maximum, 3);
    CHECK(atomic_load(&maximum) == 3);
    wsmod_atomics_raise_i64(&maximum, INT64_MAX);
    CHECK(atomic_load(&maximum) == INT64_MAX);
}

/// A larger value raises the maximum, a smaller one leaves it, and the top of the range compares as unsigned.
static void test_raise_u32() {
    atomic_uint maximum = 0;
    wsmod_atomics_raise_u32(&maximum, 10);
    CHECK(atomic_load(&maximum) == 10);
    wsmod_atomics_raise_u32(&maximum, 9);
    CHECK(atomic_load(&maximum) == 10);
    wsmod_atomics_raise_u32(&maximum, UINT32_MAX);
    CHECK(atomic_load(&maximum) == UINT32_MAX);
}

/// Runs test_raise_i64 and test_raise_u32.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_raise_i64();
    test_raise_u32();
    return check_report();
}
