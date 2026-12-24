// test_game_lights.c - test of which of the game's lights `lighting`'s hooks change, on stand-ins for its functions
//
// A Windows program, run under Wine by run_wine_test.sh.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lighting/game_lights.h"
#include "platform/game/image.h"
#include "platform/game/scene_view.h"
#include "platform/hook.h"
#include "platform/log.h"

#include <stdint.h>
#include <string.h>

typedef uint64_t LightScene(const uint8_t* scene, uint32_t pass, void* passed_on, void* passed_on_2);
typedef void WriteSun(void* helper, const float* block);
typedef void DrawLamp(void* helper, const uint8_t* block, void* const* masks, uint64_t mask_count, uint32_t mark_front,
                      uint32_t mark_back, void* predicate);
typedef void WriteFog(const float* block, float* constants, const void* view);
typedef void DrawAreaLamp(const uint8_t* entry, uint32_t mark_front, void* unused, void* predicate);

// a block's numbers: the sky's even part, the sun's colour, the way to it, shadow lift, the haze, the end of the view
static constexpr size_t SUN = 0x24;
static constexpr size_t TO_SUN = 0x2c;
static constexpr size_t LIFT = 0xad;
static constexpr size_t FOG_START = 0xae;
static constexpr size_t FOG_END = 0xaf;
static constexpr size_t VIEW_END = 0xbc;
static constexpr size_t LAMP_STRENGTH = 0x4c;

static LightScene* g_light_scene; ///< The hooks, as installed.
static WriteSun* g_write_sun;
static DrawLamp* g_draw_lamp;
static WriteFog* g_write_fog;
static DrawAreaLamp* g_draw_area_lamp;
static float g_outdoors[WSMOD_SUN_BLOCK_FLOATS]; ///< The world's lights, by address.
static float g_room[WSMOD_SUN_BLOCK_FLOATS];
static float g_window[WSMOD_SUN_BLOCK_FLOATS]; ///< A character's in the interface.
static alignas(8) uint8_t g_lamp[WSMOD_LAMP_BLOCK_BYTES];
static uint8_t g_worlds[2]; ///< Two scenes, by address.
static const uint8_t* g_world = &g_worlds[0];
static float g_written[WSMOD_SUN_BLOCK_FLOATS]; ///< What the game's function was given last.
static float g_strength; ///< Of the last lamp drawn.
static const float* g_lit; ///< What real_light_scene lights with.

/// Drops the line.
void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// It is the build the hooks know.
bool wsmod_game_image_matches_pattern([[maybe_unused]] uint32_t rva, [[maybe_unused]] const char* pattern) {
    return true;
}

/// The world's scene now.
const uint8_t* wsmod_scene_view_world() {
    return g_world;
}

/// By address.
bool wsmod_scene_view_is_outdoor_light(const void* light) {
    return light == g_outdoors;
}

/// The game's: keeps the block.
static void real_write_sun([[maybe_unused]] void* helper, const float* block) {
    memcpy(g_written, block, sizeof g_written);
}

/// The game's: keeps the block.
static void real_write_fog(const float* block, [[maybe_unused]] float* constants, [[maybe_unused]] const void* view) {
    memcpy(g_written, block, sizeof g_written);
}

/// The game's: keeps the strength.
static void real_draw_lamp([[maybe_unused]] void* helper, const uint8_t* block, [[maybe_unused]] void* const* masks,
                           [[maybe_unused]] uint64_t mask_count, [[maybe_unused]] uint32_t mark_front,
                           [[maybe_unused]] uint32_t mark_back, [[maybe_unused]] void* predicate) {
    memcpy(&g_strength, block + LAMP_STRENGTH, sizeof g_strength);
}

/// The game's: draws the lamp.
static void real_draw_area_lamp([[maybe_unused]] const uint8_t* entry, [[maybe_unused]] uint32_t mark_front,
                                [[maybe_unused]] void* unused, [[maybe_unused]] void* predicate) {
    g_draw_lamp(nullptr, g_lamp, nullptr, 0, 0, 0, nullptr);
}

/// The game's: lights with g_lit. Every argument must have come through.
static uint64_t real_light_scene([[maybe_unused]] const uint8_t* scene, const uint32_t pass, void* passed_on,
                                 void* passed_on_2) {
    CHECK(pass == 0xc && passed_on == g_room && passed_on_2 == g_window);
    g_write_sun(nullptr, g_lit);
    return 7;
}

/// Nothing: the haze over the sky is not looked at here.
static void real_draw_sky_haze([[maybe_unused]] void* helper, [[maybe_unused]] const float* block) {
}

/// Hands out the stand-ins.
void wsmod_hook_list_add([[maybe_unused]] WSModHookList* list, const uint32_t rva, void* detour, void** original) {
    switch (rva) {
    case 0x366730:
        g_light_scene = (LightScene*)detour;
        *original = (void*)real_light_scene;
        break;
    case 0x25e8c0:
        g_write_sun = (WriteSun*)detour;
        *original = (void*)real_write_sun;
        break;
    case 0x2605a0:
        g_draw_lamp = (DrawLamp*)detour;
        *original = (void*)real_draw_lamp;
        break;
    case 0x262750:
        g_write_fog = (WriteFog*)detour;
        *original = (void*)real_write_fog;
        break;
    case 0x390390:
        g_draw_area_lamp = (DrawAreaLamp*)detour;
        *original = (void*)real_draw_area_lamp;
        break;
    default:
        CHECK(rva == 0x262160);
        *original = (void*)real_draw_sky_haze;
        break;
    }
}

