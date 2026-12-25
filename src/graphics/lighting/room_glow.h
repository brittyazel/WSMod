// room_glow - no more glows in rooms than outdoors
//
// A room (a cave, a house) can have a small sky of its own. Once the camera is in the room the game takes the look of
// the whole picture from that sky, over about a second and a half: its colours, contrast and brightness, and from what
// light on things glow. Many interiors have nearly all light glow (a mine from 5% of white on, where the outdoors
// around it has 50%), and the glow is added to the picture: a cave that was dim from outside became bright around the
// player. The room keeps its look here, but light glows in it only from where it does outdoors at that hour (at midnight
// that is 12% there, and with the day's 50% the cave became darker as one walked in). It is raised in the room's sky, so
// the game's own fade between the skies has it come and go.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_ROOM_GLOW_H
#define WSMOD_LIGHTING_ROOM_GLOW_H

/// Call from the feature's apply: watches the game work out its skies (game/sky_set). The glow stays the game's until
/// wsmod_room_glow_set.
///
/// @return False if they cannot be watched (logged).
[[nodiscard]] bool wsmod_room_glow_install();

/// Call once a frame on the thread that renders, after the skies were worked out: the next frame's rooms go by what was
/// seen of the outdoors in this one.
void wsmod_room_glow_frame_end();

/// Call on the thread that renders to set it, from the next frame on.
///
/// @param share  The least light that glows in rooms, as a share of that outdoors: 1 for the same. A room that has more
///               keeps it; 0: all as in the game.
void wsmod_room_glow_set(float share);

#endif
