// sky_orbits - when the things in the game's skies are put on circles of their own (sky_places.h), and their light with
// them
//
// Each time the game has worked a sky out (platform/game/sky_set), its suns and moons are given other angles, with
// their glares and rings, and its light comes from the one that is up. It is worked out for the hour of its own day
// that the world's is stretched to (game/day_clock). A sky without a sun (a cave's, a ship's) is left as it is, and one
// that is the same at midnight as at noon (game/sky_day).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_ORBITS_H
#define WSMOD_SKY_ORBITS_H

#include <stdint.h>

/// Call from apply.
///
/// @return False if the game's code is not known (logged): there are no orbits.
[[nodiscard]] bool wsmod_sky_orbits_install();

/// Call at the end of each frame, on the thread that renders.
///
/// @param scene     The world's scene; nullptr for none.
/// @param hour      The world's hour, 0 to 24.
/// @param to_light  Where the light on things comes from in the next frame; nullptr for where the game has it.
/// @param seconds   The time since the last frame.
void wsmod_sky_orbits_set(const uint8_t* scene, float hour, const float* to_light, float seconds);

/// Call to leave the skies to the game again.
void wsmod_sky_orbits_stop();

/// Call to know whether the world's sky has a sun on its circle now.
///
/// @return True if one was put there within the last half second.
[[nodiscard]] bool wsmod_sky_orbits_shown();

#endif
