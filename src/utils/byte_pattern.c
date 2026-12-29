// byte_pattern.c - byte patterns with wildcards
//
// Implements parsing of "48 89 ?? 5C" text into bytes plus a wildcard mask, and matching a pattern
// against memory. Pure C, unit-tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "byte_pattern.h"

#include <ctype.h>

/// Converts one hexadecimal character.
///
/// @param character  The character.
/// @return Its value 0-15, or -1 if it is not a hex digit.
static int hex_digit(char character) {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    return -1;
}

/// Parses pattern text into bytes plus a wildcard mask, one two-character token at a time.
bool wsmod_byte_pattern_parse(const char* text, WSModBytePattern* out) {
    const char* cursor = text;
    out->len = 0;

    for (;;) {
        while (isspace((unsigned char)*cursor)) {
            cursor++;
        }
        if (*cursor == '\0') {
            break;
        }

        // every token is exactly two characters ("5C" or "??") followed by whitespace or the end
        char hi = cursor[0];
        char lo = hi ? cursor[1] : '\0';
        if (lo == '\0' || (cursor[2] != '\0' && !isspace((unsigned char)cursor[2]))) {
            return false;
        }
        if (out->len == WSMOD_MAX_PATTERN_BYTES) {
            return false;
        }

        if (hi == '?' && lo == '?') {
            out->bytes[out->len] = 0x00;
            out->mask[out->len] = 0x00;
        }
        else {
            int high = hex_digit(hi);
            int low = hex_digit(lo);
            if (high < 0 || low < 0) {
                return false;
            }
            out->bytes[out->len] = (uint8_t)(high << 4 | low);
            out->mask[out->len] = 0xFF;
        }
        out->len++;
        cursor += 2;
    }
    return out->len > 0;
}

/// Compares `actual` with the pattern's bytes at every non-wildcard position.
bool wsmod_byte_pattern_match(const WSModBytePattern* pattern, const uint8_t* actual) {
    for (size_t i = 0; i < pattern->len; i++) {
        if ((actual[i] & pattern->mask[i]) != (pattern->bytes[i] & pattern->mask[i])) {
            return false;
        }
    }
    return true;
}
