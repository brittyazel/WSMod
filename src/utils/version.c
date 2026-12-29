// version.c - comparing dotted version numbers (see version.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "version.h"

#include <stdint.h>

/// Reads one part of a version: its digits as a number (capped, so a long run cannot overflow), then skips what
/// follows up to and past the next dot.
///
/// @param text  Where the part starts; moved past it.
/// @return The part's number, 0 when it has no digits.
static uint64_t next_part(const char** text) {
    static constexpr uint64_t CAP = UINT64_MAX / 10 - 9;
    uint64_t number = 0;
    const char* at = *text;
    while (*at >= '0' && *at <= '9') {
        if (number < CAP) {
            number = number * 10 + (uint64_t)(*at - '0');
        }
        at++;
    }
    while (*at && *at != '.') {
        at++;
    }
    if (*at == '.') {
        at++;
    }
    *text = at;
    return number;
}

/// Compares part by part until both run out.
int wsmod_version_compare(const char* first, const char* second) {
    while (*first || *second) {
        const uint64_t part_a = next_part(&first);
        const uint64_t part_b = next_part(&second);
        if (part_a != part_b) {
            return part_a < part_b ? -1 : 1;
        }
    }
    return 0;
}
