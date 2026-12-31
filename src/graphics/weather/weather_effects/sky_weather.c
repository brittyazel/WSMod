// sky_weather.c - see sky_weather.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_weather.h"

#include "overcast.h"

#include "../zone_forecast/regions.h"
#include "../zone_forecast/weather_state.h"

#include "../../../platform/game/sky_day.h"
#include "../../../platform/game/sky_models.h"
#include "../../../platform/game/sky_set.h"
#include "../../../platform/game/sky_things.h"
#include "../../../platform/log.h"
#include "../../../utils/fields.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// Where a sky has its light on things, and the colors of the sky and its haze, kept the same way. FUN_1407d3560 works
/// each out anew in every frame.
static constexpr size_t SKY_LIGHT = 0xcb0;
static constexpr size_t SKY_BACKDROPS[] = {0xd40, 0xdd0, 0xe60};
/// The sun's color, and that of its highlights.
static constexpr size_t SKY_SUN = 0x9b0;
static constexpr size_t SKY_HIGHLIGHT = 0x9e0;
/// Where the haze starts, and where it is complete, in meters.
static constexpr size_t SKY_HAZE_START = 0xa20;
static constexpr size_t SKY_HAZE_END = 0xa24;

/// What falls from a sky by its file (which may name more than the four that the game takes): for each the length of a
/// path and the path.
static constexpr size_t FILE_FALLING_COUNT = 0x340;
static constexpr size_t FILE_FALLING = 0x348;
static constexpr size_t FALLING_BYTES = 0x10;
static constexpr size_t FALLING_PATH = 0x8;
static constexpr uint32_t MOST_FALLING = 4;

static bool g_shown;

/// The skies of a frame, each by how much there is of it. The game may work them out more than once a frame: what is
/// asked of these are shares of each other.
static struct {
    float rain; ///< How hard it rains from the outdoors' skies, times how much there is of each,
    float outdoors; ///< and that alone.
    float outdoors_seen; ///< How much of what is seen are the outdoors' skies,
    float rooms_seen; ///< are rooms' skies,
    float seen; ///< and are all of them.
} g_frame;

/// Whether a sky has weather of its own.
///
/// @param sky  The sky, wholly loaded.
/// @return True if it has.
static bool has_own_weather(const uint8_t* sky) {
    const uint8_t* file = wsmod_sky_file(sky);
    const uint8_t* list = wsmod_pointer_at(file + FILE_FALLING);
    const uint32_t count = wsmod_number_at(file, FILE_FALLING_COUNT);
    for (uint32_t i = 0; list && i < count && i < MOST_FALLING; i++) {
        uint64_t path;
        char name[WSMOD_MODEL_NAME_SIZE];
        memcpy(&path, list + i * FALLING_BYTES + FALLING_PATH, sizeof path);
        if (path != 0 && wsmod_file_name_text(path, name) && wsmod_weather_is_own(name)) {
            return true;
        }
    }
    return false;
}

/// Logs what becomes of a sky, once for each as the player comes to it.
///
/// @param sky   The sky.
/// @param name  The path of its file.
/// @param what  What becomes of it.
static void note(const uint8_t* sky, const char* name, const char* what) {
    static constexpr float MOSTLY = 0.5f;
    static char last[WSMOD_MODEL_NAME_SIZE];
    if (wsmod_sky_outdoor_share(sky) > MOSTLY && strcmp(last, name) != 0) {
        memcpy(last, name, sizeof last);
        wsmod_log("weather: %s: %s", name, what);
    }
}

/// Which region's weather a sky has.
///
/// @param sky  One of the world's skies.
/// @return It; WSMOD_WEATHER_NOWHERE if the sky is to stay as it is, or is not there yet.
static WSModWeatherRegion region_of(const uint8_t* sky) {
    char name[WSMOD_MODEL_NAME_SIZE];
    if (!wsmod_sky_loaded(sky) || !wsmod_file_name_text(wsmod_sky_path(sky), name)) {
        return WSMOD_WEATHER_NOWHERE;
    }
    const WSModWeatherRegion region = wsmod_weather_region_of(name);
    if (region == WSMOD_WEATHER_NOWHERE) {
        return region;
    }
    if (has_own_weather(sky)) {
        note(sky, name, "left alone, it has weather of its own");
        return WSMOD_WEATHER_NOWHERE;
    }
    if (!wsmod_sky_has_day(wsmod_sky_file(sky))) {
        note(sky, name, "left alone, it is the same at any hour");
        return WSMOD_WEATHER_NOWHERE;
    }
    note(sky, name, "has the weather there is");
    return region;
}

/// The weather a sky has now.
///
/// @param sky  One of the world's skies.
/// @return It; none if it is left alone.
static WSModWeather weather_of(const uint8_t* sky) {
    static constexpr WSModWeather NONE = {.clouds = 0.0f, .rain = 0.0f};
    bool any = false;
    for (WSModWeatherRegion region = 0; region < WSMOD_WEATHER_REGIONS; region++) {
        const WSModWeather there = wsmod_weather_now(region);
        any = any || there.clouds > 0.0f || there.rain > 0.0f;
    }
    // the names are looked at only when it matters
    return g_shown && any ? wsmod_weather_now(region_of(sky)) : NONE;
}

