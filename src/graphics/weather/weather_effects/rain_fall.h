// rain_fall - how the rain falls, and the numbers the drops are drawn by. Pure C (host-testable).
//
// All drops fall by one movement, which is added up frame by frame, so a change of speed or wind moves none of them
// from where it is. The shader works each one's place out from that (rain.hlsl).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_RAIN_FALL_H
#define WSMOD_WEATHER_RAIN_FALL_H

#include "roof_map.h"

#include "../../../platform/game/outdoor_light.h"

#include <stdint.h>

/// How rain looks when it rains as hard as it can.
typedef struct {
    float drops; ///< How many there are in each of the two boxes.
    float opacity; ///< How much of what is behind a drop is hidden, 0 to 1.
    float width_m; ///< How wide a streak is.
    float length_m; ///< How long.
    float speed; ///< How fast it falls, in meters a second.
    float slant; ///< How far the wind blows it to the side while it falls a meter, in meters.
    float near_m; ///< Nearer to the camera than this there are no drops; they are all there three times as far.
    float light; ///< How much of the light around them the drops have.
    float splashes; ///< How many splashes there are around the player.
    float splash_m; ///< Half of how wide one is.
    float splash_opacity; ///< How much of what is behind one is hidden, 0 to 1.
} WSModRainLook;

/// The shader's numbers: rain.hlsl's cbuffer Rain.
typedef struct {
    float to_clip[4][4];
    float fallen[3];
    float length_m;
    float eye[3];
    float half_width_m;
    float speed[3];
    float pixel;
    float color[3];
    float opacity;
    float near_m;
    float to_meters[2];
    float turns;
    float player[3];
    float splash_m;
    float splash_opacity;
    float unused[3];
    float roof_middle[3];
    float has_roofs;
    float roof_slant[2];
    float unused_too[2];
} WSModRainRows;

/// What the rain is seen by in a frame.
typedef struct {
    const float* to_clip; ///< The camera's matrix from the world to clip space, as the game has it (16 floats).
    const float* eye; ///< Where the camera is, in the world.
    const float* player; ///< Where the player stands, in the world.
    const float* light; ///< The light around, red, green, and blue.
    uint32_t height; ///< The picture's, in pixels.
    const WSModRoofMap* roofs; ///< What keeps the rain out; nullptr: nothing does.
} WSModRainView;

/// How much there is to draw.
typedef struct {
    uint32_t drops; ///< Of both boxes together.
    uint32_t splashes;
} WSModRainAmount;

/// Call once a frame: has the rain fall on.
///
/// @param look     How it looks.
/// @param rain     How hard it rains, 0 to 1.
/// @param seconds  The time since the last call.
void wsmod_rain_fall(const WSModRainLook* look, float rain, float seconds);

/// Call to learn how the rain falls, for the map of roofs.
///
/// @param look   How it looks.
/// @param slant  Receives how far it moves along x and z while it falls a meter. How hard it rains does not matter.
void wsmod_rain_slant(const WSModRainLook* look, float slant[2]);

/// Call to learn the light in the drops: they are clear, and lit from all around.
///
/// @param block  The light outdoors (game/outdoor_light).
/// @param light  Receives it, red, green, and blue, as bright as what the sky lights is.
void wsmod_rain_light(const float block[WSMOD_SUN_BLOCK_FLOATS], float light[3]);

/// Call to get what to draw.
///
/// @param look  How it looks.
/// @param rain  How hard it rains, 0 to 1.
/// @param view  What it is seen by.
/// @param rows  Receives the shader's numbers.
/// @return How much to draw; nothing at all without rain.
[[nodiscard]] WSModRainAmount wsmod_rain_rows(const WSModRainLook* look, float rain, const WSModRainView* view,
                                              WSModRainRows* rows);

#endif
