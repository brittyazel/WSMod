// cmdline.c - reading a Windows command line
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cmdline.h"

/// Tells whether a character separates command-line words (a space or a tab).
///
/// @param character  The character.
/// @return True for a space or a tab.
static bool is_space(const wchar_t character) {
    return character == L' ' || character == L'\t';
}

/// Skips leading whitespace.
const wchar_t* wsmod_cmdline_skip_space(const wchar_t* text) {
    while (is_space(*text)) {
        text++;
    }
    return text;
}

/// Reads the first word like CommandLineToArgvW reads argv[0].
const wchar_t* wsmod_cmdline_first_word(const wchar_t* cursor, const wchar_t** begin, size_t* length) {
    cursor = wsmod_cmdline_skip_space(cursor);
    if (*cursor == L'"') {
        const wchar_t* end = ++cursor;
        while (*end && *end != L'"') {
            end++;
        }
        *begin = cursor;
        *length = (size_t)(end - cursor);
        return *end ? end + 1 : end;
    }
    const wchar_t* end = cursor;
    while (*end && !is_space(*end)) {
        end++;
    }
    *begin = cursor;
    *length = (size_t)(end - cursor);
    return end;
}

/// A switch starts with '/', '-', or an en or em dash.
bool wsmod_cmdline_is_switch(const wchar_t* word, const size_t length) {
    if (length == 0) {
        return false;
    }
    const wchar_t first = word[0];
    return first == L'/' || first == L'-' || first == 0x2013 || first == 0x2014;
}
