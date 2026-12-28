// pose_cull.c - reading the settings, installing the five parts, and what is done for them once a frame (see
// pose_cull.h)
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

#include "../../platform/d3d11/hooks.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <windows.h>

/// A part of the feature. Each stands by itself, but for what `apply` says of the second.
typedef struct {
    bool (*install)(bool counting);
    void (*look_at_switch)(uint64_t now_ms);
    void (*log)(uint64_t frames);
    bool installed;
} Part;

static Part g_distance_poses = {
        .install = wsmod_distance_poses_install, .look_at_switch = wsmod_distance_poses_look_at_switch,
        .log = wsmod_distance_poses_log,
    };
static Part g_unseen_characters = {
        .install = wsmod_unseen_characters_install, .look_at_switch = wsmod_unseen_characters_look_at_switch,
        .log = wsmod_unseen_characters_log,
    };
static Part g_unseen_props = {
        .install = wsmod_unseen_props_install, .look_at_switch = wsmod_unseen_props_look_at_switch,
        .log = wsmod_unseen_props_log,
    };
static Part g_far_faces = {
        .install = wsmod_far_faces_install, .look_at_switch = wsmod_far_faces_look_at_switch,
        .log = wsmod_far_faces_log,
    };
static Part g_ground_heights = {
        .install = wsmod_ground_heights_install, .look_at_switch = wsmod_ground_heights_look_at_switch,
        .log = wsmod_ground_heights_log,
    };
/// All of them, in the order they are installed and logged in.
static Part* const PARTS[] = {
        &g_distance_poses, &g_unseen_characters, &g_unseen_props, &g_far_faces, &g_ground_heights,
    };
static constexpr size_t PART_COUNT = sizeof PARTS / sizeof PARTS[0];

static bool g_counting; ///< debug_log_cost
static WSModInterval g_log_interval;
static uint64_t g_frames; ///< Since the last log.

/// Listener: a frame is finished. Looks at the parts' off switches, and with debug_log_cost logs their counts when due.
///
/// @param swap_chain  Not used.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    const uint64_t now_ms = GetTickCount64();
    for (size_t i = 0; i < PART_COUNT; i++) {
        if (PARTS[i]->installed) {
            PARTS[i]->look_at_switch(now_ms);
        }
    }
    g_frames++;
    uint64_t elapsed_ms;
    if (!g_counting || !wsmod_interval_due(&g_log_interval, now_ms, WSMOD_LOG_INTERVAL_MS, &elapsed_ms)) {
        return;
    }
    for (size_t i = 0; i < PART_COUNT; i++) {
        if (PARTS[i]->installed) {
            PARTS[i]->log(g_frames);
        }
    }
    g_frames = 0;
}

static const WSModD3D11Listener LISTENER = {.before_present = before_present};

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
    g_counting = options.debug_log_cost;
    for (size_t i = 0; i < PART_COUNT; i++) {
        Part* part = PARTS[i];
        const bool wanted = part != &g_unseen_characters || g_distance_poses.installed;
        part->installed = wanted && part->install(g_counting);
    }
    if (!wsmod_d3d11_listen("pose_cull", &LISTENER)) {
        wsmod_log("pose_cull: the frames cannot be watched: its off switches do nothing, and no counts are logged");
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
