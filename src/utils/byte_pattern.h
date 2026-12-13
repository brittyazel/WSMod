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

/// Most bytes a pattern can hold.
constexpr int WSMOD_MAX_PATTERN_BYTES = 64;

/// A byte pattern: expected bytes plus a mask marking which positions must match.
typedef struct {
    uint8_t bytes[WSMOD_MAX_PATTERN_BYTES]; ///< Expected byte at each position (0x00 at a wildcard).
    uint8_t mask[WSMOD_MAX_PATTERN_BYTES]; ///< 0xFF = must match, 0x00 = wildcard.
    size_t len; ///< Number of bytes in use.
} WSModBytePattern;

/// Call to turn pattern text such as "48 89 ?? 5C" into a pattern ("??" matches any byte). Check the result
/// before using `out`.
///
/// @param text  The pattern text.
/// @param out   Receives the pattern. Unspecified if parsing fails.
/// @return False on any malformed token, an empty pattern, or more than WSMOD_MAX_PATTERN_BYTES bytes.
[[nodiscard]] bool wsmod_byte_pattern_parse(const char* text, WSModBytePattern* out);

/// Call before writing a pattern's bytes to memory: a pattern with wildcards cannot be written.
///
/// @param pattern  The pattern to check.
/// @return True if every byte is concrete (contains no "??").
[[nodiscard]] bool wsmod_byte_pattern_is_concrete(const WSModBytePattern* pattern);

/// Call to check whether memory holds the bytes a pattern describes. Wildcard positions match anything.
///
/// @param pattern  The pattern to match.
/// @param actual   Bytes to compare; at least `pattern->len` must be readable.
/// @return True if `actual[0..pattern->len)` equals the pattern at every non-wildcard position.
[[nodiscard]] bool wsmod_byte_pattern_match(const WSModBytePattern* pattern, const uint8_t* actual);

#endif
