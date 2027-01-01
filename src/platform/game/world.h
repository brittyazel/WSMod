// world - the game's world object, its scene, and the player in it
//
// The game has one world object while the player is in the world (build 16042), and none on the character screen. It
// holds the scene that is drawn, the clock, and the player's unit. Where these are, and the places in a scene that more
// than one feature reads, are written down here alone. Only on the thread that renders, or in a job of its.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_WORLD_H
#define WSMOD_GAME_WORLD_H

#include <stddef.h>
#include <stdint.h>

/// Where the world has its time of day, in seconds since midnight (a float; it may go on past a day).
constexpr size_t WSMOD_WORLD_CLOCK = 0x72c0;

/// The scene's six frustum planes (normals outward, distance), for the view it is set to. As the view is set they are
/// the whole view's; while its lists are built from inside a room they are narrowed to the doorway or window that the
/// outdoors is seen through, and stay so until the next view is set: what stands in the room is outside them. (The
/// scene keeps the whole view's at +0x6f0 then; WSMOD_SCENE_TO_CLIP is the whole view's always.)
constexpr size_t WSMOD_SCENE_PLANES = 0x690;
/// Where the scene's camera is (three floats): the last frame's until the next frame is rendered.
constexpr size_t WSMOD_SCENE_EYE = 0x390;
/// Where the scene measures distances from (three floats): the player. The middle of the world until that is known.
constexpr size_t WSMOD_SCENE_MIDDLE = 0x360;
/// How far from there things are drawn (a float, in meters): the view distance of the game's options.
constexpr size_t WSMOD_SCENE_VIEW_DISTANCE = 0x88;
/// For the view the scene is set to: its axes in the world (to the right, up, and back) and where it is, a row of four
/// floats each; and the matrix from the world to clip space, whose numbers for a place come one after the other. While
/// the shadow map is drawn both are the light's.
constexpr size_t WSMOD_SCENE_VIEW_AXES = 0x4c0;
constexpr size_t WSMOD_SCENE_TO_CLIP = 0x5c0;
/// And its projection, from what the camera sees to clip space, laid out the same way.
constexpr size_t WSMOD_SCENE_PROJECTION = 0x500;

/// Call to get at the world object.
///
/// @return It, or nullptr while there is none.
[[nodiscard]] uint8_t* wsmod_world();

/// Call to get the world's scene.
///
/// @return The scene, or nullptr before there is a world.
[[nodiscard]] const uint8_t* wsmod_world_scene();

/// Call to get the player's character: what draws its unit in the world (game/character_list has its layout).
///
/// @return It, or nullptr before there is one.
[[nodiscard]] const uint8_t* wsmod_world_player();

/// Call to learn where the player stands, or the mount under them.
///
/// @param at  Receives it, in the world.
/// @return False if there is no player, or it has no model yet.
[[nodiscard]] bool wsmod_world_player_place(float at[3]);

#endif
