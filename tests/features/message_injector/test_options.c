// test_options.c - host unit tests of `message_injector`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/message_injector/options.h"

OPTIONS_READER(read_message_injector, WSModMessageInjectorOptions, wsmod_message_injector_options_read)

/// Runs the checks every feature's options get, the defaults, ids in hex and decimal with a patch, and a bad id, patch
/// or size refused with its line.
static void test_options() {
    char err[256];
    check_options("message_injector", WSMOD_MESSAGE_INJECTOR_KEYS, WSMOD_MESSAGE_INJECTOR_DEFAULT_SETTINGS,
                  read_message_injector, sizeof(WSModMessageInjectorOptions), false);

    // message_injector: no id, or 0, means none (the feature then does nothing); a bad id or patch is named with its line
    static WSModMessageInjectorOptions injector;
    CHECK(read_options("message_injector", "", read_message_injector, &injector, err, sizeof err) &&
        injector.id == 0 && injector.size == 256 && !injector.deliver && injector.delay_seconds == 5 &&
        injector.count == 1 && injector.patch.count == 0);
    CHECK(read_options("message_injector", "id = 0x00c7\npatch = 0x10=2a000000, 0x20=01\n", read_message_injector,
        &injector, err, sizeof err) && injector.id == 0xc7 && injector.patch.count == 2);
    CHECK(read_options("message_injector", "id = 199\n", read_message_injector, &injector, err, sizeof err) &&
        injector.id == 199);
    CHECK(read_options("message_injector", "id = 0\n", read_message_injector, &injector, err, sizeof err) &&
        injector.id == 0);
    CHECK(rejects("message_injector", read_message_injector, "id = -1\n", "line 2: id: expected a message number"));
    CHECK(rejects("message_injector", read_message_injector, "id = 0x100000\n", "line 2: id"));
    CHECK(rejects("message_injector", read_message_injector, "id = 0xc7x\n", "line 2: id"));
    CHECK(rejects("message_injector", read_message_injector, "patch = 0x10=zz\n", "line 2: patch: bytes must be"));
    CHECK(rejects("message_injector", read_message_injector, "size = 15\n", "line 2: size"));
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
