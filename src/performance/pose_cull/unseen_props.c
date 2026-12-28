// unseen_props.c - the test, the switch and the counts (see unseen_props.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "unseen_props.h"

#include "../../platform/files.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"
#include "../../utils/shadow_reach.h"

#include <windows.h>

#include <stdatomic.h>

/// Where the game's test of a prop returns to.
static uintptr_t g_props_test;
static WSModFileSwitch g_off_switch;
/// Props are left out of the shadow map being drawn (set as its render starts, read by its jobs).
static atomic_bool g_leaving_out;

static uint64_t g_renders; ///< Shadow renders since the last log (main thread).
static atomic_ullong g_listed; ///< Props in the shadow map's view...
static atomic_ullong g_unseen; ///< ...of them, those left out.

/// As the world's shadow map is about to be rendered: whether props are left out of it. Nothing in a frame that uses
/// the last map again: no props are listed for it.
///
/// @param rendered  Whether the map is rendered in this frame.
static void shadow_render_starts(const bool rendered) {
    if (!rendered) {
        return;
    }
    g_renders++;
    atomic_store_explicit(&g_leaving_out, !g_off_switch.on, memory_order_relaxed); // the jobs start after it
}

/// The box test's handler (game/scene_view): the box of a prop the game keeps for the shadow map, and its shadow,
/// against what the shadows are drawn for.
///
/// @param context     Unused.
/// @param scene       The scene.
/// @param bounds      The box.
/// @param returns_to  Where the game's call returns to.
/// @param in_view     The game's answer.
/// @return True to leave the prop out.
static bool leave_out([[maybe_unused]] void* context, const uint8_t* scene, const float* bounds,
                      const uintptr_t returns_to, const bool in_view) {
    if (!in_view || returns_to != g_props_test || !atomic_load_explicit(&g_leaving_out, memory_order_relaxed)) {
        return false;
    }
    const WSModShadowCamera* camera = wsmod_scene_view_shadow_camera(scene);
    if (!camera) {
        return false;
    }
    atomic_fetch_add_explicit(&g_listed, 1, memory_order_relaxed);
    if (wsmod_shadow_reach_may_show(camera, bounds, bounds + 4)) {
        return false;
    }
    atomic_fetch_add_explicit(&g_unseen, 1, memory_order_relaxed);
    return true;
}

/// Watches the shadow map's render, then has a say over the box test: nothing is left out before a render.
void wsmod_unseen_props_install() {
    g_props_test = wsmod_scene_view_props_test();
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\skip_unseen_shadows_off");
    const WSModBoxHandler handler = {.leave_out = leave_out};
    if (g_props_test == 0 || !wsmod_scene_view_watch_shadows(shadow_render_starts) ||
        !wsmod_scene_view_handle_boxes(&handler)) {
        wsmod_log("pose_cull: skip_unseen_shadows: the shadow map cannot be watched, every prop is drawn into it");
        return;
    }
    wsmod_log("pose_cull: skip_unseen_shadows: props whose shadows cannot show are left out of the shadow map");
}

/// The change holds from the next map drawn on.
void wsmod_unseen_props_look_at_switch(const uint64_t now_ms) {
    if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        wsmod_log("pose_cull: skip_unseen_shadows %s",
                  g_off_switch.on ? "off (every prop is drawn into the shadow map)" : "on again");
    }
}

/// Per shadow render; nothing before the first.
void wsmod_unseen_props_log() {
    const uint64_t listed = atomic_exchange_explicit(&g_listed, 0, memory_order_relaxed);
    const uint64_t unseen = atomic_exchange_explicit(&g_unseen, 0, memory_order_relaxed);
    if (g_renders > 0) {
        const double renders = (double)g_renders;
        wsmod_log("pose_cull: skip_unseen_shadows: per map drawn (%llu): %.1f props in the shadow map's reach, %.1f "
                  "left out of it", (unsigned long long)g_renders, (double)listed / renders,
                  (double)unseen / renders);
    }
    g_renders = 0;
}
