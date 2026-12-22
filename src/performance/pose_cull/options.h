// options - the pose_cull feature's settings: the [pose_cull] section of wsmod/settings.ini and of
// wsmod/diagnostics.ini (its debug_* keys). Pure C (host-testable).
//
// The keys, the text a new settings.ini gets for the section, and reading the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_POSE_CULL_OPTIONS_H
#define WSMOD_POSE_CULL_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>

/// The keys of the [pose_cull] section, ending with a nullptr.
extern const char* const WSMOD_POSE_CULL_KEYS[];

/// The settings read from the [pose_cull] section.
typedef struct {
    bool skip_unseen; ///< Leave out the poses of characters out of view whose shadows cannot show.
    bool debug_log_cost; ///< Log how many poses were left out.
} WSModPoseCullOptions;

/// The comment written above the [pose_cull] line in a new settings.ini.
#define WSMOD_POSE_CULL_DESCRIPTION \
    "# Experimental, on by default. The game works out the poses of many characters that nothing on screen will\n" \
    "# show, some only to tell how far away they are. This leaves those out. Creating the file\n" \
    "# wsmod\\skip_distance_poses_off in the game folder has the game work those last ones out again while it\n" \
    "# runs (deleting it leaves them out again), to compare.\n"

/// The text of the [pose_cull] section for a new settings.ini, without the [pose_cull] line. It reads
/// back as the defaults; a test checks that.
#define WSMOD_POSE_CULL_DEFAULT_SETTINGS \
    "# yes = also leave out the poses and the shadows of characters when neither they nor their shadows can be\n" \
    "# seen; no = leave none of those out. Creating the file wsmod\\skip_unseen_off in the game folder turns it\n" \
    "# off while the game runs, to compare\n" \
    "skip_unseen = yes\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_POSE_CULL_DIAGNOSTICS_SETTINGS \
    "# for measuring it: yes = log every 10 seconds how many poses and characters were left out\n" \
    "debug_log_cost = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [pose_cull] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_pose_cull_options_read(const WSModIniSection* section, WSModPoseCullOptions* out,
                                                     char* err, size_t err_size);

#endif
