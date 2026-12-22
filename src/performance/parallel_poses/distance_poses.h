// distance_poses - keeps the game from working out a character's pose only to tell how far away it is
//
// In its update of each character (FUN_140467990, build 16042) the game picks how detailed the character's textures
// should be by its distance from the camera, rounded coarsely. For some kinds of character it measures it to a bone,
// first asking the model whether it has that bone (FUN_1402fb070, twice: for two bones); when it has neither, and for
// every other kind of character, it measures it to a point the character keeps instead. Finding a bone works out the
// model's whole pose when it is not up to date, which is when nothing drew the character since: it is out of view.
//
// So for such a model those two questions are answered "no", and the game measures to the character's own point. A
// model whose pose is up to date is answered by the game. The file wsmod\skip_distance_poses_off turns it off while
// the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_DISTANCE_POSES_H
#define WSMOD_PARALLEL_POSES_DISTANCE_POSES_H

/// Call once, from parallel_poses' apply, to check the game's code and hook it. Logs what happened.
///
/// @return False if it cannot: the game works those poses out as before.
[[nodiscard]] bool wsmod_distance_poses_install();

/// Call on the main thread once a frame, to count it for the log.
void wsmod_distance_poses_frame();

/// Call on the main thread to log the counts since the last call, and start again.
void wsmod_distance_poses_log();

#endif
