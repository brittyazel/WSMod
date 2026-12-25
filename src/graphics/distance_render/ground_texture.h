// ground_texture - a small copy of one of the game's ground textures, read from its file
//
// All are kept alike: four planes (brightness, two of colour at half the size, and one that is not used here), packed
// as JPEG packs them, each size of the texture by itself, the smallest first. Only the size needed is unpacked: seen
// from half a kilometre away a pixel on the screen is about as large as one of a texture of 128 pixels over 32 m.
// Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_GROUND_TEXTURE_H
#define WSMOD_DISTANCE_RENDER_GROUND_TEXTURE_H

#include <stddef.h>
#include <stdint.h>

/// How many pixels the copy has in each direction.
#define WSMOD_GROUND_TEXTURE_SIDE 128

/// Call to read the copy from a texture's file. From one thread at a time.
///
/// @param file  The file.
/// @param size  Its size in bytes.
/// @param rgb   Receives the copy, three bytes a pixel.
/// @return False if it is not such a texture, or broken.
[[nodiscard]] bool wsmod_ground_texture_read(const void* file, size_t size,
                                             uint8_t rgb[WSMOD_GROUND_TEXTURE_SIDE][WSMOD_GROUND_TEXTURE_SIDE][3]);

#endif