/// Nothing is left to do.
bool wsmod_hook_list_install([[maybe_unused]] const WSModHookList* list, [[maybe_unused]] const char* owner) {
    return true;
}

/// Fills a light: an even sky and a white sun straight above, with the game's default haze and no shadow map.
///
/// @param block  Receives it.
/// @param light  How bright both are.
/// @param lift   How far its shadows are lifted.
static void fill(float block[WSMOD_SUN_BLOCK_FLOATS], const float light, const float lift) {
    memset(block, 0, WSMOD_SUN_BLOCK_FLOATS * sizeof *block);
    for (size_t colour = 0; colour < 3; colour++) {
        block[colour * 12] = light / 0.282095f;
        block[SUN + colour] = light;
    }
    block[TO_SUN + 1] = 1.0f;
    block[LIFT] = lift;
    block[FOG_START] = 50.0f;
    block[FOG_END] = 700.0f;
    block[VIEW_END] = 600.0f;
}

/// Lights a scene with a block, as the game does.
///
/// @param scene  The scene.
/// @param block  The block.
/// @return Whether the game's function got it as it is.
static bool lit_in(const uint8_t* scene, const float* block) {
    g_lit = block;
    CHECK(g_light_scene(scene, 0xc, g_room, g_window) == 7);
    return memcmp(g_written, block, sizeof g_written) == 0;
}

/// The same in the world.
///
/// @param block  The block.
/// @return As lit_in.
static bool lit_as_is(const float* block) {
    return lit_in(g_world, block);
}

/// Lights a character in a window of the interface, which the game does without lighting a scene.
///
/// @return Whether the game's function got its light as it is.
static bool window_as_is() {
    g_write_sun(nullptr, g_window);
    return memcmp(g_written, g_window, sizeof g_written) == 0;
}

/// Draws a lamp outdoors.
///
/// @return Its strength.
static float lamp() {
    const void* entry[2] = {nullptr, nullptr}; // for no area: the outdoors
    g_draw_area_lamp((const uint8_t*)entry, 0, nullptr, nullptr);
    return g_strength;
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    const WSModLightBalance balance = {
            .sun_from_sky = 0.5f, .moon_saturation = 0.1f, .sky = 1.0f, .fog_to_view = true, .room_night = 0.7f,
            .room_day = 0.9f,
            .lamp_night = 1.25f, .lamp_day = 0.5f, .lamp_reach = 1.0f,
        };
    const float one = 1.0f;
    memcpy(g_lamp + LAMP_STRENGTH, &one, sizeof one);
    fill(g_outdoors, 1.0f, 0.0f);
    fill(g_room, 0.4f, 1.0f);
    fill(g_window, 0.1f, 0.0f);
    g_window[SUN + 2] = 0.6f; // blue, as moonlight is
    CHECK(wsmod_game_lights_install() && g_light_scene && g_write_sun && g_draw_lamp && g_write_fog &&
        g_draw_area_lamp);
    CHECK(lit_as_is(g_outdoors) && lit_as_is(g_room) && lamp() == 1.0f); // not on yet

    wsmod_game_lights_set(&balance);
    CHECK(lit_as_is(g_room) && lamp() == 1.0f); // the outdoors not seen yet: a dungeon may have none
    (void)lit_as_is(g_outdoors); // by day, and with no shadow map, as with shadows off in the game's options
    CHECK(lamp() == 0.5f && !lit_as_is(g_room) && g_written[SUN] < 0.37f && g_written[SUN] > 0.35f);
    CHECK(window_as_is()); // a window's light is its own

    fill(g_outdoors, 0.1f, 0.0f); // night
    (void)lit_as_is(g_outdoors);
    CHECK(lamp() == 1.25f && !lit_as_is(g_room) && g_written[SUN] < 0.29f && g_written[SUN] > 0.27f);
    CHECK(window_as_is() && lit_in(&g_worlds[1], g_window)); // that of another scene too
    g_world = &g_worlds[1]; // another world: its rooms are not dimmed by the last one's night
    CHECK(lit_as_is(g_room) && lamp() == 1.0f);
    (void)lit_as_is(g_outdoors);
    CHECK(!lit_as_is(g_room));

    g_write_fog(g_outdoors, nullptr, nullptr);
    CHECK(wsmod_game_lights_haze_is_ordinary() && g_written[FOG_END] == 2400.0f);
    g_write_fog(g_room, nullptr, nullptr); // indoors
    CHECK(!wsmod_game_lights_haze_is_ordinary() && g_written[FOG_END] == 700.0f);
    g_outdoors[FOG_START] = 0.0f;
    g_outdoors[FOG_END] = 55.0f; // a fog of the place's own
    g_write_fog(g_outdoors, nullptr, nullptr);
    CHECK(!wsmod_game_lights_haze_is_ordinary() && g_written[FOG_END] == 55.0f);

    wsmod_game_lights_set(nullptr); // as when the device is replaced
    CHECK(lit_as_is(g_outdoors) && lit_as_is(g_room) && lamp() == 1.0f);
    return check_report();
}
