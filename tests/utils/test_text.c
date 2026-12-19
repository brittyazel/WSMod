// test_text.c - host unit tests of `src/utils/text`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/text.h"

/// Case-insensitive comparison used for file and executable names.
static void test_text() {
    CHECK(wsmod_text_compare_nocase("WildStar64.exe", "wildstar64.EXE") == 0);
    CHECK(wsmod_text_compare_nocase("a.dll", "B.dll") < 0);
    CHECK(wsmod_text_compare_nocase("b.dll", "A.dll") > 0);
    CHECK(wsmod_text_compare_nocase("mod", "mod2") < 0);
    CHECK(wsmod_text_compare_nocase("", "") == 0);
    CHECK(wsmod_text_compare_nocase("probe.exe", "WildStar64.exe") != 0);
}

/// Decimal or 0x hex, the whole text, and a leading 0 is not octal.
static void test_to_number() {
    uint64_t value = 0;
    CHECK(wsmod_text_to_number("0111", &value) && value == 111);
    CHECK(wsmod_text_to_number("0x111", &value) && value == 0x111);
    CHECK(wsmod_text_to_number("0X98b", &value) && value == 0x98b);
    CHECK(wsmod_text_to_number("0", &value) && value == 0);
    CHECK(wsmod_text_to_number("18446744073709551615", &value) && value == UINT64_MAX);
    value = 7;
    CHECK(!wsmod_text_to_number("18446744073709551616", &value) && value == 7);
    CHECK(!wsmod_text_to_number("", &value));
    CHECK(!wsmod_text_to_number("0x", &value));
    CHECK(!wsmod_text_to_number("-1", &value));
    CHECK(!wsmod_text_to_number("+1", &value));
    CHECK(!wsmod_text_to_number(" 1", &value));
    CHECK(!wsmod_text_to_number("1 ", &value));
    CHECK(!wsmod_text_to_number("0x-1", &value));
    CHECK(!wsmod_text_to_number("12a", &value));
    CHECK(value == 7);
}

/// Runs test_text and test_to_number.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_text();
    test_to_number();
    return check_report();
}
