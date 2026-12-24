// game_lights.c - the seven hooks (see game_lights.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_lights.h"

#include "sky_suns.h"

#include "../../platform/game/image.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <windows.h>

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

/// FUN_140366730: lights a scene: the outdoors, each room in view and the doorways between them, with their lamps
/// (thread that renders).
///
/// @param scene      The scene.
/// @param pass       What is lit (the scene, the plants, the water).
/// @param passed_on  Handed on as it came, as is the next.
/// @return An HRESULT.
typedef uint64_t LightScene(const uint8_t* scene, uint32_t pass, void* passed_on, void* passed_on_2);
static constexpr uint32_t LIGHT_SCENE_RVA = 0x366730;
#define LIGHT_SCENE_START "40 53 41 55 41 56 41 57 48 83 EC 58 4C 8B E9 48 8B 89 48 18 00 00 C7 44"

/// FUN_140262160: lays the haze over the sky (thread that renders).
///
/// @param helper  The renderer's helper.
/// @param block   The scene's block, the one its sun is in.
typedef void DrawSkyHaze(void* helper, const float* block);
static constexpr uint32_t DRAW_SKY_HAZE_RVA = 0x262160;
#define DRAW_SKY_HAZE_START "48 89 5C 24 08 57 48 83 EC 40 4C 8B 82 00 03 00 00 48 8B F9 48 8B 0D"

/// Where a scene's block has its haze's start and end and, 14 floats on, where the world stops being drawn
/// (light_balance's).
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

static LightScene light_scene_detour;
static WriteSun write_sun_detour;
static DrawLamp draw_lamp_detour;
static WriteFog write_fog_detour;
static DrawAreaLamp draw_area_lamp_detour;
static DrawSkyHaze draw_sky_haze_detour;
static LightScene* g_real_light_scene;
static WriteSun* g_real_write_sun;
static DrawLamp* g_real_draw_lamp;
static WriteFog* g_real_write_fog;
static DrawAreaLamp* g_real_draw_area_lamp;
static DrawSkyHaze* g_real_draw_sky_haze;

static constexpr uint32_t SET_SKY_RVA = 0x7d3560;
#define SET_SKY_START "40 55 53 41 55 41 57 48 8B EC 48 83 EC 78 48 8B 01 44 8B FA 48 8D 55 B8"
/// FUN_1407d3560: works out what a sky looks like at a time of day (thread that renders).
///
/// @param sky   The sky.
/// @param time  The time, in seconds since midnight.
typedef void SetSky(uint8_t* sky, uint32_t time);
static SetSky set_sky_detour;
static SetSky* g_real_set_sky;

/// When a sky with a painting was last worked out (GetTickCount64), and for how long after that the sky counts as one:
/// the game works each out every frame, two while one turns into the other.
static uint64_t g_painted_ms;
static constexpr uint64_t PAINTED_FOR_MS = 1000;

static WSModLightBalance g_balance;
static bool g_lighting_world; ///< The world's scene is being lit: what is not lit by the outdoors is a room.
/// The lamp being drawn is outdoors; false: it stays the game's (inside, or in a window of the interface).
static bool g_lamp_outdoors;
static float g_daylight; ///< The light outdoors as it was last seen (wsmod_daylight).
static const uint8_t* g_daylight_world; ///< The world's scene g_daylight was seen in; nullptr: in none yet.
static DWORD g_render_thread; ///< The thread that lights the scenes; 0 before the first.
static bool g_haze_ordinary; ///< Of the haze whose constants that thread wrote last (wsmod_haze_is_ordinary).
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

/// Whether g_daylight is that of the world the player is in now.
///
/// @return False until its outdoors was lit once: a dungeon may have none.
static bool daylight_known() {
    return g_daylight_world && g_daylight_world == wsmod_scene_view_world();
}

/// Replacement for FUN_140366730 (see LightScene): notes that the world is being lit. (Its list of the rooms in view
/// does not do to tell a room's light: a doorway is also lit by the room behind it, which may not be in view.)
///
/// @param scene        Passed through.
/// @param pass         Passed through.
/// @param passed_on    Passed through.
/// @param passed_on_2  Passed through.
/// @return What the game's function returns.
static uint64_t light_scene_detour(const uint8_t* scene, const uint32_t pass, void* passed_on, void* passed_on_2) {
    g_lighting_world = scene == wsmod_scene_view_world();
    const uint64_t result = g_real_light_scene(scene, pass, passed_on, passed_on_2);
    g_lighting_world = false;
    return result;
}

