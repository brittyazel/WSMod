// hidden_characters.c - the test, the switch, and the counts (see hidden_characters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hidden_characters.h"

#include "../../platform/files.h"
#include "../../platform/game/character_list.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>

static bool g_count_only;
static WSModFileSwitch g_off_switch;
/// Hidden characters are left out this frame (set before the render starts, read by its job).
static atomic_bool g_leaving_out;

static uint64_t g_frames; ///< Since the last log (main thread).
static atomic_ullong g_listed; ///< Characters in the camera's view...
static atomic_ullong g_hidden; ///< ...of them, hidden.

/// Decides about one character, and counts it when hidden.
///
/// @param context    The depth map (a WSModOcclusionMap).
/// @param character  Unused.
/// @param min        Its box: the smallest corner.
/// @param max        The largest.
/// @return True to leave it out.
static bool leave_out(void* context, [[maybe_unused]] uint8_t* character, const float min[3], const float max[3]) {
    const WSModOcclusionMap* map = context;
    if (wsmod_occlusion_map_test(map, min, max) != WSMOD_OCCLUSION_HIDDEN) {
        return false;
    }
    atomic_fetch_add_explicit(&g_hidden, 1, memory_order_relaxed);
    return atomic_load_explicit(&g_leaving_out, memory_order_relaxed);
}

/// Its path and how often it is looked for.
void wsmod_hidden_characters_init(const bool count_only) {
    g_count_only = count_only;
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\hide_characters_off");
}

/// The switch's change is logged.
void wsmod_hidden_characters_frame() {
    wsmod_file_switch_follow(&g_off_switch, GetTickCount64(),
                             "occlusion_cull: hide_characters off (characters behind things are drawn)",
                             "occlusion_cull: hide_characters on again");
    g_frames++;
    atomic_store_explicit(&g_leaving_out, !g_count_only && !g_off_switch.on, memory_order_relaxed);
}

/// Walks the list.
void wsmod_hidden_characters_leave_out(uint8_t* scene, WSModOcclusionMap* map) {
    const WSModCharactersLeftOut result = wsmod_character_list_filter(scene, WSMOD_CHARACTER_REACH_M, leave_out, map);
    atomic_fetch_add_explicit(&g_listed, result.listed, memory_order_relaxed);
}

/// Per frame; nothing before the first.
void wsmod_hidden_characters_log() {
    const uint64_t listed = atomic_exchange_explicit(&g_listed, 0, memory_order_relaxed);
    const uint64_t hidden = atomic_exchange_explicit(&g_hidden, 0, memory_order_relaxed);
    if (g_frames > 0) {
        const double frames = (double)g_frames;
        const bool leaving_out = atomic_load_explicit(&g_leaving_out, memory_order_relaxed);
        wsmod_log("occlusion_cull: hide_characters: per frame (%llu frames): %.1f characters in view, %.1f hidden, %s",
                  (unsigned long long)g_frames, (double)listed / frames, (double)hidden / frames,
                  leaving_out ? "left out" : "drawn all the same");
    }
    g_frames = 0;
}
