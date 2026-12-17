// options.c - reading the [sender_tracer] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_SENDER_TRACER_KEYS[] = {"stack", nullptr};

/// Starts from the default (off) and reads the key if it is set.
bool wsmod_sender_tracer_options_read(const WSModIniSection* section, WSModSenderTracerOptions* out, char* err,
                                      const size_t err_size) {
    memset(out, 0, sizeof *out);
    return wsmod_ini_section_flag(section, "stack", &out->stack, err, err_size);
}
