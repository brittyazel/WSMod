// options - the parallel_sorts feature's settings: the [parallel_sorts] section of wsmod/settings.ini and of
// wsmod/diagnostics.ini (its debug_* keys). Pure C (host-testable).
//
// The keys, the text a new settings.ini and diagnostics.ini get for the section, and reading the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_SORTS_OPTIONS_H
#define WSMOD_PARALLEL_SORTS_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>

/// The keys of the [parallel_sorts] section, ending with a nullptr.
extern const char* const WSMOD_PARALLEL_SORTS_KEYS[];

/// The settings read from the [parallel_sorts] section.
typedef struct {
    bool debug_log_counts; ///< Log every 10 seconds how many lists were sorted and what it cost.
    bool debug_check; ///< Check each sort's order against the game's comparison, pair by pair.
} WSModParallelSortsOptions;

/// The comment written above the [parallel_sorts] line in a new settings.ini.
#define WSMOD_PARALLEL_SORTS_DESCRIPTION \
    "# Off by default: experimental. Before drawing, the game sorts what it draws by splitting the list into\n" \
    "# tiny jobs, and every job waits its turn at one lock that all of the game's threads share.\n" \
    "# This sorts the render queue and two of the scene's lists without the game's jobs, in the same order, so\n" \
    "# the game's threads wait less for each other. Creating the file wsmod\\parallel_sorts_off in the game folder\n" \
    "# turns it off while the game runs (deleting it turns it back on), to compare.\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_PARALLEL_SORTS_DIAGNOSTICS_SETTINGS \
    "# yes = log every 10 seconds how many lists were sorted, how long it took and how many were left to the game\n" \
    "debug_log_counts = no\n" \
    "# yes = check every sort's order against the game's own comparison (costs ~0.2 ms a sort; with\n" \
    "# debug_log_counts, the log shows any pair found out of order)\n" \
    "debug_check = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [parallel_sorts] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_parallel_sorts_options_read(const WSModIniSection* section, WSModParallelSortsOptions* out,
                                                     char* err, size_t err_size);

#endif
