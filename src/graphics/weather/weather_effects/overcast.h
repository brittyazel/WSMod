// overcast - what clouds do to the light of a sky. Pure C (host-testable).
//
// Under a gray sky the sun is a faint light without a direction to speak of, what the sky gives comes from everywhere
// alike, colors pale, and the haze is nearer. The shares here are a first guess, to be settled in the game.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_OVERCAST_H
#define WSMOD_WEATHER_OVERCAST_H

#include <stddef.h>

/// A light from all around, as a sky has it: for red, green, and blue nine spherical-harmonic numbers, the first the
/// light on average, the others by where it comes from; and three that are not used.
constexpr size_t WSMOD_SKY_LIGHT_COLORS = 3;
constexpr size_t WSMOD_SKY_LIGHT_STRIDE = 12;

/// Call to change the light a sky gives to things.
///
/// @param light   The light; changed.
/// @param clouds  How gray the sky is, 0 (nothing changes) to 1.
void wsmod_overcast_light(float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE], float clouds);

/// Call to change the colors of the sky itself, or of the haze, which are kept the same way.
///
/// @param colors  The colors; changed.
/// @param clouds  How gray the sky is.
void wsmod_overcast_backdrop(float colors[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE], float clouds);

/// Call to change the color of the sun's light.
///
/// @param color   Red, green, and blue; changed.
/// @param clouds  How gray the sky is.
void wsmod_overcast_sun(float color[WSMOD_SKY_LIGHT_COLORS], float clouds);

/// Call to change the light of the sun's highlights on things, the same way.
///
/// @param color   Red, green, and blue; changed.
/// @param clouds  How gray the sky is.
void wsmod_overcast_highlight(float color[WSMOD_SKY_LIGHT_COLORS], float clouds);

/// Call to change the color of a thing that belongs to the sky, a cloud or a mountain.
///
/// @param color   Red, green, and blue; changed.
/// @param clouds  How gray the sky is.
void wsmod_overcast_thing(float color[WSMOD_SKY_LIGHT_COLORS], float clouds);

/// Call to bring the haze nearer.
///
/// @param start_m  Where it starts, in meters; changed.
/// @param end_m    Where it is complete; changed.
/// @param clouds   How gray the sky is.
void wsmod_overcast_haze(float* start_m, float* end_m, float clouds);

#endif
