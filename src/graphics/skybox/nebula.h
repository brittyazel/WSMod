// nebula - the pictures of Algoroc's two nebulas, without the squares they were packed in
//
// They are 512 by 256 pixels over a good part of the sky, packed so that their colors are in squares of 16 pixels and
// their brightness in squares of 8, which showed. As the game is about to make the texture, the unpacked picture is
// smoothed: the colors over a wide area, among pixels about as bright, and the brightness only at the squares' edges
// and a little all over; and its smaller versions are made from it anew. With its textures on less than "Ultra" the
// game would pack the picture anew as it unpacks it: these two are left unpacked.
//
// The usual sun ("WhiteSun") is done here too. Its picture is a quarter of a disc, 256 pixels wide and packed into 3 KB,
// and its model shows that four times, mirrored about the middle. Where the four meet was a cross, and the disc had
// blotches: both past white, so they showed in HDR only. A disc is the same all around, so each pixel gets the mean of
// all as far from the middle as it is.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_NEBULA_H
#define WSMOD_NEBULA_H

#include <stddef.h>
#include <stdint.h>

/// Call from apply, before the game loads a sky.
///
/// @return False if the game's code is not known or the hook fails: the pictures stay as they are.
[[nodiscard]] bool wsmod_nebula_install();

/// Smooths a picture in its place.
///
/// @param pixels  Four bytes each: red, green, blue (or the other way around), and how solid.
/// @param width   In pixels, a multiple of 16.
/// @param height  The same.
/// @param pitch   How many bytes from one row to the next.
/// @return False if there is no memory: it is as it was.
[[nodiscard]] bool wsmod_nebula_smooth(uint8_t* pixels, size_t width, size_t height, size_t pitch);

/// Fades a picture out toward its sides, in its place: early where it is dim, late where it is bright. The colorful
/// one's haze filled it to the sides, and stood in the sky as a rectangle.
///
/// @param pixels  As above.
/// @param width   The same.
/// @param height  The same.
/// @param pitch   The same.
/// @return False if there is no memory: it is as it was.
[[nodiscard]] bool wsmod_nebula_fade(uint8_t* pixels, size_t width, size_t height, size_t pitch);

/// Makes the picture of a quarter of a disc, the middle in its last pixel, the same all around, in its place.
///
/// @param pixels  As above.
/// @param side    How many pixels it has each way.
/// @param pitch   As above.
/// @param off     Receives how far a pixel was from the mean around it, over all, of 255. May be nullptr.
/// @return False if there is no memory or it is no disc: it is as it was.
[[nodiscard]] bool wsmod_sun_round(uint8_t* pixels, size_t side, size_t pitch, float* off);

/// Makes a picture half as wide and high from another.
///
/// @param from        The larger.
/// @param from_pitch  How many bytes from one of its rows to the next.
/// @param to          Receives the smaller.
/// @param to_pitch    The same for it.
/// @param width       The larger's, 1 or more.
/// @param height      The same.
void wsmod_nebula_halve(const uint8_t* from, size_t from_pitch, uint8_t* to, size_t to_pitch, size_t width,
                        size_t height);

#endif
