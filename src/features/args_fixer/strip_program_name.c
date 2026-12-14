// strip_program_name.c - the args_fixer rule
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "strip_program_name.h"

#include "../../utils/cmdline.h"

#include <string.h> // IWYU pragma: keep

/// Drops the first word unless it is a switch.
bool wsmod_strip_program_name(const wchar_t* original, wchar_t* out, const size_t out_count) {
    const wchar_t* word;
    size_t length;
    const wchar_t* rest = wsmod_cmdline_first_word(original, &word, &length);
    if (wsmod_cmdline_is_switch(word, length)) {
        rest = wsmod_cmdline_skip_space(original); // no program name: keep the line as it is
    }
    else {
        rest = wsmod_cmdline_skip_space(rest);
    }
    const size_t count = wcslen(rest);
    if (count + 1 > out_count) {
        return false;
    }
    memcpy(out, rest, (count + 1) * sizeof(wchar_t));
    return true;
}
