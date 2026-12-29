// options - the packet_log feature's settings: the [packet_log] section of wsmod/diagnostics.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new diagnostics.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PACKET_LOG_OPTIONS_H
#define WSMOD_PACKET_LOG_OPTIONS_H

#include "number_list.h"

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// `dump_bytes` when it is not set.
#define WSMOD_PACKET_LOG_DEFAULT_DUMP_BYTES 32
/// The largest `dump_bytes` accepted (the smallest is 0).
#define WSMOD_PACKET_LOG_MAX_DUMP_BYTES 1024
/// `limit` when it is not set, in packets.
#define WSMOD_PACKET_LOG_DEFAULT_LIMIT 500
/// The smallest `limit` accepted.
#define WSMOD_PACKET_LOG_MIN_LIMIT 1
/// The largest `limit` accepted.
#define WSMOD_PACKET_LOG_MAX_LIMIT 1000000
/// How much of a packet whose number is in the `full` list is shown, in bytes.
#define WSMOD_PACKET_LOG_MAX_FULL_BYTES 65536

/// The keys of the [packet_log] section, ending with a nullptr.
extern const char* const WSMOD_PACKET_LOG_KEYS[];

/// The settings read from the [packet_log] section.
typedef struct {
    bool incoming; ///< Log what the game receives.
    bool outgoing; ///< Log what the game sends.
    uint32_t dump_bytes; ///< How many bytes of each packet to show.
    uint32_t limit; ///< Stop after this many packets, both directions together.
    bool log_keys; ///< Write each connection's key the first time it is used.
    bool unwrap; ///< For the client's bundle packet, log the message inside it.
    WSModNumberList full; ///< Message numbers shown in full.
    WSModNumberList skip; ///< Message numbers left out.
} WSModPacketLogOptions;

/// The comment written above the [packet_log] line in a new diagnostics.ini.
#define WSMOD_PACKET_LOG_DESCRIPTION \
    "# Off by default. A diagnostic for mapping the protocol: every packet the game receives (decrypted) or sends\n" \
    "# (before encryption) is written to wsmod.log with its number and first bytes, and each connection's key is\n" \
    "# written once. Changes nothing about the game. The log then holds your chat, your mail, and the keys of your\n" \
    "# connections for all to read: do not give it to anybody.\n"

/// The text of the [packet_log] section for a new diagnostics.ini, without the [packet_log] line. It reads back as the
/// defaults; a test checks that.
#define WSMOD_PACKET_LOG_DEFAULT_SETTINGS \
    "# log what the game receives\n" \
    "incoming = yes\n" \
    "# log what the game sends\n" \
    "outgoing = yes\n" \
    "# how many bytes of each packet to show (0-" WSMOD_INI_TEXT(WSMOD_PACKET_LOG_MAX_DUMP_BYTES) ")\n" \
    "dump_bytes = " WSMOD_INI_TEXT(WSMOD_PACKET_LOG_DEFAULT_DUMP_BYTES) "\n" \
    "# stop after this many packets, both directions together (" WSMOD_INI_TEXT(WSMOD_PACKET_LOG_MIN_LIMIT) "-" \
    WSMOD_INI_TEXT(WSMOD_PACKET_LOG_MAX_LIMIT) ")\n" \
    "limit = " WSMOD_INI_TEXT(WSMOD_PACKET_LOG_DEFAULT_LIMIT) "\n" \
    "# write each connection's key the first time it is used\n" \
    "log_keys = yes\n" \
    "# for the client's bundle packet (0x038c), log the message inside it instead of the bundle\n" \
    "unwrap = yes\n" \
    "# message numbers to show in full (up to " WSMOD_INI_TEXT(WSMOD_PACKET_LOG_MAX_FULL_BYTES) \
    " bytes), comma separated, e.g. 0x0111, 0x098b\n" \
    "full =\n" \
    "# message numbers to leave out, e.g. the most frequent ones: 0x0262, 0x037f\n" \
    "skip =\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [packet_log] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_packet_log_options_read(const WSModIniSection* section, WSModPacketLogOptions* out,
                                                 char* err, size_t err_size);

#endif
