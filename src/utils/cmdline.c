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
        cursor++;
        const wchar_t* end = cursor;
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

/// A switch starts with '/', '-', or an en or em dash, as Unicode or as Windows-1252.
bool wsmod_cmdline_is_switch(const wchar_t* word, const size_t length) {
    if (length == 0) {
        return false;
    }
    const wchar_t first = word[0];
    const bool long_dash = first == 0x2013 || first == 0x2014; // in Unicode
    const bool long_dash_1252 = first == 0x96 || first == 0x97; // in Windows-1252
    return first == L'/' || first == L'-' || long_dash || long_dash_1252;
}

/// The switches whose next word is a secret (the game's parser, FUN_14000ac90), in lower case.
static const wchar_t* const SECRET_SWITCHES[] = {L"password", L"authtoken"};

/// Goes on to the first whitespace outside quotes.
const wchar_t* wsmod_cmdline_word_end(const wchar_t* word) {
    const wchar_t* cursor = word;
    bool quoted = false;
    bool escaped = false;
    for (; *cursor && (quoted || !is_space(*cursor)); cursor++) {
        if (*cursor == L'"' && !escaped) {
            quoted = !quoted;
        }
        escaped = *cursor == L'\\' && !escaped;
    }
    return cursor;
}

/// Letter by letter, past the quotes.
bool wsmod_cmdline_is_switch_named(const wchar_t* word, const wchar_t* end, const wchar_t* name) {
    bool in_name = false; // past the character that makes it a switch
    for (; word < end; word++) {
        if (*word == L'"') {
            continue;
        }
        if (!in_name) {
            if (!wsmod_cmdline_is_switch(word, 1)) {
                return false;
            }
            in_name = true;
            continue;
        }
        const wchar_t lower = *word >= L'A' && *word <= L'Z' ? (wchar_t)(*word - L'A' + L'a') : *word;
        if (*name == L'\0' || lower != *name) {
            return false;
        }
        name++;
    }
    return in_name && *name == L'\0';
}

/// Word by word; the one after it as the first word of what is left.
bool wsmod_cmdline_find_switch(const wchar_t* line, const wchar_t* name, const wchar_t** begin, size_t* length) {
    for (const wchar_t* word = wsmod_cmdline_skip_space(line); *word;) {
        const wchar_t* end = wsmod_cmdline_word_end(word);
        if (wsmod_cmdline_is_switch_named(word, end, name)) {
            const wchar_t* value;
            size_t value_length;
            (void)wsmod_cmdline_first_word(end, &value, &value_length);
            if (begin) {
                *begin = value;
            }
            if (length) {
                *length = value_length;
            }
            return true;
        }
        word = wsmod_cmdline_skip_space(end);
    }
    return false;
}

/// Copies word by word with the whitespace between, or *** for a word that follows a secret's switch.
void wsmod_cmdline_hide_secrets(const wchar_t* line, wchar_t* out, const size_t out_size) {
    static const wchar_t HIDDEN[] = L"***";
    size_t used = 0;
    bool secret = false; // the next word is one
    while (*line) {
        const wchar_t* word = wsmod_cmdline_skip_space(line);
        const wchar_t* end = wsmod_cmdline_word_end(word);
        for (; line < word && used + 1 < out_size; line++) {
            out[used] = *line;
            used++;
        }
        const wchar_t* from = secret ? HIDDEN : word;
        const wchar_t* to = secret ? HIDDEN + wcslen(HIDDEN) : end;
        for (; word < end && from < to && used + 1 < out_size; from++) {
            out[used] = *from;
            used++;
        }
        const bool hidden = secret;
        secret = false;
        for (size_t i = 0; !hidden && i < sizeof SECRET_SWITCHES / sizeof SECRET_SWITCHES[0]; i++) {
            secret = secret || wsmod_cmdline_is_switch_named(word, end, SECRET_SWITCHES[i]);
        }
        line = end;
    }
    out[used] = L'\0';
}
