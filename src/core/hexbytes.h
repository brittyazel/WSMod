/*
 * hexbytes - parse byte patterns such as "48 89 5C 24 ?? 57".
 *
 * Pure C (no Windows headers) so it can be unit-tested on the host.
 * "??" marks a wildcard byte: it matches anything. Wildcards are used for
 * bytes that the Windows loader rewrites (relocated absolute addresses).
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_HEXBYTES_H
#define WSMOD_HEXBYTES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WSMOD_MAX_PATTERN_BYTES 64

typedef struct {
    uint8_t bytes[WSMOD_MAX_PATTERN_BYTES];
    uint8_t mask[WSMOD_MAX_PATTERN_BYTES]; /* 0xFF = must match, 0x00 = wildcard */
    size_t  len;
} WsmodBytes;

/* Parses `text`. Returns false (and leaves `out` unspecified) on any malformed
 * token, an empty pattern, or more than WSMOD_MAX_PATTERN_BYTES bytes. */
bool wsmod_bytes_parse(const char *text, WsmodBytes *out);

/* True if every byte of `pattern` is concrete (contains no "??"). */
bool wsmod_bytes_is_concrete(const WsmodBytes *pattern);

/* True if `actual[0..pattern->len)` equals the pattern, ignoring wildcards. */
bool wsmod_bytes_match(const WsmodBytes *pattern, const uint8_t *actual);

#endif
