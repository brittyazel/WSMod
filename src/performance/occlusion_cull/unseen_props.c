// unseen_props.c - the test, the switch and the counts (see unseen_props.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "unseen_props.h"

#include "../../platform/files.h"
#include "../../platform/log.h"
#include "../../utils/shadow_reach.h"

#include <windows.h>

#include <stdatomic.h>

static bool g_started;
static bool g_count_only;
static bool g_paused; ///< The whole feature is off (main thread).
static WSModFileSwitch g_off_switch;
/// Props are left out of the shadow map being drawn (set as its render starts, read by its jobs).
static atomic_bool g_leaving_out;

static uint64_t g_renders; ///< Shadow renders since the last log (main thread).
static atomic_ullong g_listed; ///< Props in the shadow map's view...
static atomic_ullong g_unseen; ///< ...of them, those that cannot show.

/// As the world's shadow map is about to be rendered: the switch, and whether props are left out of it. Nothing in a
/// frame that uses the last map again: no props are listed for it.
///
/// @param rendered  Whether the map is rendered in this frame.
static void shadow_render_starts(const bool rendered) {
    if (!rendered) {
        return;
    }
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        wsmod_log("occlusion_cull: skip_unseen_shadows %s",
                  g_off_switch.on ? "off (every prop is drawn into the shadow map)" : "on again");
    }
    g_renders++;
    const bool leaving_out = !g_count_only && !g_paused && !g_off_switch.on;
    atomic_store_explicit(&g_leaving_out, leaving_out, memory_order_relaxed); // the jobs start after it
}

/// Watches the shadow map's render, once.
bool wsmod_unseen_props_start(const bool count_only) {
    g_count_only = count_only;
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\skip_unseen_shadows_off", 1000);
    if (!wsmod_scene_view_watch_shadows(shadow_render_starts)) {
        wsmod_log("occlusion_cull: skip_unseen_shadows: the shadow map cannot be watched, every prop is drawn into it");
        return false;
    }
    g_started = true;
    return true;
}

/// Keeps it for the next shadow render.
void wsmod_unseen_props_pause(const bool paused) {
    g_paused = paused;
}

/// The box and its shadow against what the shadows are drawn for.
bool wsmod_unseen_props_leave_out(const WSModShadowCamera* camera, const float* bounds) {
    if (!g_started) {
        return false;
    }
    atomic_fetch_add_explicit(&g_listed, 1, memory_order_relaxed);
    if (wsmod_shadow_reach_may_show(camera, bounds, bounds + 4)) {
        return false;
    }
    atomic_fetch_add_explicit(&g_unseen, 1, memory_order_relaxed);
    return atomic_load_explicit(&g_leaving_out, memory_order_relaxed);
}

/// Per shadow render; nothing before the first.
void wsmod_unseen_props_log() {
    const uint64_t listed = atomic_exchange_explicit(&g_listed, 0, memory_order_relaxed);
    const uint64_t unseen = atomic_exchange_explicit(&g_unseen, 0, memory_order_relaxed);
    if (g_renders > 0) {
        const double renders = (double)g_renders;
        const bool leaving_out = atomic_load_explicit(&g_leaving_out, memory_order_relaxed);
        wsmod_log("occlusion_cull: skip_unseen_shadows: per map drawn (%llu): %.1f props in the shadow map's reach, "
                  "%.1f whose shadows cannot show, %s", (unsigned long long)g_renders, (double)listed / renders,
                  (double)unseen / renders, leaving_out ? "left out" : "drawn all the same");
    }
    g_renders = 0;
}
