// object_list - has what stands on the ground come and go by object_reach and object_arrival
//
// The game (build 16042) loads the squares of ground of 32 m within the view distance, lists those of them a view
// needs (FUN_140359e70), and from these the things in the view, with how solid each is (FUN_1403640d0). While this is
// on, for the camera's view of the world:
//   - squares are listed one further out, from those the game has loaded, and taken off the list again, so their
//     ground and plants are not drawn: only the things on them that are part of one within the view distance are added;
//   - how solid a thing is comes from here, in place of the game's two fades, by distance and by size.
// In the sun's shadow map what is listed is whole, however far away: the game's fade by distance took a shadow away at
// once, that of a rock high over the land from all around the player.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_OBJECT_LIST_H
#define WSMOD_DISTANCE_RENDER_OBJECT_LIST_H

#include <stdint.h>

/// Call once, when the feature starts: checks the game's code and hooks it. Nothing changes before
/// wsmod_object_list_frame.
///
/// @return False if it is not the build this knows or cannot be hooked (logged): things come and go as in the game.
[[nodiscard]] bool wsmod_object_list_install();

/// Call at the end of each frame, on the thread that renders.
///
/// @param scene  The world's scene; nullptr to have things come and go as the game has it.
void wsmod_object_list_frame(const uint8_t* scene);

#endif