/// Pales one of a sky's colors.
///
/// @param sky     The sky; changed.
/// @param offset  Where the color is.
/// @param change  How.
/// @param weather  The weather.
static void change_color(uint8_t* sky, const size_t offset,
                         void (*change)(float color[WSMOD_SKY_LIGHT_COLORS], const WSModWeather* weather),
                         const WSModWeather* weather) {
    float color[WSMOD_SKY_LIGHT_COLORS];
    memcpy(color, sky + offset, sizeof color);
    change(color, weather);
    memcpy(sky + offset, color, sizeof color);
}

/// Hides what is behind the clouds, and pales what is in front.
///
/// @param sky     The sky; changed.
/// @param weather  The weather.
static void change_things(const uint8_t* sky, const WSModWeather* weather) {
    uint64_t count;
    uint8_t* model = wsmod_sky_models(sky, &count);
    for (uint64_t i = 0; i < count; i++, model += WSMOD_SKY_MODEL_BYTES) {
        uint64_t address;
        memcpy(&address, model, sizeof address);
        const WSModSkyThing* thing = wsmod_sky_thing(address);
        if (!thing) {
            continue;
        }
        if (thing->kind == WSMOD_SKY_THING_OTHER || thing->kind == WSMOD_SKY_THING_CANOPY) {
            change_color(model, WSMOD_SKY_MODEL_COLOR, wsmod_overcast_thing, weather);
            continue;
        }
        float solid;
        memcpy(&solid, model + WSMOD_SKY_MODEL_ALPHA, sizeof solid);
        solid *= 1.0f - weather->clouds;
        memcpy(model + WSMOD_SKY_MODEL_ALPHA, &solid, sizeof solid);
    }
}

/// Changes the light, the colors, and the haze.
///
/// @param sky     The sky; changed.
/// @param weather  The weather.
static void change_light(uint8_t* sky, const WSModWeather* weather) {
    float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE];
    memcpy(light, sky + SKY_LIGHT, sizeof light);
    wsmod_overcast_light(light, weather);
    memcpy(sky + SKY_LIGHT, light, sizeof light);
    for (size_t i = 0; i < sizeof SKY_BACKDROPS / sizeof SKY_BACKDROPS[0]; i++) {
        memcpy(light, sky + SKY_BACKDROPS[i], sizeof light);
        wsmod_overcast_backdrop(light, weather);
        memcpy(sky + SKY_BACKDROPS[i], light, sizeof light);
    }
    change_color(sky, SKY_SUN, wsmod_overcast_sun, weather);
    change_color(sky, SKY_HIGHLIGHT, wsmod_overcast_highlight, weather);
    float start;
    float end;
    memcpy(&start, sky + SKY_HAZE_START, sizeof start);
    memcpy(&end, sky + SKY_HAZE_END, sizeof end);
    wsmod_overcast_haze(&start, &end, weather);
    memcpy(sky + SKY_HAZE_START, &start, sizeof start);
    memcpy(sky + SKY_HAZE_END, &end, sizeof end);
}

/// Once the game has worked a sky out: puts the weather in it, and adds it to the frame's.
///
/// @param sky  The sky.
static void after_sky(uint8_t* sky) {
    if (!wsmod_sky_of_world(sky)) {
        return;
    }
    const float seen = wsmod_sky_share(sky);
    g_frame.seen += seen;
    const float outdoors = wsmod_sky_outdoor_share(sky);
    if (!(outdoors > 0.0f) && wsmod_sky_room_share(sky) > 0.0f) {
        g_frame.rooms_seen += seen;
    }
    if (!(outdoors > 0.0f)) {
        return;
    }
    const WSModWeather weather = weather_of(sky);
    g_frame.outdoors += outdoors;
    g_frame.outdoors_seen += seen;
    g_frame.rain += weather.rain * outdoors;
    if (weather.clouds > 0.0f) {
        change_light(sky, &weather);
        change_things(sky, &weather);
    }
}

/// Watches the skies being worked out.
bool wsmod_sky_weather_install() {
    const WSModSkyWatcher watcher = {.after = after_sky};
    return wsmod_sky_set_watch(&watcher);
}

/// Kept for the next sky.
void wsmod_sky_weather_show(const bool shown) {
    g_shown = shown;
}

/// The outdoors' skies' mean, times how much of what is seen they are.
float wsmod_sky_weather_rain(const bool past_rooms) {
    if (!(g_frame.rain > 0.0f) || !(g_frame.seen > 0.0f)) {
        return 0.0f;
    }
    const float counts = g_frame.outdoors_seen + (past_rooms ? g_frame.rooms_seen : 0.0f);
    const float rain = g_frame.rain / g_frame.outdoors * (counts / g_frame.seen);
    return rain < 1.0f ? rain : 1.0f;
}

/// Starts the sums anew.
void wsmod_sky_weather_frame_end() {
    memset(&g_frame, 0, sizeof g_frame);
}
