// options - the job_workers feature's settings: the [job_workers] section of wsmod/settings.ini. Pure C
// (host-testable).
//
// The keys, their defaults and ranges, the text a new settings.ini gets for the section, and reading the section.
// The defaults and ranges are macros so the text is built from them and cannot say something else.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_JOB_WORKERS_OPTIONS_H
#define WSMOD_JOB_WORKERS_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The most workers the game's job system ever starts (its own limit): `workers` is capped at it, and at the logical
/// CPUs.
#define WSMOD_JOB_WORKERS_MAX_WORKERS 32

/// The keys of the [job_workers] section, ending with a nullptr.
extern const char* const WSMOD_JOB_WORKERS_KEYS[];

/// The settings read from the [job_workers] section.
typedef struct {
    bool workers_auto; ///< `workers = auto` (the default): one per physical core.
    uint32_t workers; ///< Otherwise: how many worker threads the game's job system gets (capped, never refused).
    bool debug_log_levels; ///< Log the levels' sizes every 10 seconds.
} WSModJobWorkersOptions;

/// The comment written above the [job_workers] line in a new settings.ini.
#define WSMOD_JOB_WORKERS_DESCRIPTION \
    "# On by default. The game starts one job-system worker thread per logical CPU, and they all take turns at\n" \
    "# one lock: with many CPUs they spend much of the frame waiting for each other. This starts fewer. And\n" \
    "# while the workers update the scene's objects, the main thread waits idle: this has it update them too,\n" \
    "# and run itself any job it waits for that no worker has picked up yet. Creating the file\n" \
    "# wsmod\\main_helps_off in the game folder leaves those waits to the game while it exists.\n"

/// The text of the [job_workers] section for a new settings.ini, without the [job_workers] line. It reads back as
/// the defaults; a test checks that.
#define WSMOD_JOB_WORKERS_DEFAULT_SETTINGS \
    "# how many worker threads the game's job system starts (auto = one per physical core). A larger number\n" \
    "# is capped at what the game would start by itself: one per logical CPU, at most " \
    WSMOD_INI_TEXT(WSMOD_JOB_WORKERS_MAX_WORKERS) "\n" \
    "workers = auto\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_JOB_WORKERS_DIAGNOSTICS_SETTINGS \
    "# for checking it: yes = log every 10 seconds how many groups of objects the main thread and the workers\n" \
    "# updated, and how big, and how many job waits the main thread helped with\n" \
    "debug_log_levels = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [job_workers] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_job_workers_options_read(const WSModIniSection* section, WSModJobWorkersOptions* out,
                                                  char* err, size_t err_size);

/// Call to work out how many workers the game should start.
///
/// @param options         The settings.
/// @param game_count      What the game would start by itself: the logical CPUs, at most 32.
/// @param physical_cores  The physical cores, or 0 if they could not be counted.
/// @return The setting, or for auto the physical cores (half of `game_count` when they are unknown); never more than
///         `game_count`, never less than 1.
[[nodiscard]] uint32_t wsmod_job_workers_count(const WSModJobWorkersOptions* options, uint32_t game_count,
                                               uint32_t physical_cores);

#endif
