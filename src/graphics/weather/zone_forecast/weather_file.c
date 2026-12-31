// weather_file.c - see weather_file.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "weather_file.h"

#include <stdio.h>
#include <string.h>

static constexpr float ALL_PERCENT = 100.0f;
static constexpr float USUAL_SECONDS = 20.0f;
static constexpr float MOST_SECONDS = 3600.0f;

/// A word, up to two numbers, and nothing more.
bool wsmod_weather_file_read(const char* text, WSModWeatherWish* wish) {
    char word[8] = "";
    float percent = ALL_PERCENT;
    float seconds = USUAL_SECONDS;
    char line[64];
    char rest = '\0';
    if (sscanf(text, " %63[^\r\n] %c", line, &rest) != 1) {
        return false; // nothing, or a second line
    }
    if (sscanf(line, "%7s", word) != 1) {
        return false;
    }
    const char* numbers = line + strlen(word);
    if (numbers[strspn(numbers, " \t")] != '\0') {
        const int read = sscanf(numbers, "%f %f %c", &percent, &seconds, &rest);
        if (read != 1 && read != 2) {
            return false;
        }
        const char* after_first = numbers + strspn(numbers, " \t");
        after_first += strcspn(after_first, " \t");
        const bool second_is_there = after_first[strspn(after_first, " \t")] != '\0';
        if (second_is_there && read != 2) {
            return false; // it is no number
        }
    }
    const bool in_range = percent >= 0.0f && percent <= ALL_PERCENT && seconds >= 0.0f && seconds <= MOST_SECONDS;
    if (!in_range) {
        return false; // also what is not a number
    }
    const float amount = percent / ALL_PERCENT;
    WSModWeatherWish read = {.seconds = seconds};
    if (strcmp(word, "clouds") == 0) {
        read.to.clouds = amount;
    }
    else if (strcmp(word, "rain") == 0) {
        // a drizzle has a gray sky too
        read.to.clouds = amount > 0.0f ? 1.0f : 0.0f;
        read.to.rain = amount;
    }
    else if (strcmp(word, "clear") != 0) {
        return false;
    }
    *wish = read;
    return true;
}
