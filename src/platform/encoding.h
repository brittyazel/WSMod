// encoding - text conversion between the loader's UTF-8 and Windows' UTF-16
//
// The loader keeps its configuration as UTF-8; Windows command lines are UTF-16.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ENCODING_H
#define WSMOD_ENCODING_H

#include <stddef.h>
#include <wchar.h>

// Converts the NUL-terminated UTF-8 `utf8` to UTF-16 in `out` (room for `out_count` characters
// including the terminator). False if it does not fit.
[[nodiscard]] bool wsmod_encoding_utf8_to_wide(const char* utf8, wchar_t* out, size_t out_count);

#endif
