// options.c - reading the [packet_log] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <stdio.h>
#include <string.h>

const char* const WSMOD_PACKET_LOG_KEYS[] = {
        "incoming", "outgoing", "dump_bytes", "limit", "log_keys", "full", "skip", "unwrap",
        nullptr
    };

/// Reads a comma-separated list of message numbers; a key that is not set is an empty list.
///
/// @param section   The [packet_log] section.
/// @param key       The key: `full` or `skip`.
/// @param out       Receives the list.
/// @param err       Receives a one-line message naming the line if the value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if it is set to something that is not a list of numbers from 0 to 0xffff.
static bool read_list(const WSModIniSection* section, const char* key, WSModNumberList* out, char* err,
                      const size_t err_size) {
    const char* text = wsmod_ini_section_get(section, key, nullptr);
    char problem[160];
    if (!wsmod_number_list_parse(text, out, problem, sizeof problem)) {
        char at[64];
        wsmod_ini_section_where(section, key, at, sizeof at);
        snprintf(err, err_size, "%s: %s: %s", at, key, problem);
        return false;
    }
    return true;
}

/// Starts from the defaults (both directions, keys and unwrapping on, no lists) and reads each key that is set over
/// them.
bool wsmod_packet_log_options_read(const WSModIniSection* section, WSModPacketLogOptions* out, char* err,
                                   const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->incoming = true;
    out->outgoing = true;
    out->dump_bytes = WSMOD_PACKET_LOG_DEFAULT_DUMP_BYTES;
    out->limit = WSMOD_PACKET_LOG_DEFAULT_LIMIT;
    out->log_keys = true;
    out->unwrap = true;
    return wsmod_ini_section_flag(section, "incoming", &out->incoming, err, err_size) &&
        wsmod_ini_section_flag(section, "outgoing", &out->outgoing, err, err_size) &&
        wsmod_ini_section_flag(section, "log_keys", &out->log_keys, err, err_size) &&
        wsmod_ini_section_flag(section, "unwrap", &out->unwrap, err, err_size) &&
        read_list(section, "full", &out->full, err, err_size) &&
        read_list(section, "skip", &out->skip, err, err_size) &&
        wsmod_ini_section_uint(section, "dump_bytes", 0, WSMOD_PACKET_LOG_MAX_DUMP_BYTES, &out->dump_bytes, err,
                               err_size) &&
        wsmod_ini_section_uint(section, "limit", WSMOD_PACKET_LOG_MIN_LIMIT, WSMOD_PACKET_LOG_MAX_LIMIT, &out->limit,
                               err, err_size);
}
