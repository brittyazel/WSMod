// encoding.c - text conversion between UTF-8 and UTF-16
//
// Wraps MultiByteToWideChar.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "encoding.h"

#include <windows.h>

// wsmod_encoding_utf8_to_wide: UTF-8 to UTF-16 (malformed bytes become U+FFFD, as Windows does by default).
bool wsmod_encoding_utf8_to_wide(const char* utf8, wchar_t* out, size_t out_count) {
    if (out_count == 0 || out_count > 0x7FFFFFFF) {
        return false;
    }
    return MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out, (int)out_count) != 0;
}
