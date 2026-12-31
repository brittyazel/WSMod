// test_sky_weather.c - host unit tests of `weather`'s `sky_weather`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"
#include "graphics/weather/weather_effects/sky_weather.h"
#include "graphics/weather/zone_forecast/weather_state.h"
#include "platform/game/sky_set.h"
#include "utils/fields.h"

#include <stdint.h>
#include <string.h>
#include <uchar.h>

// the parts of a sky and its file that are looked at
static constexpr size_t SKY_SIZE = 0xf00;
static constexpr size_t FILE_SIZE = 0x4c0;
static constexpr size_t PLACES = 4;

static WSModSkyWatcher g_watcher;
static float g_share = 1.0f;
static float g_outdoors = 1.0f;
static float g_room; ///< How much a sky is a room's.

static uint8_t g_skies[0xbc0]; ///< What works the skies out.

/// A sky with its file.
typedef struct {
    alignas(16) uint8_t sky[SKY_SIZE];
    alignas(16) uint8_t file[FILE_SIZE];
    uint64_t falling[PLACES][2]; ///< The file's list of what falls.
    uint32_t times[2];
    float sunlight[2][4];
    alignas(64) char16_t path[64]; ///< Names are read in pieces of 64 bytes.
} Sky;

/// Makes a sky with a day, light, and nothing that falls.
///
/// @param made  Receives it.
/// @param path  The path of its file.
static void make_sky(Sky* made, const char16_t* path) {
    memset(made, 0, sizeof *made);
    for (size_t i = 0; path[i]; i++) {
        made->path[i] = path[i];
    }
    wsmod_set_pointer_at(made->sky + 0x8, made->file);
    wsmod_set_pointer_at(made->sky + 0x18, g_skies);
    wsmod_set_pointer_at(made->sky + 0x90, (const uint8_t*)made->path);
    made->times[1] = 43200;
    made->sunlight[1][0] = 1.0f;
    const uint32_t two = 2;
    memcpy(made->file + 0x288, &two, sizeof two);
    wsmod_set_pointer_at(made->file + 0x290, (const uint8_t*)made->times);
    wsmod_set_pointer_at(made->file + 0x298, (const uint8_t*)made->sunlight);
}

/// Has things fall from a sky by its own file.
///
/// @param made   The sky.
/// @param paths  Their files; nullptr: an empty place.
/// @param count  How many.
static void add_falling(Sky* made, const char16_t* const paths[], const uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        made->falling[i][1] = (uint64_t)(uintptr_t)paths[i];
    }
    memcpy(made->file + 0x340, &count, sizeof count);
    wsmod_set_pointer_at(made->file + 0x348, (const uint8_t*)made->falling);
}

/// Works a sky out as the game does, with the same light each time.
///
/// @param made  The sky.
static void work_out(Sky* made) {
    const float light = 0.5f;
    const float sun[] = {0.5f, 0.5f, 0.5f};
    const float haze[] = {50.0f, 700.0f};
    memcpy(made->sky + 0xcb0, &light, sizeof light);
    memcpy(made->sky + 0x9b0, sun, sizeof sun);
    memcpy(made->sky + 0xa20, haze, sizeof haze);
    g_watcher.after(made->sky);
}

/// A frame with one sky.
///
/// @param made  The sky.
/// @return How hard it rains in it.
static float frame(Sky* made) {
    wsmod_sky_weather_frame_end();
    work_out(made);
    return wsmod_sky_weather_rain(false);
}

