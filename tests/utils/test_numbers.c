// test_numbers.c - host unit tests of `numbers`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/numbers.h"

#include <math.h>

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    CHECK(wsmod_smaller(1.0f, 2.0f) == 1.0f && wsmod_smaller(2.0f, 1.0f) == 1.0f);
    CHECK(wsmod_larger(1.0f, 2.0f) == 2.0f && wsmod_larger(2.0f, 1.0f) == 2.0f);
    CHECK(wsmod_smaller(-3.0f, -3.0f) == -3.0f && wsmod_larger(-3.0f, -4.0f) == -3.0f);
    CHECK(wsmod_smaller(NAN, 5.0f) == 5.0f && wsmod_larger(NAN, 5.0f) == 5.0f);
    return check_report();
}
