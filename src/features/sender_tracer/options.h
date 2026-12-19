// options - the sender_tracer feature's settings: the [sender_tracer] section of wsmod/diagnostics.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new diagnostics.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SENDER_TRACER_OPTIONS_H
#define WSMOD_SENDER_TRACER_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The keys of the [sender_tracer] section, ending with a nullptr.
extern const char* const WSMOD_SENDER_TRACER_KEYS[];

/// The settings read from the [sender_tracer] section.
typedef struct {
    bool stack; ///< Also log each message's whole call stack.
} WSModSenderTracerOptions;

/// The comment written above the [sender_tracer] line in a new diagnostics.ini.
#define WSMOD_SENDER_TRACER_DESCRIPTION \
    "# Off by default. A diagnostic for mapping the protocol: every message the game sends to the server is written\n" \
    "# to wsmod.log with its number and where in the game's code it was sent from. Changes nothing about the game.\n"

/// The text of the [sender_tracer] section for a new diagnostics.ini, without the [sender_tracer] line. It reads back
/// as the defaults; a test checks that.
#define WSMOD_SENDER_TRACER_DEFAULT_SETTINGS \
    "# also write the whole call stack of each message, to see which part of the interface sent it (long lines)\n" \
    "stack = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [sender_tracer] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_sender_tracer_options_read(const WSModIniSection* section, WSModSenderTracerOptions* out,
                                                    char* err, size_t err_size);

#endif
