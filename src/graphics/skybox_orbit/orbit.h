// orbit - where the sun and the moon stand at an hour, each on a circle round the world
//
// The game's own go up and come down again on one side, and share the sky for hours. Here the sun is up from 6 to 18,
// from the west to the east, and the moon from 18 to 6, from the south to the north; each goes on under the ground for
// the other half. As it is Nexus that turns, all that is far off goes round as the sun does, on its circle, but the
// farther the slower, for depth; the moon and the rings go round Nexus, on circles of their own. The game's skies are
// light for 20 hours of the 24, so their hours are stretched to fit. Directions are unit vectors in the world: x to the
// east, y up, z to the south. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ORBIT_H
#define WSMOD_ORBIT_H

/// Which circle.
typedef enum {
    WSMOD_ORBIT_SUN,
    WSMOD_ORBIT_MOON,
    /// Where Nexus's inner ring lies: as the game has it by day, from the south-east high over the south-west to the
    /// north-west. It is nearer than the moon and its ring, and passes in front of them.
    WSMOD_ORBIT_INNER_RING,
} WSModOrbit;

/// Call to know which of the two is up.
///
/// @param hour  0 to 24.
/// @return It.
[[nodiscard]] WSModOrbit wsmod_orbit_up(float hour);

/// Call to know which of the two a light comes from: while one hands over to the other it is still the last one's for a
/// while.
///
/// @param to_light  The way to it. It may stand higher than the sun or moon does.
/// @param hour      0 to 24.
/// @return The nearer one.
[[nodiscard]] WSModOrbit wsmod_orbit_of_light(const float to_light[3], float hour);

/// Call to know whether the clock was set, not only running, from one frame to the next.
///
/// @param last  The hour of the last frame, 0 to 24.
/// @param now   This one's.
/// @return True if it is more than a quarter of an hour on, or back.
[[nodiscard]] bool wsmod_orbit_leapt(float last, float now);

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

/// Call to know how far the night has come, for what goes round more slowly than once a day: it is at the same place
/// each midnight, and starts anew at noon, when it does not show.
///
/// @param hour  0 to 24.
/// @return Hours from midnight, -12 to 12.
[[nodiscard]] float wsmod_orbit_from_midnight(float hour);

/// Call to place a model whose middle is over its head (the nebulas' are) on the sun's circle.
///
/// @param past_top  How far it is past its highest, in degrees: below 0 it is still to come there.
/// @param size      How large: 1 for as it is.
/// @param matrix    Receives its matrix.
void wsmod_orbit_far(float past_top, float size, float matrix[16]);

/// Call to learn the way to a place on the sun's circle.
///
/// @param past_top  As above.
/// @param to        Receives the direction.
void wsmod_orbit_on_suns_circle(float past_top, float to[3]);

/// Call to turn a dome of stars as the sun goes round.
///
/// @param angles   The game's two for it.
/// @param degrees  How far, from the west to the east.
/// @param matrix   Receives its matrix.
void wsmod_orbit_dome(const float angles[2], float degrees, float matrix[16]);

/// Call to learn how much of the sun's light to keep when it stands higher than the game had it. A morning's is half as
/// strong again as noon's, made for a sun 10 degrees up that hardly touches the ground: from 40 it washed all out.
///
/// @param games_up  The sine of the height the game had it at.
/// @param up        That of the height it shines from.
/// @return The share, 1 if it does not stand higher.
[[nodiscard]] float wsmod_orbit_sun_strength(float games_up, float up);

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
