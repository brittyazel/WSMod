// game_lights.c - the four hooks (see game_lights.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_lights.h"

#include "world_skies.h"

#include "../../platform/game/image.h"
#include "../../platform/game/outdoor_light.h"
#include "../../platform/game/sky_light.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/// FUN_140262c40: turns a light from the world into the camera's space (main thread, before the scene is drawn). The
/// game has just copied it there, for the outdoors and for each room with a light of its own, and all that is drawn
/// reads it: what is solid, what is seen through, particles, and the haze. So it is changed here, once, and made anew
/// each frame.
///
/// @param block    The sun and sky; changed.
/// @param view     The camera's matrix.
/// @param turned   The same, turned around.
typedef void TurnLight(float* block, const float* view, void* turned);
static constexpr uint32_t TURN_LIGHT_RVA = 0x262c40;
#define TURN_LIGHT_START "48 89 5C 24 18 48 89 74 24 20 57 48 81 EC 90 00 00 00 48 8B 05"
static constexpr uint32_t DRAW_LAMP_RVA = 0x2605a0;
#define DRAW_LAMP_START "40 55 53 41 54 41 55 41 56 41 57 48 8D 6C 24 98 48 81 EC 68 01 00 00"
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
/// Where that light has the scene it is in, and its block, as the camera sees it.
static constexpr size_t LIGHT_SCENE = 0x10;
static constexpr size_t LIGHT_BLOCK = 0x40;

/// FUN_140262160: lays the haze over the sky (thread that renders).
///
/// @param helper  The renderer's helper.
/// @param block   The scene's block, the one its sun is in.
typedef void DrawSkyHaze(void* helper, const float* block);
static constexpr uint32_t DRAW_SKY_HAZE_RVA = 0x262160;
#define DRAW_SKY_HAZE_START "48 89 5C 24 08 57 48 83 EC 40 4C 8B 82 00 03 00 00 48 8B F9 48 8B 0D"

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

static TurnLight turn_light_detour;
static DrawLamp draw_lamp_detour;
static DrawAreaLamp draw_area_lamp_detour;
static DrawSkyHaze draw_sky_haze_detour;
static TurnLight* g_real_turn_light;
static DrawLamp* g_real_draw_lamp;
static DrawAreaLamp* g_real_draw_area_lamp;
static DrawSkyHaze* g_real_draw_sky_haze;

static WSModLightBalance g_balance;
/// Where the lamp being drawn shines: the light on the ground there; nullptr: it stays the game's.
static const WSModGroundLight* g_lamp_ground;
static bool g_lamp_inside; ///< That is a room's floor.
/// The room whose lamps were drawn last (its light, by address), and the light on its floor.
static const uint8_t* g_floor_of;
static WSModGroundLight g_floor;
static float g_daylight; ///< How much of a day it is outdoors, as it was last lit.
static WSModGroundLight g_ground; ///< And the light on the ground there.
static float g_up[3]; ///< The way up in the camera's space then.
static const uint8_t* g_daylight_world; ///< The world's scene g_daylight was seen in; nullptr: in none yet.
static bool g_changing; ///< False: the game's own light.

/// Whether g_daylight is that of the world the player is in now.
///
/// @return False until its outdoors was lit once: a dungeon may have none.
static bool daylight_known() {
    return g_daylight_world && g_daylight_world == wsmod_world_scene();
}

/// Learns which way is up in the space of the world's light: the second number of each of the camera's axes.
///
/// @param scene  The world's scene.
static void read_up(const uint8_t* scene) {
    for (size_t axis = 0; axis < 3; axis++) {
        memcpy(&g_up[axis], scene + WSMOD_SCENE_VIEW_AXES + (axis * 4 + 1) * sizeof(float), sizeof g_up[axis]);
    }
}

