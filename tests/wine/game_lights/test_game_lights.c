// test_game_lights.c - test of which of the game's lights `lighting`'s hooks change, on stand-ins for its functions
//
// A Windows program, run under Wine by run_wine_test.sh.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lighting/game_lights.h"
#include "graphics/lighting/world_skies.h"
#include "platform/game/day_clock.h"
#include "platform/game/image.h"
#include "platform/game/outdoor_light.h"
#include "platform/game/sky_light.h"
#include "platform/game/world.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

typedef uint64_t LightScene(const uint8_t* scene, uint32_t pass, void* passed_on, void* passed_on_2);
typedef void WriteSun(void* helper, const float* block);
typedef void DrawLamp(void* helper, const uint8_t* block, void* const* masks, uint64_t mask_count, uint32_t mark_front,
                      uint32_t mark_back, void* predicate);
typedef void DrawAreaLamp(const uint8_t* entry, uint32_t mark_front, void* unused, void* predicate);

// a block's numbers: the sky's even part, the sun's color, the way to it, shadow lift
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
static alignas(8) uint8_t g_worlds[2][0xb00]; ///< Two scenes: by address, and for their fades.
static const uint8_t* g_world = g_worlds[0];
static float g_written[WSMOD_SUN_BLOCK_FLOATS]; ///< What the game's function was given last.
static float g_said_sun; ///< The sun in the outdoors' light as it was handed on; 0: none was.
static float g_strength; ///< Of the last lamp drawn.
static const float* g_lit; ///< What real_light_scene lights with.
static const void* const* g_lamp_entry; ///< A lamp it draws before that; nullptr: none.

/// Drops the line.
void wsmod_log([[maybe_unused]] const char* format, ...) {}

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

static bool g_moved; ///< The sun was moved: the game had it to the world's east, twice as strong.

/// As the test says.
bool wsmod_sky_light_games(float to_light[3], float* strength) {
    static const float east[3] = {1.0f, 0.0f, 0.0f};
    memcpy(to_light, east, sizeof east);
    *strength = 0.5f;
    return g_moved;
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
    if (g_lamp_entry) {
        g_draw_area_lamp((const uint8_t*)g_lamp_entry, 0, nullptr, nullptr); // a room's lamps go first
    }
    g_write_sun(nullptr, g_lit);
    return 7;
}

/// The game's: keeps the block.
static void real_draw_sky_haze([[maybe_unused]] void* helper, const float* block) {
    memcpy(g_written, block, sizeof g_written);
}

static constexpr size_t MODEL_RED = 0x10; ///< Of a model in a sky's array.
static alignas(8) uint8_t g_sun[0x20]; ///< A sky's one model, a sun.

/// The game's: gives the sun its color for the time.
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

