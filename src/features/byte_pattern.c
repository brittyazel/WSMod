// byte_pattern.c - byte patterns with wildcards
//
// Implements parsing of "48 89 ?? 5C" text into bytes plus a wildcard mask, and matching a pattern
// against memory. Pure C, unit-tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "byte_pattern.h"

#include <ctype.h>

// hex_digit: value 0-15 of a hexadecimal character, or -1 if it is not one.
static int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// wsmod_byte_pattern_parse: turns "48 89 ?? 5C" into bytes plus a mask (?? = wildcard). Every token must
// be exactly two characters; empty text, bad tokens or too many bytes fail.
bool wsmod_byte_pattern_parse(const char* text, WsmodBytePattern* out) {
    const char* p = text;
    out->len = 0;

    for (;;) {
        while (isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }

        // every token is exactly two characters ("5C" or "??") followed by whitespace or the end
        char hi = p[0];
        char lo = hi ? p[1] : '\0';
        if (lo == '\0' || (p[2] != '\0' && !isspace((unsigned char)p[2]))) {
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
            int h = hex_digit(hi), l = hex_digit(lo);
            if (h < 0 || l < 0) {
                return false;
            }
            out->bytes[out->len] = (uint8_t)(h << 4 | l);
            out->mask[out->len] = 0xFF;
        }
        out->len++;
        p += 2;
    }
    return out->len > 0;
}

// wsmod_byte_pattern_is_concrete: true if the pattern has no wildcards (needed for bytes we WRITE).
bool wsmod_byte_pattern_is_concrete(const WsmodBytePattern* pattern) {
    for (size_t i = 0; i < pattern->len; i++) {
        if (pattern->mask[i] != 0xFF) {
            return false;
        }
    }
    return true;
}

// wsmod_byte_pattern_match: true if `actual` equals the pattern at every non-wildcard position.
bool wsmod_byte_pattern_match(const WsmodBytePattern* pattern, const uint8_t* actual) {
    for (size_t i = 0; i < pattern->len; i++) {
        if ((actual[i] & pattern->mask[i]) != (pattern->bytes[i] & pattern->mask[i])) {
            return false;
        }
    }
    return true;
}
