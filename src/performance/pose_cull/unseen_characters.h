// unseen_characters - leaves out characters that are out of view, and whose shadows cannot show
//
// The game works out the pose of every character within a distance, in view or not, and of every one the shadow map
// draws, which covers far more ground than the camera sees. The light has one direction for a map, so where a shadow
// can fall is known: a character whose box, and the space its shadow falls through, are out of the camera's view, or
// stay farther from it than shadows show, is taken off the shadow map's list and, from the next frame on, left out of
// the early queue by distance. (One in view but far off is among them: only its shadow is left out, for the reason
// below.)
//
// For the camera the game lists characters by a box with room for all their animations, 20 m across for a man. One
// whose own box (wsmod_character_box) is beside the camera's view is taken off that list too, and is then as one the
// game itself found out of view.
//
// Nothing is ever drawn with an old pose: the game queues every character it lists for a view again, after the camera
// is set, so one that comes into view (or whose shadow does) has its pose worked out in that frame whatever was left
// out before. A bone looked up on a character left out is worked out by the lookup, on the main thread; nearly all of
// those lookups only told how far away it is, and distance_poses spares them, which is why this goes with it.
//
// Hooks FUN_1402f64d0 (build 16042), a model's queueing for its pose; and through game/scene_view, the world's shadow
// map's render, for the camera it is drawn for, and the job that lists a view's characters. The file
// wsmod\skip_unseen_off turns it off while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_POSE_CULL_UNSEEN_CHARACTERS_H
#define WSMOD_POSE_CULL_UNSEEN_CHARACTERS_H

#include <stdint.h>

/// Call once, from pose_cull's apply after distance_poses is in, to check the game's code and hook it. Logs what
/// happened; if it cannot, the game (and the rest of pose_cull) runs as before.
///
/// @param counting  Whether to count for the log.
/// @return Whether it is in.
[[nodiscard]] bool wsmod_unseen_characters_install(bool counting);

/// Call on the main thread once a frame: looks at the switch.
///
/// @param now_ms  GetTickCount64 now.
void wsmod_unseen_characters_look_at_switch(uint64_t now_ms);

/// Call on the main thread to log what was left out since the last call, and start counting again.
///
/// @param frames  How many frames that was.
void wsmod_unseen_characters_log(uint64_t frames);

#endif
