// test_sky_orbits.c - a sky's suns and moons put on their circles (src/graphics/skybox/sky_orbits.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/graphics/skybox/nebula.h"
#include "../../../src/graphics/skybox/orbit.h"
#include "../../../src/graphics/skybox/ring_shape.h"
#include "../../../src/graphics/skybox/sky_orbits.h"
#include "../../../src/platform/game/image.h"
#include "../../../src/platform/game/sky_set.h"
#include "../../../src/platform/game/sky_things.h"
#include "../../../src/platform/hook.h"
#include "../../../src/platform/log.h"
#include "../../../src/platform/memory.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

static constexpr float FRAME = 0.02f; ///< Seconds.
static WSModSkyWatcher g_watcher;

const float WSMOD_INNER_RING_AXIS[3] = {-0.0740f, 0.9973f, 0.0039f};

/// Hooks nothing.
bool wsmod_nebula_install() {
    return true;
}

/// Hooks nothing.
bool wsmod_ring_shape_install() {
    return true;
}

static unsigned g_stopped; ///< How many rings had their pictures stopped.

/// Once their data is there: the first time it is not.
bool wsmod_ring_stop_picture([[maybe_unused]] const uint64_t model) {
    g_stopped++;
    return g_stopped > 1;
}

/// It is the build the hook knows.
bool wsmod_sky_set_known() {
    return true;
}

/// Keeps the watcher.
bool wsmod_sky_set_watch(const WSModSkyWatcher* watcher) {
    g_watcher = *watcher;
    return true;
}

static bool g_shows = true;

/// As the test says.
float wsmod_sky_share([[maybe_unused]] const uint8_t* sky) {
    return g_shows ? 1.0f : 0.0f;
}

/// Where the test has it.
const uint8_t* wsmod_sky_file(const uint8_t* sky) {
    const uint8_t* file;
    memcpy(&file, sky + 0x8, sizeof file);
    return file;
}

static bool g_of_world = true;

/// As the test says.
bool wsmod_sky_of_world([[maybe_unused]] const uint8_t* sky) {
    return g_of_world;
}

/// All of the outdoors'.
float wsmod_sky_outdoor_share([[maybe_unused]] const uint8_t* sky) {
    return 1.0f;
}

static unsigned g_moved; ///< How often it was said where the game had the light, and what was said last.
static float g_games[3];
static float g_strength;

/// Notes it.
void wsmod_sky_light_moved(const float to_light[3], const float strength, [[maybe_unused]] const float share) {
    g_moved++;
    memcpy(g_games, to_light, sizeof g_games);
    g_strength = strength;
}

static bool g_stretched; ///< The scene's clock, as it was set.

/// Hooks nothing.
bool wsmod_day_clock_install() {
    return true;
}

/// Notes it.
void wsmod_day_clock_stretch(const bool stretched) {
    g_stretched = stretched;
}

typedef void SetMatrix(uint8_t* model, const float* matrix);
static SetMatrix* g_set_matrix;
static float g_given[16]; ///< The matrix the game's own was given last.

/// The game's.
static void real_set_matrix([[maybe_unused]] uint8_t* model, const float* matrix) {
    memcpy(g_given, matrix, sizeof g_given);
}

/// Hands out the stand-in.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == 0x2f5fc0);
    g_set_matrix = (SetMatrix*)detour;
    *original = (void*)real_set_matrix;
    return true;
}

/// It is the build the hook knows.
bool wsmod_game_image_matches_pattern([[maybe_unused]] uint32_t rva, [[maybe_unused]] const char* pattern) {
    return true;
}

/// Says nothing.
void wsmod_log([[maybe_unused]] const char* format, ...) {}

/// Reads this program's own memory, but for the first page.
bool wsmod_memory_read(const uint64_t address, void* buffer, const size_t size) {
    if (address < 0x1000) {
        return false;
    }
    memcpy(buffer, (const void*)(uintptr_t)address, size);
    return true;
}

// a sky, its file, and its models: a small sun, the main one, a glare, a moon, its ring, a planet, the
// ring's other layer, ..., the sun's own glare, and what goes with the planet and the moon
enum {
    SMALL, MAIN, GLARE, MOON, RING, PLANET, AROUND, INNER, NEBULA, GREEN, STARS, SUN_GLARE, GLOW, FLAMES, MODELS
};

