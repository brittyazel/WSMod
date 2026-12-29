// world_clock.c - holding the world's clock (see world_clock.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "world_clock.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static constexpr float NOON = 12.0f * 3600.0f;
static constexpr float DAY = 24.0f * 3600.0f;
static constexpr float SHORTEST_DAY = 10.0f;

/// Tries the two words, then an hour with or without minutes. Whatever is left after it makes it wrong.
bool wsmod_time_read(const char* text, float* seconds) {
    char word[8] = "";
    char rest = '\0';
    if (sscanf(text, " %7s %c", word, &rest) != 1) {
        return false;
    }
    if (strcmp(word, "day") == 0) {
        *seconds = NOON;
        return true;
    }
    if (strcmp(word, "night") == 0) {
        *seconds = 0.0f;
        return true;
    }
    if (strspn(word, "0123456789:") != strlen(word)) {
        return false; // a sign, which %u would take
    }
    unsigned hour = 0;
    unsigned minute = 0;
    const bool with_minutes = strchr(word, ':') != nullptr;
    const int read = with_minutes
                         ? sscanf(word, "%2u:%2u%c", &hour, &minute, &rest)
                         : sscanf(word, "%2u%c", &hour, &rest);
    if (read != (with_minutes ? 2 : 1) || hour > 23 || minute > 59) {
        return false;
    }
    *seconds = (float)(hour * 3600 + minute * 60);
    return true;
}

/// A time, a number, and nothing more.
bool wsmod_running_day_read(const char* text, float* seconds, float* day_seconds) {
    char time[8] = "";
    char rest = '\0';
    return sscanf(text, " %7s %f %c", time, day_seconds, &rest) == 2 && *day_seconds >= SHORTEST_DAY &&
        isfinite(*day_seconds) && wsmod_time_read(time, seconds);
}

/// The start and the share of a day that has passed.
float wsmod_running_day_time(const float start, const float day_seconds, const float passed) {
    return fmodf(start + fmodf(passed, day_seconds) / day_seconds * DAY, DAY);
}

/// Whether the world still has what hold wrote.
///
/// @param clock  The clock.
/// @param base   The world's time.
/// @param rate   Its rate.
/// @return True if so.
static bool still_held(const WSModWorldClock* clock, const float base, const float rate) {
    return clock->held && base == clock->at && rate == 0.0f;
}

/// Keeps what is there unless it is what was written last, then writes.
void wsmod_world_clock_hold(WSModWorldClock* clock, uint8_t* world, const float seconds) {
    float base;
    float rate;
    memcpy(&base, world + WSMOD_CLOCK_BASE, sizeof base);
    memcpy(&rate, world + WSMOD_CLOCK_RATE, sizeof rate);
    if (!still_held(clock, base, rate)) {
        clock->base = base;
        clock->rate = rate;
    }
    clock->held = true;
    clock->at = seconds;
    constexpr float stopped = 0.0f;
    memcpy(world + WSMOD_CLOCK_BASE, &seconds, sizeof seconds);
    memcpy(world + WSMOD_CLOCK_RATE, &stopped, sizeof stopped);
}

/// Puts back what was kept, unless the server has set the time since.
void wsmod_world_clock_release(WSModWorldClock* clock, uint8_t* world) {
    float base;
    float rate;
    memcpy(&base, world + WSMOD_CLOCK_BASE, sizeof base);
    memcpy(&rate, world + WSMOD_CLOCK_RATE, sizeof rate);
    if (still_held(clock, base, rate)) {
        memcpy(world + WSMOD_CLOCK_BASE, &clock->base, sizeof clock->base);
        memcpy(world + WSMOD_CLOCK_RATE, &clock->rate, sizeof clock->rate);
    }
    clock->held = false;
}
