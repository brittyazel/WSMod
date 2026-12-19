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
        options.threads_auto && !options.debug_log_counts && !options.debug_count_only);
    CHECK(read_options("occlusion_cull", "threads = 3\n", read_occlusion_cull, &options, err, sizeof err) &&
        !options.threads_auto && options.threads == 3);
    CHECK(rejects("occlusion_cull", read_occlusion_cull, "threads = 0\n", "expected auto or a number from 1"));
    CHECK(read_options("occlusion_cull", "threads = 64\n", read_occlusion_cull, &options, err, sizeof err) &&
        options.threads == 64); // too many: capped later, not refused
    CHECK(rejects("occlusion_cull", read_occlusion_cull, "debug_count_only = maybe\n", "line 2: debug_count_only"));
    CHECK(read_options("occlusion_cull", "debug_log_counts = yes\n", read_occlusion_cull, &options, err,
        sizeof err) && options.debug_log_counts && !options.debug_count_only);
    CHECK(read_options("occlusion_cull", "debug_count_only = yes\n", read_occlusion_cull, &options, err,
        sizeof err) && options.debug_count_only);
}

/// wsmod_occlusion_cull_threads gives auto the job system's workers (the logical CPUs when job_workers did not set
/// them), and caps auto or a set number at the logical CPUs and 32.
static void test_threads() {
    const WSModOcclusionCullOptions automatic = {.threads_auto = true};
    CHECK(wsmod_occlusion_cull_threads(&automatic, 8, 16) == 8);
    CHECK(wsmod_occlusion_cull_threads(&automatic, 0, 16) == 16);
    CHECK(wsmod_occlusion_cull_threads(&automatic, 0, 64) == 32);
    CHECK(wsmod_occlusion_cull_threads(&automatic, 8, 4) == 4);
    const WSModOcclusionCullOptions set = {.threads = 3};
    CHECK(wsmod_occlusion_cull_threads(&set, 8, 16) == 3);
    const WSModOcclusionCullOptions many = {.threads = 64};
    CHECK(wsmod_occlusion_cull_threads(&many, 8, 16) == 16);
}

/// Runs test_options and test_threads.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_threads();
    return check_report();
}
