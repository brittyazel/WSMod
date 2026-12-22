// hidden_characters.c - the test, the mark, the switch and the counts (see hidden_characters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hidden_characters.h"

#include "../../platform/files.h"
#include "../../platform/game/character_list.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <string.h>

static WSModFileSwitch g_off_switch;
/// Hidden characters are left out this frame (set before the render starts, read by its job).
static atomic_bool g_leaving_out;

static uint64_t g_frames; ///< Since the last log (main thread).
static atomic_ullong g_listed; ///< Characters in the camera's view...
static atomic_ullong g_hidden; ///< ...of them, hidden.

/// What the walk of the list needs to decide.
typedef struct {
    const WSModOcclusionMap* map;
    int32_t frame;
    bool leaving_out;
} Walk;

/// Decides about one character: counted when hidden, and marked as drawn when left out for it.
///
/// @param context    The Walk.
/// @param character  The character.
/// @param min        Its box: the smallest corner.
/// @param max        The largest.
/// @return True to leave it out.
static bool leave_out(void* context, uint8_t* character, const float min[3], const float max[3]) {
    const Walk* walk = context;
    if (wsmod_occlusion_map_test(walk->map, min, max) != WSMOD_OCCLUSION_HIDDEN) {
        return false;
    }
    atomic_fetch_add_explicit(&g_hidden, 1, memory_order_relaxed);
    if (!walk->leaving_out) {
        return false;
    }
    memcpy(character + WSMOD_CHARACTER_DRAWN_FRAME, &walk->frame, sizeof walk->frame);
    return true;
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
void wsmod_hidden_characters_leave_out(uint8_t* scene, const WSModOcclusionMap* map, const int32_t frame) {
    Walk walk = {
            .map = map, .frame = frame, .leaving_out = atomic_load_explicit(&g_leaving_out, memory_order_relaxed),
        };
    const WSModCharactersLeftOut result = wsmod_character_list_filter(scene, leave_out, &walk);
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