/// Learns where the game had the sun, if it was moved.
///
/// @param games  Receives it.
/// @return False if it was not.
static bool games_sun(WSModGamesSun* games) {
    float to_sun[3]; // in the world
    if (!wsmod_sky_light_games(to_sun, &games->strength)) {
        return false;
    }
    for (size_t axis = 0; axis < 3; axis++) {
        float way[3];
        memcpy(way, g_daylight_world + WSMOD_SCENE_VIEW_AXES + axis * 4 * sizeof(float), sizeof way);
        games->to_sun[axis] = way[0] * to_sun[0] + way[1] * to_sun[1] + way[2] * to_sun[2];
    }
    return true;
}

/// Whether a light is that of a room in the world: not one of another scene, as a picture in the interface is.
///
/// @param light  The light; its block is LIGHT_BLOCK on.
/// @return True if so.
static bool is_rooms(const uint8_t* light) {
    const uint8_t* scene;
    memcpy(&scene, light + LIGHT_SCENE, sizeof scene);
    return scene && scene == wsmod_world_scene();
}

/// Shares the outdoors' light out anew, and learns from it how much of a day it is and how bright the ground.
///
/// @param block  The light, as the game has it; changed.
static void change_outdoors(float* block) {
    g_daylight = wsmod_world_skies_day(wsmod_daylight(block));
    g_daylight_world = wsmod_world_scene();
    WSModGamesSun games;
    wsmod_balance_sun(block, &g_balance, g_daylight, wsmod_world_skies_night(), games_sun(&games) ? &games : nullptr);
    read_up(g_daylight_world);
    g_ground = wsmod_ground_light(block, g_up);
}

/// Dims a room's light by that.
///
/// @param block  The light, as the game has it; changed.
static void change_room(float* block) {
    read_up(g_daylight_world);
    const float strength = wsmod_balance_room(block, &g_balance, g_up, &g_ground);
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("lighting: rooms brighter than the shade outdoors come nearer to that: the first at %.0f%% of the "
                  "game's light", (double)strength * 100.0);
    }
}

/// Replacement for FUN_140262c40 (see TurnLight): the game's, and then the light is changed if it is the world's. The
/// outdoors' comes before the rooms'.
///
/// @param block   Passed through.
/// @param view    Passed through.
/// @param turned  Passed through.
static void turn_light_detour(float* block, const float* view, void* turned) {
    g_real_turn_light(block, view, turned);
    if (!g_changing) {
        return;
    }
    if (wsmod_outdoor_light_is(block)) {
        change_outdoors(block);
        g_floor_of = nullptr; // it may have changed since the last frame
    }
    else if (daylight_known() && is_rooms((const uint8_t*)block - LIGHT_BLOCK)) {
        change_room(block);
    }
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
    if (!g_changing || !g_lamp_ground) {
        g_real_draw_lamp(helper, block, masks, mask_count, mark_front, mark_back, predicate);
        return;
    }
    alignas(16) uint8_t changed[WSMOD_LAMP_BLOCK_BYTES];
    memcpy(changed, block, sizeof changed);
    WSModLightBalance balance = g_balance;
    if (g_lamp_inside) {
        // a room keeps its mood: its lamps are never stronger than the game's
        balance.lamp_most = fminf(balance.lamp_most, 1.0f);
        balance.lamp_reach = 1.0f;
    }
    wsmod_balance_lamp(changed, &balance, g_lamp_ground);
    g_real_draw_lamp(helper, changed, masks, mask_count, mark_front, mark_back, predicate);
}

/// The light on a room's floor. Worked out once for all of the room's lamps: the game draws them one after the other.
///
/// @param light  The room's light.
/// @return It.
static const WSModGroundLight* floor_of(const uint8_t* light) {
    if (g_floor_of != light) {
        alignas(16) float block[WSMOD_SUN_BLOCK_FLOATS];
        memcpy(block, light + LIGHT_BLOCK, sizeof block);
        read_up(wsmod_world_scene());
        g_floor = wsmod_ground_light(block, g_up);
        g_floor_of = light;
    }
    return &g_floor;
}

