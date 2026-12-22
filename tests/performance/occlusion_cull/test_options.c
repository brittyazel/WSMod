// test_options.c - host unit tests of `occlusion_cull`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "performance/occlusion_cull/options.h"

OPTIONS_READER(read_occlusion_cull, WSModOcclusionCullOptions, wsmod_occlusion_cull_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini; the defaults (threads
/// auto, both flags off), a wrong flag and threads = 0 refused, a number past the cap kept as set, and each key read.
static void test_options() {
    char err[256];
    static const char texts[] = WSMOD_OCCLUSION_CULL_DEFAULT_SETTINGS WSMOD_OCCLUSION_CULL_DIAGNOSTICS_SETTINGS;
    check_options("occlusion_cull", WSMOD_OCCLUSION_CULL_KEYS, texts, read_occlusion_cull,
                  sizeof(WSModOcclusionCullOptions), false);
    check_split("occlusion_cull", WSMOD_OCCLUSION_CULL_DEFAULT_SETTINGS, WSMOD_OCCLUSION_CULL_DIAGNOSTICS_SETTINGS);
    WSModOcclusionCullOptions options;
    CHECK(read_options("occlusion_cull", "", read_occlusion_cull, &options, err, sizeof err) &&
        options.threads_auto && options.hide_characters && options.skip_unseen_shadows && !options.debug_log_counts && !options.debug_count_only);
    CHECK(read_options("occlusion_cull", "threads = 3\n", read_occlusion_cull, &options, err, sizeof err) &&
        !options.threads_auto && options.threads == 3);
    CHECK(rejects("occlusion_cull", read_occlusion_cull, "threads = 0\n", "expected auto or a number from 1"));
    CHECK(read_options("occlusion_cull", "threads = 64\n", read_occlusion_cull, &options, err, sizeof err) &&
        options.threads == 64); // too many: capped later, not refused
    CHECK(read_options("occlusion_cull", "hide_characters = no\n", read_occlusion_cull, &options, err,
        sizeof err) && !options.hide_characters && options.skip_unseen_shadows);
    CHECK(read_options("occlusion_cull", "skip_unseen_shadows = no\n", read_occlusion_cull, &options, err,
        sizeof err) && !options.skip_unseen_shadows);
    CHECK(rejects("occlusion_cull", read_occlusion_cull, "debug_count_only = maybe\n", "line 2: debug_count_only"));
    CHECK(read_options("occlusion_cull", "debug_log_counts = yes\n", read_occlusion_cull, &options, err,
        sizeof err) && options.debug_log_counts && !options.debug_count_only);
    CHECK(read_options("occlusion_cull", "debug_count_only = yes\n", read_occlusion_cull, &options, err,
        sizeof err) && options.debug_count_only);
}

/// Runs test_options.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    return check_report();
}
