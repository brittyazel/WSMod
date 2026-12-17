// options.c - reading the [packet_probe] section (see options.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "options.h"

#include <string.h>

const char* const WSMOD_PACKET_PROBE_KEYS[] = {"log_ids", "dump_first", nullptr};

/// Starts from the defaults and reads each key that is set over them.
bool wsmod_packet_probe_options_read(const WSModIniSection* section, WSModPacketProbeOptions* out, char* err,
                                     const size_t err_size) {
    memset(out, 0, sizeof *out);
    out->dump_first = WSMOD_PACKET_PROBE_DEFAULT_DUMP_FIRST;
    return wsmod_ini_section_flag(section, "log_ids", &out->log_ids, err, err_size) &&
        wsmod_ini_section_uint(section, "dump_first", 0, WSMOD_PACKET_PROBE_MAX_DUMP_FIRST, &out->dump_first, err,
                               err_size);
}
