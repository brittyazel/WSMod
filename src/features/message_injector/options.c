// options.c - reading the [message_injector] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char* const WSMOD_MESSAGE_INJECTOR_KEYS[] = {
        "id", "size", "deliver", "delay_seconds", "count", "patch", nullptr
    };

/// Reads `id`, a message number in decimal or 0x hex (0: none), if it is set.
///
/// @param section   The [message_injector] section.
/// @param out       Receives the number; left as it is if `id` is not set.
/// @param err       Receives a one-line message naming the line if the value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if it is set to something that is not a number from 0 to WSMOD_MESSAGE_INJECTOR_MAX_ID.
static bool read_id(const WSModIniSection* section, uint32_t* out, char* err, const size_t err_size) {
    unsigned line = 0;
    const char* text = wsmod_ini_section_get(section, "id", &line);
    if (!text) {
        return true;
    }
    char* end = nullptr;
    const unsigned long value = strtoul(text, &end, 0);
    if (end == text || *end != '\0' || value > WSMOD_MESSAGE_INJECTOR_MAX_ID) {
        snprintf(err, err_size, "line %u: id: expected a message number from 0 (none) to 0x%x: %s", line,
                 WSMOD_MESSAGE_INJECTOR_MAX_ID, text);
        return false;
    }
    *out = (uint32_t)value;
    return true;
}

/// Reads `patch`, the edits to make to the copy, if it is set.
///
/// @param section   The [message_injector] section.
/// @param out       Receives the edits; left as it is if `patch` is not set.
/// @param err       Receives a one-line message naming the line if the value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if it is set to something that is not a list of offset=bytes edits.
static bool read_patch(const WSModIniSection* section, WSModMessagePatch* out, char* err, const size_t err_size) {
    unsigned line = 0;
    const char* text = wsmod_ini_section_get(section, "patch", &line);
    if (!text) {
        return true;
    }
    char problem[160];
    if (!wsmod_message_patch_parse(text, out, problem, sizeof problem)) {
        snprintf(err, err_size, "line %u: patch: %s", line, problem);
        return false;
    }
    return true;
}

/// Starts from the defaults (no id, no patch) and reads each key that is set over them: the numbers and the flag
/// first, then `id` and `patch`.
bool wsmod_message_injector_options_read(const WSModIniSection* section, WSModMessageInjectorOptions* out, char* err,
                                         const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->size = WSMOD_MESSAGE_INJECTOR_DEFAULT_SIZE;
    out->delay_seconds = WSMOD_MESSAGE_INJECTOR_DEFAULT_DELAY_SECONDS;
    out->count = WSMOD_MESSAGE_INJECTOR_DEFAULT_COUNT;
    return wsmod_ini_section_flag(section, "deliver", &out->deliver, err, err_size) &&
        wsmod_ini_section_uint(section, "size", WSMOD_MESSAGE_INJECTOR_MIN_SIZE, WSMOD_MESSAGE_INJECTOR_MAX_SIZE,
                               &out->size, err, err_size) &&
        wsmod_ini_section_uint(section, "delay_seconds", 0, WSMOD_MESSAGE_INJECTOR_MAX_DELAY_SECONDS,
                               &out->delay_seconds, err, err_size) &&
        wsmod_ini_section_uint(section, "count", WSMOD_MESSAGE_INJECTOR_MIN_COUNT, WSMOD_MESSAGE_INJECTOR_MAX_COUNT,
                               &out->count, err, err_size) &&
        read_id(section, &out->id, err, err_size) &&
        read_patch(section, &out->patch, err, err_size);
}
