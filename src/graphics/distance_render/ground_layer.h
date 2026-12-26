// ground_layer - a small copy of one of the textures the game mixes the ground of
//
// The map files give them by a number of the game's table WorldLayer. The row is looked up, the file read and its
// picture unpacked by the game's own functions (build 16042); of the picture only the size needed: seen from half a
// kilometre away a pixel on the screen is about as large as one of a texture of 128 pixels over 32 m.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_GROUND_LAYER_H
#define WSMOD_DISTANCE_RENDER_GROUND_LAYER_H

#include <stdint.h>

/// How many pixels the copy has in each direction.
#define WSMOD_GROUND_LAYER_SIDE 128

/// Call once, when the feature starts: checks the game's code.
///
/// @return False if it is not the build this knows.
[[nodiscard]] bool wsmod_ground_layer_known();

/// Call to read a texture, on any thread, once the game has shown a world: it has the table by then.
///
/// @param number  Its number.
/// @param pixels  Receives the copy: red, green, blue, and how many metres of ground the texture covers. One without a
///                file, or with one that is not known, is all its average colour.
/// @return False if there is none of that number.
[[nodiscard]] bool wsmod_ground_layer_read(uint32_t number,
                                           uint8_t pixels[WSMOD_GROUND_LAYER_SIDE][WSMOD_GROUND_LAYER_SIDE][4]);

#endif
