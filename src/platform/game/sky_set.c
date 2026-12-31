// sky_set.c - the hook on FUN_1407d3560 (see sky_set.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_set.h"

#include "image.h"
#include "world.h"
#include "../hook.h"
#include "../log.h"
#include "../../utils/fields.h"

#include <stddef.h>
#include <string.h>

static constexpr uint32_t SET_SKY_RVA = 0x7d3560;
#define SET_SKY_START "40 55 53 41 55 41 57 48 8B EC 48 83 EC 78 48 8B 01 44 8B FA 48 8D 55 B8"

/// FUN_1407d3560: works out what a sky looks like at the time its manager holds (thread that renders).
///
/// @param sky    The sky.
/// @param flags  Bit 0: the sky's timed sounds may start.
typedef void SetSky(uint8_t* sky, uint32_t flags);
static SetSky set_sky_detour;
static SetSky* g_real_set_sky;

static constexpr size_t MOST_WATCHERS = 4;
static WSModSkyWatcher g_watchers[MOST_WATCHERS];
static size_t g_watcher_count;

/// Replacement for FUN_1407d3560 (see SetSky): the watchers before, the game's, the watchers after.
///
/// @param sky    The sky.
/// @param flags  Passed through.
static void set_sky_detour(uint8_t* sky, const uint32_t flags) {
    for (size_t i = 0; i < g_watcher_count; i++) {
        if (g_watchers[i].before) {
            g_watchers[i].before(sky);
        }
    }
    g_real_set_sky(sky, flags);
    for (size_t i = 0; i < g_watcher_count; i++) {
        g_watchers[i].after(sky);
    }
}

/// The sky's layers' shares together, as the game's function has just worked them out.
float wsmod_sky_share(const uint8_t* sky) {
    static constexpr size_t SKY_SHARE = 0x5c;
    float share;
    memcpy(&share, sky + SKY_SHARE, sizeof share);
    return share;
}

/// The share in the lowest of its three layers, which the game clears once it has put the skies together.
float wsmod_sky_outdoor_share(const uint8_t* sky) {
    static constexpr size_t SKY_LOWEST_LAYER = 0x50;
    float share;
    memcpy(&share, sky + SKY_LOWEST_LAYER, sizeof share);
    return share;
}

/// The share in the middle layer (FUN_1403726d0 sets it from the scene's fade between rooms).
float wsmod_sky_room_share(const uint8_t* sky) {
    static constexpr size_t SKY_MIDDLE_LAYER = 0x54;
    float share;
    memcpy(&share, sky + SKY_MIDDLE_LAYER, sizeof share);
    return share;
}

/// One of its fields.
const uint8_t* wsmod_sky_skies(const uint8_t* sky) {
    static constexpr size_t SKY_SKIES = 0x18;
    return wsmod_pointer_at(sky + SKY_SKIES);
}

/// The scene has what works its skies out too.
bool wsmod_sky_of_world(const uint8_t* sky) {
    static constexpr size_t SCENE_SKIES = 0x120;
    const uint8_t* scene = wsmod_world_scene();
    return scene && wsmod_sky_skies(sky) == wsmod_pointer_at(scene + SCENE_SKIES);
}

/// One of its fields.
const uint8_t* wsmod_sky_file(const uint8_t* sky) {
    static constexpr size_t SKY_FILE = 0x8;
    return wsmod_pointer_at(sky + SKY_FILE);
}

/// By what loads it, which is gone when it is done (FUN_1407d2220).
bool wsmod_sky_loaded(const uint8_t* sky) {
    static constexpr size_t SKY_LOADER = 0xd8;
    return !wsmod_pointer_at(sky + SKY_LOADER) && wsmod_sky_file(sky);
}

/// One of its fields, set as it is made (FUN_1407d1f00).
uint64_t wsmod_sky_path(const uint8_t* sky) {
    static constexpr size_t SKY_PATH = 0x90;
    return (uint64_t)(uintptr_t)wsmod_pointer_at(sky + SKY_PATH);
}

/// By its first bytes, until the hook is over them.
bool wsmod_sky_set_known() {
    return g_real_set_sky || wsmod_game_image_matches_pattern(SET_SKY_RVA, SET_SKY_START);
}

/// Hooks it the first time.
bool wsmod_sky_set_watch(const WSModSkyWatcher* watcher) {
    if (g_watcher_count == MOST_WATCHERS) {
        wsmod_log("sky_set: too many watchers");
        return false;
    }
    if (!wsmod_sky_set_known()) {
        wsmod_log("sky_set: the sky's code is not the build this knows");
        return false;
    }
    if (!g_real_set_sky &&
        !wsmod_hook_install(SET_SKY_RVA, (void*)set_sky_detour, (void**)&g_real_set_sky)) {
        wsmod_log("sky_set: hook failed");
        return false;
    }
    g_watchers[g_watcher_count] = *watcher;
    g_watcher_count++;
    return true;
}
