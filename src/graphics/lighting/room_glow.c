// room_glow.c - see room_glow.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "room_glow.h"

#include "../../platform/game/sky_set.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// Where a scene has what works its skies out, and a sky that and from what light on things glow in it. The game sets
/// that for the hour each time it works the sky out, then mixes the skies' by how much of each there is
/// (FUN_1407c4fc0).
static constexpr size_t SCENE_SKIES = 0x120;
static constexpr size_t SKY_SKIES = 0x18;
static constexpr size_t SKY_GLOW_FROM = 0xa7c;

static float g_share; ///< The least in rooms, as a share of that outdoors; 0: the game's.

/// From what light on things glow outdoors.
static struct {
    const uint8_t* skies; ///< What works them out.
    float from; ///< As of the last frame; 0: not known yet.
    float share; ///< In this frame: how much of the outdoors' sky was worked out (two, while one turns into the other),
    float sum; ///< and the light, each by its share.
} g_outdoors;

/// Once the game has worked a sky out: notes the light if it is one of the outdoors', and raises it if it is a room's.
/// A room's may come first, so it goes by the last frame's.
///
/// @param sky  The sky.
static void sky_worked_out(uint8_t* sky) {
    const uint8_t* scene = wsmod_world_scene();
    const uint8_t* skies = wsmod_pointer_at(sky + SKY_SKIES);
    if (!scene || skies != wsmod_pointer_at(scene + SCENE_SKIES)) {
        return; // of a picture in the interface
    }
    if (skies != g_outdoors.skies) {
        memset(&g_outdoors, 0, sizeof g_outdoors);
        g_outdoors.skies = skies;
    }
    float from;
    memcpy(&from, sky + SKY_GLOW_FROM, sizeof from);
    const float outdoors = wsmod_sky_outdoor_share(sky);
    if (outdoors > 0.0f) {
        g_outdoors.share += outdoors;
        g_outdoors.sum += outdoors * from;
        return;
    }
    const float least = g_outdoors.from * g_share;
    if (!(wsmod_sky_room_share(sky) > 0.0f) || !(from < least)) {
        return;
    }
    memcpy(sky + SKY_GLOW_FROM, &least, sizeof least);
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("lighting: the camera is in a room where more light glows than outdoors, where it does from %.0f%% of "
                  "white on: here too now", (double)g_outdoors.from * 100.0);
    }
}

/// Watches the skies being worked out.
bool wsmod_room_glow_install() {
    const WSModSkyWatcher watcher = {.after = sky_worked_out};
    if (!wsmod_sky_set_watch(&watcher)) {
        wsmod_log("lighting: the skies cannot be watched: rooms glow as in the game");
        return false;
    }
    return true;
}

/// This frame's is the last frame's from now on.
void wsmod_room_glow_frame_end() {
    if (g_outdoors.share > 0.0f) {
        g_outdoors.from = g_outdoors.sum / g_outdoors.share;
    }
    g_outdoors.share = 0.0f;
    g_outdoors.sum = 0.0f;
}

/// Read at the next sky.
void wsmod_room_glow_set(const float share) {
    g_share = share;
}
