// test_options.c - host unit tests of `event_tracer`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "features/event_tracer/options.h"

OPTIONS_READER(read_event_tracer, WSModEventTracerOptions, wsmod_event_tracer_options_read)

/// Runs the checks every feature's options get, and a messages_only that is not yes or no is refused.
static void test_options() {
    check_options("event_tracer", WSMOD_EVENT_TRACER_KEYS, WSMOD_EVENT_TRACER_DEFAULT_SETTINGS, read_event_tracer,
                  sizeof(WSModEventTracerOptions), false);
    CHECK(rejects("event_tracer", read_event_tracer, "messages_only = maybe\n", "line 2: messages_only"));
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
