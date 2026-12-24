// game_lights.c - the five hooks (see game_lights.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_lights.h"

#include "../../platform/game/image.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stdint.h>
#include <string.h>

static constexpr uint32_t WRITE_SUN_RVA = 0x25e8c0;
#define WRITE_SUN_START "48 89 5C 24 08 57 48 83 EC 40 4C 8B 82 F8 02 00 00 48 8B FA 4D 85 C0 75 07 4C 8B 81"
static constexpr uint32_t DRAW_LAMP_RVA = 0x2605a0;
#define DRAW_LAMP_START "40 55 53 41 54 41 55 41 56 41 57 48 8D 6C 24 98 48 81 EC 68 01 00 00"
static constexpr uint32_t WRITE_FOG_RVA = 0x262750;
#define WRITE_FOG_START \
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 30 F3 0F 10 89 BC 02 00 00 F3 0F 10 81 B8 02 00 00"

/// FUN_140390390: draws a lamp for one of the areas of the scene it lights (thread that renders). A lamp in a doorway
/// is drawn for the outdoors and for the inside.
///
/// @param entry       The lamp in the area's list.
/// @param mark_front  Stencil bits that keep it to the area.
/// @param unused      Not read by the function; passed through.
/// @param predicate   A query the marking hangs on, or nullptr.
typedef void DrawAreaLamp(const uint8_t* entry, uint32_t mark_front, void* unused, void* predicate);
static constexpr uint32_t DRAW_AREA_LAMP_RVA = 0x390390;
#define DRAW_AREA_LAMP_START "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 40 8B 05"
/// Where an entry has the area it is for (a pointer; nullptr: the outdoors), and an area its own light (a pointer;
/// nullptr: the sun and sky of the outdoors light it, as they do an open porch).
static constexpr size_t ENTRY_AREA = 0x00;
static constexpr size_t AREA_LIGHT = 0x18;

/// FUN_140262160: lays the haze over the sky (thread that renders).
///
/// @param helper  The renderer's helper.
/// @param block   The scene's block, the one its sun is in.
typedef void DrawSkyHaze(void* helper, const float* block);
static constexpr uint32_t DRAW_SKY_HAZE_RVA = 0x262160;
#define DRAW_SKY_HAZE_START "48 89 5C 24 08 57 48 83 EC 40 4C 8B 82 00 03 00 00 48 8B F9 48 8B 0D"

/// Where a scene's block has its sun's shadow map, in floats (a pointer; nullptr: the scene has none).
static constexpr size_t SHADOW_MAP = 0xc2;

/// Where it has its haze's start and end and, 14 floats on, where the world stops being drawn (light_balance's).
static constexpr size_t HAZE_NUMBERS = 0xae;

/// FUN_14025e8c0: writes a scene's sun and sky into a lighting draw's constants, and binds its reflection and shadow
/// map (thread that renders).
///
/// @param helper  The renderer's helper.
/// @param block   The scene's sun and sky.
typedef void WriteSun(void* helper, const float* block);

/// FUN_1402605a0: draws a lamp (thread that renders).
///
/// @param helper      The renderer's helper.
/// @param block       The lamp.
/// @param masks       Volumes the lamp does not light.
/// @param mask_count  How many.
/// @param mark_front  Stencil bits handed on.
/// @param mark_back   The same.
/// @param predicate   A query the marking hangs on, or nullptr.
typedef void DrawLamp(void* helper, const uint8_t* block, void* const* masks, uint64_t mask_count, uint32_t mark_front,
                      uint32_t mark_back, void* predicate);

/// FUN_140262750: writes a scene's fog into a draw's constants (any thread that draws).
///
/// @param block      The scene's block, the one its sun is in.
/// @param constants  Receives them.
/// @param view       The camera.
typedef void WriteFog(const float* block, float* constants, const void* view);

