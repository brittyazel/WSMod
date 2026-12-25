// sky_drawing - the things in the sky drawn in the order they lie behind each other (sky_order), at the game's own sort
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_DRAWING_H
#define WSMOD_SKY_DRAWING_H

/// Call from apply.
///
/// @return False if the game's sort cannot be hooked: the sky is drawn in the game's order.
[[nodiscard]] bool wsmod_sky_drawing_install();

#endif
