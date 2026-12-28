// cmdline_supply.c - the custom_server rule
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cmdline_supply.h"

#include "../../utils/cmdline.h"

#include <string.h> // IWYU pragma: keep

/// Supplies the wanted arguments unless the line has an /auth of its own.
bool wsmod_cmdline_supply(const wchar_t* in, const wchar_t* wanted, wchar_t* out, const size_t out_count) {
    const wchar_t* rest = wsmod_cmdline_skip_space(in);
    const size_t wanted_length = wcslen(wanted);
    const size_t rest_length = wcslen(rest);
    const bool given = wsmod_cmdline_find_switch(rest, L"auth", nullptr, nullptr);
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
