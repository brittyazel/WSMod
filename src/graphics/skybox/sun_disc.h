// sun_disc - where a sun's disc was drawn
//
// The usual sun of the game's skies (build 16042) crosses the sky by an animation inside its model, in the file's words
// "StandardSun": the game asks it for its bone 9, where the disc is, to put the glare there, and this does the same.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SUN_DISC_H
#define WSMOD_SUN_DISC_H

#include <stdint.h>

/// Call at the end of a frame, on the thread that renders.
///
/// @param scene    The world's scene.
/// @param model    The sun's model.
/// @param to_disc  Receives the direction to its disc, a unit vector in the world.
/// @return False if it has no such bone, or cannot be read.
[[nodiscard]] bool wsmod_sun_disc(const uint8_t* scene, uint64_t model, float to_disc[3]);

/// Call once a frame: measures where the discs of the suns known are on their models, as the frame drew them, and notes
/// it with them (game/sky_things).
///
/// @param scene  The world's scene.
void wsmod_sun_discs_measure(const uint8_t* scene);

#endif
