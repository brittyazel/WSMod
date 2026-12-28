// options - the event_tracer feature's settings: the [event_tracer] section of wsmod/diagnostics.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new diagnostics.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_EVENT_TRACER_OPTIONS_H
#define WSMOD_EVENT_TRACER_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The keys of the [event_tracer] section, ending with a nullptr.
extern const char* const WSMOD_EVENT_TRACER_KEYS[];

/// The settings read from the [event_tracer] section.
typedef struct {
    bool log_messages; ///< Log every server message, even those that fire no event.
    bool messages_only; ///< Log only events fired while a server message is handled.
} WSModEventTracerOptions;

/// The comment written above the [event_tracer] line in a new diagnostics.ini.
#define WSMOD_EVENT_TRACER_DESCRIPTION \
    "# Off by default. A diagnostic for mapping the protocol: every Lua event the game fires is written to\n" \
    "# wsmod.log with the number of the server message being handled when it fired. Changes nothing about the game.\n" \
    "# What others write in the chat can be in it: think of that before you give the log to anybody.\n"

/// The text of the [event_tracer] section for a new diagnostics.ini, without the [event_tracer] line. It reads back as
/// the defaults; a test checks that.
#define WSMOD_EVENT_TRACER_DEFAULT_SETTINGS \
    "# also log every server message, even those that fire no event (a lot of lines)\n" \
    "log_messages = no\n" \
    "# log only events fired while a server message is handled, leaving out those from the interface and timers\n" \
    "messages_only = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [event_tracer] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_event_tracer_options_read(const WSModIniSection* section, WSModEventTracerOptions* out,
                                                   char* err, size_t err_size);

#endif
