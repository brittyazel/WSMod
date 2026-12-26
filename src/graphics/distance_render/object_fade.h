// object_fade - how suddenly what stands on the ground comes up at the view distance
//
// The game (build 16042) draws an object the more solid the nearer it is: from nothing at the view distance to whole at
// 95% of it, by its nearest edge. That goes by the distance alone, so whoever stands still sees a tree that is half
// there for as long as they stand. In the game nobody did: the world was faded into the sky by then. With the far land
// behind it a tree is seen through, so here it is whole at 99%: few metres, crossed in a moment.
//
// It has a second fade, by how large an object is on the screen: whole at the least size it draws (its setting
// world.propScreenHeightPercentMin), gone at three quarters of that. A tree some 13 m tall is half there over the outer
// quarter of a view distance of 600 m that way. Here the two sizes are 1% apart, just above the smaller one, so that
// things are drawn as far away as in the game, but whole.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_OBJECT_FADE_H
#define WSMOD_DISTANCE_RENDER_OBJECT_FADE_H

/// Call from apply: checks the game's code.
///
/// @return False if it is not the build this knows (logged): the fade stays the game's.
bool wsmod_object_fade_install();

/// Call on the thread that renders, as often as you like.
///
/// @param short_fade  True for the short one, false for the game's.
void wsmod_object_fade_set(bool short_fade);

/// Call to learn of what size on the screen an object is gone.
///
/// @return That, for a least size of 1 (the setting's value).
[[nodiscard]] float wsmod_object_fade_gone();

#endif
