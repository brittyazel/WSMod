// test_byte_pattern.c - host unit tests of `src/utils/byte_pattern`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/byte_pattern.h"
#include <stdint.h>
#include <string.h>

// test_byte_pattern: byte-pattern parsing and matching, including wildcards and malformed input.
static void test_byte_pattern() {
    WSModBytePattern b;
    CHECK(wsmod_byte_pattern_parse("48 89 5c ?? 57", &b));
    CHECK(b.len == 5 && b.bytes[0] == 0x48 && b.bytes[2] == 0x5c && b.mask[3] == 0 && b.mask[4] == 0xFF);
    CHECK(!wsmod_byte_pattern_is_concrete(&b));

    constexpr uint8_t hit[] = {0x48, 0x89, 0x5c, 0x99, 0x57};
    constexpr uint8_t miss[] = {0x48, 0x89, 0x5d, 0x99, 0x57};
    CHECK(wsmod_byte_pattern_match(&b, hit));
    CHECK(!wsmod_byte_pattern_match(&b, miss));

    CHECK(!wsmod_byte_pattern_parse("", &b));
    CHECK(!wsmod_byte_pattern_parse("   ", &b));
    CHECK(!wsmod_byte_pattern_parse("4", &b));
    CHECK(!wsmod_byte_pattern_parse("489", &b));
    CHECK(!wsmod_byte_pattern_parse("zz", &b));
    CHECK(!wsmod_byte_pattern_parse("?1", &b));

    char big[3 * (WSMOD_MAX_PATTERN_BYTES + 1) + 1] = "";
    for (int i = 0; i <= WSMOD_MAX_PATTERN_BYTES; i++) {
        strcat(big, "90 ");
    }
    CHECK(!wsmod_byte_pattern_parse(big, &b));
}

// test_ini: sections and keys are found, comments and blank lines are ignored, and every kind of mistake rejects

int main() {
    test_byte_pattern();
    return check_report();
}
