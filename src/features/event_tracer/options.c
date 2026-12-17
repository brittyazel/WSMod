// options.c - reading the [event_tracer] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_EVENT_TRACER_KEYS[] = {"log_messages", "messages_only", nullptr};

/// Starts from the defaults (both off) and reads each key that is set over them.
bool wsmod_event_tracer_options_read(const WSModIniSection* section, WSModEventTracerOptions* out, char* err,
                                     const size_t err_size) {
    memset(out, 0, sizeof *out);
    return wsmod_ini_section_flag(section, "log_messages", &out->log_messages, err, err_size) &&
        wsmod_ini_section_flag(section, "messages_only", &out->messages_only, err, err_size);
}
