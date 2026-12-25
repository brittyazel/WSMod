// day_clock - when it is day and when it is night, for everything
//
// The one place that says so: whatever changes with the hour asks here, or goes by the time the world's scene is at,
// which this sets. The game (build 16042) gives its scene the world's time once a frame, and by that its skies take
// their colours and its lamps come on. Its nights last from 22 to 2. `skybox_orbit` has the sun up from 6 to 18 and the
// moon from 18 to 6: it has the clock stretched, and the scene is given the hour of the game's own day that ours is
// like, so that sky, lamps and light go into the night together. The world's own clock, which the interface shows,
// stays. Every call is on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_DAY_CLOCK_H
#define WSMOD_GAME_DAY_CLOCK_H

/// The world's hours at which the sun comes up and goes down while the clock is stretched, and only then: they are for
/// the feature that stretches it. Without it the game's day is longer than its night, so whatever else goes by day and
/// night asks wsmod_day_clock_day, which holds either way, also when the feature is turned off while the game runs.
constexpr float WSMOD_SUNRISE = 6.0f;
constexpr float WSMOD_SUNSET = 18.0f;

/// Call from the apply of the feature that stretches it.
///
/// @return False if the game's code is not known, or could not be hooked.
[[nodiscard]] bool wsmod_day_clock_install();

/// Call as often as you like, from that feature.
///
/// @param stretched  True for those hours, from the next frame on; false for the game's (the start).
void wsmod_day_clock_stretch(bool stretched);

/// Call to learn which of the game's hours one of the world's is like while the clock is stretched.
///
/// @param hour  The world's, 0 to 24.
/// @return The game's, 0 to 24.
[[nodiscard]] float wsmod_day_clock_games_hour(float hour);

/// Call to learn how much of a day it is in the world now, stretched or not.
///
/// @return 0 at night, 1 by day (and without a world), and in between at dawn and dusk.
[[nodiscard]] float wsmod_day_clock_day();

#endif
