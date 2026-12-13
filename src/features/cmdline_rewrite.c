// cmdline_rewrite.c - the command-line rewrite rules
//
// Implements wsmod_cmdline_rewrite (rules and examples in cmdline_rewrite.h). Pure C with no Windows API,
// so it is unit-tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cmdline_rewrite.h"

#include <string.h> // IWYU pragma: keep

/// Tells whether a character separates command-line words (a space or a tab).
///
/// @param c  The character.
/// @return True for a space or a tab.
static bool is_space(wchar_t c) {
    return c == L' ' || c == L'\t';
}

/// Reads the first token as CommandLineToArgvW reads argv[0]: "quoted" up to the closing quote,
/// otherwise up to whitespace.
///
/// @param p       The text to read from.
/// @param begin   Receives the start of the token's contents.
/// @param length  Receives the length of the token's contents.
/// @return The text after the token.
static const wchar_t* first_token(const wchar_t* p, const wchar_t** begin, size_t* length) {
    while (is_space(*p)) {
        p++;
    }
    if (*p == L'"') {
        const wchar_t* end = ++p;
        while (*end && *end != L'"') {
            end++;
        }
        *begin = p;
        *length = (size_t)(end - p);
        return *end ? end + 1 : end;
    }
    const wchar_t* end = p;
    while (*end && !is_space(*end)) {
        end++;
    }
    *begin = p;
    *length = (size_t)(end - p);
    return end;
}

/// Tells whether a token is "/auth" or "-auth", in any case.
///
/// @param token   Start of the token.
/// @param length  Length of the token.
/// @return True if it is the auth switch.
static bool is_auth_token(const wchar_t* token, size_t length) {
    static const wchar_t word[] = L"auth";
    if (length != 5 || (token[0] != L'/' && token[0] != L'-')) {
        return false;
    }
    for (size_t i = 0; i < 4; i++) {
        if ((token[i + 1] | 0x20) != word[i]) {
            return false;
        }
    }
    return true;
}

/// Copies a NUL-terminated string into `out`.
///
/// @param out        Receives the copy.
/// @param out_count  Room in `out`, in characters, including the terminator.
/// @param text       The string to copy.
/// @return False, writing nothing, if it does not fit.
static bool copy(wchar_t* out, size_t out_count, const wchar_t* text) {
    size_t n = wcslen(text);
    if (n + 1 > out_count) {
        return false;
    }
    memcpy(out, text, (n + 1) * sizeof(wchar_t));
    return true;
}

/// Works out the command line the game should see (rules and examples: see the top of this file).
bool wsmod_cmdline_rewrite(const wchar_t* original, const wchar_t* wanted, wchar_t* out, size_t out_count) {
    // Already starting with /auth: unchanged. Starting with a program name: the name is dropped; explicit
    // /auth arguments after it are used as given (normal command-line use works), otherwise `wanted` is
    // supplemented in front of any other extra arguments. `wanted` == NULL supplements nothing.
    const wchar_t* token;
    size_t length;

    const wchar_t* rest = first_token(original, &token, &length);
    if (is_auth_token(token, length)) {
        return copy(out, out_count, original); // retail form
    }

    // the first word is not /auth, so it is a program name (the normal Windows start): drop it
    while (is_space(*rest)) {
        rest++;
    }

    const wchar_t* next;
    size_t next_length;
    first_token(rest, &next, &next_length);
    if (is_auth_token(next, next_length)) {
        return copy(out, out_count, rest); // caller gave its own
    }

    // otherwise: our arguments first, then whatever else the caller passed
    // nothing to supplement with: leave a command line without /auth exactly as it was
    if (!wanted) {
        return copy(out, out_count, original);
    }

    size_t wanted_length = wcslen(wanted), rest_length = wcslen(rest);
    size_t total = wanted_length + (rest_length ? 1 + rest_length : 0) + 1;
    if (total > out_count) {
        return false;
    }

    memcpy(out, wanted, wanted_length * sizeof(wchar_t));
    out[wanted_length] = L'\0';
    if (rest_length) {
        out[wanted_length] = L' ';
        memcpy(out + wanted_length + 1, rest, (rest_length + 1) * sizeof(wchar_t));
    }
    return true;
}