/// Hands out the one that is hooked by itself: the sky's (platform/game/sky_set).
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
    for (size_t color = 0; color < 3; color++) {
        block[color * 12] = light / 0.282095f;
        block[SUN + color] = light;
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
    wsmod_world_skies_frame_end();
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

/// Draws a lamp in a room, as the game lights a scene.
///
/// @param scene  The scene.
/// @return Its strength.
static float lamp_inside(const uint8_t* scene) {
    static alignas(16) uint8_t light[0x40 + sizeof g_room];
    static alignas(8) uint8_t area[0x20];
    memcpy(light + 0x40, g_room, sizeof g_room);
    const void* pointer = light;
    memcpy(area + 0x18, &pointer, sizeof pointer);
    const void* const entry[2] = {area, nullptr};
    g_lamp_entry = entry;
    (void)lit_in(scene, g_room);
    g_lamp_entry = nullptr;
    return g_strength;
}

/// Puts a pointer into memory.
///
/// @param at       Where.
/// @param pointer  The pointer.
static void put(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Copies memory: every address here is good but for those near 0.
bool wsmod_memory_read(const uint64_t address, void* out, const size_t size) {
    if (address < 0x10000) {
        return false;
    }
    memcpy(out, (const void*)(uintptr_t)address, size);
    return true;
}

static alignas(8) uint8_t g_sky_file[0x2a0]; ///< Its sunlight's keys: none, so it has no day, until give_day.
static float g_day; ///< How much of a day the clock says it is.
static float g_outdoor_share = -1.0f; ///< How much of the outdoors' sky a sky is; below 0: as much as of what is seen.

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
    static alignas(8) uint8_t sky[0xa80];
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
    const float outdoors = g_outdoor_share < 0.0f ? share : g_outdoor_share;
    memcpy(sky + 0x50, &outdoors, sizeof outdoors);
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

/// A place the camera is in, or comes from.
typedef enum { OUTDOORS, MINE, HALL } Place;

static float g_outdoors_glow = 0.5f; ///< From what light on things glow outdoors.

/// Has the game work the skies of a frame out while the camera goes from one place to another, and mixes from what
/// light on things glow by their shares, as it does: a mine that glows from 0.05 on, a hall from 0.7 on, and the
/// outdoors, two skies of a half each, from g_outdoors_glow on.
///
/// @param to    Where the camera is.
/// @param from  Where it was.
/// @param in    How much of the first there is.
/// @return From what light on the picture glows.
static float glows_from(const Place to, const Place from, const float in) {
    const float LIGHTS[3] = {g_outdoors_glow, 0.05f, 0.7f};
    static alignas(8) uint8_t room_skies[3][0xa80];
    static alignas(8) uint8_t skies[0x10c0];
    put(g_worlds[0] + 0x120, skies);
    const float rooms = (to != OUTDOORS ? in : 0.0f) + (from != OUTDOORS ? 1.0f - in : 0.0f);
    float glow = 0.0f;
    for (size_t i = 0; i < 3; i++) {
        const size_t place = 2 - i; // the rooms' before the outdoors'
        const float here = (place == to ? in : 0.0f) + (place == from ? 1.0f - in : 0.0f);
        const bool outdoors = place == OUTDOORS;
        const float half = 0.5f;
        const float room = rooms > 0.0f ? here / rooms : 0.0f;
        const float none = 0.0f;
        memcpy(room_skies[place] + 0x50, outdoors ? &half : &none, sizeof half);
        memcpy(room_skies[place] + 0x54, outdoors ? &none : &room, sizeof room);
        put(room_skies[place] + 0x18, skies);
        for (int again = 0; again < (outdoors ? 2 : 1); again++) {
            memcpy(room_skies[place] + 0xa7c, &LIGHTS[place], sizeof LIGHTS[place]); // the game sets it each time
            g_set_sky(room_skies[place], 0);
        }
        float light;
        memcpy(&light, room_skies[place] + 0xa7c, sizeof light);
        glow += light * (outdoors ? 1.0f - rooms : rooms * room);
    }
    wsmod_world_skies_frame_end();
    return glow;
}

/// Whether two numbers are the same but for rounding.
static bool same(const float first, const float second) {
    return fabsf(first - second) < 1e-5f;
}

/// From what light on things glow in a sky.
///
/// @param sky  The sky.
/// @return It.
static float glow_of(const uint8_t* sky) {
    float from;
    memcpy(&from, sky + 0xa7c, sizeof from);
    return from;
}

/// In rooms, and only there, light must be as bright to glow as outdoors at the time. It changes with the game's fade,
/// without a step, and a room that asks for more keeps that.
static void test_room_glow() {
    g_world = g_worlds[0];
    CHECK(same(glows_from(MINE, OUTDOORS, 1.0f), 0.05f)); // not asked for yet
    static uint8_t other_skies[0x10c0]; // the outdoors of another world is not this one's
    put(g_worlds[0] + 0x120, other_skies);
    static alignas(8) uint8_t other[0xa80];
    constexpr float one = 1.0f;
    constexpr float low = 0.01f;
    memcpy(other + 0x54, &one, sizeof one);
    memcpy(other + 0xa7c, &low, sizeof low);
    put(other + 0x18, other_skies);
    const WSModSkiesLook look = {.sun_shine = 1.0f, .room_glow = 0.8f};
    wsmod_world_skies_set(&look);
    g_set_sky(other, 0);
    CHECK(glow_of(other) == low); // nothing known of its outdoors yet
    (void)glows_from(MINE, OUTDOORS, 1.0f);
    CHECK(same(glows_from(MINE, OUTDOORS, 1.0f), 0.4f));
    CHECK(same(glows_from(MINE, OUTDOORS, 0.0f), 0.5f));
    CHECK(same(glows_from(MINE, OUTDOORS, 0.5f), 0.45f)); // half way in ...
    CHECK(same(glows_from(OUTDOORS, MINE, 0.5f), 0.45f)); // ... and out
    CHECK(same(glows_from(HALL, MINE, 0.5f), 0.55f)); // from room to room
    CHECK(same(glows_from(HALL, OUTDOORS, 1.0f), 0.7f));
    CHECK(same(glows_from(OUTDOORS, OUTDOORS, 1.0f), 0.5f));
    g_set_sky(other, 0);
    CHECK(glow_of(other) == low); // a sky in a window of the interface
    static alignas(8) uint8_t third[0xa80]; // one of the game's third kind
    memcpy(third + 0x58, &one, sizeof one);
    memcpy(third + 0xa7c, &low, sizeof low);
    memcpy(third + 0x18, g_worlds[0] + 0x120, sizeof(void*));
    g_set_sky(third, 0);
    CHECK(glow_of(third) == low);
    g_outdoors_glow = 0.125f; // at midnight
    (void)glows_from(MINE, OUTDOORS, 1.0f);
    CHECK(same(glows_from(MINE, OUTDOORS, 1.0f), 0.1f));
    g_outdoors_glow = 0.02f; // more glows outdoors than in the room
    (void)glows_from(MINE, OUTDOORS, 1.0f);
    CHECK(same(glows_from(MINE, OUTDOORS, 1.0f), 0.05f));
    g_outdoors_glow = 0.5f;
    (void)glows_from(MINE, OUTDOORS, 1.0f);
    wsmod_world_skies_set(nullptr);
    CHECK(same(glows_from(MINE, OUTDOORS, 1.0f), 0.05f));
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    const WSModLightBalance balance = {
            .sun_from_sky = 0.5f, .moon_saturation = 0.1f,
            .room_to_shade = 0.5f, .sky_haze = 0.3f,
            .ground_most = 1.3f, .lamp_most = 1.25f, .lamp_least = 0.25f, .lamp_reach = 1.0f,
        };
    const float one = 1.0f;
    memcpy(g_lamp + LAMP_STRENGTH, &one, sizeof one);
    memcpy(g_lamp + 0x60, &one, sizeof one); // red
    memcpy(g_worlds[0] + 0x4c0 + 5 * sizeof one, &one, sizeof one); // the camera looks level: its up is the world's
    memcpy(g_worlds[1] + 0x4c0 + 5 * sizeof one, &one, sizeof one);
    memcpy(g_worlds[0] + 0x4c0 + 4 * sizeof one, &one, sizeof one); // (that axis' other numbers are not of the way up)
    memcpy(g_worlds[1] + 0x4c0 + 4 * sizeof one, &one, sizeof one);
    fill(g_outdoors, 1.0f, 0.0f);
    fill(g_room, 0.4f, 1.0f);
    fill(g_window, 0.1f, 0.0f);
    g_window[SUN + 2] = 0.6f; // blue, as moonlight is
    CHECK(wsmod_world_skies_install() && wsmod_game_lights_install() && g_light_scene && g_write_sun && g_draw_lamp &&
        g_draw_area_lamp);
    CHECK(lit_as_is(g_outdoors) && lit_as_is(g_room) && lamp() == 1.0f && sun_red(2) == 2.0f); // not on yet
    g_outdoors[0xb9] = 0.0f; // the game has no haze over the sky

    const WSModSkiesLook look = {.sun_shine = 4.0f};
    wsmod_game_lights_set(&balance);
    wsmod_world_skies_set(&look);
    CHECK(lit_as_is(g_room) && lamp() == 1.0f); // the outdoors not seen yet: a dungeon may have none
    CHECK(fabsf(lamp_inside(g_world) - 0.6f) < 1e-3f); // but its rooms have floors
    (void)lit_as_is(g_outdoors); // by day, and with no shadow map, as with shadows off in the game's options
    CHECK(lamp() == 0.25f && lit_as_is(g_room)); // the ground is bright enough, and the shade brighter than the room
    CHECK(window_as_is()); // a window's light is its own
    CHECK(fabsf(lamp_inside(g_world) - (1.3f - 0.4f * 1.75f)) < 1e-3f); // on a floor that is bright already, ...
    fill(g_room, 0.1f, 1.0f);
    CHECK(lamp_inside(g_world) == 1.0f); // ... in a dark room, where it could be stronger, ...
    fill(g_room, 0.4f, 1.0f);
    CHECK(lamp_inside(g_worlds[1]) == 1.0f && lamp() == 0.25f); // ... and in another scene
    CHECK(sun_red(3) == 12.0f);
    CHECK(sky_haze() == 0.0f); // and no haze is laid over it
    static const uint16_t painted[] = u"Art\\Sky\\SkyBox\\Celestion\\SKY_Celestion_Canopy_000.m3";
    CHECK(sky_of(1, painted, 1, 0.0f) == 1.0f && sky_haze() == 0.0f); // another sky covers the painted one
    CHECK(sky_of(1, painted, 1, 1.0f) == 1.0f && sky_haze() == 0.3f);
    wsmod_world_skies_frame_end();
    (void)sky_of(1, painted, 1, 0.25f); // it goes over into another
    (void)sky_of(0, u"Art\\Sky\\Celestial\\Sky_Celestial_Sun_000.m3", 1, 0.75f);
    CHECK(fabsf(sky_haze() - 0.075f) < 1e-5f);
    wsmod_world_skies_frame_end();
    (void)sun_red(1);
    CHECK(sky_haze() == 0.0f); // at once, once it is gone

    // the sky of a picture in the interface: its sun is the game's, its paint and its day are not the world's
    static uint8_t others[8];
    put(g_worlds[0] + 0x120, others);
    CHECK(sky_of(1, painted, 1, 1.0f) == 1.0f && sun_red(3) == 3.0f && sky_haze() == 0.0f);
    put(g_worlds[0] + 0x120, nullptr);
    CHECK(sun_red(3) == 12.0f);

    // a sun that was moved: the sky's light is taken from where the game had it, in the camera's space (it looks to the
    // south: the east is to its left)
    const float left[3] = {-1.0f, 0.0f, 0.0f};
    memcpy(g_worlds[0] + 0x4c0, left, sizeof left);
    g_outdoors[1] = 0.0f;
    g_outdoors[3] = 1.0f; // red, brighter to the camera's left
    (void)lit_as_is(g_outdoors);
    CHECK(g_written[3] == 1.0f && g_written[SUN] == 1.0f); // not from where the sun is, straight above
    g_moved = true;
    (void)lit_as_is(g_outdoors);
    CHECK(g_written[3] > 0.45f && g_written[3] < 0.55f && g_written[SUN] > 1.05f);
    g_moved = false;
    g_outdoors[3] = 0.0f;
    memset(g_worlds[0] + 0x4c0, 0, sizeof left);

    fill(g_outdoors, 0.1f, 0.0f); // night, with a blue moon that loses some of its color
    g_outdoors[SUN + 2] = 0.5f;
    CHECK(!lit_as_is(g_outdoors) && g_said_sun == g_written[SUN] && g_said_sun > 0.1f); // it is handed on as it became
    const float floor = 0.4f * 1.75f;
    const float dimmed = (floor + 0.1f * 0.92f) / 2.0f; // the room is, half way to the shade: there is more room for it
    CHECK(fabsf(lamp_inside(g_world) - (1.3f - dimmed)) < 1e-3f);
    CHECK(lamp() > 1.0f && lamp() < 1.25f && !lit_as_is(g_room) && g_written[SUN] < 0.24f && g_written[SUN] > 0.21f);
    CHECK(window_as_is() && lit_in(g_worlds[1], g_window)); // that of another scene too
    g_world = g_worlds[1]; // another world: its rooms are not dimmed by the last one's night
    CHECK(lit_as_is(g_room) && lamp() == 1.0f);
    (void)lit_as_is(g_outdoors);
    CHECK(!lit_as_is(g_room));

    // a sun at the horizon, to the camera's right: level ground has none of it, only the sky's light
    fill(g_outdoors, 0.5f, 0.0f);
    g_outdoors[TO_SUN] = 1.0f;
    g_outdoors[TO_SUN + 1] = 0.0f;
    (void)lit_as_is(g_outdoors);
    const float sky = g_written[0] * 0.282095f; // dimmed: by this light it is dusk
    CHECK(sky > 0.2f && sky < 0.5f && fabsf(lamp() - (1.3f - sky * 0.92f)) < 1e-3f);
    fill(g_outdoors, 0.1f, 0.0f);

    // where the sky has a day the clock tells, not the light: the same weak light is a day's or a night's
    give_day();
    g_day = 1.0f;
    (void)sun_red(3);
    (void)lit_as_is(g_outdoors);
    CHECK(wsmod_game_lights_day() == 1.0f);
    g_day = 0.0f;
    (void)sun_red(3);
    (void)lit_as_is(g_outdoors);
    CHECK(wsmod_game_lights_day() == 0.0f);
    g_day = 1.0f;
    (void)sky_of(0, painted, 3, 0.0f); // one that is covered says nothing: by the light it is night
    (void)lit_as_is(g_outdoors);
    CHECK(wsmod_game_lights_day() == 0.0f);

    // in a room its sky, of one mood, lies over the outdoors': that one is still asked, and has the clock's day
    g_outdoor_share = 1.0f;
    (void)sky_of(0, painted, 3, 0.0f);
    constexpr uint32_t no_keys = 0;
    memcpy(g_sky_file + 0x288, &no_keys, sizeof no_keys);
    g_outdoor_share = 0.0f;
    (void)sky_of(0, painted, 3, 1.0f);
    (void)lit_as_is(g_outdoors);
    CHECK(wsmod_game_lights_day() == 1.0f);
    g_outdoor_share = -1.0f;

    wsmod_world_skies_set(nullptr);
    wsmod_game_lights_set(nullptr); // as when the device is replaced
    CHECK(lit_as_is(g_outdoors) && lit_as_is(g_room) && lamp() == 1.0f && sun_red(5) == 5.0f);
    CHECK(lamp_inside(g_world) == 1.0f);
    CHECK(g_said_sun == 0.0f && wsmod_game_lights_day() == 0.0f);
    test_room_glow();
    return check_report();
}
