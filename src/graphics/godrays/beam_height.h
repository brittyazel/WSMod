// beam_height - how strong beams are by how high the sun or moon stands. Pure C (host-testable).
//
// From high up beams come down through trees and past buildings. From a low light, which only a sky that goes round has
// (platform/game/sky_light), they lay across the picture, and looked wrong.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_BEAM_HEIGHT_H
#define WSMOD_BEAM_HEIGHT_H

/// Call to learn it.
///
/// @param up  How far up the way to the light points: the y of a unit vector.
/// @return 0 up to 27 degrees, 1 from 38 (the game's own light is at 45), and between them in between.
[[nodiscard]] float wsmod_beam_height_share(float up);

#endif
