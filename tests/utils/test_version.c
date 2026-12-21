// test_version.c - host unit tests of utils' version
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/version.h"

/// Parts compare as numbers, missing parts are 0, text after a part's digits is ignored, and an empty version comes
/// first.
static void test_compare() {
    CHECK(wsmod_version_compare("0.1.10", "0.1.9") > 0);
    CHECK(wsmod_version_compare("0.1.9", "0.1.10") < 0);
    CHECK(wsmod_version_compare("0.1.10", "0.1.10") == 0);
    CHECK(wsmod_version_compare("0.2", "0.1.99") > 0);
    CHECK(wsmod_version_compare("1.0", "0.9.9") > 0);
    CHECK(wsmod_version_compare("0.1", "0.1.0") == 0);
    CHECK(wsmod_version_compare("0.1.0", "0.1") == 0);
    CHECK(wsmod_version_compare("0.1.1", "0.1") > 0);
    CHECK(wsmod_version_compare("", "0.0.1") < 0);
    CHECK(wsmod_version_compare("", "") == 0);
    CHECK(wsmod_version_compare("0.1.10-dev", "0.1.10") == 0);
    CHECK(wsmod_version_compare("0.1.11-dev", "0.1.10") > 0);
    CHECK(wsmod_version_compare("unknown", "0.0.1") < 0); // no digits: 0
    CHECK(wsmod_version_compare("99999999999999999999999.1", "1.1") > 0); // a long part is capped, not wrapped
}

/// Runs test_compare.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_compare();
    return check_report();
}
