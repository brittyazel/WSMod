// unseen_characters - leaves out the poses of characters when neither they nor their shadows can be in view
// (skip_unseen)
//
// The game works out the pose of every character within a distance, in view or not, and of every one the shadow map
// draws, which covers far more ground than the camera sees. The sun never moves, so where a shadow can fall is known:
// a character whose box, and the space its shadow falls through, are out of the camera's view is taken off the shadow
// map's list and, from the next frame on, left out of the early queue by distance.
//
// Nothing is ever drawn with an old pose: the game queues every character it lists for a view again, after the camera
// is set, so one that comes into view (or whose shadow does) has its pose worked out in that frame whatever was left
// out before. A bone looked up on a character left out is worked out by the lookup, as the game does for characters
// too far to be queued; parallel_poses does those ahead on its threads, which is why this is part of it.
//
// Hooks (build 16042): FUN_14036f190, the shadow map's render (notes the camera's planes); FUN_14035b0e0, the job
// that lists a view's characters; FUN_1402f64d0, a model's queueing for its pose. The file wsmod\skip_unseen_off turns
// it off while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_UNSEEN_CHARACTERS_H
#define WSMOD_PARALLEL_POSES_UNSEEN_CHARACTERS_H

#include <stdint.h>

/// Call once, from parallel_poses' apply after its own hooks are in, to check the game's code and hook it. Logs what
/// happened; if it cannot, the game (and the rest of parallel_poses) runs as before.
void wsmod_unseen_characters_install();

/// Call on the main thread as a frame starts to say which model scene (class C_140b64180) is the world's: only
/// characters in it are left out.
///
/// @param scene  The scene, or nullptr to leave nothing out.
void wsmod_unseen_characters_set_world(const uint8_t* scene);

/// Call on the main thread to log what was left out since the last call, and start counting again.
void wsmod_unseen_characters_log();

#endif
