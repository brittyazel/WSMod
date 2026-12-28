// hidden_characters.c - the test, the switch and the counts (see hidden_characters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hidden_characters.h"

#include "../../platform/files.h"
#include "../../platform/game/character_list.h"
#include "../../platform/log.h"
#include "../../utils/view_sides.h"

#include <windows.h>

#include <stdatomic.h>

static bool g_count_only;
static WSModFileSwitch g_off_switch;
/// Hidden characters are left out this frame (set before the render starts, read by its job).
static atomic_bool g_leaving_out;

static uint64_t g_frames; ///< Since the last log (main thread).
static atomic_ullong g_listed; ///< Characters in the camera's view...
static atomic_ullong g_hidden; ///< ...of them, hidden.

/// What the camera sees.
typedef struct {
    const WSModOcclusionMap* map; ///< The depth map.
    WSModViewSides sides; ///< The whole view's. The game listed the characters by a box far too large for them.
} View;

/// Decides about one character, and counts it when hidden: behind things, or beside the view.
///
/// @param context    What the camera sees (a View).
/// @param character  Unused.
/// @param min        Its box: the smallest corner.
/// @param max        The largest.
/// @return True to leave it out.
static bool leave_out(void* context, [[maybe_unused]] uint8_t* character, const float min[3], const float max[3]) {
    const View* view = context;
    const bool beside = wsmod_view_box_outside(&view->sides, min, max);
    if (!beside && wsmod_occlusion_map_test(view->map, min, max) != WSMOD_OCCLUSION_HIDDEN) {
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
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        wsmod_log("occlusion_cull: hide_characters %s",
                  g_off_switch.on ? "off (characters behind things are drawn)" : "on again");
    }
    g_frames++;
    atomic_store_explicit(&g_leaving_out, !g_count_only && !g_off_switch.on, memory_order_relaxed);
}

/// Walks the list. The view is the map's camera's: the scene's own planes are narrowed to the doorway while the
/// camera is in a room.
void wsmod_hidden_characters_leave_out(uint8_t* scene, const WSModOcclusionMap* map) {
    View view = {.map = map};
    float to_clip[4][4]; // a row for each of x, y, z and w, where the map's matrix has a column
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            to_clip[row][column] = map->view_projection.m[column][row];
        }
    }
    wsmod_view_sides(to_clip, &view.sides);
    const WSModCharactersLeftOut result = wsmod_character_list_filter(scene, WSMOD_CHARACTER_REACH_M, leave_out, &view);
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