/// Replacement for FUN_140390390 (see DrawAreaLamp): has the lamp go by the light on the ground, or on the floor of the
/// room the game draws it for.
///
/// @param entry       The lamp in the area's list.
/// @param mark_front  Passed through.
/// @param unused      Passed through.
/// @param predicate   Passed through.
static void draw_area_lamp_detour(const uint8_t* entry, const uint32_t mark_front, void* unused, void* predicate) {
    const uint8_t* area;
    memcpy(&area, entry + ENTRY_AREA, sizeof area);
    const uint8_t* own_light = nullptr;
    if (area) {
        memcpy(&own_light, area + AREA_LIGHT, sizeof own_light);
    }
    g_lamp_inside = own_light != nullptr;
    if (!own_light) {
        g_lamp_ground = daylight_known() ? &g_ground : nullptr;
    }
    else {
        g_lamp_ground = g_changing && is_rooms(own_light) ? floor_of(own_light) : nullptr;
    }
    g_real_draw_area_lamp(entry, mark_front, unused, predicate);
    g_lamp_ground = nullptr;
}

/// Replacement for FUN_140262160 (see DrawSkyHaze): the game's, with a changed copy of the block if the sky is painted.
/// Over any other the haze only dimmed what is in it: of a sun hardly anything was left.
///
/// @param helper  Passed through.
/// @param block   The scene's block.
static void draw_sky_haze_detour(void* helper, const float* block) {
    const float painted = wsmod_world_skies_painted();
    if (!g_changing || !(painted > 0.0f)) {
        g_real_draw_sky_haze(helper, block);
        return;
    }
    alignas(16) float changed[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(changed, block, sizeof changed);
    wsmod_balance_sky_haze(changed, &g_balance, g_daylight, painted);
    g_real_draw_sky_haze(helper, changed);
}

/// Checks the bytes, then hooks them.
bool wsmod_game_lights_install() {
    if (!wsmod_game_image_matches_pattern(TURN_LIGHT_RVA, TURN_LIGHT_START) ||
        !wsmod_game_image_matches_pattern(DRAW_LAMP_RVA, DRAW_LAMP_START) ||
        !wsmod_game_image_matches_pattern(DRAW_AREA_LAMP_RVA, DRAW_AREA_LAMP_START) ||
        !wsmod_game_image_matches_pattern(DRAW_SKY_HAZE_RVA, DRAW_SKY_HAZE_START)) {
        wsmod_log("lighting: the lights' code is not the build this knows: the sun, sky, haze, and lamps stay "
            "the game's");
        return false;
    }
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, TURN_LIGHT_RVA, (void*)turn_light_detour, (void**)&g_real_turn_light);
    wsmod_hook_list_add(&hooks, DRAW_LAMP_RVA, (void*)draw_lamp_detour, (void**)&g_real_draw_lamp);
    wsmod_hook_list_add(&hooks, DRAW_AREA_LAMP_RVA, (void*)draw_area_lamp_detour, (void**)&g_real_draw_area_lamp);
    wsmod_hook_list_add(&hooks, DRAW_SKY_HAZE_RVA, (void*)draw_sky_haze_detour, (void**)&g_real_draw_sky_haze);
    if (!wsmod_hook_list_install(&hooks, "lighting")) {
        wsmod_log("lighting: hook failed: the sun, sky, haze, and lamps stay the game's");
        return false;
    }
    return true;
}

/// Keeps a copy.
void wsmod_game_lights_set(const WSModLightBalance* balance) {
    g_changing = balance != nullptr;
    if (balance) {
        g_balance = *balance;
    }
    else {
        g_daylight_world = nullptr; // it may be another world next
    }
}

/// That of the last frame's lights.
float wsmod_game_lights_day() {
    return daylight_known() ? g_daylight : 0.0f;
}
