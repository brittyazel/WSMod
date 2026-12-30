// hidden_rooms.c - the test and the switch (see hidden_rooms.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hidden_rooms.h"

#include "../../platform/files.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <windows.h>

#include <stdatomic.h>
#include <string.h>

/// Where a room has its box, and its building's prop; and that its box.
static constexpr size_t ROOM_BOX = 0x20;
static constexpr size_t ROOM_PROP = 0x08;
static constexpr size_t PROP_BOX = 0x270;

static bool g_count_only;
static WSModFileSwitch g_off_switch;
/// Hidden rooms are left out this frame (set before the render starts, read by its job).
static atomic_bool g_leaving_out;

/// Its path and how often it is looked for.
void wsmod_hidden_rooms_init(const bool count_only) {
    g_count_only = count_only;
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\hide_rooms_off");
}

/// The switch's change is logged.
void wsmod_hidden_rooms_frame() {
    wsmod_file_switch_follow(&g_off_switch, GetTickCount64(),
                             "occlusion_cull: hide_rooms off (buildings behind things are drawn)",
                             "occlusion_cull: hide_rooms on again");
    atomic_store_explicit(&g_leaving_out, !g_count_only && !g_off_switch.on, memory_order_relaxed);
}

/// The room's box first: most are in sight.
bool wsmod_hidden_rooms_leave_out(const WSModOcclusionMap* map, const float* bounds) {
    if (!atomic_load_explicit(&g_leaving_out, memory_order_relaxed) ||
        wsmod_occlusion_map_test(map, bounds, bounds + 4) != WSMOD_OCCLUSION_HIDDEN) {
        return false;
    }
    const uint8_t* room = (const uint8_t*)bounds - ROOM_BOX;
    const uint8_t* prop = wsmod_pointer_at(room + ROOM_PROP);
    if (!prop) {
        return false;
    }
    float box[8];
    memcpy(box, prop + PROP_BOX, sizeof box);
    return wsmod_occlusion_map_test(map, box, box + 4) == WSMOD_OCCLUSION_HIDDEN;
}
