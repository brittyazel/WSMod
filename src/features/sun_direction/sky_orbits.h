// sky_orbits - the suns and moons of the game's skies put on circles of their own (orbit.h)
//
// Each time the game has worked a sky out (platform/game/sky_set), its suns and moons are given other angles, with
// their glares and rings, and its light comes from the one that is up; and it is worked out for the hour of its own day
// that orbit.h stretches the world's to. A sky without a sun (a cave's, a ship's) is left as it is.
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
/// @param scene       The world's scene; nullptr for none.
/// @param hour        The world's hour, 0 to 24.
/// @param to_light    Where the light on things comes from in the next frame.
/// @param ring_width   How much of its width Nexus's ring keeps, 1 for the game's.
/// @param inner_width  The same for its inner ring.
/// @param nebula_size  How large Algoroc's nebulas are, 1 for the game's.
void wsmod_sky_orbits_set(const uint8_t* scene, float hour, const float to_light[3], float ring_width,
                          float inner_width, float nebula_size);

/// Call to leave the skies to the game again.
void wsmod_sky_orbits_stop();

/// Call to know whether the world's sky has a sun on its circle now.
///
/// @return True if one was put there within the last 60 frames.
[[nodiscard]] bool wsmod_sky_orbits_shown();

#endif
