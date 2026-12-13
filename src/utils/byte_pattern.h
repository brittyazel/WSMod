// byte_pattern - byte patterns such as "48 89 5C 24 ?? 57".
//
// Lives in src/utils/, so it depends on nothing else in the project and is unit-tested on the host.
// "??" marks a wildcard byte: it matches anything. Wildcards are used for
// bytes that the Windows loader rewrites (relocated absolute addresses).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_BYTE_PATTERN_H
#define WSMOD_BYTE_PATTERN_H

#include <stddef.h>
#include <stdint.h>

constexpr int WSMOD_MAX_PATTERN_BYTES = 64;

typedef struct {
    uint8_t bytes[WSMOD_MAX_PATTERN_BYTES];
    uint8_t mask[WSMOD_MAX_PATTERN_BYTES]; // 0xFF = must match, 0x00 = wildcard
    size_t len;
} WSModBytePattern;

// Parses `text`. Returns false (and leaves `out` unspecified) on any malformed
// token, an empty pattern, or more than WSMOD_MAX_PATTERN_BYTES bytes.
[[nodiscard]] bool wsmod_byte_pattern_parse(const char* text, WSModBytePattern* out);

// True if every byte of `pattern` is concrete (contains no "??").
[[nodiscard]] bool wsmod_byte_pattern_is_concrete(const WSModBytePattern* pattern);

// True if `actual[0..pattern->len)` equals the pattern, ignoring wildcards.
[[nodiscard]] bool wsmod_byte_pattern_match(const WSModBytePattern* pattern, const uint8_t* actual);

#endif
