// test_options.c - host unit tests of `light_probe`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/light_probe/options.h"

OPTIONS_READER(read_light_probe, WSModLightProbeOptions, wsmod_light_probe_options_read)

/// Runs the checks every feature's options get; the default, and values out of range refused.
static void test_options() {
    char err[256];
    check_options("light_probe", WSMOD_LIGHT_PROBE_KEYS, WSMOD_LIGHT_PROBE_DEFAULT_SETTINGS, read_light_probe,
                  sizeof(WSModLightProbeOptions), false);
    WSModLightProbeOptions options;
    CHECK(read_options("light_probe", "", read_light_probe, &options, err, sizeof err) && options.every_seconds == 10);
    CHECK(rejects("light_probe", read_light_probe, "every_seconds = 0\n",
        "line 2: every_seconds: expected a number from 1 to 600"));
    CHECK(rejects("light_probe", read_light_probe, "every_seconds = 601\n", "line 2: every_seconds"));
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
