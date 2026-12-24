// world_clock - the world's time of day held at an hour, and let go again
//
// The world object (build 16042) has the time the server gave it, in seconds since midnight, when that was, and how
// many of its seconds pass in a real one; each frame it works the time out from the three. This sets the first to the
// hour wanted and the last to 0, and keeps what was there: put back, the world is where it would have been. Pure C
// (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TIME_OF_DAY_WORLD_CLOCK_H
#define WSMOD_TIME_OF_DAY_WORLD_CLOCK_H

#include <stddef.h>
#include <stdint.h>

/// Where the world's clock is, in the world object; its numbers are at WSMOD_CLOCK_BASE and WSMOD_CLOCK_RATE from
/// there (floats).
constexpr size_t WSMOD_WORLD_CLOCK = 0x72c0;
constexpr size_t WSMOD_CLOCK_BASE = 0x04;
constexpr size_t WSMOD_CLOCK_RATE = 0x0c;

/// The clock being held. Zeroed: it is not.
typedef struct {
    bool held;
    float at; ///< The time it is held at.
    float base; ///< What the world had.
    float rate;
} WSModWorldClock;

/// Call to read an hour from text: "day" (noon), "night" (midnight), "22" or "22:30". Spaces and line ends round it
/// do not matter.
///
/// @param text     The text.
/// @param seconds  Receives the time, in seconds since midnight.
/// @return False if it is none of those.
[[nodiscard]] bool wsmod_time_read(const char* text, float* seconds);

/// Call to read a day that runs from text: a time as above, then how many seconds the whole day takes, 10 or more
/// ("5:00 120").
///
/// @param text         The text.
/// @param seconds      Receives the time it starts at, in seconds since midnight.
/// @param day_seconds  Receives how long the day takes.
/// @return False if it is not that.
[[nodiscard]] bool wsmod_running_day_read(const char* text, float* seconds, float* day_seconds);

/// Call to learn the time in a day that runs.
///
/// @param start        The time it started at, in seconds since midnight.
/// @param day_seconds  How long the day takes.
/// @param passed       How long it has run, in seconds.
/// @return The time, in seconds since midnight; after midnight it goes on from 0.
[[nodiscard]] float wsmod_running_day_time(float start, float day_seconds, float passed);

/// Call once a frame while the clock is to be held. If the server set the time since, or the world is a new one, what
/// it has now is kept instead.
///
/// @param clock    The clock being held.
/// @param world    The world's clock (WSMOD_WORLD_CLOCK in it).
/// @param seconds  The time to hold it at.
void wsmod_world_clock_hold(WSModWorldClock* clock, uint8_t* world, float seconds);

/// Call to let it run again, from the time it would have by now. Does nothing if it is not held.
///
/// @param clock  The clock being held.
/// @param world  The world's clock.
void wsmod_world_clock_release(WSModWorldClock* clock, uint8_t* world);

#endif
