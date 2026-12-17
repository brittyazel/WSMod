// options.c - reading the [winhttp_timeout] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_WINHTTP_TIMEOUT_KEYS[] = {"timeout_ms", "log_requests", nullptr};

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_winhttp_timeout_options_read(const WSModIniSection* section, WSModWinhttpTimeoutOptions* out, char* err,
                                        const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->timeout_ms = WSMOD_WINHTTP_TIMEOUT_DEFAULT_TIMEOUT_MS;
    return wsmod_ini_section_uint(section, "timeout_ms", WSMOD_WINHTTP_TIMEOUT_MIN_TIMEOUT_MS,
                                  WSMOD_WINHTTP_TIMEOUT_MAX_TIMEOUT_MS, &out->timeout_ms, err, err_size) &&
        wsmod_ini_section_flag(section, "log_requests", &out->log_requests, err, err_size);
}
