// test_options.c - host unit tests of `sender_tracer`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/sender_tracer/options.h"

OPTIONS_READER(read_sender_tracer, WSModSenderTracerOptions, wsmod_sender_tracer_options_read)

/// Runs the checks every feature's options get, and a stack that is not yes or no is refused.
static void test_options() {
    check_options("sender_tracer", WSMOD_SENDER_TRACER_KEYS, WSMOD_SENDER_TRACER_DEFAULT_SETTINGS, read_sender_tracer,
                  sizeof(WSModSenderTracerOptions), false);
    CHECK(rejects("sender_tracer", read_sender_tracer, "stack = 2\n", "line 2: stack"));
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
