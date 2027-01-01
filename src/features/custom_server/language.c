// language.c - the custom_server rule for a language whose files are not installed (see language.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "language.h"

#include "../../utils/cmdline.h"

#include <string.h>

const char* const WSMOD_LANGUAGES[WSMOD_LANGUAGE_COUNT] = {"en", "de", "fr", "zh"};

/// Tells whether a word is a language's code, without regard to letter case, as the game compares them.
///
/// @param word      The word's start.
/// @param length    Its length.
/// @param language  The code, in lower case.
/// @return True if it is.
static bool is_language(const wchar_t* word, const size_t length, const char* language) {
    if (length != strlen(language)) {
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        const wchar_t letter = word[i];
        const wchar_t lower = letter >= L'A' && letter <= L'Z' ? (wchar_t)(letter - L'A' + L'a') : letter;
        if (lower != (wchar_t)language[i]) {
            return false;
        }
    }
    return true;
}

/// The first one installed, unless the one asked for is.
const char* wsmod_language_instead(const wchar_t* line, const bool* installed) {
    const wchar_t* asked = L"";
    size_t asked_length = 0;
    (void)wsmod_cmdline_find_switch(line, L"lang", &asked, &asked_length);
    size_t wanted = 0; // the game's default, for none and for one it does not know
    for (size_t i = 0; i < WSMOD_LANGUAGE_COUNT; i++) {
        if (is_language(asked, asked_length, WSMOD_LANGUAGES[i])) {
            wanted = i;
        }
    }
    if (installed[wanted]) {
        return nullptr;
    }
    for (size_t i = 0; i < WSMOD_LANGUAGE_COUNT; i++) {
        if (installed[i]) {
            return WSMOD_LANGUAGES[i];
        }
    }
    return nullptr;
}

/// The line up to the switch, the language, and what comes after the old one.
bool wsmod_language_set(const wchar_t* line, const char* language, wchar_t* out, const size_t out_count) {
    const wchar_t* line_end = line + wcslen(line);
    const wchar_t* head_end = line_end; // the end of what stays before the language
    const wchar_t* tail = line_end; // the start of what stays after it
    const wchar_t* added = L" /lang ";
    for (const wchar_t* word = wsmod_cmdline_skip_space(line); *word;) {
        const wchar_t* word_end = wsmod_cmdline_word_end(word);
        const wchar_t* next = wsmod_cmdline_skip_space(word_end);
        if (wsmod_cmdline_is_switch_named(word, word_end, L"lang")) {
            const bool has_value = *next && !wsmod_cmdline_is_switch(next, 1);
            head_end = word_end;
            tail = has_value ? wsmod_cmdline_word_end(next) : word_end;
            added = L" ";
            break;
        }
        word = next;
    }

    const size_t head_length = (size_t)(head_end - line);
    const size_t added_length = wcslen(added);
    const size_t language_length = strlen(language);
    const size_t tail_length = (size_t)(line_end - tail);
    if (head_length + added_length + language_length + tail_length + 1 > out_count) {
        return false;
    }
    wmemcpy(out, line, head_length);
    wchar_t* cursor = out + head_length;
    wmemcpy(cursor, added, added_length);
    cursor += added_length;
    for (size_t i = 0; i < language_length; i++) {
        cursor[i] = (wchar_t)language[i];
    }
    cursor += language_length;
    wmemcpy(cursor, tail, tail_length + 1); // with the terminator
    return true;
}
