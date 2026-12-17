// options.c - reading the [url_mapper] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <stdio.h>
#include <string.h>

const char* const WSMOD_URL_MAPPER_KEYS[] = {
        "replace", "replace_2", "replace_3", "replace_4", "replace_5", "replace_6", "replace_7", "replace_8",
        "replace_9", "replace_10", "replace_11", "replace_12", nullptr
    };

/// Reads replace, replace_2 ... replace_12 in that order, skipping the ones not set or empty, and checks each rule:
/// an arrow between two texts that fit, and new text no longer than the old.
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
        if (to_length > from_length) {
            snprintf(err, err_size, "line %u: %s: the new text is %u characters, longer than the old text (%u); "
                     "it has to fit in the same space", line, WSMOD_URL_MAPPER_KEYS[r], (unsigned)to_length,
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
