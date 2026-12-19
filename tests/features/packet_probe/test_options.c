// test_options.c - host unit tests of `packet_probe`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/packet_probe/options.h"

OPTIONS_READER(read_packet_probe, WSModPacketProbeOptions, wsmod_packet_probe_options_read)

/// Runs the checks every feature's options get, and the defaults (dump_first 12, log_ids off).
static void test_options() {
    char err[256];
    check_options("packet_probe", WSMOD_PACKET_PROBE_KEYS, WSMOD_PACKET_PROBE_DEFAULT_SETTINGS, read_packet_probe,
                  sizeof(WSModPacketProbeOptions), false);
    WSModPacketProbeOptions packet_probe;
    CHECK(read_options("packet_probe", "", read_packet_probe, &packet_probe, err, sizeof err) &&
        packet_probe.dump_first == 12 && !packet_probe.log_ids);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
