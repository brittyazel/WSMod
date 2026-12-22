// options - the parallel_poses feature's settings: the [parallel_poses] section of wsmod/settings.ini. Pure C
// (host-testable).
//
// The keys, the text a new settings.ini gets for the section, and reading the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_OPTIONS_H
#define WSMOD_PARALLEL_POSES_OPTIONS_H

#include "../../core/job_system.h"
#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The keys of the [parallel_poses] section, ending with a nullptr.
extern const char* const WSMOD_PARALLEL_POSES_KEYS[];

/// The settings read from the [parallel_poses] section.
typedef struct {
    bool threads_auto; ///< `threads = auto` (the default): as many as the game's job system has workers.
    uint32_t threads; ///< Otherwise: how many threads evaluate the poses, the main thread counted (1: it alone).
    bool skip_unseen; ///< Leave out the poses of characters out of view whose shadows are too.
    bool debug_log_cost; ///< Log how many poses were evaluated ahead, and how long the main thread waited for them.
    bool debug_check; ///< Evaluate each pose evaluated ahead again the game's way, and count the differences.
} WSModParallelPosesOptions;

/// The comment written above the [parallel_poses] line in a new settings.ini.
#define WSMOD_PARALLEL_POSES_DESCRIPTION \
    "# Experimental, on by default. While the game updates the world, it works out the pose of each character\n" \
    "# whose hands or attachments something asks about, one at a time on its main thread. This works out last\n" \
    "# frame's ones on other threads as each frame starts, so the main thread finds them done. Creating the file\n" \
    "# wsmod\\parallel_poses_off in the game folder turns it off while the game runs (deleting it turns it back\n" \
    "# on), to compare.\n"

/// The text of the [parallel_poses] section for a new settings.ini, without the [parallel_poses] line. It reads
/// back as the defaults; a test checks that.
#define WSMOD_PARALLEL_POSES_DEFAULT_SETTINGS \
    "# how many threads work out the poses, the main thread counted (1 = the main thread alone, which works\n" \
    "# nothing out ahead; auto = as many as the game's job system has workers: job_workers' workers, or one per\n" \
    "# logical CPU when job_workers is off; with 8, the main thread and 7 more). A larger number is capped at\n" \
    "# the logical CPUs, at most " WSMOD_INI_TEXT(WSMOD_JOB_SYSTEM_MAX_THREADS) "\n" \
    "threads = auto\n" \
    "# yes = leave out the poses and the shadows of characters when neither they nor their shadows can be in\n" \
    "# view (not with threads = 1); no = leave none out. Creating the file wsmod\\skip_unseen_off in the game\n" \
    "# folder turns it off while the game runs, to compare\n" \
    "skip_unseen = yes\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_PARALLEL_POSES_DIAGNOSTICS_SETTINGS \
    "# for measuring it: yes = log every 10 seconds how many poses were worked out ahead, how long that took and\n" \
    "# how long the main thread waited for them, and how many characters skip_unseen left out\n" \
    "debug_log_cost = no\n" \
    "# for checking it: yes = work out each pose done ahead again the game's way, use the game's, and log every\n" \
    "# 10 seconds how many differed (costs frame rate)\n" \
    "debug_check = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [parallel_poses] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_parallel_poses_options_read(const WSModIniSection* section, WSModParallelPosesOptions* out,
                                                     char* err, size_t err_size);

#endif
