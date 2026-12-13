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

/// Call to convert UTF-8 text, such as a config value, to UTF-16 for a Windows API. Check the result: it
/// fails if the output buffer is too small.
///
/// @param utf8       NUL-terminated UTF-8 text.
/// @param out        Receives the UTF-16 text, NUL-terminated.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @return False if the result does not fit.
[[nodiscard]] bool wsmod_encoding_utf8_to_wide(const char* utf8, wchar_t* out, size_t out_count);

#endif
