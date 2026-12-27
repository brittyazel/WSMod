// game_lights.c - the six hooks (see game_lights.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_lights.h"

#include "sky_suns.h"

#include "../../platform/game/day_clock.h"
#include "../../platform/game/image.h"
#include "../../platform/game/outdoor_light.h"
#include "../../platform/game/sky_day.h"
#include "../../platform/game/sky_light.h"
#include "../../platform/game/sky_set.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

static constexpr uint32_t WRITE_SUN_RVA = 0x25e8c0;
#define WRITE_SUN_START "48 89 5C 24 08 57 48 83 EC 40 4C 8B 82 F8 02 00 00 48 8B FA 4D 85 C0 75 07 4C 8B 81"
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
/// Where that light has its block, as the camera sees it.
static constexpr size_t LIGHT_BLOCK = 0x40;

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

static LightScene light_scene_detour;
static WriteSun write_sun_detour;
static DrawLamp draw_lamp_detour;
static DrawAreaLamp draw_area_lamp_detour;
static DrawSkyHaze draw_sky_haze_detour;
static LightScene* g_real_light_scene;
static WriteSun* g_real_write_sun;
static DrawLamp* g_real_draw_lamp;
static DrawAreaLamp* g_real_draw_area_lamp;
static DrawSkyHaze* g_real_draw_sky_haze;

/// What the skies of the last frame are, two while one turns into the other. Of the day only the outdoors' tell: a
/// room's, which lies over them while the camera is in it, has one mood mostly.
static struct {
    bool ended; ///< The frame has ended: the next sky is of another.
    float hour_day; ///< How much of a day it is by the clock in the sky being worked out; below 0: it has one mood.
    float told; ///< How much of the outdoors' sky are those that have a day,
    float day; ///< and that times how much of a day it is in them.
    float untold; ///< How much are the others.
    float painted; ///< How much of what is seen of the sky are those with a painting.
} g_skies;

static WSModLightBalance g_balance;
static bool g_lighting_world; ///< The world's scene is being lit: what is not lit by the outdoors is a room.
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

