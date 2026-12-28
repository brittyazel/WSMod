// picture_size - whether a picture is the screen's, by its size. Pure C (host-testable).
//
// The game can draw the world in fewer pixels than the screen has and enlarge it at the end: at 75% with its setting
// "Low". FXAA, and CMAA2 in its place, come before that. The pictures of characters in windows are smoothed too, by the
// same draw, and are to be left alone.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMAA2_PICTURE_SIZE_H
#define WSMOD_CMAA2_PICTURE_SIZE_H

#include <stdint.h>

/// Call to learn it.
///
/// @param width          The picture's, in pixels.
/// @param height         The same.
/// @param screen_width   The screen's; 0 while it is not known.
/// @param screen_height  The same.
/// @return True if it is as large as the screen, or as much smaller or larger both ways as the game can make it.
[[nodiscard]] bool wsmod_cmaa2_is_screens(uint32_t width, uint32_t height, uint32_t screen_width,
                                          uint32_t screen_height);

#endif
