// cmdline_supply.c - the custom_server rule
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cmdline_supply.h"

#include "../../utils/cmdline.h"

#include <string.h> // IWYU pragma: keep

/// Tells whether a word is "/auth" or "-auth", in any case.
///
/// @param word    Start of the word.
/// @param length  Length of the word.
/// @return True if it is the auth switch.
static bool is_auth_word(const wchar_t* word, const size_t length) {
    static const wchar_t name[] = L"auth";
    if (length != 5 || (word[0] != L'/' && word[0] != L'-')) {
        return false;
    }
    for (size_t i = 0; i < 4; i++) {
        if ((word[i + 1] | 0x20) != name[i]) {
            return false;
        }
    }
    return true;
}

/// Supplies the wanted arguments unless the line starts with /auth.
bool wsmod_cmdline_supply(const wchar_t* in, const wchar_t* wanted, wchar_t* out, const size_t out_count) {
    const wchar_t* rest = wsmod_cmdline_skip_space(in);
    const wchar_t* word;
    size_t length;
    wsmod_cmdline_first_word(rest, &word, &length);

    const size_t wanted_length = wcslen(wanted);
    const size_t rest_length = wcslen(rest);
    const bool given = is_auth_word(word, length);
    const size_t total = given ? rest_length + 1 : wanted_length + (rest_length ? 1 + rest_length : 0) + 1;
    if (total > out_count) {
        return false;
    }
    if (given) {
        memcpy(out, rest, (rest_length + 1) * sizeof(wchar_t)); // the caller gave its own
        return true;
    }
    memcpy(out, wanted, wanted_length * sizeof(wchar_t));
    out[wanted_length] = L'\0';
    if (rest_length) {
        out[wanted_length] = L' ';
        memcpy(out + wanted_length + 1, rest, (rest_length + 1) * sizeof(wchar_t));
    }
    return true;
}
