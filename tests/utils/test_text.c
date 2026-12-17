// test_text.c - host unit tests of `src/utils/text`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/text.h"

// test_text: case-insensitive comparison used for file and executable names.
static void test_text() {
    CHECK(wsmod_text_compare_nocase("WildStar64.exe", "wildstar64.EXE") == 0);
    CHECK(wsmod_text_compare_nocase("a.dll", "B.dll") < 0);
    CHECK(wsmod_text_compare_nocase("b.dll", "A.dll") > 0);
    CHECK(wsmod_text_compare_nocase("mod", "mod2") < 0);
    CHECK(wsmod_text_compare_nocase("", "") == 0);
    CHECK(wsmod_text_compare_nocase("probe.exe", "WildStar64.exe") != 0);
}

int main() {
    test_text();
    return check_report();
}