/// Replacement for FUN_14025e8c0 (see WriteSun): the game's, with a changed copy of the block of the
/// outdoors or of a room.
///
/// @param helper  Passed through.
/// @param block   The scene's sun and sky.
static void write_sun_detour(void* helper, const float* block) {
    g_render_thread = GetCurrentThreadId();
    const bool outdoors = g_changing && wsmod_scene_view_is_outdoor_light(block);
    const bool room = g_changing && !outdoors && g_lighting_world;
    if (!outdoors && !room) { // or a character in a window of the interface, which has a light of its own
        g_real_write_sun(helper, block);
        return;
    }
    alignas(16) float changed[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(changed, block, sizeof changed);
    if (outdoors) {
        g_daylight = wsmod_daylight(block);
        g_daylight_world = wsmod_scene_view_world();
        say_haze(block);
        wsmod_balance_sun(changed, &g_balance);
    } else if (daylight_known()) {
        wsmod_balance_room(changed, &g_balance, g_daylight);
        static bool said;
        if (!said) {
            said = true;
            wsmod_log("lighting: rooms follow the light outdoors, from %.0f%% of the game's by day to %.0f%% at night",
                      (double)g_balance.room_day * 100.0, (double)g_balance.room_night * 100.0);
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
    if (!g_changing || !g_lamp_outdoors || !daylight_known()) {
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
    if (GetCurrentThreadId() == g_render_thread) {
        g_haze_ordinary = wsmod_haze_is_ordinary(block) > 0.0f;
    }
    if (!g_changing) {
        g_real_write_fog(block, constants, view);
        return;
    }
    alignas(16) float changed[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(changed, block, sizeof changed);
    wsmod_balance_fog(changed, &g_balance);
    g_real_write_fog(changed, constants, view);
}

/// Replacement for FUN_1407d3560 (see SetSky): the game's, then the suns made brighter, and a painted sky noted.
///
/// @param sky   The sky.
/// @param time  Passed through.
static void set_sky_detour(uint8_t* sky, const uint32_t time) {
    g_real_set_sky(sky, time);
    if (!g_changing) {
        return;
    }
    const WSModSkyFound found = wsmod_sky_suns_brighten(sky, g_balance.sun_shine, wsmod_memory_read);
    if (found.painted) {
        g_painted_ms = GetTickCount64();
    }
    static bool said;
    if (found.suns > 0 && !said) {
        said = true;
        wsmod_log("lighting: the sky's suns shine %.0f%% as bright (%u here)", (double)g_balance.sun_shine * 100.0,
                  found.suns);
    }
}

/// Replacement for FUN_140262160 (see DrawSkyHaze): the game's, with a changed copy of the block if the sky is painted.
/// Over any other the haze only dimmed what is in it: of a sun hardly anything was left.
///
/// @param helper  Passed through.
/// @param block   The scene's block.
static void draw_sky_haze_detour(void* helper, const float* block) {
    if (!g_changing || g_painted_ms == 0 || GetTickCount64() - g_painted_ms > PAINTED_FOR_MS) {
        g_real_draw_sky_haze(helper, block);
        return;
    }
    alignas(16) float changed[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(changed, block, sizeof changed);
    wsmod_balance_sky_haze(changed, &g_balance);
    g_real_draw_sky_haze(helper, changed);
}

/// Checks the bytes, then hooks the seven.
bool wsmod_game_lights_install() {
    if (!wsmod_game_image_matches_pattern(LIGHT_SCENE_RVA, LIGHT_SCENE_START) ||
        !wsmod_game_image_matches_pattern(WRITE_SUN_RVA, WRITE_SUN_START) ||
        !wsmod_game_image_matches_pattern(DRAW_LAMP_RVA, DRAW_LAMP_START) ||
        !wsmod_game_image_matches_pattern(WRITE_FOG_RVA, WRITE_FOG_START) ||
        !wsmod_game_image_matches_pattern(DRAW_AREA_LAMP_RVA, DRAW_AREA_LAMP_START) ||
        !wsmod_game_image_matches_pattern(DRAW_SKY_HAZE_RVA, DRAW_SKY_HAZE_START) ||
        !wsmod_game_image_matches_pattern(SET_SKY_RVA, SET_SKY_START)) {
        wsmod_log("lighting: the lights' code is not the build this knows: the sun, sky, haze and lamps stay "
                  "the game's");
        return false;
    }
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, LIGHT_SCENE_RVA, (void*)light_scene_detour, (void**)&g_real_light_scene);
    wsmod_hook_list_add(&hooks, WRITE_SUN_RVA, (void*)write_sun_detour, (void**)&g_real_write_sun);
    wsmod_hook_list_add(&hooks, DRAW_LAMP_RVA, (void*)draw_lamp_detour, (void**)&g_real_draw_lamp);
    wsmod_hook_list_add(&hooks, WRITE_FOG_RVA, (void*)write_fog_detour, (void**)&g_real_write_fog);
    wsmod_hook_list_add(&hooks, DRAW_AREA_LAMP_RVA, (void*)draw_area_lamp_detour, (void**)&g_real_draw_area_lamp);
    wsmod_hook_list_add(&hooks, DRAW_SKY_HAZE_RVA, (void*)draw_sky_haze_detour, (void**)&g_real_draw_sky_haze);
    wsmod_hook_list_add(&hooks, SET_SKY_RVA, (void*)set_sky_detour, (void**)&g_real_set_sky);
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
        g_daylight_world = nullptr; // it may be another world next
    }
}

/// As write_fog_detour noted.
bool wsmod_game_lights_haze_is_ordinary() {
    return g_haze_ordinary;
}
