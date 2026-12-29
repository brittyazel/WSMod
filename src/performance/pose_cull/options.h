// options - the pose_cull feature's settings: the [pose_cull] section of wsmod/settings.ini, which has only `enabled`,
// and of wsmod/diagnostics.ini (its debug_* key). Pure C (host-testable).
//
// The keys, the texts new files get for the section, and reading the section.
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
    bool debug_log_cost; ///< Log how many poses were left out.
} WSModPoseCullOptions;

/// The comment written above the [pose_cull] line in a new settings.ini.
#define WSMOD_POSE_CULL_DESCRIPTION \
    "# Experimental, on by default. The game works out the poses of many characters that nothing on screen will\n" \
    "# show: some only to tell how far away they are, others out of view with their shadows. This leaves those\n" \
    "# out, and out of the sun's shadow map the characters and things whose shadows cannot be seen. It works the\n" \
    "# faces of characters far off out only now and then, and does not look for the ground under a character\n" \
    "# again while it hardly moves. While the game runs, creating a file in the game folder turns a part off, to\n" \
    "# compare (deleting it turns it back on): wsmod\\skip_distance_poses_off the poses for distances,\n" \
    "# wsmod\\skip_unseen_off the characters out of view, wsmod\\skip_unseen_shadows_off the shadows of things,\n" \
    "# wsmod\\skip_far_faces_off the faces, and wsmod\\reuse_ground_off the ground.\n"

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
[[nodiscard]] bool wsmod_pose_cull_options_read(const WSModIniSection* section, WSModPoseCullOptions* out, char* err,
                                                size_t err_size);

#endif
