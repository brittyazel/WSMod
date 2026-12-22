// pose_cull.c - reading the settings, installing the two parts, and their log (see pose_cull.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "pose_cull.h"

#include "distance_poses.h"
#include "options.h"
#include "unseen_characters.h"

#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <windows.h>

/// How often the counts are logged.
static constexpr uint64_t LOG_INTERVAL_MS = 10000;

static WSModInterval g_log_interval;

/// As the world's shadow map is about to be rendered, once a frame: counts it, and logs both parts' counts when due.
static void frame_starts() {
    wsmod_distance_poses_frame();
    uint64_t elapsed_ms;
    if (wsmod_interval_due(&g_log_interval, GetTickCount64(), LOG_INTERVAL_MS, &elapsed_ms)) {
        wsmod_distance_poses_log();
        wsmod_unseen_characters_log();
    }
}

/// Reads the settings and installs the parts. Without the first, a bone looked up on a character left out would work
/// its pose out on the main thread, so the second is not installed then.
///
/// @param settings  The [pose_cull] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModPoseCullOptions options;
    char error[160];
    if (!wsmod_pose_cull_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("pose_cull: [pose_cull] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_distance_poses_install()) {
        return;
    }
    if (options.skip_unseen) {
        wsmod_unseen_characters_install();
    }
    if (options.debug_log_cost && !wsmod_scene_view_watch_shadows(frame_starts)) {
        wsmod_log("pose_cull: the frames cannot be watched, no counts are logged");
    }
}

const WSModFeature wsmod_pose_cull_feature = {
        .name = "pose_cull",
        .enabled_by_default = true,
        .description = WSMOD_POSE_CULL_DESCRIPTION,
        .default_settings = WSMOD_POSE_CULL_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_POSE_CULL_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_POSE_CULL_KEYS,
        .apply = apply,
    };
