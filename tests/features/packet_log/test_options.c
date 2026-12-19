// test_options.c - host unit tests of `packet_log`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/packet_log/options.h"

OPTIONS_READER(read_packet_log, WSModPacketLogOptions, wsmod_packet_log_options_read)

/// Runs the checks every feature's options get, the defaults, a `full` list, and a bad `skip` or `limit` refused with
/// its line.
static void test_options() {
    char err[256];
    check_options("packet_log", WSMOD_PACKET_LOG_KEYS, WSMOD_PACKET_LOG_DEFAULT_SETTINGS, read_packet_log,
                  sizeof(WSModPacketLogOptions), false);

    // packet_log: on by default, its lists, and a bad list named with its line
    static WSModPacketLogOptions packet_log;
    CHECK(read_options("packet_log", "", read_packet_log, &packet_log, err, sizeof err) && packet_log.incoming &&
        packet_log.outgoing && packet_log.log_keys && packet_log.unwrap && packet_log.dump_bytes == 32 &&
        packet_log.limit == 500 && packet_log.full.count == 0 && packet_log.skip.count == 0);
    CHECK(read_options("packet_log", "full = 0x0111, 0x098b\n", read_packet_log, &packet_log, err, sizeof err) &&
        packet_log.full.count == 2 && wsmod_number_list_contains(&packet_log.full, 0x098b));
    CHECK(rejects("packet_log", read_packet_log, "skip = 0x10000\n", "line 2: skip: not a message number"));
    CHECK(rejects("packet_log", read_packet_log, "limit = 0\n", "line 2: limit"));
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
