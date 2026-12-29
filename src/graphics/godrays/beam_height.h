// beam_height - what beams make of heights: how strong they are by how high the sun or moon stands, and from what
// height on they are there. Pure C (host-testable).
//
// From high up beams come down through trees and past buildings. From a low light, which only a sky that goes around
// has (platform/game/sky_light), they lay across the picture, and looked wrong.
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

/// Call once a frame to follow the height the player stands at slowly, so that the beams do not bob as they jump. It is
/// never more than 20 m off: in a long fall, or in another place.
///
/// @param followed  What it was; not a finite number at the start.
/// @param feet      The height they stand at now.
/// @param seconds   The time since the last call.
/// @return What it is now.
[[nodiscard]] float wsmod_beam_height_follow(float followed, float feet, float seconds);

#endif
