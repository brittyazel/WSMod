// options - the packet_probe feature's settings: the [packet_probe] section of wsmod/diagnostics.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new diagnostics.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PACKET_PROBE_OPTIONS_H
#define WSMOD_PACKET_PROBE_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// `dump_first` when it is not set.
#define WSMOD_PACKET_PROBE_DEFAULT_DUMP_FIRST 12
/// The largest `dump_first` accepted (the smallest is 0).
#define WSMOD_PACKET_PROBE_MAX_DUMP_FIRST 1000

/// The keys of the [packet_probe] section, ending with a nullptr.
extern const char* const WSMOD_PACKET_PROBE_KEYS[];

/// The settings read from the [packet_probe] section.
typedef struct {
    bool log_ids; ///< Log the number of every message received.
    uint32_t dump_first; ///< How many of the first messages to write the raw bytes of.
} WSModPacketProbeOptions;

/// The comment written above the [packet_probe] line in a new diagnostics.ini.
#define WSMOD_PACKET_PROBE_DESCRIPTION \
    "# Off by default. A diagnostic: learns how a message from the server reaches the game's code. The first few\n" \
    "# messages' raw bytes are written to wsmod.log. Changes nothing about the game.\n"

/// The text of the [packet_probe] section for a new diagnostics.ini, without the [packet_probe] line. It reads back as
/// the defaults; a test checks that.
#define WSMOD_PACKET_PROBE_DEFAULT_SETTINGS \
    "# how many of the first messages to write the raw bytes of (0-" \
    WSMOD_INI_TEXT(WSMOD_PACKET_PROBE_MAX_DUMP_FIRST) ")\n" \
    "dump_first = " WSMOD_INI_TEXT(WSMOD_PACKET_PROBE_DEFAULT_DUMP_FIRST) "\n" \
    "# also log the number of every message received, with the addresses it was handed (a lot of lines)\n" \
    "log_ids = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [packet_probe] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_packet_probe_options_read(const WSModIniSection* section, WSModPacketProbeOptions* out,
                                                   char* err, size_t err_size);

#endif
