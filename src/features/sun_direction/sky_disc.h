// sky_disc - where the sun or the moon stands in the sky the world shows
//
// A sky (build 16042) lists its models and says which of them is its sun. The usual sun crosses the sky by an animation
// of its own, in the file's words "StandardSun": the game asks it for its bone 9, where the disc is, to put the glare
// there, and this does the same. Any other model stands where its height and way round say. At night the sun
// is painted black. Many a moon is up by day and sinks as the sun does. Every step is read through wsmod_memory_read: a
// sky may be half loaded.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_DISC_H
#define WSMOD_SKY_DISC_H

#include <stdint.h>

/// What gives the world its light.
typedef enum {
    WSMOD_SKY_UNKNOWN, ///< The sky cannot be read now.
    WSMOD_SKY_NEITHER, ///< Neither shows.
    WSMOD_SKY_SUN,
    WSMOD_SKY_MOON,
} WSModSkyLight;

/// Call at the end of a frame, on the thread that renders. The sun, while it is well up or alone; a moon that shows,
/// once the sun is low; and neither when what shines stands too low to be seen over the hills.
///
/// @param scene     The world's scene.
/// @param low_sun   A sun lower than this gives way to a moon that stands higher than it, in degrees.
/// @param low_moon  A moon lower than this is behind the hills.
/// @param to_disc   Receives the direction to the sun or moon, a unit vector in the world.
/// @return Which it is.
[[nodiscard]] WSModSkyLight wsmod_sky_disc(const uint8_t* scene, float low_sun, float low_moon, float to_disc[3]);

/// Call at the end of a frame to learn where a sun's disc was drawn, by its bone 9.
///
/// @param scene    The world's scene.
/// @param model    The sun's model.
/// @param to_disc  Receives the direction to it, a unit vector in the world.
/// @return False if it has no such bone, or cannot be read.
[[nodiscard]] bool wsmod_sky_disc_on_model(const uint8_t* scene, uint64_t model, float to_disc[3]);

#endif
