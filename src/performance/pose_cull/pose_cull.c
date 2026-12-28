// pose_cull.c - reading the settings, installing the five parts, and their log (see pose_cull.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "pose_cull.h"

#include "distance_poses.h"
#include "far_faces.h"
#include "ground_heights.h"
#include "options.h"
#include "unseen_characters.h"
#include "unseen_props.h"

#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <windows.h>

static bool g_log_counts; ///< debug_log_cost
static WSModInterval g_log_interval;

/// Looks at the other four parts' off switches: called from the characters' update, which runs with the game's shadows
/// turned off too.
///
/// @param now_ms  GetTickCount64 now.
static void look_at_switches(const uint64_t now_ms) {
    wsmod_unseen_characters_look_at_switch(now_ms);
    wsmod_unseen_props_look_at_switch(now_ms);
    wsmod_far_faces_look_at_switch(now_ms);
    wsmod_ground_heights_look_at_switch(now_ms);
}

/// As the world's shadow map is about to be rendered or used again, once a frame: counts it, and with debug_log_cost
/// logs the parts' counts when due.
///
/// @param rendered  Whether the map is rendered in this frame (not used).
static void frame_starts([[maybe_unused]] const bool rendered) {
    wsmod_distance_poses_frame();
    wsmod_far_faces_frame();
    wsmod_ground_heights_frame();
    uint64_t elapsed_ms;
    if (g_log_counts && wsmod_interval_due(&g_log_interval, GetTickCount64(), WSMOD_LOG_INTERVAL_MS, &elapsed_ms)) {
        wsmod_distance_poses_log();
        wsmod_unseen_characters_log();
        wsmod_unseen_props_log();
        wsmod_far_faces_log();
        wsmod_ground_heights_log();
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
    if (!wsmod_distance_poses_install(look_at_switches)) {
        return;
    }
    wsmod_unseen_characters_install();
    wsmod_unseen_props_install();
    wsmod_far_faces_install();
    wsmod_ground_heights_install();
    g_log_counts = options.debug_log_cost;
    if (!wsmod_scene_view_watch_shadows(frame_starts)) {
        wsmod_log("pose_cull: the frames cannot be watched: no counts are logged");
    }
}

const WSModFeature wsmod_pose_cull_feature = {
        .name = "pose_cull",
        .enabled_by_default = true,
        .description = WSMOD_POSE_CULL_DESCRIPTION,
        .default_settings = nullptr,
        .diagnostics_settings = WSMOD_POSE_CULL_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_POSE_CULL_KEYS,
        .apply = apply,
    };
