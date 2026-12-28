// land_ground - the ground of the land around the player, read as the player goes
//
// What the game mixes the ground from close by, read from the same files (land_file, ground_layer) at the size it is
// seen at from far away. The thread that reads the map's squares (game/map_squares) makes them ready (land_pictures);
// the thread that renders puts them into the textures (land_textures), a square a frame, or several while a
// loading screen is up.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_GROUND_H
#define WSMOD_DISTANCE_RENDER_LAND_GROUND_H

#include "sea_map.h"

/// Call once, when the feature starts: checks the code that reads the game's files.
///
/// @return False if it is not the build this knows (logged).
[[nodiscard]] bool wsmod_land_ground_known();

/// Call from the feature's apply to have the ground read, once it is known.
///
/// @return False if it cannot be (logged).
[[nodiscard]] bool wsmod_land_ground_read();

/// Call on the thread that renders to learn whether the land can be drawn.
///
/// @return True if, as of the last update of the squares, all its ground within WSMOD_LAND_END_M is there.
[[nodiscard]] bool wsmod_land_ground_ready();

/// Call on the thread that renders to get at the sea of the squares that are there.
///
/// @return Where it is; wsmod_sea_map_settle is for who draws it.
[[nodiscard]] WSModSeaMap* wsmod_land_ground_sea();

/// Call once a frame on the thread that renders: logs, once a map, that all the land around is there.
void wsmod_land_ground_say();

/// Call on the thread that renders to learn how low and how high a piece of the ground lies.
///
/// @param west   Its north-west corner, in the world, in metres.
/// @param north  The same.
/// @param side   Its side.
/// @param low    Receives the lowest, in the world.
/// @param high   Receives the highest.
/// @return False if not all of that ground is there.
[[nodiscard]] bool wsmod_land_ground_range(float west, float north, float side, float* low, float* high);

#endif
