// weather_state - what weather there is, who said so, and how it turns into other weather. Pure C (host-testable).
//
// What decides the weather is kept apart from what shows it. Whoever decides it is a source, and says for a region what
// the weather is to be and how long it takes to come. What shows it asks only what there is now, and does not know
// where that came from. So a source can be added, or taken away, without a change to anything else: a timetable worked
// out on the player's computer, say, or a server's message.
//
// Several sources may have a say on a region at once. The highest in WSModWeatherSource counts, and once it has nothing
// to say any more, the next below it does.
//
// Every call is on the thread that renders. A source on another thread hands its wish over there first.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_STATE_H
#define WSMOD_WEATHER_STATE_H

#include "regions.h"

/// The weather in a place.
typedef struct {
    float clouds; ///< How gray the sky is, from 0 (as the game has it) to 1. Never less than the rain.
    float rain; ///< How hard it rains, from 0 (not at all) to 1.
} WSModWeather;

/// Who may say what the weather is, from the least to say to the most.
typedef enum {
    WSMOD_WEATHER_BY_TIMETABLE, ///< Worked out here by the clock. (Not built yet.)
    WSMOD_WEATHER_BY_SERVER, ///< Said by the server, the same for all its players. (Not built yet.)
    WSMOD_WEATHER_BY_FILE, ///< The file for trying things out (weather_file).
    WSMOD_WEATHER_SOURCES, ///< How many there are.
} WSModWeatherSource;

/// What a source wants.
typedef struct {
    WSModWeather to; ///< The weather.
    float seconds; ///< How long it takes to come; 0: it is there at once, as for one who comes into the rain.
} WSModWeatherWish;

/// Call whenever a source has something new to say on a region. Saying the same again changes nothing.
///
/// @param source  Which it is.
/// @param region  The region.
/// @param wish    What it wants; numbers out of range, or none at all, are put right. nullptr: it has nothing to say,
///                and what it said last goes as slowly as it came.
void wsmod_weather_wish(WSModWeatherSource source, WSModWeatherRegion region, const WSModWeatherWish* wish);

/// Call once a frame: moves the weather everywhere on.
///
/// @param seconds  The time since the last call.
void wsmod_weather_step(float seconds);

/// Call to learn what there is now.
///
/// @param region  Where; WSMOD_WEATHER_NOWHERE will do.
/// @return The weather; none at all nowhere.
[[nodiscard]] WSModWeather wsmod_weather_now(WSModWeatherRegion region);

#endif