static const char* const NAMES[MODELS] = {
        "Sky_Celestial_Sun_Tiny_000.m3", "Sky_Celestial_StandardSun_White.m3", "Sky_Glare_AdvancedSunGlare_White.m3",
        "SKY_Algoroc_Moon_000.m3", "Sky_Algoroc_Ring_000.m3", "Sky_NorthernWilds_Planet_001.m3",
        "Sky_Algoroc_Ring_003.m3", "Sky_Algoroc_Ring_001.m3",
        "Sky_Algoroc_Nebula_001.m3", "Sky_Algoroc_Nebula_000.m3", "Sky_Night_StarBase_000.m3",
        "Sky_Glare_AdvancedSunGlare_Yellow_Small.m3", "Sky_Galeras_GlowSmall_000.m3", "Sky_LunarFlames_000.m3",
    };
alignas(8) static uint8_t g_sky[0xa00];
alignas(8) static uint8_t g_file[0x300];
// its models as its file lists them, each with a layer: the ring over all, the inner one under all
alignas(8) static uint8_t g_listed[MODELS][0x30];
static const uint16_t FILE_LAYERS[MODELS] = {
        [SMALL] = 273, [MAIN] = 304, [GLARE] = 400, [MOON] = 171, [RING] = 70, [PLANET] = 500, [AROUND] = 1000,
        [NEBULA] = 2, [GREEN] = 1, [STARS] = 203, [GLOW] = 450, [FLAMES] = 440,
    };
// its sunlight: dark at midnight, bright at noon
static const uint32_t g_times[2] = {0, 12 * 3600};
static float g_sunlight[2][4] = {{0.1f, 0.1f, 0.1f, 1.0f}, {0.4f, 0.4f, 0.4f, 1.0f}};
// the stars' keys over the day: the game swings them to and fro
alignas(8) static float g_star_keys[2][8] = {{0.0f, 67.0f}, {45.0f, 30.0f}};
static bool g_swung; ///< The game has them at the second now.
alignas(8) static float g_moon_keys[2][8] = {{[7] = 0.0f}, {[7] = 0.32f}}; ///< The moon's: shown at some hour.
alignas(8) static uint8_t g_places[MODELS][0x20];
alignas(8) static uint8_t g_models[MODELS][0x400];
alignas(8) static uint8_t g_resources[MODELS][0x20];
alignas(64) static uint16_t g_names[MODELS][64]; ///< Names are read in whole pieces of 64 bytes.

/// Writes a pointer.
///
/// @param at  Where.
/// @param to  To what.
static void point(uint8_t* at, const void* to) {
    memcpy(at, &to, sizeof to);
}

/// Gives a model another file's name.
///
/// @param model  Which.
/// @param name   The name.
static void call_it(const int model, const char* name) {
    memset(g_names[model], 0, sizeof g_names[model]);
    for (size_t k = 0; name[k]; k++) {
        g_names[model][k] = (uint16_t)name[k];
    }
}

/// The layer a model has now.
///
/// @param model  Which.
/// @return It.
static uint32_t layer_of(const int model) {
    uint32_t layer;
    memcpy(&layer, g_models[model] + 0x130, sizeof layer);
    return layer;
}

/// Whether every model has the layer its file gives it.
///
/// @return True if so.
static bool has_files_layers() {
    bool all = true;
    for (int i = 0; i < MODELS; i++) {
        all = all && layer_of(i) == FILE_LAYERS[i];
    }
    return all;
}

/// The game works the sky out, with the watcher around it: the angles are its own again.
static void work_out() {
    static const float games[MODELS][2] = {
            {56.0f, 70.0f}, {20.0f, 53.0f}, {65.0f, 53.0f}, {29.0f, 132.0f}, {29.0f, 132.0f}, {54.0f, 165.0f},
            {29.0f, 132.0f}, {75.0f, 153.0f}, {59.0f, 11.0f},
            {36.0f, 53.0f}, {0.0f, 67.0f}, {8.0f, 56.0f}, {54.0f, 165.0f}, {29.0f, 132.0f},
        };
    g_watcher.before(g_sky);
    for (int i = 0; i < MODELS; i++) {
        memcpy(g_places[i] + 8, games[i], sizeof games[i]);
        if (i == STARS && g_swung) {
            memcpy(g_places[i] + 8, g_star_keys[1], sizeof games[i]);
        }
        const float faint = i == INNER ? 0.15f : 0.32f;
        memcpy(g_places[i] + 0x1c, &faint, sizeof faint);
    }
    g_watcher.after(g_sky);
}

