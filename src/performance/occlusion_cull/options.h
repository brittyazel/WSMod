// options - the occlusion_cull feature's settings: the [occlusion_cull] section of wsmod/settings.ini and of
// wsmod/diagnostics.ini (its debug_* keys). Pure C (host-testable).
//
// The keys, the text a new settings.ini and diagnostics.ini get for the section, and reading the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_CULL_OPTIONS_H
#define WSMOD_OCCLUSION_CULL_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The most threads: `threads` is capped at it, and at the logical CPUs.
#define WSMOD_OCCLUSION_CULL_MAX_THREADS 32

/// The keys of the [occlusion_cull] section, ending with a nullptr.
extern const char* const WSMOD_OCCLUSION_CULL_KEYS[];

/// The settings read from the [occlusion_cull] section.
typedef struct {
    bool threads_auto; ///< `threads = auto` (the default): as many as the game's job system has workers.
    uint32_t threads; ///< Otherwise: how many threads help the main thread build the map (capped, never refused).
    bool debug_log_counts; ///< Log every 10 seconds how many boxes were in view and hidden, and what it cost.
    bool debug_count_only; ///< Count what would be hidden, but cull nothing.
} WSModOcclusionCullOptions;

/// The comment written above the [occlusion_cull] line in a new settings.ini.
#define WSMOD_OCCLUSION_CULL_DESCRIPTION \
    "# Off by default: experimental. The game draws every prop and piece of ground in the camera's view, even\n" \
    "# what is hidden behind a building or a wall. This skips those, judged from the frame before's depth, so\n" \
    "# the game has less to draw in crowded places. Something hidden can show up a frame or two late when it\n" \
    "# comes into view. Creating the file wsmod\\occlusion_cull_off in the game folder turns it off while the\n" \
    "# game runs (deleting it turns it back on), to compare.\n"

/// The text of the [occlusion_cull] section for a new settings.ini, without the [occlusion_cull] line. It reads back
/// as the defaults; a test checks that.
#define WSMOD_OCCLUSION_CULL_DEFAULT_SETTINGS \
    "# how many threads help the main thread turn the last frame's depth into this frame's map (auto = as many as\n" \
    "# the game's job system has workers: job_workers' workers, or one per logical CPU when job_workers is off). A\n" \
    "# larger number is capped at the logical CPUs, at most " WSMOD_INI_TEXT(WSMOD_OCCLUSION_CULL_MAX_THREADS) "\n" \
    "threads = auto\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_OCCLUSION_CULL_DIAGNOSTICS_SETTINGS \
    "# yes = log every 10 seconds how many props and pieces of ground were in view, how many were hidden, how old\n" \
    "# the depth was and what it cost\n" \
    "debug_log_counts = no\n" \
    "# yes = only count what is hidden (with debug_log_counts), and draw everything as the game would\n" \
    "debug_count_only = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [occlusion_cull] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_occlusion_cull_options_read(const WSModIniSection* section, WSModOcclusionCullOptions* out,
                                                     char* err, size_t err_size);

/// Call to work out how many threads help build the map.
///
/// @param options       The settings.
/// @param job_workers   The job system's workers as job_workers set them (wsmod_job_system_workers), or 0 when it
///                      did not: then the game's own count, one per logical CPU.
/// @param logical_cpus  The machine's logical CPUs.
/// @return The setting, or for auto the job system's workers; at least 1, at most the logical CPUs and
///         WSMOD_OCCLUSION_CULL_MAX_THREADS.
[[nodiscard]] uint32_t wsmod_occlusion_cull_threads(const WSModOcclusionCullOptions* options, uint32_t job_workers,
                                                    uint32_t logical_cpus);

#endif
