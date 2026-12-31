// weather_state.c - see weather_state.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "weather_state.h"

#include <stddef.h>

/// Of the time weather takes to come, the clouds take the first two thirds and the rain the last two; as it goes it is
/// the other way around. So it never rains out of a clear sky.
static constexpr float PART_OF_CHANGE = 2.0f / 3.0f;

static constexpr WSModWeather CLEAR = {.clouds = 0.0f, .rain = 0.0f};

/// What is going on in a region.
typedef struct {
    WSModWeatherWish wishes[WSMOD_WEATHER_SOURCES];
    bool has_wish[WSMOD_WEATHER_SOURCES];
    WSModWeather from; ///< The weather as it began to change,
    WSModWeather to; ///< what it changes to,
    float seconds; ///< how long that takes,
    float passed; ///< and how much of that has passed.
    WSModWeather now;
} Region;

static Region g_regions[WSMOD_WEATHER_REGIONS];

/// A number from 0 to 1.
///
/// @param number  Any; what is not a number counts as 0.
/// @return It, or the nearer end.
static float share(const float number) {
    if (!(number > 0.0f)) {
        return 0.0f;
    }
    return number < 1.0f ? number : 1.0f;
}

/// How far a part of the weather has come on its way.
///
/// @param from      What it was.
/// @param to        What it is to be.
/// @param progress  How much of the whole change's time has passed, 0 to 1.
/// @param first     It goes in the first two thirds of the time; false: in the last.
/// @return What it is.
static float on_the_way(const float from, const float to, const float progress, const bool first) {
    const float start = first ? 0.0f : 1.0f - PART_OF_CHANGE;
    const float part = share((progress - start) / PART_OF_CHANGE);
    const float eased = part * part * (3.0f - 2.0f * part);
    return from + (to - from) * eased;
}

/// Works out what the weather is now.
///
/// @param region  The region; changed.
static void work_out(Region* region) {
    if (!(region->passed < region->seconds)) {
        region->now = region->to;
        return;
    }
    const float progress = region->passed / region->seconds;
    const bool clouds_first = region->to.clouds > region->from.clouds;
    const bool rain_first = region->to.rain < region->from.rain;
    region->now.clouds = on_the_way(region->from.clouds, region->to.clouds, progress, clouds_first);
    region->now.rain = on_the_way(region->from.rain, region->to.rain, progress, rain_first);
    if (region->now.clouds < region->now.rain) {
        region->now.clouds = region->now.rain; // turned around on its way
    }
}

/// Has the weather change to other weather from now on, unless it does already.
///
/// @param region   The region; changed.
/// @param to       The weather.
/// @param seconds  How long it takes.
static void change_to(Region* region, const WSModWeather to, const float seconds) {
    if (region->to.clouds == to.clouds && region->to.rain == to.rain) {
        return;
    }
    region->from = region->now;
    region->to = to;
    region->seconds = seconds;
    region->passed = 0.0f;
    work_out(region);
}

/// Has it change to what the highest source that has a wish wants.
///
/// @param region   The region; changed.
/// @param seconds  How long it takes to clear up if none has one.
static void follow_wishes(Region* region, const float seconds) {
    for (size_t source = WSMOD_WEATHER_SOURCES; source > 0; source--) {
        if (region->has_wish[source - 1]) {
            const WSModWeatherWish* wish = &region->wishes[source - 1];
            change_to(region, wish->to, wish->seconds);
            return;
        }
    }
    change_to(region, CLEAR, seconds);
}

/// Keeps a copy with its numbers in range.
void wsmod_weather_wish(const WSModWeatherSource source, const WSModWeatherRegion region,
                        const WSModWeatherWish* wish) {
    if (region >= WSMOD_WEATHER_REGIONS || source >= WSMOD_WEATHER_SOURCES) {
        return;
    }
    Region* at = &g_regions[region];
    const float last_seconds = at->wishes[source].seconds;
    at->has_wish[source] = wish != nullptr;
    if (wish) {
        WSModWeatherWish* kept = &at->wishes[source];
        kept->to.rain = share(wish->to.rain);
        kept->to.clouds = share(wish->to.clouds);
        if (kept->to.clouds < kept->to.rain) {
            kept->to.clouds = kept->to.rain;
        }
        kept->seconds = wish->seconds > 0.0f ? wish->seconds : 0.0f;
    }
    follow_wishes(at, last_seconds);
}

/// Each region by the same time.
void wsmod_weather_step(const float seconds) {
    if (!(seconds > 0.0f)) {
        return;
    }
    for (size_t i = 0; i < WSMOD_WEATHER_REGIONS; i++) {
        Region* region = &g_regions[i];
        if (region->passed < region->seconds) {
            region->passed += seconds;
        }
        work_out(region);
    }
}

/// As last worked out.
WSModWeather wsmod_weather_now(const WSModWeatherRegion region) {
    return region < WSMOD_WEATHER_REGIONS ? g_regions[region].now : CLEAR;
}
