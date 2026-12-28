// sky_light - where the light of the sun or moon comes from, said by the feature that moves the sky and followed by
// those that draw that light
//
// The game casts the world's shadows from one direction, 45 degrees up, whatever its sky shows. A feature that puts the
// sun and moon where it wants (skybox) says here each frame which way to the one that is up. The features that
// draw its light (shadows, godrays) say whether they follow it. While one does, the shadow map, which both are drawn
// from, is turned to it; with none, or nothing said, it stays the game's. At a leap, from the sun to the moon, the
// light goes out, the map is turned, and it comes up again (utils/handover).
//
// The sky's own light stays brightest from where the game has the sun: it is not turned. So the feature that moves the
// sun also says where that is, for `lighting`, which goes by it.
//
// Every call is on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_SKY_LIGHT_H
#define WSMOD_GAME_SKY_LIGHT_H

/// Who draws the light.
typedef enum { WSMOD_SKY_LIGHT_SHADOWS, WSMOD_SKY_LIGHT_BEAMS, WSMOD_SKY_LIGHT_FOLLOWERS } WSModSkyLightFollower;

/// Call from the apply of the feature that says it.
///
/// @return False if the game's shadow map cannot be turned (logged): nothing follows what is said.
[[nodiscard]] bool wsmod_sky_light_start();

/// Call at the end of each frame, from that feature.
///
/// @param to_light  The way to the sun or moon, a unit vector in the world; nullptr for none, as in a cave.
/// @param seconds   The time since the last call.
void wsmod_sky_light_say(const float* to_light, float seconds);

/// Call before wsmod_sky_light_say when the whole sky has leapt, as when the clock is set: what is said next is taken
/// at once. (Handed over to, the light went out and came up again under a sky that was there already.)
void wsmod_sky_light_leap();

/// Call whenever it changes, from a feature that draws the light. None does at the start. Only while the game draws
/// shadows: without them nothing hides the leap from the sun to the moon.
///
/// @param follower  Which it is.
/// @param follows   Whether it follows what is said.
void wsmod_sky_light_follow(WSModSkyLightFollower follower, bool follows);

/// Call to learn where shadows are cast from.
///
/// @param to_light  Receives the direction, never lower than the map can take.
/// @return False if it is the game's own.
[[nodiscard]] bool wsmod_sky_light_cast_from(float to_light[3]);

/// Call to learn how much of its light the sun or moon gives: less while one hands over to the other.
///
/// @return 0 to 1.
[[nodiscard]] float wsmod_sky_light_share();

/// Call to learn how much of it the ground near the player shows: `shadows` draws that, so without it the ground is as
/// light as ever while the light changes.
///
/// @return 0 to 1.
[[nodiscard]] float wsmod_sky_light_ground_share();

/// Call each frame for each of the outdoors' skies, from the feature that says the light, when it has given the sky's
/// light another way: from where the game had it. For one it left alone while it moves others, say that with a strength
/// of 1.
///
/// @param to_light  The game's way to the sun or moon, a unit vector in the world.
/// @param strength  How much of the game's light was kept, 0 to 1.
/// @param share     How much of the outdoors' sky is that one.
void wsmod_sky_light_moved(const float to_light[3], float strength, float share);

/// Call to learn where the game had it: of two skies, while one turns into the other, the mean.
///
/// @param to_light  Receives the way there, a unit vector in the world.
/// @param strength  Receives how much of the game's light was kept.
/// @return False if the light comes from where the game has it.
[[nodiscard]] bool wsmod_sky_light_games(float to_light[3], float* strength);

#endif
