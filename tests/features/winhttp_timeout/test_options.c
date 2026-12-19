// test_options.c - host unit tests of `winhttp_timeout`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/winhttp_timeout/options.h"

OPTIONS_READER(read_winhttp_timeout, WSModWinhttpTimeoutOptions, wsmod_winhttp_timeout_options_read)

/// Runs the checks every feature's options get, the defaults (10000 ms, no request log), and a timeout below 1000 ms
/// refused.
static void test_options() {
    char err[256];
    check_options("winhttp_timeout", WSMOD_WINHTTP_TIMEOUT_KEYS, WSMOD_WINHTTP_TIMEOUT_DEFAULT_SETTINGS,
                  read_winhttp_timeout, sizeof(WSModWinhttpTimeoutOptions), false);
    WSModWinhttpTimeoutOptions winhttp;
    CHECK(read_options("winhttp_timeout", "", read_winhttp_timeout, &winhttp, err, sizeof err) &&
        winhttp.timeout_ms == 10000 && !winhttp.log_requests);
    CHECK(rejects("winhttp_timeout", read_winhttp_timeout, "timeout_ms = 999\n", "from 1000 to 600000"));
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
