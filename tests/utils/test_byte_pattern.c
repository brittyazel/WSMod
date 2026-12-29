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

/// Byte-pattern parsing and matching, including wildcards and malformed input.
static void test_byte_pattern() {
    WSModBytePattern pattern;
    CHECK(wsmod_byte_pattern_parse("48 89 5c ?? 57", &pattern));
    CHECK(pattern.len == 5 && pattern.bytes[0] == 0x48 && pattern.bytes[2] == 0x5c && pattern.mask[3] == 0 &&
        pattern.mask[4] == 0xFF);

    constexpr uint8_t hit[] = {0x48, 0x89, 0x5c, 0x99, 0x57};
    constexpr uint8_t miss[] = {0x48, 0x89, 0x5d, 0x99, 0x57};
    CHECK(wsmod_byte_pattern_match(&pattern, hit));
    CHECK(!wsmod_byte_pattern_match(&pattern, miss));

    CHECK(!wsmod_byte_pattern_parse("", &pattern));
    CHECK(!wsmod_byte_pattern_parse("   ", &pattern));
    CHECK(!wsmod_byte_pattern_parse("4", &pattern));
    CHECK(!wsmod_byte_pattern_parse("489", &pattern));
    CHECK(!wsmod_byte_pattern_parse("zz", &pattern));
    CHECK(!wsmod_byte_pattern_parse("?1", &pattern));

    char big[3 * (WSMOD_MAX_PATTERN_BYTES + 1) + 1] = "";
    for (int i = 0; i <= WSMOD_MAX_PATTERN_BYTES; i++) {
        strcat(big, "90 ");
    }
    CHECK(!wsmod_byte_pattern_parse(big, &pattern));
}

/// Runs test_byte_pattern.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_byte_pattern();
    return check_report();
}
