// picture_range - how far past white the picture of the world goes now
//
// `lighting` has it do so while frames are shown in HDR; `cmaa2`, which works on the same picture, goes by it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_PICTURE_RANGE_H
#define WSMOD_GAME_PICTURE_RANGE_H

/// What the picture's steps to this power are its light.
constexpr float WSMOD_PICTURE_POWER = 2.2f;
/// How much of the way from white to the brightest shown light goes as it is; the rest comes ever nearer to that.
/// (lighting's hdr_sizes.h has it for the shader that does this.)
constexpr float WSMOD_PICTURE_LEFT_ALONE = 0.45f;

/// Call before the last color pass of each frame, on the thread that renders.
///
/// @param brightest  The brightest light the monitor is given of that frame's picture, white being 1; 1: the picture
///                   ends at white.
void wsmod_picture_range_set(float brightest);

/// Call after that pass, on the same thread.
///
/// @return What was said for this frame, at least 1; 1 if nothing ever was.
[[nodiscard]] float wsmod_picture_range();

#endif
