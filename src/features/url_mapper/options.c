// options.c - reading the [url_mapper] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include "../../utils/cmdline.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

const char* const WSMOD_URL_MAPPER_KEYS[] = {
        "replace", "replace_2", "replace_3", "replace_4", "replace_5", "replace_6", "replace_7", "replace_8",
        "replace_9", "replace_10", "replace_11", "replace_12", nullptr
    };

/// Makes a rule's new text with something in the place of WSMOD_URL_MAPPER_SERVER.
///
/// @param to        The new text.
/// @param server    What to put there.
/// @param out       Receives it; nullptr to learn only how long it is.
/// @param out_size  Size of `out`, in bytes.
/// @return Its length without the terminator, whether or not it fits.
static size_t with_server(const char* to, const char* server, char* out, const size_t out_size) {
    static constexpr size_t MARK_LENGTH = sizeof WSMOD_URL_MAPPER_SERVER - 1;
    size_t length = 0;
    while (*to) {
        const bool is_mark = strncmp(to, WSMOD_URL_MAPPER_SERVER, MARK_LENGTH) == 0;
        const char* piece = is_mark ? server : to;
        const size_t piece_length = is_mark ? strlen(server) : 1;
        for (size_t i = 0; i < piece_length; i++) {
            if (out && length + 1 < out_size) {
                out[length] = piece[i];
            }
            length++;
        }
        to += is_mark ? MARK_LENGTH : 1;
    }
    if (out && out_size > 0) {
        out[length < out_size ? length : out_size - 1] = '\0';
    }
    return length;
}

/// Letters, digits and . - _ up to a port. An IPv6 address has more colons than one, and is none.
bool wsmod_url_mapper_server(const wchar_t* line, char* out, const size_t out_size) {
    out[0] = '\0';
    const wchar_t* word;
    size_t length;
    if (!wsmod_cmdline_find_switch(line, L"auth", &word, &length)) {
        return false;
    }
    size_t used = 0;
    while (used < length && word[used] != L':') {
        const wchar_t c = word[used];
        if (c > 0x7e || (!isalnum((int)c) && c != L'.' && c != L'-' && c != L'_') || used + 1 >= out_size) {
            out[0] = '\0';
            return false;
        }
        out[used] = (char)c;
        used++;
    }
    out[used] = '\0';
    for (size_t i = used + 1; i < length; i++) {
        if (word[i] < L'0' || word[i] > L'9') { // not a port
            out[0] = '\0';
            return false;
        }
    }
    return used > 0;
}

/// Each rule by itself: one that is short goes nowhere while the others lead to the server.
int wsmod_url_mapper_fill(WSModUrlMapperOptions* options, const char* server) {
    int nowhere = 0;
    for (int r = 0; r < options->rule_count; r++) {
        WSModUrlMapperRule* rule = &options->rules[r];
        if (!strstr(rule->to, WSMOD_URL_MAPPER_SERVER)) {
            continue;
        }
        const bool fits = server[0] && with_server(rule->to, server, nullptr, 0) <= strlen(rule->from);
        char filled[WSMOD_URL_MAPPER_MAX_RULE_TEXT];
        (void)with_server(rule->to, fits ? server : WSMOD_URL_MAPPER_NOWHERE, filled, sizeof filled);
        memcpy(rule->to, filled, sizeof filled);
        nowhere += !fits;
    }
    return nowhere;
}

/// Reads replace, replace_2 ... replace_12 in that order, skipping the ones not set or empty, and checks each rule:
/// an arrow between two texts that fit, and new text no longer than the old (with the shortest that can stand for the
/// server).
bool wsmod_url_mapper_options_read(const WSModIniSection* section, WSModUrlMapperOptions* out, char* err,
                                   const size_t err_size) {
    memset(out, 0, sizeof *out);
    for (int r = 0; r < WSMOD_URL_MAPPER_MAX_RULES; r++) {
        unsigned line = 0;
        const char* text = wsmod_ini_section_get(section, WSMOD_URL_MAPPER_KEYS[r], &line);
        if (!text || !text[0]) {
            continue; // not set, or empty: no rule
        }
        const char* arrow = strstr(text, " -> ");
        const size_t from_length = arrow ? (size_t)(arrow - text) : 0;
        const char* to = arrow ? arrow + 4 : "";
        const size_t to_length = strlen(to);
        if (!arrow || from_length == 0 || to_length == 0 || from_length >= WSMOD_URL_MAPPER_MAX_RULE_TEXT ||
            to_length >= WSMOD_URL_MAPPER_MAX_RULE_TEXT) {
            snprintf(err, err_size, "line %u: %s: expected old text -> new text, each 1 to %u characters", line,
                     WSMOD_URL_MAPPER_KEYS[r], (unsigned)(WSMOD_URL_MAPPER_MAX_RULE_TEXT - 1));
            return false;
        }
        const size_t least_length = with_server(to, WSMOD_URL_MAPPER_NOWHERE, nullptr, 0);
        if (least_length > from_length) {
            snprintf(err, err_size, "line %u: %s: the new text is %u characters, longer than the old text (%u); "
                     "it has to fit in the same space", line, WSMOD_URL_MAPPER_KEYS[r], (unsigned)least_length,
                     (unsigned)from_length);
            return false;
        }
        WSModUrlMapperRule* rule = &out->rules[out->rule_count++];
        memcpy(rule->from, text, from_length);
        rule->from[from_length] = '\0';
        memcpy(rule->to, to, to_length + 1);
    }
    return true;
}