static WriteSun write_sun_detour;
static DrawLamp draw_lamp_detour;
static WriteFog write_fog_detour;
static DrawAreaLamp draw_area_lamp_detour;
static DrawSkyHaze draw_sky_haze_detour;
static WriteSun* g_real_write_sun;
static DrawLamp* g_real_draw_lamp;
static WriteFog* g_real_write_fog;
static DrawAreaLamp* g_real_draw_area_lamp;
static DrawSkyHaze* g_real_draw_sky_haze;

static WSModLightBalance g_balance;
/// The lamp being drawn is outdoors; false: it stays the game's (inside, or in a window of the interface).
static bool g_lamp_outdoors;
static float g_daylight; ///< The light outdoors as it was last seen (wsmod_daylight).
static bool g_seen_outdoors; ///< Since the world was entered: g_daylight is the light there.
static bool g_changing; ///< False: the game's own light.

/// Logs, once, the haze and the view distance of the first scene outdoors.
///
/// @param block  The scene's block.
static void say_haze(const float* block) {
    static bool said;
    if (said) {
        return;
    }
    said = true;
    wsmod_log("lighting: the game's haze goes from %.0f to %.0f m here, and the world is drawn to %.0f m",
              (double)block[HAZE_NUMBERS], (double)block[HAZE_NUMBERS + 1], (double)block[HAZE_NUMBERS + 14]);
}

