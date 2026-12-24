// orbit - where the sun and the moon stand at an hour, each on a circle round the world
//
// The game's own go up and come down again on one side, and share the sky for hours. Here the sun is up from 6 to 18,
// from the west to the east, and the moon from 18 to 6, from the south to the north; each goes on under the ground for
// the other half. A planet is up from 20 to 8, from the west over the south to the east. The game's skies are light for
// 19 hours of the 24, so their hours are stretched to fit. Directions are unit vectors in the world: x to the east, y
// up, z to the south. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ORBIT_H
#define WSMOD_ORBIT_H

/// Which circle.
typedef enum {
    WSMOD_ORBIT_SUN,
    WSMOD_ORBIT_MOON,
    WSMOD_ORBIT_PLANET,
    /// Where Nexus's outer ring lies: it meets the moon's circle in the south and the north alone, at the horizon, and
    /// leans as far to the east as that does to the west. The game had it across the moon's way, where it showed
    /// through the moon, which is painted half clear.
    WSMOD_ORBIT_OUTER_RING,
} WSModOrbit;

/// Call to lean the moon's circle, with the ring it is in, to the west, and the outer ring as far to the east.
///
/// @param degrees  How far from upright: 37 to begin with.
void wsmod_orbit_lean_rings(float degrees);

/// Call to know which of the two is up.
///
/// @param hour  0 to 24.
/// @return It.
[[nodiscard]] WSModOrbit wsmod_orbit_up(float hour);

/// Call to learn where one stands.
///
/// @param orbit   Which circle.
/// @param hour    0 to 24.
/// @param behind  How far behind the first on it, in hours: for a second sun or moon, on a circle a little lower.
/// @param to      Receives the direction to it.
void wsmod_orbit_stand(WSModOrbit orbit, float hour, float behind, float to[3]);

/// Call to place a band that lies all round the viewer (Nexus's ring) along a circle and turn it with what is on that.
///
/// @param orbit   The circle.
/// @param hour    0 to 24.
/// @param own     What the band stands at right angles to in its model's own axes, a unit vector.
/// @param width   How much of its width it keeps, 0 to 1: a narrower one looks further away.
/// @param matrix  Receives the model's matrix, a row for each of its axes and one for its place.
void wsmod_orbit_band(WSModOrbit orbit, float hour, const float own[3], float width, float matrix[16]);

/// Call to learn which of the game's hours a sky is to look like.
///
/// @param hour  0 to 24.
/// @return The game's, 0 to 24.
[[nodiscard]] float wsmod_orbit_sky_hour(float hour);

/// Call to turn a direction into the game's two angles.
///
/// @param to      The direction.
/// @param angles  Receives the height and the way round, in degrees: 0 the north, 90 the west.
void wsmod_orbit_angles(const float to[3], float angles[2]);

/// Call to turn the two angles into a direction.
///
/// @param angles  The height and the way round, in degrees.
/// @param to      Receives the direction.
void wsmod_orbit_direction(const float angles[2], float to[3]);

/// Call to learn what angles a model must have for something on it to stand in a direction: the usual sun's disc moves
/// about on its model.
///
/// @param own     The disc's direction in the model's own axes: { 0, 0, -1 } is straight ahead, where the angles point.
/// @param to      The direction wanted.
/// @param angles  Receives the angles.
void wsmod_orbit_model_angles(const float own[3], const float to[3], float angles[2]);

#endif
