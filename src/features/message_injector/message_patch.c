// message_patch.c - parse and apply byte edits
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "message_patch.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/// Value of one hex digit, or -1.
///
/// @param c  The character.
/// @return 0 to 15, or -1 if `c` is not a hex digit.
static int hex_value(const char c) {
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

/// Reads one edit such as `0x10=2a000000` (no commas, no surrounding spaces).
///
/// @param text      The edit's text.
/// @param edit      Receives the edit.
/// @param err       Receives a message on failure.
/// @param err_size  Size of `err`.
/// @return False if the text has a mistake.
static bool parse_edit(const char* text, WSModPatchEdit* edit, char* err, const size_t err_size) {
    char* end = nullptr;
    const unsigned long offset = strtoul(text, &end, 0);
    if (end == text || *end != '=' || offset > 0xffff) {
        snprintf(err, err_size, "expected offset=bytes, got: %s", text);
        return false;
    }
    edit->offset = (uint32_t)offset;
    edit->length = 0;
    for (const char* p = end + 1; *p; p += 2) {
        const int high = hex_value(p[0]);
        const int low = high < 0 ? -1 : hex_value(p[1]);
        if (low < 0 || edit->length >= WSMOD_PATCH_MAX_EDIT_BYTES) {
            snprintf(err, err_size, "bytes must be 1 to %llu whole bytes of hex digits: %s",
                     (unsigned long long)WSMOD_PATCH_MAX_EDIT_BYTES, text);
            return false;
        }
        edit->bytes[edit->length++] = (uint8_t)(high << 4 | low);
    }
    if (edit->length == 0) {
        snprintf(err, err_size, "no bytes after the equals sign: %s", text);
        return false;
    }
    return true;
}

/// Splits the text at commas, trims each piece, and parses it.
bool wsmod_message_patch_parse(const char* text, WSModMessagePatch* out, char* err, const size_t err_size) {
    out->count = 0;
    const char* p = text;
    while (true) {
        while (isspace((unsigned char)*p)) {
            p++;
        }
        const char* stop = strchr(p, ',');
        const char* end = stop ? stop : p + strlen(p);
        while (end > p && isspace((unsigned char)end[-1])) {
            end--;
        }
        if (end > p) {
            char piece[64];
            if ((size_t)(end - p) >= sizeof piece) {
                snprintf(err, err_size, "an edit is too long");
                return false;
            }
            memcpy(piece, p, (size_t)(end - p));
            piece[end - p] = '\0';
            if (out->count >= WSMOD_PATCH_MAX_EDITS) {
                snprintf(err, err_size, "more than %llu edits", (unsigned long long)WSMOD_PATCH_MAX_EDITS);
                return false;
            }
            if (!parse_edit(piece, &out->edits[out->count], err, err_size)) {
                return false;
            }
            out->count++;
        }
        else if (stop) {
            snprintf(err, err_size, "an empty edit between commas");
            return false;
        }
        if (!stop) {
            return true;
        }
        p = stop + 1;
    }
}

/// Checks every edit fits, then writes them in order.
bool wsmod_message_patch_apply(const WSModMessagePatch* patch, uint8_t* buffer, const size_t size) {
    for (size_t i = 0; i < patch->count; i++) {
        if ((size_t)patch->edits[i].offset + patch->edits[i].length > size) {
            return false;
        }
    }
    for (size_t i = 0; i < patch->count; i++) {
        memcpy(buffer + patch->edits[i].offset, patch->edits[i].bytes, patch->edits[i].length);
    }
    return true;
}
