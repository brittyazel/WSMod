// test_game_lights.c - test of which of the game's lights `lighting`'s hooks change, on stand-ins for its functions
//
// A Windows program, run under Wine by run_wine_test.sh.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lighting/game_lights.h"
#include "platform/game/day_clock.h"
#include "platform/game/image.h"
#include "platform/game/outdoor_light.h"
#include "platform/game/world.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <stdint.h>
#include <string.h>

typedef uint64_t LightScene(const uint8_t* scene, uint32_t pass, void* passed_on, void* passed_on_2);
typedef void WriteSun(void* helper, const float* block);
typedef void DrawLamp(void* helper, const uint8_t* block, void* const* masks, uint64_t mask_count, uint32_t mark_front,
                      uint32_t mark_back, void* predicate);
typedef void DrawAreaLamp(const uint8_t* entry, uint32_t mark_front, void* unused, void* predicate);

// a block's numbers: the sky's even part, the sun's colour, the way to it, shadow lift
static constexpr size_t SUN = 0x24;
static constexpr size_t TO_SUN = 0x2c;
static constexpr size_t LIFT = 0xad;
static constexpr size_t LAMP_STRENGTH = 0x4c;

static LightScene* g_light_scene; ///< The hooks, as installed.
static WriteSun* g_write_sun;
static DrawLamp* g_draw_lamp;
typedef void DrawSkyHaze(void* helper, const float* block);
typedef void SetSky(uint8_t* sky, uint32_t time);
static DrawSkyHaze* g_draw_sky_haze;
static SetSky* g_set_sky;
static DrawAreaLamp* g_draw_area_lamp;
static float g_outdoors[WSMOD_SUN_BLOCK_FLOATS]; ///< The world's lights, by address.
static float g_room[WSMOD_SUN_BLOCK_FLOATS];
static float g_window[WSMOD_SUN_BLOCK_FLOATS]; ///< A character's in the interface.
static alignas(8) uint8_t g_lamp[WSMOD_LAMP_BLOCK_BYTES];
static uint8_t g_worlds[2][1]; ///< Two scenes, by address.
static const uint8_t* g_world = g_worlds[0];
static float g_written[WSMOD_SUN_BLOCK_FLOATS]; ///< What the game's function was given last.
static float g_said_sun; ///< The sun in the outdoors' light as it was handed on; 0: none was.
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
const uint8_t* wsmod_world_scene() {
    return g_world;
}

/// Keeps what lighting hands on for distance_render.
void wsmod_outdoor_light_say(const float* block) {
    g_said_sun = block ? block[SUN] : 0.0f;
}

/// By address.
bool wsmod_outdoor_light_is(const void* light) {
    return light == g_outdoors;
}

/// The game's: keeps the block.
static void real_write_sun([[maybe_unused]] void* helper, const float* block) {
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

/// The game's: keeps the block.
static void real_draw_sky_haze([[maybe_unused]] void* helper, const float* block) {
    memcpy(g_written, block, sizeof g_written);
}

static constexpr size_t MODEL_RED = 0x10; ///< Of a model in a sky's array.
static alignas(8) uint8_t g_sun[0x20]; ///< A sky's one model, a sun.

/// The game's: gives the sun its colour for the time.
static void real_set_sky([[maybe_unused]] uint8_t* sky, const uint32_t time) {
    const float red = (float)time;
    memcpy(g_sun + MODEL_RED, &red, sizeof red);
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
    case 0x390390:
        g_draw_area_lamp = (DrawAreaLamp*)detour;
        *original = (void*)real_draw_area_lamp;
        break;
    default:
        CHECK(rva == 0x262160);
        g_draw_sky_haze = (DrawSkyHaze*)detour;
        *original = (void*)real_draw_sky_haze;
        break;
    }
}

/// Hands out the sky's, which platform/game/sky_set hooks by itself.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == 0x7d3560);
    g_set_sky = (SetSky*)detour;
    *original = (void*)real_set_sky;
    return true;
}

/// Nothing is left to do.
bool wsmod_hook_list_install([[maybe_unused]] const WSModHookList* list, [[maybe_unused]] const char* owner) {
    return true;
}

/// Fills a light: an even sky and a white sun straight above and no shadow map.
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