/// Has it rain.
///
/// @param rain  How hard.
static void rain(const float rain) {
    const WSModWeatherWish wish = {.to = {.clouds = rain > 0.0f ? 1.0f : 0.0f, .rain = rain}};
    wsmod_weather_wish(WSMOD_WEATHER_BY_FILE, WSMOD_WEATHER_GALERAS, &wish);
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

/// As the test says.
float wsmod_sky_share([[maybe_unused]] const uint8_t* sky) {
    return g_share;
}

/// As the test says.
float wsmod_sky_outdoor_share([[maybe_unused]] const uint8_t* sky) {
    return g_outdoors;
}

/// As the test says.
float wsmod_sky_room_share([[maybe_unused]] const uint8_t* sky) {
    return g_room;
}

/// All are the world's.
bool wsmod_sky_of_world([[maybe_unused]] const uint8_t* sky) {
    return true;
}

/// As in sky_set.c.
const uint8_t* wsmod_sky_skies(const uint8_t* sky) {
    return wsmod_pointer_at(sky + 0x18);
}

/// As in sky_set.c.
const uint8_t* wsmod_sky_file(const uint8_t* sky) {
    return wsmod_pointer_at(sky + 0x8);
}

/// As in sky_set.c.
bool wsmod_sky_loaded(const uint8_t* sky) {
    return !wsmod_pointer_at(sky + 0xd8) && wsmod_sky_file(sky);
}

/// As in sky_set.c.
uint64_t wsmod_sky_path(const uint8_t* sky) {
    return (uint64_t)(uintptr_t)wsmod_pointer_at(sky + 0x90);
}

alignas(64) static const char16_t HAY[64] = u"Art\\Hay_LightDirectional_YLW.m3";
alignas(64) static const char16_t OWN_RAIN[64] = u"Art\\Rain_MediumDown_BLU.m3";

/// It rains as hard as it is to, less in the door of a room, and not in the room.
static void test_rain() {
    static Sky galeras;
    make_sky(&galeras, u"Sky\\Galeras_Main_007.sky");
    const char16_t* const own[] = {nullptr, HAY};
    add_falling(&galeras, own, 2);
    CHECK(frame(&galeras) == 0.0f);
    rain(0.5f);
    CHECK(frame(&galeras) == 0.5f);
    static Sky room;
    make_sky(&room, u"Sky\\Interior_GalerasInn.sky");
    for (int i = 0; i <= 4; i++) {
        const float inside = (float)i / 4.0f;
        wsmod_sky_weather_frame_end();
        g_share = 1.0f - inside;
        g_outdoors = 1.0f;
        work_out(&galeras);
        g_share = inside;
        g_outdoors = 0.0f;
        g_room = 1.0f;
        work_out(&room);
        g_room = 0.0f;
        CHECK(near(wsmod_sky_weather_rain(false), 0.5f * (1.0f - inside), 1e-6f));
        CHECK(near(wsmod_sky_weather_rain(true), 0.5f, 1e-6f)); // what roofs let through is seen from inside
        // a sky that a quest has put over all hides the rain either way
        g_share = 1.0f;
        work_out(&room);
        CHECK(wsmod_sky_weather_rain(true) < 0.26f);
    }
    g_share = 1.0f;
    g_outdoors = 1.0f;
    rain(0.0f);
    CHECK(frame(&galeras) == 0.0f);
}

/// At a border it rains by how much there is of each sky, also if the game works them out twice in a frame; two skies
/// of one region are as one.
static void test_border() {
    static Sky galeras;
    static Sky thayd;
    static Sky algoroc;
    make_sky(&galeras, u"Sky\\Galeras_Main_007.sky");
    make_sky(&thayd, u"Sky\\Galeras_SZ_Thayd_002.sky");
    make_sky(&algoroc, u"Sky\\Algoroc_Main7.sky");
    rain(1.0f);
    for (int times = 1; times <= 2; times++) {
        wsmod_sky_weather_frame_end();
        for (int i = 0; i < times; i++) {
            g_share = g_outdoors = 0.75f;
            work_out(&galeras);
            g_share = g_outdoors = 0.25f;
            work_out(&algoroc);
        }
        CHECK(near(wsmod_sky_weather_rain(false), 0.75f, 1e-6f));
    }
    wsmod_sky_weather_frame_end();
    g_share = g_outdoors = 0.85f;
    work_out(&galeras);
    g_share = g_outdoors = 0.15f;
    work_out(&thayd);
    CHECK(near(wsmod_sky_weather_rain(false), 1.0f, 1e-6f));
    g_share = g_outdoors = 1.0f;
}

/// The light goes gray with the clouds, by as much in every frame, and is the game's again after.
static void test_light() {
    static Sky galeras;
    make_sky(&galeras, u"Sky\\Galeras_Main_007.sky");
    rain(1.0f);
    frame(&galeras);
    const float once = wsmod_float_at(galeras.sky, 0x9b0);
    CHECK(once > 0.0f && once < 0.2f);
    CHECK(wsmod_float_at(galeras.sky, 0xcb0) < 0.5f && wsmod_float_at(galeras.sky, 0xa24) < 700.0f);
    frame(&galeras);
    CHECK(wsmod_float_at(galeras.sky, 0x9b0) == once);
    wsmod_sky_weather_show(false);
    frame(&galeras);
    CHECK(wsmod_float_at(galeras.sky, 0x9b0) == 0.5f && wsmod_sky_weather_rain(false) == 0.0f);
    wsmod_sky_weather_show(true);
}

/// Skies that are left alone: another zone's, one with rain of its own, one of a single mood, one that is not loaded,
/// and one that is not outdoors.
static void test_left_alone() {
    static Sky sky;
    rain(1.0f);
    make_sky(&sky, u"Sky\\Algoroc_Main7.sky");
    CHECK(frame(&sky) == 0.0f && wsmod_float_at(sky.sky, 0x9b0) == 0.5f);

    make_sky(&sky, u"Sky\\Galeras_SZ_MurghCamps_002.sky");
    const char16_t* const own[] = {HAY, OWN_RAIN};
    add_falling(&sky, own, 2);
    stand_in_log_clear();
    CHECK(frame(&sky) == 0.0f && wsmod_float_at(sky.sky, 0x9b0) == 0.5f);
    CHECK(strstr(stand_in_log_all(), "weather of its own"));

    make_sky(&sky, u"Sky\\Galeras_Chasm.sky");
    sky.sunlight[1][0] = 0.0f;
    CHECK(frame(&sky) == 0.0f && strstr(stand_in_log_last(), "same at any hour"));

    make_sky(&sky, u"Sky\\Galeras_Main05.sky");
    wsmod_set_pointer_at(sky.sky + 0xd8, sky.file);
    CHECK(frame(&sky) == 0.0f && wsmod_float_at(sky.sky, 0x9b0) == 0.5f);

    make_sky(&sky, u"Sky\\Galeras_Main05.sky");
    g_outdoors = 0.0f;
    CHECK(frame(&sky) == 0.0f);
    g_outdoors = 1.0f;
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    CHECK(wsmod_sky_weather_install());
    wsmod_sky_weather_show(true);
    test_rain();
    test_border();
    test_light();
    test_left_alone();
    return check_report();
}
