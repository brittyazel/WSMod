// ground_heights - the ground under a character that hardly moves is not looked for again in every frame
//
// Most characters' skeletons have a bone that follows the ground. For each, every time a pose is worked out, the game
// asks its scene how high the ground is there (FUN_14036d040, build 16042, on the job system's threads and the main
// one). It keeps answers, but by the exact place, and a bone never comes back to the same one to the last bit, not even
// while its character stands: in a city crowd (2026-12-25) not one of 265 questions a frame was answered from there.
// Each looked through the land and tested the props around with lines, 2.7 ms a frame over all threads and 0.3 on the
// main one.
//
// Here the answers to the poses' questions are kept by the place to 2 cm, for a second or so (ground_memory). Tried in
// that crowd by the bone, within 1 cm: 71.5 against 69.5 FPS, and no answer used was off by 1 cm.
// Only for the poses: where a unit stands is asked for as before. The file wsmod\reuse_ground_off turns it off while
// the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_POSE_CULL_GROUND_HEIGHTS_H
#define WSMOD_POSE_CULL_GROUND_HEIGHTS_H

#include <stdint.h>

/// Call once, from pose_cull's apply, to check the game's code and hook it. Logs what happened; if it cannot, the
/// ground is looked for every time, as before.
///
/// @param counting  Whether to count for the log.
/// @return Whether it is in.
[[nodiscard]] bool wsmod_ground_heights_install(bool counting);

/// Call on the main thread once a frame: looks at the switch.
///
/// @param now_ms  GetTickCount64 now.
void wsmod_ground_heights_look_at_switch(uint64_t now_ms);

/// Call on the main thread to log the counts since the last call, and start again.
///
/// @param frames  How many frames that was.
void wsmod_ground_heights_log(uint64_t frames);

#endif
