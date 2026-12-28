// hidden_rooms - leaves out of the camera's view the rooms of buildings hidden behind nearer things
//
// The game lists its buildings as rooms, their outsides among them (FUN_14035ac20, build 16042). Its list of scenery
// (FUN_1403640d0) then has each listed room's part of the building drawn, and puts the building's own prop back on the
// list if a box test took it off, without another test: so a building hidden behind another was drawn all the same,
// though its prop had been left out. A room left out as it is tested is as one outside the view, for its part of the
// building, its prop and what stands in it. The rooms seen through its doorways go with it, unless another room in view
// has a doorway to them. Indoors nothing goes through this: there the game lists only what it sees through doorways.
//
// Both the room's box and its building's have to be hidden: a room's may be the smaller one. The shadow map lists its
// rooms itself, so the shadows stay. The file wsmod\hide_rooms_off turns it off while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_CULL_HIDDEN_ROOMS_H
#define WSMOD_OCCLUSION_CULL_HIDDEN_ROOMS_H

#include "occlusion_map.h"

/// Call once, from the feature's apply, to set up its off switch.
void wsmod_hidden_rooms_init();

/// Call on the main thread before each render of the world for the camera: looks at the switch.
///
/// @param culling  Whether what is hidden is left out this frame.
void wsmod_hidden_rooms_frame(bool culling);

/// Call for a room's box that the game finds in the camera's view, on any thread.
///
/// @param map     The depth map for this frame's camera.
/// @param bounds  The room's box, where the room has it: smallest corner (three floats at 0), largest (at 4).
/// @return True to leave the room out.
[[nodiscard]] bool wsmod_hidden_rooms_leave_out(const WSModOcclusionMap* map, const float* bounds);

#endif
