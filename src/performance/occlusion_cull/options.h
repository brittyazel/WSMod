// options - the occlusion_cull feature's settings: the [occlusion_cull] section of wsmod/settings.ini and of
// wsmod/diagnostics.ini (its debug_* keys). Pure C (host-testable).
//
// The keys, the text a new settings.ini and diagnostics.ini get for the section, and reading the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_CULL_OPTIONS_H
#define WSMOD_OCCLUSION_CULL_OPTIONS_H

#include "../../core/job_system.h"
#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// The keys of the [occlusion_cull] section, ending with a nullptr.
extern const char* const WSMOD_OCCLUSION_CULL_KEYS[];

/// The settings read from the [occlusion_cull] section.
typedef struct {
    bool threads_auto; ///< `threads = auto` (the default): as many as the game's job system has workers.
    uint32_t threads; ///< Otherwise: how many threads build the map, the main thread counted (1: it alone).
    bool hide_characters; ///< Leave out characters hidden behind nearer things, as props and terrain tiles are.
    bool skip_unseen_shadows; ///< Leave out of the shadow map the props out of view whose shadows are too.
    bool debug_log_counts; ///< Log every 10 seconds how many boxes were in view and hidden, and what it cost.
    bool debug_count_only; ///< Count what would be hidden, but cull nothing.
} WSModOcclusionCullOptions;

/// The comment written above the [occlusion_cull] line in a new settings.ini.
#define WSMOD_OCCLUSION_CULL_DESCRIPTION \
    "# Experimental, on by default. The game draws every prop and piece of ground in the camera's view, even\n" \
    "# what is hidden behind a building or a wall. This skips those, judged from a recent frame's depth, so\n" \
    "# the game has less to draw in crowded places. Something hidden can show up a frame or two late when it\n" \
    "# comes into view. Creating the file wsmod\\occlusion_cull_off in the game folder turns it off while the\n" \
    "# game runs (deleting it turns it back on), to compare.\n"

/// The text of the [occlusion_cull] section for a new settings.ini, without the [occlusion_cull] line. It reads back
/// as the defaults; a test checks that.
#define WSMOD_OCCLUSION_CULL_DEFAULT_SETTINGS \
    "# how many threads turn the last frame's depth into this frame's map, the main thread counted (1 = the main\n" \
    "# thread alone; auto = as many as the game's job system has workers: job_workers' workers, or one per\n" \
    "# logical CPU when job_workers is off; with 8, the main thread and 7 more). A larger number is capped at\n" \
    "# the logical CPUs, at most " WSMOD_INI_TEXT(WSMOD_JOB_SYSTEM_MAX_THREADS) "\n" \
    "threads = auto\n" \
    "# yes = also leave out characters hidden behind something, with what they wear and their effects (their\n" \
    "# shadows stay); no = draw them. Creating the file wsmod\\hide_characters_off in the game folder turns it\n" \
    "# off while the game runs, to compare\n" \
    "hide_characters = yes\n" \
    "# yes = also leave out of the sun's shadow map the props that are out of view and whose shadows are too; no =\n" \
    "# leave none out. Creating the file wsmod\\skip_unseen_shadows_off in the game folder turns it off while the\n" \
    "# game runs, to compare\n" \
    "skip_unseen_shadows = yes\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_OCCLUSION_CULL_DIAGNOSTICS_SETTINGS \
    "# yes = log every 10 seconds how many props and pieces of ground were in view, how many were hidden, how old\n" \
    "# the depth was and what it cost, and how many characters were hidden and props' shadows left out\n" \
    "debug_log_counts = no\n" \
    "# yes = only count what would be left out (with debug_log_counts), and draw everything as the game would\n" \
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

#endif