/// Whether a model stands in a direction.
///
/// @param model  Which.
/// @param to     The direction.
/// @return True if so.
static bool stands(const int model, const float to[3]) {
    float angles[2];
    float now[3];
    memcpy(angles, g_places[model] + 8, sizeof angles);
    wsmod_orbit_direction(angles, now);
    return near(now[0], to[0], 1e-3f) && near(now[1], to[1], 1e-3f) && near(now[2], to[2], 1e-3f);
}

/// Has the models' names read again, as for another sky, and works that out.
///
/// @param to_light  Where the light comes from.
static void look_anew(const float to_light[3]) {
    for (int round = 0; round < 9; round++) {
        // no sky had them for so long
        wsmod_sky_things_age();
    }
    wsmod_sky_orbits_set(nullptr, 9.0f, to_light, FRAME);
    work_out();
}

/// Picks what holds at an hour.
///
/// @param hour     The hour.
/// @param night    What holds from 20 to 6.
/// @param day      From 8 to 18.
/// @param between  In the hour between the two.
/// @return It.
static float by_hour(const int hour, const float night, const float day, const float between) {
    if (hour >= 20 || hour <= 6) {
        return night;
    }
    if (hour >= 8 && hour <= 18) {
        return day;
    }
    return between;
}

int main() {
    for (int i = 0; i < MODELS; i++) {
        point(g_places[i], g_models[i]);
        point(g_models[i] + 0x38, g_resources[i]);
        point(g_resources[i] + 0x18, g_names[i]);
        memcpy(g_listed[i], &FILE_LAYERS[i], sizeof FILE_LAYERS[i]);
        const uint32_t layer = FILE_LAYERS[i]; // as the game gives it on loading
        memcpy(g_models[i] + 0x130, &layer, sizeof layer);
        for (size_t k = 0; NAMES[i][k]; k++) {
            g_names[i][k] = (uint16_t)NAMES[i][k];
        }
    }
    const uint64_t count = MODELS;
    const uint32_t file[2] = {1, MAIN};
    point(g_sky + 0x8, g_file);
    point(g_sky + 0x118, g_places);
    memcpy(g_sky + 0x120, &count, sizeof count);
    memcpy(g_file + 0x8, file, sizeof file);
    const uint32_t listed = MODELS;
    memcpy(g_file + 0x2e8, &listed, sizeof listed);
    point(g_file + 0x2f0, g_listed);
    const uint32_t star_keys = 2;
    memcpy(g_listed[STARS] + 0x18, &star_keys, sizeof star_keys);
    point(g_listed[STARS] + 0x28, g_star_keys);
    memcpy(g_listed[MOON] + 0x18, &star_keys, sizeof star_keys);
    point(g_listed[MOON] + 0x28, g_moon_keys);
    const uint32_t keys = 2;
    memcpy(g_file + 0x288, &keys, sizeof keys);
    point(g_file + 0x290, g_times);
    point(g_file + 0x298, g_sunlight);
    CHECK(wsmod_sky_orbits_install());

    const float planet[3] = {-0.1521f, 0.8090f, 0.5678f};
    float games_moon[3];
    work_out();
    CHECK(!g_stretched && stands(PLANET, planet)); // not asked for yet: the game's
    memcpy(games_moon, g_places[MOON] + 8, 2 * sizeof(float));
    CHECK(games_moon[0] == 29.0f && !wsmod_sky_orbits_shown());

    float to_light[3];
    float to_sun[3];
    float to_second[3];
    float to_moon[3];
    float to_planet[3];
    wsmod_orbit_on_suns_circle(-10.0f + 0.9f * 9.0f * 15.0f, to_planet);
    wsmod_orbit_stand(WSMOD_ORBIT_SUN, 9.0f, 0.0f, to_sun);
    wsmod_orbit_stand(WSMOD_ORBIT_SUN, 9.0f, 1.0f, to_second);
    wsmod_orbit_stand(WSMOD_ORBIT_MOON, 9.0f, 0.0f, to_moon);
    memcpy(to_light, to_sun, sizeof to_light);
    for (int frame = 0; frame < 300; frame++) {
        wsmod_sky_orbits_set(nullptr, 9.0f, to_light, FRAME);
        work_out();
        CHECK(g_stretched);
        CHECK(stands(MAIN, to_sun) && stands(GLARE, to_sun) && stands(SMALL, to_second));
        CHECK(stands(MOON, to_moon) && to_moon[1] < 0.0f);
        CHECK(stands(PLANET, to_planet));
    }
    // the ring goes around with the moon, whatever matrix the game makes of its angles, and its picture stays still:
    // the first of the two was asked for twice
    CHECK(g_stopped == 3);
    static const float games_matrix[16] = {1.0f};
    for (int hour = 0; hour < 24; hour++) {
        wsmod_sky_orbits_set(nullptr, (float)hour, to_light, FRAME);
        work_out();
        float wanted[16];
        static const float axis[3] = {-0.7984f, 0.6018f, 0.0209f};
        wsmod_orbit_band(WSMOD_ORBIT_MOON, (float)hour, axis, 0.4f, wanted);
        g_set_matrix(g_models[RING], games_matrix);
        CHECK(memcmp(g_given, wanted, sizeof wanted) == 0);
        wsmod_orbit_band(WSMOD_ORBIT_MOON, (float)hour + 12.0f, axis, 0.4f, wanted); // half around from it
        g_set_matrix(g_models[AROUND], games_matrix);
        CHECK(memcmp(g_given, wanted, sizeof wanted) == 0);
        const float from_midnight = (float)(hour < 12 ? hour : hour - 24) * 15.0f;
        int stars_hours = hour;
        if (hour >= 18) {
            stars_hours = hour - 24;
        }
        else if (hour >= 6) {
            stars_hours = 12 - hour; // back by day
        }
        const float stars_on = (float)stars_hours * 15.0f;
        wsmod_orbit_far(40.0f + 0.25f * stars_on, 0.42f, wanted); // the nebulas go with the stars
        g_set_matrix(g_models[NEBULA], games_matrix);
        CHECK(memcmp(g_given, wanted, sizeof wanted) == 0);
        wsmod_orbit_far(5.0f + 0.25f * stars_on, 0.42f, wanted);
        g_set_matrix(g_models[GREEN], games_matrix);
        CHECK(memcmp(g_given, wanted, sizeof wanted) == 0);
        float to_planet_now[3];
        wsmod_orbit_on_suns_circle(-10.0f + 0.9f * from_midnight, to_planet_now);
        CHECK(stands(PLANET, to_planet_now) && stands(GLOW, to_planet_now));
        // a glare is at the one that is up, but for the sun's own
        float to_sun_now[3];
        float to_moon_now[3];
        wsmod_orbit_stand(WSMOD_ORBIT_SUN, (float)hour, 0.0f, to_sun_now);
        wsmod_orbit_stand(WSMOD_ORBIT_MOON, (float)hour, 0.0f, to_moon_now);
        CHECK(stands(SUN_GLARE, to_sun_now) && stands(FLAMES, to_moon_now));
        CHECK(stands(GLARE, hour >= 6 && hour < 18 ? to_sun_now : to_moon_now));
        // away from the moon while they show, and there only in the dark
        float nebula_alpha[2];
        memcpy(&nebula_alpha[0], g_places[NEBULA] + 0x1c, sizeof nebula_alpha[0]);
        memcpy(&nebula_alpha[1], g_places[GREEN] + 0x1c, sizeof nebula_alpha[1]);
        const bool dark = hour >= 21 || hour <= 3;
        const bool light = hour >= 6 && hour <= 18;
        for (int i = 0; i < 2; i++) {
            CHECK(!dark || near(nebula_alpha[i], 0.32f * 0.6f, 1e-4f));
            CHECK(!light || nebula_alpha[i] == 0.0f);
            CHECK(dark || light || (nebula_alpha[i] > 0.0f && nebula_alpha[i] < 0.32f * 0.6f));
            float moon_now[3];
            float nebula_now[3];
            wsmod_orbit_stand(WSMOD_ORBIT_MOON, (float)hour, 0.0f, moon_now);
            wsmod_orbit_on_suns_circle((i == 0 ? 40.0f : 5.0f) + 0.25f * stars_on, nebula_now);
            const float cosine = moon_now[0] * nebula_now[0] + moon_now[1] * nebula_now[1] +
                moon_now[2] * nebula_now[2];
            CHECK(light || cosine < 0.86f); // 30 degrees: the moon's 15 and most of a nebula's 16
        }
        static const float stars[2] = {0.0f, 67.0f};
        wsmod_orbit_dome(stars, 0.25f * stars_on, wanted);
        g_set_matrix(g_models[STARS], games_matrix);
        CHECK(memcmp(g_given, wanted, sizeof wanted) == 0);
        g_swung = true; // where the game has them now does not count
        work_out();
        g_swung = false;
        g_set_matrix(g_models[STARS], games_matrix);
        CHECK(memcmp(g_given, wanted, sizeof wanted) == 0);
        float alpha;
        memcpy(&alpha, g_places[PLANET] + 0x1c, sizeof alpha);
        CHECK(near(alpha, by_hour(hour, 1.0f, 0.32f, 0.66f), 1e-3f));
        memcpy(&alpha, g_places[INNER] + 0x1c, sizeof alpha);
        CHECK(near(alpha, by_hour(hour, 0.45f, 0.15f, 0.30f), 1e-3f));
        memcpy(&alpha, g_places[MOON] + 0x1c, sizeof alpha);
        CHECK(alpha == 0.32f); // the moon is as the game paints it
        g_moon_keys[1][7] = 0.0f; // but one that is never shown is there by night
        work_out();
        g_moon_keys[1][7] = 0.32f;
        memcpy(&alpha, g_places[MOON] + 0x1c, sizeof alpha);
        CHECK(near(alpha, by_hour(hour, 1.0f, 0.32f, 0.66f), 1e-3f));
        g_set_matrix(g_models[MOON], games_matrix);
        CHECK(memcmp(g_given, games_matrix, sizeof wanted) == 0);
    }

    // the stars leap at no hour: a minute turns them by a fifteenth of a degree at most
    float before[16];
    for (int minute = 0; minute <= 24 * 60; minute++) {
        wsmod_sky_orbits_set(nullptr, fmodf((float)minute / 60.0f, 24.0f), to_light, FRAME);
        work_out();
        g_set_matrix(g_models[STARS], games_matrix);
        for (int k = 0; k < 16 && minute > 0; k++) {
            CHECK(near(g_given[k], before[k], 0.0013f));
        }
        memcpy(before, g_given, sizeof before);
    }

    // drawn from the farthest to the nearest, whatever the file says; what is not ours keeps its layer
    static const int NEARER[] = {MAIN, STARS, GLOW, PLANET, RING, AROUND, FLAMES, MOON, INNER};
    for (size_t i = 1; i < sizeof NEARER / sizeof NEARER[0]; i++) {
        CHECK(i == 1 || layer_of(NEARER[i - 1]) < layer_of(NEARER[i]));
    }
    CHECK(layer_of(MAIN) == FILE_LAYERS[MAIN] && layer_of(STARS) == FILE_LAYERS[STARS]);
    CHECK(layer_of(GLOW) > 304 && layer_of(INNER) < 400); // between the suns, and the nearest mist, in the game's files

    // the inner ring goes on, faster than the moon, through midnight too, and not when the clock is set
    float inner_hour = NAN;
    for (int tenth = 0; tenth <= 480; tenth++) {
        wsmod_sky_orbits_set(nullptr, fmodf(0.1f * (float)tenth, 24.0f), to_light, FRAME);
        work_out();
        g_set_matrix(g_models[INNER], games_matrix);
        float ahead[3]; // the way to its ahead, but for the little of that along its axis
        for (int column = 0; column < 3; column++) {
            ahead[column] = -g_given[8 + column];
        }
        // from where it rises, level, to its top
        const float along = ahead[0] * 0.8537f + ahead[2] * 0.5208f;
        const float hour = atan2f(ahead[1] / 0.9673f, along) / 3.14159265f * 12.0f;
        if (tenth > 0) {
            float passed = hour - inner_hour;
            passed += passed < -12.0f ? 24.0f : 0.0f;
            CHECK(near(passed, 0.13f, 0.01f));
        }
        inner_hour = hour;
    }
    float stays[16];
    memcpy(stays, g_given, sizeof stays);
    wsmod_sky_orbits_set(nullptr, 15.0f, to_light, FRAME);
    work_out();
    g_set_matrix(g_models[INNER], games_matrix);
    CHECK(memcmp(stays, g_given, sizeof stays) == 0);
    wsmod_sky_orbits_set(nullptr, 9.0f, to_light, FRAME);
    work_out();

    float light[2];
    float from[3];
    memcpy(light, g_sky + 0x9d0, sizeof light);
    wsmod_orbit_direction(light, from);
    CHECK(near(from[0], to_light[0], 1e-3f) && near(from[1], to_light[1], 1e-3f));
    CHECK(wsmod_sky_orbits_shown());
    // a morning sun, 10 degrees up in the game: weaker from higher up; the moon's light too
    static const float games_color[3] = {1.43f, 1.09f, 1.02f};
    static const float low[2] = {10.0f, 53.0f};
    float color[3];
    memcpy(g_sky + 0x9b0, games_color, sizeof games_color);
    memcpy(g_sky + 0x9d0, low, sizeof low);
    wsmod_sky_orbits_set(nullptr, 9.0f, to_light, FRAME);
    work_out();
    memcpy(color, g_sky + 0x9b0, sizeof color);
    const float strength = wsmod_orbit_light_strength(sinf(10.0f * 3.14159265f / 180.0f), to_light[1]);
    float games_way[3];
    wsmod_orbit_direction(low, games_way);
    CHECK(near(g_strength, strength, 1e-3f) && memcmp(g_games, games_way, sizeof games_way) == 0);
    CHECK(strength < 0.6f && near(color[0], 1.43f * strength, 1e-3f) && near(color[2], 1.02f * strength, 1e-3f));
    memcpy(g_sky + 0x9b0, games_color, sizeof games_color);
    memcpy(g_sky + 0x9d0, low, sizeof low);
    float to_moonlight[3];
    wsmod_orbit_stand(WSMOD_ORBIT_MOON, 23.0f, 0.0f, to_moonlight);
    wsmod_sky_orbits_set(nullptr, 23.0f, to_moonlight, FRAME);
    work_out();
    memcpy(color, g_sky + 0x9b0, sizeof color);
    const float moon = wsmod_orbit_light_strength(sinf(10.0f * 3.14159265f / 180.0f), to_moonlight[1]);
    CHECK(moon < 0.5f && near(color[0], 1.43f * moon, 1e-3f) && near(color[2], 1.02f * moon, 1e-3f));
    memcpy(g_sky + 0x9b0, games_color, sizeof games_color);
    // while the sun hands over to the moon its light is weaker as before, though it is evening by the clock
    float to_last_sun[3];
    wsmod_orbit_stand(WSMOD_ORBIT_SUN, 17.9f, 0.0f, to_last_sun);
    to_last_sun[0] *= 0.9063f; // held 25 degrees up
    to_last_sun[1] = 0.4226f;
    memcpy(g_sky + 0x9d0, low, sizeof low);
    wsmod_sky_orbits_set(nullptr, 18.02f, to_last_sun, FRAME);
    work_out();
    memcpy(color, g_sky + 0x9b0, sizeof color);
    CHECK(near(color[0], 1.43f * wsmod_orbit_light_strength(sinf(10.0f * 3.14159265f / 180.0f), 0.4226f), 1e-2f));
    memcpy(g_sky + 0x9b0, games_color, sizeof games_color);
    // and with none said it is where the game has it
    const float games_light[2] = {45.0f, 45.0f};
    memcpy(g_sky + 0x9d0, games_light, sizeof games_light);
    wsmod_sky_orbits_set(nullptr, 9.0f, nullptr, FRAME);
    const unsigned moved = g_moved;
    work_out();
    CHECK(g_moved == moved);
    CHECK(memcmp(g_sky + 0x9d0, games_light, sizeof games_light) == 0);
    CHECK(memcmp(g_sky + 0x9b0, games_color, sizeof games_color) == 0);

    // each has its place by its name, whatever the order it is listed in and with whatever: the tiny sun is an hour
    // behind, another big one two, and the planets apart by as much as ever
    float to_third[3];
    float to_small_planet[3];
    wsmod_orbit_stand(WSMOD_ORBIT_SUN, 9.0f, 2.0f, to_third);
    wsmod_orbit_on_suns_circle(-10.0f - 30.0f + 0.9f * 9.0f * 15.0f, to_small_planet);
    call_it(GREEN, "Sky_Celestial_Sun_000.m3");
    call_it(PLANET, "Sky_Algoroc_PlanetSmall_000.m3");
    look_anew(to_light);
    CHECK(stands(MAIN, to_sun) && stands(SMALL, to_second) && stands(GREEN, to_third));
    CHECK(stands(PLANET, to_small_planet) && stands(GLOW, to_small_planet));
    call_it(SMALL, "Sky_Celestial_Sun_000.m3");
    call_it(GREEN, "Sky_Celestial_Sun_Small_000.m3");
    look_anew(to_light);
    CHECK(stands(MAIN, to_sun) && stands(SMALL, to_third) && stands(GREEN, to_second));
    // with none marked a big one goes first, though a small one is listed before it
    const uint32_t unmarked = 0;
    memcpy(g_file + 0x8, &unmarked, sizeof unmarked);
    call_it(SMALL, "Sky_Celestial_Sun_Tiny_000.m3");
    look_anew(to_light);
    CHECK(stands(MAIN, to_sun) && stands(SMALL, to_second));
    memcpy(g_file + 0x8, file, sizeof file);
    call_it(GREEN, NAMES[GREEN]);
    call_it(PLANET, NAMES[PLANET]);
    look_anew(to_light);

    // a sky with one mood is left alone, sun or no sun
    memcpy(g_sunlight[0], g_sunlight[1], sizeof g_sunlight[0]);
    wsmod_sky_orbits_set(nullptr, 9.0f, to_light, FRAME);
    work_out();
    CHECK(!stands(MOON, to_moon) && !stands(MAIN, to_sun) && has_files_layers());
    // its light too, but it is said where that comes from; not of a picture's in the interface
    const float left[2] = {45.0f, 45.0f};
    memcpy(g_sky + 0x9d0, left, sizeof left);
    g_moved = 0;
    work_out();
    float left_way[3];
    wsmod_orbit_direction(left, left_way);
    CHECK(g_moved == 1 && g_strength == 1.0f && memcmp(g_games, left_way, sizeof left_way) == 0);
    CHECK(memcmp(g_sky + 0x9d0, left, sizeof left) == 0);
    g_of_world = false;
    work_out();
    CHECK(g_moved == 1);
    g_of_world = true;
    g_sunlight[0][1] = 0.1f;
    wsmod_sky_orbits_set(nullptr, 9.0f, to_light, FRAME);
    work_out();
    CHECK(stands(MOON, to_moon) && !has_files_layers());

    // a sky without a sun is left alone, and after a while does not count as one
    g_names[SMALL][4] = 'X';
    g_names[MAIN][4] = 'X';
    look_anew(to_light);
    for (int frame = 0; frame < 100; frame++) {
        wsmod_sky_orbits_set(nullptr, 9.0f, to_light, FRAME);
        work_out();
    }
    g_set_matrix(g_models[RING], games_matrix);
    CHECK(memcmp(g_given, games_matrix, sizeof games_matrix) == 0); // and its ring is the game's again
    work_out();
    CHECK(!stands(MOON, to_moon) && !wsmod_sky_orbits_shown() && has_files_layers());
    // a sky that another covers does not count, though it goes around; nor does any once stopped, when a model that
    // comes to be where the ring was has the matrix the game gives it
    call_it(SMALL, NAMES[SMALL]);
    call_it(MAIN, NAMES[MAIN]);
    look_anew(to_light);
    for (int frame = 0; frame < 30; frame++) {
        g_shows = frame < 1;
        wsmod_sky_orbits_set(nullptr, 9.0f, to_light, FRAME);
        work_out();
        CHECK(frame == 25 || wsmod_sky_orbits_shown() == (frame < 25)); // half a second
    }
    g_shows = true;
    work_out();
    CHECK(wsmod_sky_orbits_shown());
    wsmod_sky_orbits_stop();
    CHECK(!wsmod_sky_orbits_shown() && !g_stretched);
    g_set_matrix(g_models[RING], games_matrix);
    CHECK(memcmp(g_given, games_matrix, sizeof games_matrix) == 0);
    CHECK(!has_files_layers());
    g_moved = 0;
    work_out(); // the next sky the game works out is its own again, layers too
    CHECK(g_moved == 0);
    CHECK(has_files_layers());
    return check_report();
}
