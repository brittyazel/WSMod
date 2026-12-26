// land_ground - the ground of the land around the player, read as the player goes
//
// What the game mixes the ground from close by, read from the same files (land_file, ground_layer) at the size it is
// seen at from far away. A thread of its own reads them, the nearest square first, and makes them ready
// (land_pictures); the thread that renders puts them into the textures (land_textures), a square a frame.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_LAND_GROUND_H
#define WSMOD_DISTANCE_RENDER_LAND_GROUND_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

/// Call once, when the feature starts: checks the code that reads the game's files.
///
/// @return False if it is not the build this knows (logged).
[[nodiscard]] bool wsmod_land_ground_known();

/// Call at the end of each frame, on the thread that renders, while the player's character is in the world: has the
/// land around where the scene is seen from read, and puts what was read into the textures. At the first call it makes
/// them and starts the thread that reads.
///
/// @param context  The game's immediate context.
/// @param scene    The world's scene; nullptr while there is none.
void wsmod_land_ground_update(ID3D11DeviceContext* context, const uint8_t* scene);

/// Call to learn whether the land can be drawn.
///
/// @return True if, as of the last update, the map has far land and all its ground within WSMOD_LAND_END_M is there.
[[nodiscard]] bool wsmod_land_ground_ready();

/// Call on the thread that renders to learn how low and how high a piece of the ground lies.
///
/// @param west   Its north-west corner, in the world, in metres.
/// @param north  The same.
/// @param side   Its side.
/// @param low    Receives the lowest, in the world.
/// @param high   Receives the highest.
/// @return False if not all of that ground is there.
[[nodiscard]] bool wsmod_land_ground_range(float west, float north, float side, float* low, float* high);

/// Call on the thread that renders to learn whether some of the land around, or of the trees on it, is still to come.
///
/// @return True if so; false too while it is not known where the player is, or if there is none to come.
[[nodiscard]] bool wsmod_land_ground_loading();

/// Call when the player is not in the world: nothing more is read, and it is not
/// ready, until the next update.
void wsmod_land_ground_pause();

#endif
