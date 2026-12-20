// options - the job_signals feature's settings: the [job_signals] section of wsmod/settings.ini and of
// wsmod/diagnostics.ini (its debug_* keys). Pure C (host-testable).
//
// The keys, the text a new settings.ini and diagnostics.ini get for the section, and reading the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_JOB_SIGNALS_OPTIONS_H
#define WSMOD_JOB_SIGNALS_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>

/// The keys of the [job_signals] section, ending with a nullptr.
extern const char* const WSMOD_JOB_SIGNALS_KEYS[];

/// The settings read from the [job_signals] section.
typedef struct {
    bool debug_log_counts; ///< Log every 10 seconds how many signals, resets and waits the gate answered itself.
} WSModJobSignalsOptions;

/// The comment written above the [job_signals] line in a new settings.ini.
#define WSMOD_JOB_SIGNALS_DESCRIPTION \
    "# Off by default: experimental. When a job of the game's job system finishes, the game wakes the job's\n" \
    "# waiters while it holds the one lock all of its threads share, even when no thread waits. Under Wine each\n" \
    "# such wake-up costs about 20 microseconds, thousands of times a second. This skips the wake-up when no\n" \
    "# thread is waiting, so the lock is held for less time. Turning it off needs a restart of the game; while\n" \
    "# the file wsmod\\job_signals_off is in the game folder, it signals every time again, to compare.\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_JOB_SIGNALS_DIAGNOSTICS_SETTINGS \
    "# yes = log every 10 seconds how many of the jobs' signals, resets and waits were answered without the\n" \
    "# system's event, and how many still went to it\n" \
    "debug_log_counts = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [job_signals] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_job_signals_options_read(const WSModIniSection* section, WSModJobSignalsOptions* out,
                                                  char* err, size_t err_size);

#endif
