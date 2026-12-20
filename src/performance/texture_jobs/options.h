// options - the texture_jobs feature's settings: the [texture_jobs] section of wsmod/settings.ini and of
// wsmod/diagnostics.ini (its debug_* keys). Pure C (host-testable).
//
// The keys, the text a new settings.ini and diagnostics.ini get for the section, and reading the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXTURE_JOBS_OPTIONS_H
#define WSMOD_TEXTURE_JOBS_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The most threads: `threads` is capped at it, and at the logical CPUs.
#define WSMOD_TEXTURE_JOBS_MAX_THREADS 32

/// The keys of the [texture_jobs] section, ending with a nullptr.
extern const char* const WSMOD_TEXTURE_JOBS_KEYS[];

/// The settings read from the [texture_jobs] section.
typedef struct {
    bool threads_auto; ///< `threads = auto` (the default): as many as the game's job system has workers.
    uint32_t threads; ///< Otherwise: how many threads run the texture work (capped, never refused).
    bool start_loads_off_main; ///< Start the texture loads on a thread of WSMod's, not the main one (the default).
    bool debug_log_counts; ///< Log every 10 seconds how many texture jobs were made and what was left to the game.
    bool debug_check; ///< Track every texture job and log any older than 10 seconds.
} WSModTextureJobsOptions;

/// The comment written above the [texture_jobs] line in a new settings.ini.
#define WSMOD_TEXTURE_JOBS_DESCRIPTION \
    "# Off by default: experimental. Every texture the game loads goes through five small jobs on its job\n" \
    "# system, and each job takes the one lock that all of the game's threads share, so running into a new place\n" \
    "# crowds that lock. This runs the texture loading's jobs on threads of WSMod's own, without that lock, and\n" \
    "# starts the loads on a thread of WSMod's instead of the main thread; the loading itself is the game's own\n" \
    "# code. Turning it off needs a restart of the game.\n"

/// The text of the [texture_jobs] section for a new settings.ini, without the [texture_jobs] line. It reads back as
/// the defaults; a test checks that.
#define WSMOD_TEXTURE_JOBS_DEFAULT_SETTINGS \
    "# how many threads run the texture loading's work (auto = as many as the game's job system has workers:\n" \
    "# job_workers' workers, or one per logical CPU when job_workers is off). A larger number is capped at the\n" \
    "# logical CPUs, at most " WSMOD_INI_TEXT(WSMOD_TEXTURE_JOBS_MAX_THREADS) "\n" \
    "threads = auto\n" \
    "# yes = start the texture loads (opening the file, asking for its header) on a thread of WSMod's, so the\n" \
    "# main thread goes on at once; a texture can show up a frame or two later. Creating the file\n" \
    "# wsmod\\texture_starts_off in the game folder starts them on the main thread again while it exists\n" \
    "start_loads_off_main = yes\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_TEXTURE_JOBS_DIAGNOSTICS_SETTINGS \
    "# yes = log every 10 seconds how many texture jobs ran on WSMod's threads, by step, how many were left\n" \
    "# to the game, and how many loads were started on WSMod's thread\n" \
    "debug_log_counts = no\n" \
    "# yes = keep a list of the texture jobs and log any older than 10 seconds (one that never finishes would\n" \
    "# keep the game waiting)\n" \
    "debug_check = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [texture_jobs] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_texture_jobs_options_read(const WSModIniSection* section, WSModTextureJobsOptions* out,
                                                   char* err, size_t err_size);

/// Call to work out how many threads run the texture work.
///
/// @param options       The settings.
/// @param job_workers   The job system's workers as job_workers set them (wsmod_job_system_workers), or 0 when it
///                      did not: then the game's own count, one per logical CPU.
/// @param logical_cpus  The machine's logical CPUs.
/// @return The setting, or for auto the job system's workers; at least 1, at most the logical CPUs and
///         WSMOD_TEXTURE_JOBS_MAX_THREADS.
[[nodiscard]] uint32_t wsmod_texture_jobs_threads(const WSModTextureJobsOptions* options, uint32_t job_workers,
                                                  uint32_t logical_cpus);

#endif
