// options - the winhttp_timeout feature's settings: the [winhttp_timeout] section of wsmod/settings.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new settings.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WINHTTP_TIMEOUT_OPTIONS_H
#define WSMOD_WINHTTP_TIMEOUT_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// `timeout_ms` when it is not set.
#define WSMOD_WINHTTP_TIMEOUT_DEFAULT_TIMEOUT_MS 10000
/// The smallest `timeout_ms` accepted.
#define WSMOD_WINHTTP_TIMEOUT_MIN_TIMEOUT_MS 1000
/// The largest `timeout_ms` accepted.
#define WSMOD_WINHTTP_TIMEOUT_MAX_TIMEOUT_MS 600000

/// The keys of the [winhttp_timeout] section, ending with a nullptr.
extern const char* const WSMOD_WINHTTP_TIMEOUT_KEYS[];

/// The settings read from the [winhttp_timeout] section.
typedef struct {
    uint32_t timeout_ms; ///< How long a request may take to connect, send or receive, in milliseconds.
    bool log_requests; ///< Log every connection and request.
} WSModWinhttpTimeoutOptions;

/// The comment written above the [winhttp_timeout] line in a new settings.ini.
#define WSMOD_WINHTTP_TIMEOUT_DESCRIPTION \
    "# Off by default. The game waits for its web requests (asset downloads) with no time limit, so one that\n" \
    "# is never answered can freeze the game, for example when quitting. This gives each request a time limit.\n"

/// The text of the [winhttp_timeout] section for a new settings.ini, without the [winhttp_timeout] line. It reads
/// back as the defaults; a test checks that.
#define WSMOD_WINHTTP_TIMEOUT_DEFAULT_SETTINGS \
    "# how long, in milliseconds, a request may take to connect, send or receive before it fails (" \
    WSMOD_INI_TEXT(WSMOD_WINHTTP_TIMEOUT_MIN_TIMEOUT_MS) "-" \
    WSMOD_INI_TEXT(WSMOD_WINHTTP_TIMEOUT_MAX_TIMEOUT_MS) ")\n" \
    "timeout_ms = " WSMOD_INI_TEXT(WSMOD_WINHTTP_TIMEOUT_DEFAULT_TIMEOUT_MS) "\n" \
    "# log every connection's host and port and every request's verb and path, to see which one is not answered\n" \
    "log_requests = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [winhttp_timeout] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_winhttp_timeout_options_read(const WSModIniSection* section,
                                                      WSModWinhttpTimeoutOptions* out, char* err, size_t err_size);

#endif
