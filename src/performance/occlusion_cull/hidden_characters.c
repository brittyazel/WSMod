// hidden_characters.c - the test, the switch and the counts (see hidden_characters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hidden_characters.h"

#include "../../platform/files.h"
#include "../../platform/game/character_list.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"
#include "../../utils/shadow_reach.h"

#include <windows.h>

#include <stdatomic.h>
#include <string.h>

static WSModFileSwitch g_off_switch;
/// Hidden characters are left out this frame (set before the render starts, read by its job).
static atomic_bool g_leaving_out;

static uint64_t g_frames; ///< Since the last log (main thread).
static atomic_ullong g_listed; ///< Characters in the camera's view...
static atomic_ullong g_hidden; ///< ...of them, hidden.

/// How much larger than its body a character is taken to be: for what it holds or rides, and for how far it moves
/// before the depth map shows it.
static constexpr float MARGIN_M = 2.5f;

/// What the camera sees.
typedef struct {
    const WSModOcclusionMap* map; ///< The depth map.
    float planes[6][4]; ///< The whole view's planes. The game listed the characters by a box far too large for them.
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
    constexpr float down[3] = {0.0f, -1.0f, 0.0f}; // (any way will do: the box is not moved)
    const bool in_view = wsmod_shadow_reach_in_view(view->planes, min, max, down, 0.0f);
    if (in_view && wsmod_occlusion_map_test(view->map, min, max) != WSMOD_OCCLUSION_HIDDEN) {
        return false;
    }
    atomic_fetch_add_explicit(&g_hidden, 1, memory_order_relaxed);
    return atomic_load_explicit(&g_leaving_out, memory_order_relaxed);
}

/// Its path and how often it is looked for.
void wsmod_hidden_characters_init() {
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\hide_characters_off", 1000);
}

/// The switch's change is logged.
void wsmod_hidden_characters_frame(const bool culling) {
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        wsmod_log("occlusion_cull: hide_characters %s",
                  g_off_switch.on ? "off (characters behind things are drawn)" : "on again");
    }
    g_frames++;
    atomic_store_explicit(&g_leaving_out, culling && !g_off_switch.on, memory_order_relaxed);
}

/// Walks the list.
void wsmod_hidden_characters_leave_out(uint8_t* scene, const WSModOcclusionMap* map) {
    View view = {.map = map};
    memcpy(view.planes, scene + WSMOD_SCENE_WHOLE_PLANES, sizeof view.planes);
    const WSModCharactersLeftOut result = wsmod_character_list_filter(scene, MARGIN_M, leave_out, &view);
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