/// How much of a day it is outdoors: by the hour in a sky that has a day, by the light in another.
///
/// @param block  The outdoors' block, not changed.
/// @return 0 at night to 1 by day.
static float day_outdoors(const float* block) {
    const float by_the_light = wsmod_daylight(block);
    const float all = g_skies.told + g_skies.untold;
    return all > 0.0f ? (g_skies.day + g_skies.untold * by_the_light) / all : by_the_light;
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

/// Replacement for FUN_140366730 (see LightScene): notes that the world is being lit. (Its list of the rooms in view
/// does not do to tell a room's light: a doorway is also lit by the room behind it, which may not be in view.)
///
/// @param scene        Passed through.
/// @param pass         Passed through.
/// @param passed_on    Passed through.
/// @param passed_on_2  Passed through.
/// @return What the game's function returns.
static uint64_t light_scene_detour(const uint8_t* scene, const uint32_t pass, void* passed_on, void* passed_on_2) {
    g_lighting_world = scene == wsmod_world_scene();
    g_floor_of = nullptr; // it may have changed since the last frame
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
    const bool outdoors = g_changing && wsmod_outdoor_light_is(block);
    const bool room = g_changing && !outdoors && g_lighting_world;
    if (!outdoors && !room) { // or a character in a window of the interface, which has a light of its own
        g_real_write_sun(helper, block);
        return;
    }
    alignas(16) float changed[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(changed, block, sizeof changed);
    if (outdoors) {
        g_daylight = day_outdoors(block);
        g_daylight_world = wsmod_world_scene();
        WSModGamesSun games;
        wsmod_balance_sun(changed, &g_balance, g_daylight, games_sun(&games) ? &games : nullptr);
        read_up(g_daylight_world);
        g_ground = wsmod_ground_light(changed, g_up);
        wsmod_outdoor_light_say(changed);
    } else if (daylight_known()) {
        read_up(g_daylight_world);
        const float strength = wsmod_balance_room(changed, &g_balance, g_up, &g_ground);
        static bool said;
        if (!said) {
            said = true;
            wsmod_log("lighting: rooms brighter than the shade outdoors come nearer to that: the first at %.0f%% of the "
                      "game's light", (double)strength * 100.0);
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
    if (!g_changing || !g_lamp_ground) {
        g_real_draw_lamp(helper, block, masks, mask_count, mark_front, mark_back, predicate);
        return;
    }
    alignas(16) uint8_t changed[WSMOD_LAMP_BLOCK_BYTES];
    memcpy(changed, block, sizeof changed);
    WSModLightBalance balance = g_balance;
    if (g_lamp_inside) { // a room keeps its mood: its lamps are never stronger than the game's
        balance.lamp_most = fminf(balance.lamp_most, 1.0f);
        balance.lamp_reach = 1.0f;
    }
    wsmod_balance_lamp(changed, &balance, g_lamp_ground);
    g_real_draw_lamp(helper, changed, masks, mask_count, mark_front, mark_back, predicate);
}

/// The light on a room's floor, with the room dimmed as it is drawn. Worked out once for all of the room's lamps: the
/// game draws them one after the other, before the room's own light.
///
/// @param light  The room's light.
/// @return It.
static const WSModGroundLight* floor_of(const uint8_t* light) {
    if (g_floor_of != light) {
        alignas(16) float block[WSMOD_SUN_BLOCK_FLOATS];
        memcpy(block, light + LIGHT_BLOCK, sizeof block);
        read_up(wsmod_world_scene());
        if (daylight_known()) {
            (void)wsmod_balance_room(block, &g_balance, g_up, &g_ground);
        }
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
        g_lamp_ground = g_changing && g_lighting_world ? floor_of(own_light) : nullptr;
    }
    g_real_draw_area_lamp(entry, mark_front, unused, predicate);
    g_lamp_ground = nullptr;
}

/// Before the game works a sky out: looks whether it has a day.
///
/// @param sky  The sky.
static void sky_starts(uint8_t* sky) {
    g_skies.hour_day = wsmod_sky_has_day(wsmod_sky_file(sky)) ? wsmod_day_clock_day() : -1.0f;
}

/// Notes what a sky says of the day.
///
/// @param share  How much of the outdoors' sky is it; 0: a sky laid over that.
static void note_day(const float share) {
    if (g_skies.hour_day < 0.0f) {
        g_skies.untold += share;
        return;
    }
    g_skies.told += share;
    g_skies.day += share * g_skies.hour_day;
}

/// Once the game has worked one of the world's skies out: the suns made brighter, and a painted sky and the day noted.
///
/// @param sky  The sky.
static void sky_worked_out(uint8_t* sky) {
    if (!g_changing || !wsmod_sky_of_world(sky)) {
        return;
    }
    if (g_skies.ended) {
        g_skies.ended = false;
        g_skies.told = 0.0f;
        g_skies.day = 0.0f;
        g_skies.untold = 0.0f;
        g_skies.painted = 0.0f;
    }
    note_day(wsmod_sky_outdoor_share(sky));
    const WSModSkyFound found = wsmod_sky_suns_brighten(sky, g_balance.sun_shine);
    if (found.painted) {
        g_skies.painted += wsmod_sky_share(sky);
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
    if (!g_changing || !(g_skies.painted > 0.0f)) {
        g_real_draw_sky_haze(helper, block);
        return;
    }
    alignas(16) float changed[WSMOD_SUN_BLOCK_FLOATS];
    memcpy(changed, block, sizeof changed);
    wsmod_balance_sky_haze(changed, &g_balance, g_daylight, fminf(g_skies.painted, 1.0f));
    g_real_draw_sky_haze(helper, changed);
}

/// Checks the bytes, then hooks them.
bool wsmod_game_lights_install() {
    if (!wsmod_game_image_matches_pattern(LIGHT_SCENE_RVA, LIGHT_SCENE_START) ||
        !wsmod_game_image_matches_pattern(WRITE_SUN_RVA, WRITE_SUN_START) ||
        !wsmod_game_image_matches_pattern(DRAW_LAMP_RVA, DRAW_LAMP_START) ||
        !wsmod_game_image_matches_pattern(DRAW_AREA_LAMP_RVA, DRAW_AREA_LAMP_START) ||
        !wsmod_game_image_matches_pattern(DRAW_SKY_HAZE_RVA, DRAW_SKY_HAZE_START) ||
        !wsmod_sky_set_known()) {
        wsmod_log("lighting: the lights' code is not the build this knows: the sun, sky, haze and lamps stay "
                  "the game's");
        return false;
    }
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, LIGHT_SCENE_RVA, (void*)light_scene_detour, (void**)&g_real_light_scene);
    wsmod_hook_list_add(&hooks, WRITE_SUN_RVA, (void*)write_sun_detour, (void**)&g_real_write_sun);
    wsmod_hook_list_add(&hooks, DRAW_LAMP_RVA, (void*)draw_lamp_detour, (void**)&g_real_draw_lamp);
    wsmod_hook_list_add(&hooks, DRAW_AREA_LAMP_RVA, (void*)draw_area_lamp_detour, (void**)&g_real_draw_area_lamp);
    wsmod_hook_list_add(&hooks, DRAW_SKY_HAZE_RVA, (void*)draw_sky_haze_detour, (void**)&g_real_draw_sky_haze);
    const WSModSkyWatcher sky_watcher = {.before = sky_starts, .after = sky_worked_out};
    if (!wsmod_hook_list_install(&hooks, "lighting") || !wsmod_sky_set_watch(&sky_watcher)) {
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
        wsmod_outdoor_light_say(nullptr);
    }
}

/// Not at the first light that is made with them: an indoor scene may make none.
void wsmod_game_lights_frame_end() {
    g_skies.ended = true;
}

/// That of the last frame's lights.
float wsmod_game_lights_day() {
    return daylight_known() ? g_daylight : 0.0f;
}