/// Replacement for FUN_14025e8c0 (see WriteSun): the game's, with a changed copy of the block.
///
/// @param helper  Passed through.
/// @param block   The scene's sun and sky.
static void write_sun_detour(void* helper, const float* block) {
    if (!g_changing) {
        g_real_write_sun(helper, block);
        return;
    }
    const void* shadow_map;
    memcpy(&shadow_map, &block[SHADOW_MAP], sizeof shadow_map);
    if (shadow_map) { // outdoors: not a house's inside, nor a character in a window
        g_daylight = wsmod_daylight(block);
        g_seen_outdoors = true;
        say_haze(block);
    }
    alignas(16) float changed[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(changed, block, sizeof changed);
    wsmod_balance_sun(changed, &g_balance);
    if (g_seen_outdoors && wsmod_scene_view_is_room_light(block)) {
        wsmod_balance_room(changed, &g_balance, g_daylight);
        static bool said;
        if (!said) {
            said = true;
            wsmod_log("lighting: rooms follow the light outdoors, down to %.0f%% of the game's at night",
                      (double)g_balance.room_night * 100.0);
        }
    }
    g_real_write_sun(helper, changed);
}

/// Replacement for FUN_1402605a0 (see DrawLamp): the game's, with a changed copy of the block.
///
/// @param helper      Passed through.
/// @param block       The lamp.
/// @param masks       Passed through.
/// @param mask_count  Passed through.
/// @param mark_front  Passed through.
/// @param mark_back   Passed through.
/// @param predicate   Passed through.
static void draw_lamp_detour(void* helper, const uint8_t* block, void* const* masks, const uint64_t mask_count,
                             const uint32_t mark_front, const uint32_t mark_back, void* predicate) {
    if (!g_changing || !g_lamp_outdoors) {
        g_real_draw_lamp(helper, block, masks, mask_count, mark_front, mark_back, predicate);
        return;
    }
    alignas(16) uint8_t changed[WSMOD_LAMP_BLOCK_BYTES];
    memcpy(changed, block, sizeof changed);
    const float strength = g_balance.lamp_night + (g_balance.lamp_day - g_balance.lamp_night) * g_daylight;
    wsmod_balance_lamp(changed, strength, g_balance.lamp_reach);
    g_real_draw_lamp(helper, changed, masks, mask_count, mark_front, mark_back, predicate);
}

/// Replacement for FUN_140390390 (see DrawAreaLamp): has the lamp follow the light outdoors while the game draws it for
/// an area that light reaches. Inside it stays the game's, day and night.
///
/// @param entry       The lamp in the area's list.
/// @param mark_front  Passed through.
/// @param unused      Passed through.
/// @param predicate   Passed through.
static void draw_area_lamp_detour(const uint8_t* entry, const uint32_t mark_front, void* unused, void* predicate) {
    const uint8_t* area;
    memcpy(&area, entry + ENTRY_AREA, sizeof area);
    const void* own_light = nullptr;
    if (area) {
        memcpy(&own_light, area + AREA_LIGHT, sizeof own_light);
    }
    g_lamp_outdoors = !own_light;
    g_real_draw_area_lamp(entry, mark_front, unused, predicate);
    g_lamp_outdoors = false;
}

/// Replacement for FUN_140262750 (see WriteFog): the game's, with a changed copy of the block. Threads that record
/// draws come here too; what they read changes only between frames.
///
/// @param block      The scene's block.
/// @param constants  Passed through.
/// @param view       Passed through.
static void write_fog_detour(const float* block, float* constants, const void* view) {
    if (!g_changing) {
        g_real_write_fog(block, constants, view);
        return;
    }
    alignas(16) float changed[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(changed, block, sizeof changed);
    wsmod_balance_fog(changed, &g_balance);
    g_real_write_fog(changed, constants, view);
}

/// Replacement for FUN_140262160 (see DrawSkyHaze): the game's, with a changed copy of the block.
///
/// @param helper  Passed through.
/// @param block   The scene's block.
static void draw_sky_haze_detour(void* helper, const float* block) {
    if (!g_changing) {
        g_real_draw_sky_haze(helper, block);
        return;
    }
    alignas(16) float changed[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(changed, block, sizeof changed);
    wsmod_balance_sky_haze(changed, &g_balance);
    g_real_draw_sky_haze(helper, changed);
}

/// Checks the bytes, then hooks the five.
bool wsmod_game_lights_install() {
    if (!wsmod_game_image_matches_pattern(WRITE_SUN_RVA, WRITE_SUN_START) ||
        !wsmod_game_image_matches_pattern(DRAW_LAMP_RVA, DRAW_LAMP_START) ||
        !wsmod_game_image_matches_pattern(WRITE_FOG_RVA, WRITE_FOG_START) ||
        !wsmod_game_image_matches_pattern(DRAW_AREA_LAMP_RVA, DRAW_AREA_LAMP_START) ||
        !wsmod_game_image_matches_pattern(DRAW_SKY_HAZE_RVA, DRAW_SKY_HAZE_START)) {
        wsmod_log("lighting: the lights' code is not the build this knows: the sun, sky, haze and lamps stay "
                  "the game's");
        return false;
    }
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, WRITE_SUN_RVA, (void*)write_sun_detour, (void**)&g_real_write_sun);
    wsmod_hook_list_add(&hooks, DRAW_LAMP_RVA, (void*)draw_lamp_detour, (void**)&g_real_draw_lamp);
    wsmod_hook_list_add(&hooks, WRITE_FOG_RVA, (void*)write_fog_detour, (void**)&g_real_write_fog);
    wsmod_hook_list_add(&hooks, DRAW_AREA_LAMP_RVA, (void*)draw_area_lamp_detour, (void**)&g_real_draw_area_lamp);
    wsmod_hook_list_add(&hooks, DRAW_SKY_HAZE_RVA, (void*)draw_sky_haze_detour, (void**)&g_real_draw_sky_haze);
    if (!wsmod_hook_list_install(&hooks, "lighting")) {
        wsmod_log("lighting: hook failed: the sun, sky, haze and lamps stay the game's");
        return false;
    }
    return true;
}

/// Keeps a copy.
void wsmod_game_lights_set(const WSModLightBalance* balance) {
    g_changing = balance != nullptr;
    if (balance) {
        g_balance = *balance;
    } else {
        g_seen_outdoors = false; // it may be another world next
    }
}
