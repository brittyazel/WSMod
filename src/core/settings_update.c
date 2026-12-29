// settings_update.c - what an update of WSMod's settings files keeps (see settings_update.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "settings_update.h"

#include "../utils/text.h"
#include "../utils/version.h"

#include <string.h>

/// The first line's start, before the version.
#define TAG "# WSMod "

/// Takes the word after TAG on the first line, if it starts with a digit.
bool wsmod_settings_update_version(const char* text, char* out, const size_t out_size) {
    if (out_size == 0) {
        return false;
    }
    out[0] = '\0';
    if (strncmp(text, TAG, sizeof TAG - 1) != 0) {
        return false;
    }
    const char* start = text + sizeof TAG - 1;
    if (*start < '0' || *start > '9') {
        return false;
    }
    size_t length = 0;
    while (start[length] && start[length] != ' ' && start[length] != '\t' && start[length] != '\r' &&
        start[length] != '\n') {
        length++;
    }
    if (length >= out_size) {
        return false;
    }
    memcpy(out, start, length);
    out[length] = '\0';
    return true;
}

/// Keeps the value unless a changed default of the key applies to `version` and the value is that old default.
bool wsmod_settings_update_keeps(const WSModFeature* feature, const char* key, const char* value,
                                 const char* version) {
    for (const WSModDefaultChange* change = feature->changed_defaults; change && change->version; change++) {
        if (wsmod_text_compare_nocase(change->key, key) == 0 &&
            wsmod_version_compare(version, change->version) < 0 &&
            wsmod_text_compare_nocase(change->value, value) == 0) {
            return false;
        }
    }
    return true;
}