/// Puts a pointer into memory.
///
/// @param at       Where.
/// @param pointer  The pointer.
static void put(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Copies memory: every address here is good.
bool wsmod_memory_read(const uint64_t address, void* out, const size_t size) {
    memcpy(out, (const void*)(uintptr_t)address, size);
    return true;
}

static alignas(8) uint8_t g_sky_file[0x2a0]; ///< Its sunlight's keys: none, so it has no day, until give_day.
static float g_day; ///< How much of a day the clock says it is.

/// The clock.
float wsmod_day_clock_day() {
    return g_day;
}

/// Gives the sky a day and a night.
static void give_day() {
    static const uint32_t times[2] = {0, 12 * 3600};
    static const float colors[2][4] = {{0.1f, 0.1f, 0.4f, 1.0f}, {0.2f, 0.2f, 0.1f, 1.0f}};
    const uint32_t keys = 2;
    memcpy(g_sky_file + 0x288, &keys, sizeof keys);
    put(g_sky_file + 0x290, times);
    put(g_sky_file + 0x298, colors);
}

/// Has the game work a sky out that has one model.
///
/// @param which  0 or 1: another model each.
/// @param name   Its file.
/// @param time   The time: the red the game gives it.
/// @param share  How much of the sky there is, 0 to 1.
/// @return The red it has after.
static float sky_of(const size_t which, const uint16_t* name, const uint32_t time, const float share) {
    static alignas(8) uint8_t sky[0x200];
    static alignas(8) uint8_t models[2][0x40];
    static alignas(8) uint8_t resources[2][0x20];
    static alignas(64) uint16_t names[2][128];
    for (size_t i = 0; name[i] != 0; i++) {
        names[which][i] = name[i];
    }
    put(resources[which] + 0x18, names[which]);
    put(models[which] + 0x38, resources[which]);
    put(g_sun, models[which]);
    put(sky + 0x118, g_sun);
    put(sky + 0x8, g_sky_file);
    constexpr uint64_t one = 1;
    memcpy(sky + 0x120, &one, sizeof one);
    memcpy(sky + 0x5c, &share, sizeof share);
    g_set_sky(sky, time);
    float red;
    memcpy(&red, g_sun + MODEL_RED, sizeof red);
    return red;
}

/// That of a sky with a sun.
///
/// @param time  As sky_of's.
/// @return The red it has after.
static float sun_red(const uint32_t time) {
    return sky_of(0, u"Art\\Sky\\Celestial\\Sky_Celestial_Sun_000.m3", time, 1.0f);
}

/// The haze over the sky, by day.
///
/// @return How much of the sky it hides.
static float sky_haze() {
    g_draw_sky_haze(nullptr, g_outdoors);
    return g_written[0xb9];
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    const WSModLightBalance balance = {
            .sun_from_sky = 0.5f, .moon_saturation = 0.1f, .sky = 1.0f, .sky_night = 1.0f,
            .room_night = 0.7f,
            .room_day = 0.9f, .sun_shine = 4.0f, .sky_haze = 0.3f,
            .lamp_night = 1.25f, .lamp_day = 0.5f, .lamp_reach = 1.0f,
        };
    const float one = 1.0f;
    memcpy(g_lamp + LAMP_STRENGTH, &one, sizeof one);
    fill(g_outdoors, 1.0f, 0.0f);
    fill(g_room, 0.4f, 1.0f);
    fill(g_window, 0.1f, 0.0f);
    g_window[SUN + 2] = 0.6f; // blue, as moonlight is
    CHECK(wsmod_game_lights_install() && g_light_scene && g_write_sun && g_draw_lamp &&
        g_draw_area_lamp);
    CHECK(lit_as_is(g_outdoors) && lit_as_is(g_room) && lamp() == 1.0f && sun_red(2) == 2.0f); // not on yet
    g_outdoors[0xb9] = 0.0f; // the game has no haze over the sky

    wsmod_game_lights_set(&balance);
    CHECK(lit_as_is(g_room) && lamp() == 1.0f); // the outdoors not seen yet: a dungeon may have none
    (void)lit_as_is(g_outdoors); // by day, and with no shadow map, as with shadows off in the game's options
    CHECK(lamp() == 0.5f && !lit_as_is(g_room) && g_written[SUN] < 0.37f && g_written[SUN] > 0.35f);
    CHECK(window_as_is()); // a window's light is its own
    CHECK(sun_red(3) == 12.0f);
    CHECK(sky_haze() == 0.0f); // and no haze is laid over it
    static const uint16_t painted[] = u"Art\\Sky\\SkyBox\\Celestion\\SKY_Celestion_Canopy_000.m3";
    CHECK(sky_of(1, painted, 1, 0.0f) == 1.0f && sky_haze() == 0.0f); // another sky covers the painted one
    CHECK(sky_of(1, painted, 1, 1.0f) == 1.0f && sky_haze() == 0.3f);

    fill(g_outdoors, 0.1f, 0.0f); // night, with a blue moon that loses some of its colour
    g_outdoors[SUN + 2] = 0.5f;
    CHECK(!lit_as_is(g_outdoors) && g_said_sun == g_written[SUN] && g_said_sun > 0.1f); // it is handed on as it became
    CHECK(lamp() == 1.25f && !lit_as_is(g_room) && g_written[SUN] < 0.29f && g_written[SUN] > 0.27f);
    CHECK(window_as_is() && lit_in(g_worlds[1], g_window)); // that of another scene too
    g_world = g_worlds[1]; // another world: its rooms are not dimmed by the last one's night
    CHECK(lit_as_is(g_room) && lamp() == 1.0f);
    (void)lit_as_is(g_outdoors);
    CHECK(!lit_as_is(g_room));

    // where the sky has a day the clock tells, not the light: the same weak light is a day's or a night's
    give_day();
    g_day = 1.0f;
    (void)sun_red(3);
    (void)lit_as_is(g_outdoors);
    CHECK(lamp() == 0.5f);
    g_day = 0.0f;
    (void)sun_red(3);
    (void)lit_as_is(g_outdoors);
    CHECK(lamp() == 1.25f);
    g_day = 1.0f;
    (void)sky_of(0, painted, 3, 0.0f); // one that is covered says nothing: by the light it is night
    (void)lit_as_is(g_outdoors);
    CHECK(lamp() == 1.25f);

    wsmod_game_lights_set(nullptr); // as when the device is replaced
    CHECK(lit_as_is(g_outdoors) && lit_as_is(g_room) && lamp() == 1.0f && sun_red(5) == 5.0f);
    CHECK(g_said_sun == 0.0f);
    return check_report();
}
