// sky_weather - the world's skies with the weather in them, and how hard it rains from them
//
// Each of the outdoors' skies is changed by itself, right after the game has worked it out: its light, its colors, its
// haze, and the models in it. The game then mixes it with the others there are, as at a border between two zones or in
// the door of a room, so weather comes and goes there as the skies do. What is lit by a sky, and what other features
// make of that light, follows by itself.
//
// Left as they are: skies that belong to no region, those with weather of their own, and those of a single mood, as
// light at midnight as at noon, which were made so for their place. What the game lays over the outdoors' sky, for a
// quest or a room, hides the weather with it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_SKY_WEATHER_H
#define WSMOD_WEATHER_SKY_WEATHER_H

/// Call from the feature's apply.
///
/// @return False if the game's code is not the build this knows or cannot be hooked (logged): there is no weather.
[[nodiscard]] bool wsmod_sky_weather_install();

/// Call to show the weather (weather_state), or to leave all skies as the game has them, which they are at the start.
/// On the thread that renders.
///
/// @param shown  Which.
void wsmod_sky_weather_show(bool shown);

/// Call once the game has worked a frame's skies out, to learn how hard it is to rain where the camera is: less at the
/// border of a region, and not at all under a sky that the game has put over all others, for a quest say.
///
/// @param past_rooms  From inside a room with a sky of its own: true for how hard it rains outside, if roofs keep that
///                    out; false for none.
/// @return 0 (not at all) to 1.
[[nodiscard]] float wsmod_sky_weather_rain(bool past_rooms);

/// Call at the end of each frame.
void wsmod_sky_weather_frame_end();

#endif
