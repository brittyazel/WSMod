// day_clock.c - see day_clock.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "day_clock.h"

#include "image.h"
#include "world.h"
#include "../hook.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// The hours at which the game's skies end their night and begin it, and how long their dawn and dusk take.
static constexpr float NIGHT_ENDS = 2.0f;
static constexpr float NIGHT_BEGINS = 22.0f;
static constexpr float DAWN = 1.0f;

/// Where a scene has the time it is at, in seconds since midnight (a uint32_t).
static constexpr size_t SCENE_SECONDS = 0x380;

/// FUN_140367de0: sets it (the world's update).
///
/// @param scene    The scene.
/// @param seconds  The time.
/// @return 0.
typedef uint64_t SetTime(uint8_t* scene, uint32_t seconds);
static constexpr uint32_t SET_TIME_RVA = 0x367de0;
#define SET_TIME_START "89 91 80 03 00 00 33 C0 C3 CC CC CC CC CC CC CC"
static SetTime set_time_detour;
static SetTime* g_real_set_time;

static bool g_stretched;

/// Replacement for FUN_140367de0 (see SetTime): the world's scene gets the game's hour that ours is like.
///
/// @param scene    The scene.
/// @param seconds  The world's time.
/// @return What the game's returns.
static uint64_t set_time_detour(uint8_t* scene, const uint32_t seconds) {
    if (!g_stretched || scene != wsmod_world_scene()) {
        return g_real_set_time(scene, seconds);
    }
    const float hour = fmodf((float)seconds / 3600.0f, 24.0f);
    return g_real_set_time(scene, (uint32_t)(wsmod_day_clock_games_hour(hour) * 3600.0f));
}

/// Checks its bytes: all of the function, and what is after it.
bool wsmod_day_clock_install() {
    return wsmod_game_image_matches_pattern(SET_TIME_RVA, SET_TIME_START) &&
        wsmod_hook_install(SET_TIME_RVA, (void*)set_time_detour, (void**)&g_real_set_time);
}

/// The game sets the time in every frame, so nothing has to be put back.
void wsmod_day_clock_stretch(const bool stretched) {
    g_stretched = stretched;
}

/// The day's hours stretched over the light ones, the night's over the dark.
float wsmod_day_clock_games_hour(const float hour) {
    if (hour >= WSMOD_SUNRISE && hour < WSMOD_SUNSET) {
        const float share = (hour - WSMOD_SUNRISE) / (WSMOD_SUNSET - WSMOD_SUNRISE);
        return NIGHT_ENDS + share * (NIGHT_BEGINS - NIGHT_ENDS);
    }
    const float since = hour >= WSMOD_SUNSET ? hour - WSMOD_SUNSET : hour + 24.0f - WSMOD_SUNSET;
    const float share = since / (24.0f - WSMOD_SUNSET + WSMOD_SUNRISE);
    return fmodf(NIGHT_BEGINS + share * (24.0f - NIGHT_BEGINS + NIGHT_ENDS), 24.0f);
}

/// By the time the scene is at, and how far that is from midnight, either way.
float wsmod_day_clock_day() {
    static_assert(NIGHT_ENDS == 24.0f - NIGHT_BEGINS, "midnight is in the middle of the night");
    const uint8_t* scene = wsmod_world_scene();
    if (!scene) {
        return 1.0f;
    }
    uint32_t seconds;
    memcpy(&seconds, scene + SCENE_SECONDS, sizeof seconds);
    const float hour = fmodf((float)seconds / 3600.0f, 24.0f);
    const float from_midnight = fminf(hour, 24.0f - hour);
    return fminf(fmaxf((from_midnight - NIGHT_ENDS) / DAWN, 0.0f), 1.0f);
}
