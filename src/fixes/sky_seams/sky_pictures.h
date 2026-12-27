// sky_pictures - which file is one of the nine pictures on Everstar Grove's two skies. Pure C.
//
// As the game makes a texture the file's name is no longer there, only what is in it: a picture is told by its smaller
// sizes.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_SEAMS_SKY_PICTURES_H
#define WSMOD_SKY_SEAMS_SKY_PICTURES_H

#include <stdint.h>

/// Call to find the picture in a .tex file, if it is one of them.
///
/// @param file  The file's bytes; may be nullptr.
/// @param size  How many.
/// @return The pixels of its largest size, WSMOD_BOX_SIDE in each direction; nullptr if it is another file.
[[nodiscard]] uint8_t* wsmod_sky_picture(uint8_t* file, uint64_t size);

#endif
