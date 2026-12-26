// picture_file - a small copy of a picture from one of the game's .tex files
//
// A file has the picture in several sizes, as BC1 or BC3 blocks or packed much as JPEG packs them; the last are
// unpacked by the game's own function (build 16042).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_PICTURE_FILE_H
#define WSMOD_DISTANCE_RENDER_PICTURE_FILE_H

#include "../../platform/game/game_file.h"

#include <stdint.h>

/// Call once, when the feature starts: checks the game's code.
///
/// @return False if it is not the build this knows.
[[nodiscard]] bool wsmod_picture_file_known();

/// Call to read a picture, on any thread: the largest size that fits the copy, spread over it if it is smaller.
///
/// @param file    The file.
/// @param side    How many pixels the copy has in each direction.
/// @param pixels  Receives it: red, green, blue and the last channel, side * side * 4 bytes. Not changed otherwise.
/// @return False if there is no file, or it is no such picture, or broken.
[[nodiscard]] bool wsmod_picture_file_read(const WSModGameFile* file, uint32_t side, uint8_t* pixels);

#endif
