// options - the parallel_draws feature's settings: the [parallel_draws] section of wsmod/settings.ini. Pure C
// (host-testable).
//
// The keys, the text a new settings.ini gets for the section, and reading the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_OPTIONS_H
#define WSMOD_PARALLEL_DRAWS_OPTIONS_H

#include "../../core/job_system.h"
#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The keys of the [parallel_draws] section, ending with a nullptr.
extern const char* const WSMOD_PARALLEL_DRAWS_KEYS[];

/// The settings read from the [parallel_draws] section.
typedef struct {
    bool threads_auto; ///< `threads = auto` (the default): as many as the game's job system has workers.
    uint32_t threads; ///< Otherwise: how many threads record, the main thread counted (1: nothing is recorded).
    bool debug_log_cost; ///< Log the time recording and playing back takes.
    bool debug_log_passes; ///< Log the render queue's passes: their time, items, and handlers.
} WSModParallelDrawsOptions;

/// The comment written above the [parallel_draws] line in a new settings.ini.
#define WSMOD_PARALLEL_DRAWS_DESCRIPTION \
    "# Experimental, on by default. The game sends every draw to the graphics card from its main thread, which\n" \
    "# is what limits the frame rate. This records the draws of the terrain, of the scene's models and buildings,\n" \
    "# of what is see-through (particles, glows, and glass), and of the shadow map on several threads at once into\n" \
    "# command lists, which the main thread then plays back.\n" \
    "# Creating the file wsmod\\parallel_draws_off in the game folder turns it off while the game runs (deleting\n" \
    "# it turns it back on), to compare.\n"

/// The text of the [parallel_draws] section for a new settings.ini, without the [parallel_draws] line. It reads
/// back as the defaults; a test checks that.
#define WSMOD_PARALLEL_DRAWS_DEFAULT_SETTINGS \
    "# how many threads record, the main thread counted (1 = nothing is recorded; auto = as many as the\n" \
    "# game's job system has workers: job_workers' workers, or one per logical CPU when job_workers is off;\n" \
    "# with 8, the main thread and 7 more). A larger number is capped at the logical CPUs, at most " \
    WSMOD_INI_TEXT(WSMOD_JOB_SYSTEM_MAX_THREADS) "\n" \
    "threads = auto\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_PARALLEL_DRAWS_DIAGNOSTICS_SETTINGS \
    "# for measuring it: yes = log every 10 seconds how long recording and playing back took\n" \
    "debug_log_cost = no\n" \
    "# for finding what to record next: yes = log every 10 seconds the game's render passes, how long each takes\n" \
    "# and what it draws, and where the time of the recorded passes goes (sort, runner, draws, recording)\n" \
    "debug_log_passes = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [parallel_draws] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_parallel_draws_options_read(const WSModIniSection* section, WSModParallelDrawsOptions* out,
                                                     char* err, size_t err_size);

#endif
