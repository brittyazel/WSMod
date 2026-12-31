// overcast - what clouds do to the light of a sky. Pure C (host-testable).
//
// Under a gray sky the sun is a faint light without a direction to speak of, what the sky gives comes from everywhere
// alike, colors pale, and the haze is nearer. How much of all that goes by how hard it rains: a sky that only drizzles is
// bright, one of a downpour is dark.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_OVERCAST_H
#define WSMOD_WEATHER_OVERCAST_H

#include "../zone_forecast/weather_state.h"

#include <stddef.h>

/// A light from all around, as a sky has it: for red, green, and blue nine spherical-harmonic numbers, the first the
/// light on average, the others by where it comes from; and three that are not used.
constexpr size_t WSMOD_SKY_LIGHT_COLORS = 3;
constexpr size_t WSMOD_SKY_LIGHT_STRIDE = 12;

/// Call to change the light a sky gives to things.
///
/// @param light    The light; changed.
/// @param weather  The weather; without clouds nothing changes.
void wsmod_overcast_light(float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE],
                          const WSModWeather* weather);

/// Call to change the colors of the sky itself, or of the haze, which are kept the same way.
///
/// @param colors   The colors; changed.
/// @param weather  The weather.
void wsmod_overcast_backdrop(float colors[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE],
                             const WSModWeather* weather);

/// Call to change the color of the sun's light.
///
/// @param color    Red, green, and blue; changed.
/// @param weather  The weather.
void wsmod_overcast_sun(float color[WSMOD_SKY_LIGHT_COLORS], const WSModWeather* weather);

/// Call to change the light of the sun's highlights on things, the same way.
///
/// @param color    Red, green, and blue; changed.
/// @param weather  The weather.
void wsmod_overcast_highlight(float color[WSMOD_SKY_LIGHT_COLORS], const WSModWeather* weather);

/// Call to change the color of a thing that belongs to the sky, a cloud or a mountain.
///
/// @param color    Red, green, and blue; changed.
/// @param weather  The weather.
void wsmod_overcast_thing(float color[WSMOD_SKY_LIGHT_COLORS], const WSModWeather* weather);

/// Call to bring the haze nearer.
///
/// @param start_m  Where it starts, in meters; changed.
/// @param end_m    Where it is complete; changed.
/// @param weather  The weather.
void wsmod_overcast_haze(float* start_m, float* end_m, const WSModWeather* weather);

#endif
