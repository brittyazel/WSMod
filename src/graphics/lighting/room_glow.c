// room_glow.c - see room_glow.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "room_glow.h"

#include "../../platform/game/image.h"
#include "../../platform/game/sky_set.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"
#include "../../utils/fields.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// FUN_1402584d0: the glow's first step, which keeps the light that glows (BrightPassPS; thread that renders).
///
/// @param helper   The renderer's helper.
/// @param targets  What it reads and draws into.
/// @param from     Light up to this does not glow.
/// @param power    The power the rest is raised to.
typedef void KeepBright(void* helper, void* targets, float from, float power);
static constexpr uint32_t KEEP_BRIGHT_RVA = 0x2584d0;
#define KEEP_BRIGHT_START \
    "48 8B C4 48 89 58 18 48 89 70 20 55 57 41 56 48 8D 68 A1 48 81 EC C0 00 00 00 0F 29 70 D8 0F 29"

/// Where a scene has what works its skies out, and where that has the light that glows, for the picture.
static constexpr uint64_t SCENE_SKIES = 0x120;
static constexpr uint64_t SKIES_GLOW_FROM = 0x10bc;
/// A scene's fade to the look of the room the camera is in: the light of that room, the one it fades from (each a
/// pointer; nullptr: the outdoors), and how much of the first there is, 0 to 1 (FUN_1403724f0).
static constexpr uint64_t SCENE_ROOM_LIGHT = 0xa48;
static constexpr uint64_t SCENE_LAST_LIGHT = 0xa50;
static constexpr uint64_t SCENE_ROOM_SHARE = 0xa58;
/// Where a room's light has its sky, and a sky what works it out and the light that glows, as worked out for the hour.
static constexpr uint64_t LIGHT_SKY = 0x28;
static constexpr uint64_t SKY_SKIES = 0x18;
static constexpr uint64_t SKY_GLOW_FROM = 0xa7c;

static KeepBright keep_bright_detour;
static KeepBright* g_real_keep_bright;
static float g_share; ///< The least in rooms, as a share of that outdoors; 0: the game's.

/// From what light on things glow outdoors: that of its skies, two while one turns into the other.
static struct {
    const uint8_t* skies; ///< What worked them out; nullptr: none seen yet.
    bool read; ///< A picture was made with them: the next sky is of another frame.
    float share; ///< How much of the outdoors' sky they are together,
    float from; ///< and the light that glows, each by its share.
} g_outdoors;

/// Once the game has worked a sky out: notes the light that glows if it is one of the outdoors'.
///
/// @param sky  The sky.
static void sky_worked_out(uint8_t* sky) {
    const float share = wsmod_sky_outdoor_share(sky);
    const uint8_t* scene = wsmod_world_scene();
    const uint8_t* skies = wsmod_pointer_at(sky + SKY_SKIES);
    if (!(share > 0.0f) || !scene || skies != wsmod_pointer_at(scene + SCENE_SKIES)) {
        return;
    }
    if (g_outdoors.read || g_outdoors.skies != skies) {
        g_outdoors.skies = skies;
        g_outdoors.read = false;
        g_outdoors.share = 0.0f;
        g_outdoors.from = 0.0f;
    }
    float from;
    memcpy(&from, sky + SKY_GLOW_FROM, sizeof from);
    g_outdoors.share += share;
    g_outdoors.from += share * from;
}

/// Follows a pointer.
///
/// @param address  Where it is.
/// @return It; 0 if it cannot be read.
static uint64_t pointer_at(const uint64_t address) {
    uint64_t pointer;
    return wsmod_memory_read(address, &pointer, sizeof pointer) ? pointer : 0;
}

/// How much more light than in the game something needs to glow in a room.
///
/// @param light  The room's light; 0: the outdoors.
/// @param least  The least that is to glow.
/// @return It; 0 outdoors and in a room that has the least or more.
static float missing_in(const uint64_t light, const float least) {
    const uint64_t sky = light != 0 ? pointer_at(light + LIGHT_SKY) : 0;
    float from;
    if (sky == 0 || !wsmod_memory_read(sky + SKY_GLOW_FROM, &from, sizeof from) || !isfinite(from)) {
        return 0.0f;
    }
    return fmaxf(least - from, 0.0f);
}

/// The same for the picture: that of the room, and that of what the game fades from, by how much of each there is.
///
/// @param from  From what light on the picture glows, as the game has it.
/// @return It; 0 for another picture than the world's.
static float missing_in_picture(const float from) {
    const uint64_t scene = (uint64_t)(uintptr_t)wsmod_world_scene();
    const uint64_t skies = scene != 0 ? pointer_at(scene + SCENE_SKIES) : 0;
    if (skies == 0 || skies != (uint64_t)(uintptr_t)g_outdoors.skies) {
        return 0.0f;
    }
    float worlds;
    float share;
    if (!wsmod_memory_read(skies + SKIES_GLOW_FROM, &worlds, sizeof worlds) ||
        worlds != from || !wsmod_memory_read(scene + SCENE_ROOM_SHARE, &share, sizeof share) ||
        !(share >= 0.0f && share <= 1.0f)) {
        return 0.0f;
    }
    g_outdoors.read = true;
    const float least = g_outdoors.from / g_outdoors.share * g_share;
    const float in_room = missing_in(pointer_at(scene + SCENE_ROOM_LIGHT), least);
    const float in_last = missing_in(pointer_at(scene + SCENE_LAST_LIGHT), least);
    return in_room * share + in_last * (1.0f - share);
}

/// Replacement for FUN_1402584d0 (see KeepBright): the game's, with less light that glows in a room.
///
/// @param helper   Passed through.
/// @param targets  Passed through.
/// @param from     Raised in a room.
/// @param power    Passed through.
static void keep_bright_detour(void* helper, void* targets, const float from, const float power) {
    const float missing = g_share > 0.0f ? missing_in_picture(from) : 0.0f;
    static bool said;
    if (missing > 0.0f && !said) {
        said = true;
        wsmod_log("lighting: the camera is in a room where more light glows than outdoors, where it does from %.0f%% of "
                  "white on: here too now", (double)(g_outdoors.from / g_outdoors.share) * 100.0);
    }
    g_real_keep_bright(helper, targets, from + missing, power);
}

/// Checks the bytes, then hooks them, the glow last: without the outdoors' skies it changes nothing.
bool wsmod_room_glow_install() {
    if (!wsmod_game_image_matches_pattern(KEEP_BRIGHT_RVA, KEEP_BRIGHT_START)) {
        wsmod_log("lighting: the code for the glow is not the build this knows: rooms glow as in the game");
        return false;
    }
    const WSModSkyWatcher watcher = {.after = sky_worked_out};
    if (!wsmod_sky_set_watch(&watcher)) {
        wsmod_log("lighting: the outdoors' glow cannot be read: rooms glow as in the game");
        return false;
    }
    if (!wsmod_hook_install(KEEP_BRIGHT_RVA, (void*)keep_bright_detour, (void**)&g_real_keep_bright)) {
        wsmod_log("lighting: hook failed: rooms glow as in the game");
        return false;
    }
    return true;
}

/// Read at the next call.
void wsmod_room_glow_set(const float share) {
    g_share = share;
}
