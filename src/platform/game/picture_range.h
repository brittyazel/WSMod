// picture_range - whether the picture of the world goes past white now
//
// `lighting` has it do so while frames are shown in HDR; `cmaa2`, which works on the same picture, goes by it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_PICTURE_RANGE_H
#define WSMOD_GAME_PICTURE_RANGE_H

/// Call before the last color pass of each frame, on the thread that renders.
///
/// @param past_white  Whether that frame's picture goes past white.
void wsmod_picture_range_set(bool past_white);

/// Call after that pass, on the same thread.
///
/// @return What was said for this frame; false if nothing ever was.
[[nodiscard]] bool wsmod_picture_range_past_white();

#endif
