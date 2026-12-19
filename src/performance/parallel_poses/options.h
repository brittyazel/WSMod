// options - the parallel_poses feature's settings: the [parallel_poses] section of wsmod/settings.ini. Pure C
// (host-testable).
//
// The keys, the text a new settings.ini gets for the section, and reading the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_OPTIONS_H
#define WSMOD_PARALLEL_POSES_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The most threads: `threads` is capped at it, and at the logical CPUs.
#define WSMOD_PARALLEL_POSES_MAX_THREADS 32

/// The keys of the [parallel_poses] section, ending with a nullptr.
extern const char* const WSMOD_PARALLEL_POSES_KEYS[];

/// The settings read from the [parallel_poses] section.
typedef struct {
    bool threads_auto; ///< `threads = auto` (the default): as many as the game's job system has workers.
    uint32_t threads; ///< Otherwise: how many threads evaluate the poses ahead (capped, never refused).
    bool debug_log_cost; ///< Log how many poses were evaluated ahead, and how long the main thread waited for them.
    bool debug_check; ///< Evaluate each pose evaluated ahead again the game's way, and count the differences.
    bool debug_log_visibility; ///< Log the pose updates by whether their models were drawn (parallel_draws' passes).
} WSModParallelPosesOptions;

/// The comment written above the [parallel_poses] line in a new settings.ini.
#define WSMOD_PARALLEL_POSES_DESCRIPTION \
    "# Off by default: experimental. While the game updates the world, it works out the pose of each character\n" \
    "# whose hands or attachments something asks about, one at a time on its main thread. This works out last\n" \
    "# frame's ones on other threads as each frame starts, so the main thread finds them done. Creating the file\n" \
    "# wsmod\\parallel_poses_off in the game folder turns it off while the game runs (deleting it turns it back\n" \
    "# on), to compare.\n"

/// The text of the [parallel_poses] section for a new settings.ini, without the [parallel_poses] line. It reads
/// back as the defaults; a test checks that.
#define WSMOD_PARALLEL_POSES_DEFAULT_SETTINGS \
    "# how many threads work out the poses (auto = as many as the game's job system has workers: job_workers'\n" \
    "# workers, or one per logical CPU when job_workers is off). A larger number is capped at the logical\n" \
    "# CPUs, at most " WSMOD_INI_TEXT(WSMOD_PARALLEL_POSES_MAX_THREADS) "\n" \
    "threads = auto\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_PARALLEL_POSES_DIAGNOSTICS_SETTINGS \
    "# for measuring it: yes = log every 10 seconds how many poses were worked out ahead, how long that took and\n" \
    "# how long the main thread waited for them\n" \
    "debug_log_cost = no\n" \
    "# for checking it: yes = work out each pose done ahead again the game's way, use the game's, and log every\n" \
    "# 10 seconds how many differed (costs frame rate)\n" \
    "debug_check = no\n" \
    "# for deciding what to skip: yes = log every 10 seconds how many pose updates (and how much time) went to\n" \
    "# models drawn in the main scene, only in the shadow map, or in neither (needs parallel_draws on)\n" \
    "debug_log_visibility = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [parallel_poses] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_parallel_poses_options_read(const WSModIniSection* section, WSModParallelPosesOptions* out,
                                                     char* err, size_t err_size);

/// Call to work out how many threads evaluate the poses.
///
/// @param options       The settings.
/// @param job_workers   The job system's workers as job_workers set them (wsmod_job_system_workers), or 0 when it
///                      did not: then the game's own count, one per logical CPU.
/// @param logical_cpus  The machine's logical CPUs.
/// @return The setting, or for auto the job system's workers; at least 1, at most the logical CPUs and
///         WSMOD_PARALLEL_POSES_MAX_THREADS.
[[nodiscard]] uint32_t wsmod_parallel_poses_threads(const WSModParallelPosesOptions* options, uint32_t job_workers,
                                                    uint32_t logical_cpus);

#endif
