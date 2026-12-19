// options - the parallel_draws feature's settings: the [parallel_draws] section of wsmod/settings.ini. Pure C
// (host-testable).
//
// The keys, the text a new settings.ini gets for the section, and reading the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_OPTIONS_H
#define WSMOD_PARALLEL_DRAWS_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The largest `threads` accepted.
#define WSMOD_PARALLEL_DRAWS_MAX_THREADS 7

/// The keys of the [parallel_draws] section, ending with a nullptr.
extern const char* const WSMOD_PARALLEL_DRAWS_KEYS[];

/// The settings read from the [parallel_draws] section.
typedef struct {
    bool threads_auto; ///< `threads = auto` (the default): as many as job_workers gives the game's job system.
    uint32_t threads; ///< Otherwise: threads that record besides the main thread; 0 records on the main thread alone.
    bool debug_log_cost; ///< Log the time recording and playing back takes.
    bool debug_log_passes; ///< Log the render queue's passes: their time, items and handlers.
} WSModParallelDrawsOptions;

/// The comment written above the [parallel_draws] line in a new settings.ini.
#define WSMOD_PARALLEL_DRAWS_DESCRIPTION \
    "# Off by default: experimental. The game sends every draw to the graphics card from its main thread, which\n" \
    "# is what limits the frame rate. This records the draws of the terrain and of the scene's models on several\n" \
    "# threads at once into command lists, which the main thread then only plays back. Creating the file\n" \
    "# wsmod\\parallel_draws_off in the game folder turns it off while the game runs (deleting it turns it back\n" \
    "# on), to compare.\n"

/// The text of the [parallel_draws] section for a new settings.ini, without the [parallel_draws] line. It reads
/// back as the defaults; a test checks that.
#define WSMOD_PARALLEL_DRAWS_DEFAULT_SETTINGS \
    "# how many threads record besides the main thread (0-" WSMOD_INI_TEXT(WSMOD_PARALLEL_DRAWS_MAX_THREADS) \
    "; 0 = the main thread alone; auto = half the physical\n" \
    "# cores, at least 2, as job_workers gives the game's job system)\n" \
    "threads = auto\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_PARALLEL_DRAWS_DIAGNOSTICS_SETTINGS \
    "# for measuring it: yes = log every 10 seconds how long recording and playing back took\n" \
    "debug_log_cost = no\n" \
    "# for finding what to record next: yes = log every 10 seconds the game's render passes, how long each takes\n" \
    "# and what it draws\n" \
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

/// Call to work out how many threads record besides the main thread.
///
/// @param options         The settings.
/// @param physical_cores  The machine's physical cores, or 0 if they could not be counted.
/// @param logical_cpus    Its logical CPUs, for when the cores are unknown.
/// @return The setting, or for auto half the physical cores (a quarter of the logical CPUs when the cores are
///         unknown), at least 2; never more than WSMOD_PARALLEL_DRAWS_MAX_THREADS.
[[nodiscard]] uint32_t wsmod_parallel_draws_threads(const WSModParallelDrawsOptions* options, uint32_t physical_cores,
                                                    uint32_t logical_cpus);

#endif
