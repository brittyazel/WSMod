// cmdline_supply.c - the custom_server rule
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "cmdline_supply.h"

#include "../../utils/cmdline.h"

#include <string.h> // IWYU pragma: keep

/// The line being made.
typedef struct {
    wchar_t* text;
    size_t size; ///< Room in it, in characters, including the terminator.
    size_t used;
    bool fits; ///< All of it has so far.
} Line;

/// The first /auth of a line.
typedef struct {
    const wchar_t* at; ///< Where it starts; the line's end if there is none.
    const wchar_t* server; ///< What follows it, with any quotes.
    const wchar_t* end; ///< The end of that.
    bool named; ///< There is a server, and not only a pair of quotes.
} Auth;

/// Adds words to a line, with a space before them if they are not the first. Whitespace at their end is left out.
///
/// @param line   The line.
/// @param begin  Where they start.
/// @param end    Where they end. Nothing is added if there are none.
static void add(Line* line, const wchar_t* begin, const wchar_t* end) {
    while (end > begin && (end[-1] == L' ' || end[-1] == L'\t')) {
        end--;
    }
    const size_t length = (size_t)(end - begin);
    const size_t space = line->used > 0 ? 1 : 0;
    if (length == 0) {
        return;
    }
    if (line->used + space + length + 1 > line->size) {
        line->fits = false;
        return;
    }
    if (space) {
        line->text[line->used] = L' ';
        line->used++;
    }
    memcpy(line->text + line->used, begin, length * sizeof *begin);
    line->used += length;
    line->text[line->used] = L'\0';
}

/// Adds a whole text to a line (see add).
///
/// @param line  The line.
/// @param text  The text.
static void add_text(Line* line, const wchar_t* text) {
    add(line, text, text + wcslen(text));
}

/// Finds a line's /auth.
///
/// @param line  The line.
/// @return It.
static Auth find_auth(const wchar_t* line) {
    const wchar_t* word = wsmod_cmdline_skip_space(line);
    while (*word) {
        const wchar_t* word_end = wsmod_cmdline_word_end(word);
        if (wsmod_cmdline_is_switch_named(word, word_end, L"auth")) {
            const wchar_t* server = wsmod_cmdline_skip_space(word_end);
            const wchar_t* contents;
            size_t length;
            (void)wsmod_cmdline_first_word(server, &contents, &length);
            const Auth found = {
                    .at = word, .server = server, .end = wsmod_cmdline_word_end(server), .named = length > 0
                };
            return found;
        }
        word = wsmod_cmdline_skip_space(word_end);
    }
    const Auth none = {.at = word, .server = word, .end = word};
    return none;
}

/// Whether a line has the same switch as a word of another.
///
/// @param line  The line.
/// @param word  The word's start.
/// @param end   Its end.
/// @return True if so; false too if the word is not a switch.
static bool has_switch_of(const wchar_t* line, const wchar_t* word, const wchar_t* end) {
    wchar_t name[32] = {};
    const size_t length = (size_t)(end - word);
    if (length < 2 || length > sizeof name / sizeof name[0] || !wsmod_cmdline_is_switch(word, length)) {
        return false; // none that the game has is as long
    }
    for (size_t i = 1; i < length; i++) {
        const wchar_t letter = word[i];
        name[i - 1] = letter >= L'A' && letter <= L'Z' ? (wchar_t)(letter - L'A' + L'a') : letter;
    }
    return wsmod_cmdline_find_switch(line, name, nullptr, nullptr);
}

/// Adds the settings' switches, each with what follows it, that the typed line lacks. /auth is there already.
///
/// @param line           The line being made.
/// @param typed          The typed line.
/// @param wanted         The settings' arguments.
/// @param servers_given  The other two servers are there already too.
static void add_missing(Line* line, const wchar_t* typed, const wchar_t* wanted, const bool servers_given) {
    const wchar_t* word = wsmod_cmdline_skip_space(wanted);
    while (*word) {
        const wchar_t* word_end = wsmod_cmdline_word_end(word);
        const wchar_t* end = word_end;
        const wchar_t* next = wsmod_cmdline_skip_space(end);
        while (*next && !wsmod_cmdline_is_switch(next, 1)) {
            end = wsmod_cmdline_word_end(next);
            next = wsmod_cmdline_skip_space(end);
        }
        const bool is_server = wsmod_cmdline_is_switch_named(word, word_end, L"authnc") ||
            wsmod_cmdline_is_switch_named(word, word_end, L"patcher");
        if (!wsmod_cmdline_is_switch_named(word, word_end, L"auth") && !(is_server && servers_given) &&
            !has_switch_of(typed, word, word_end)) {
            add(line, word, end);
        }
        word = next;
    }
}

/// Makes each word that starts with a Unicode dash start with '-'.
///
/// @param line  The line.
static void make_dashes_plain(wchar_t* line) {
    for (wchar_t* cursor = line; *cursor;) {
        cursor += wsmod_cmdline_skip_space(cursor) - cursor;
        const size_t length = (size_t)(wsmod_cmdline_word_end(cursor) - cursor);
        wchar_t* first = *cursor == L'"' ? cursor + 1 : cursor;
        if (*first == 0x2013 || *first == 0x2014) {
            *first = L'-';
        }
        cursor += length;
    }
}

/// By its first /auth.
bool wsmod_cmdline_names_server(const wchar_t* line) {
    return find_auth(line).named;
}

/// The server first, then what is missing, then the typed line without its /auth.
bool wsmod_cmdline_supply(const wchar_t* in, const wchar_t* wanted, wchar_t* out, const size_t out_count) {
    Line line = {.text = out, .size = out_count, .fits = true};
    const wchar_t* typed = wsmod_cmdline_skip_space(in);
    if (*typed == L'\0') {
        add_text(&line, wanted);
        return line.fits;
    }
    const Auth given = find_auth(typed);
    const Auth set = find_auth(wanted);
    const Auth* auth = given.named ? &given : &set;
    add_text(&line, L"/auth");
    add(&line, auth->server, auth->end);
    if (given.named) {
        static const wchar_t* const OTHER_SERVERS[] = {L"/authNc", L"/patcher"};
        for (size_t i = 0; i < sizeof OTHER_SERVERS / sizeof OTHER_SERVERS[0]; i++) {
            const wchar_t* name = OTHER_SERVERS[i];
            if (!has_switch_of(typed, name, name + wcslen(name))) {
                add_text(&line, name);
                add(&line, given.server, given.end);
            }
        }
    }
    add_missing(&line, typed, wanted, given.named);
    add(&line, typed, given.at);
    add_text(&line, wsmod_cmdline_skip_space(given.end));
    if (line.fits) {
        make_dashes_plain(out);
    }
    return line.fits;
}
