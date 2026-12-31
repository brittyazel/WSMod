// regions.c - see regions.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "regions.h"

#include <stddef.h>
#include <string.h>

/// How the names of a region's skies start.
static const char* const SKY_NAMES[WSMOD_WEATHER_REGIONS] = {
        [WSMOD_WEATHER_GALERAS] = "galeras_",
    };

/// How the names of the models start that are weather.
static const char* const WEATHER_NAMES[] = {"rain_", "snow_", "sandstorm_", "ash_"};

/// The name of a file without its folders.
///
/// @param path  Its path.
/// @return Where the name starts in it.
static const char* name_in(const char* path) {
    const char* last = strrchr(path, '\\');
    return last ? last + 1 : path;
}

/// Whether a name starts with a word.
///
/// @param name  The name.
/// @param word  The word.
/// @return True if it does.
static bool starts_with(const char* name, const char* word) {
    return strncmp(name, word, strlen(word)) == 0;
}

/// By the start of the name.
WSModWeatherRegion wsmod_weather_region_of(const char* sky_path) {
    const char* name = name_in(sky_path);
    for (size_t i = 0; i < WSMOD_WEATHER_REGIONS; i++) {
        if (starts_with(name, SKY_NAMES[i])) {
            return (WSModWeatherRegion)i;
        }
    }
    return WSMOD_WEATHER_NOWHERE;
}

/// By the start of the name.
bool wsmod_weather_is_own(const char* model_path) {
    const char* name = name_in(model_path);
    for (size_t i = 0; i < sizeof WEATHER_NAMES / sizeof WEATHER_NAMES[0]; i++) {
        if (starts_with(name, WEATHER_NAMES[i])) {
            return true;
        }
    }
    return false;
}
