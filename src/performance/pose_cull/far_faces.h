// far_faces - works the faces of characters far from the camera out about twice a second, not every frame
//
// For each character drawn, every frame, the game (FUN_1401e3e40, build 16042, on the job system's threads) works out a
// second small model and carries its 83 values over to the character's own, one by one: mostly the shape of the face,
// which never changes, and the eyes' small turns and blinks. In a crowd that was 5.5 ms a frame over all threads and
// 0.6 on the main one, and four fifths of the characters were over 80 m away, their heads a few pixels high.
//
// Past 40 m from the camera a face is worked out when its turn comes (face_turns) and keeps its last values in between.
// Only the world's characters: those the game shows in its windows are always worked out.
// This is not work that cannot show, as the rest of pose_cull leaves out, but work nobody will notice: an eye may move
// up to half a second late there. The file wsmod\skip_far_faces_off turns it off while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_POSE_CULL_FAR_FACES_H
#define WSMOD_POSE_CULL_FAR_FACES_H

#include <stdint.h>

/// Call once, from pose_cull's apply, to check the game's code and hook it. Logs what happened; if it cannot, every
/// face is worked out every frame, as before.
///
/// @param counting  Whether to count for the log.
/// @return Whether it is in.
[[nodiscard]] bool wsmod_far_faces_install(bool counting);

/// Call on the main thread once a frame: looks at the switch.
///
/// @param now_ms  GetTickCount64 now.
void wsmod_far_faces_look_at_switch(uint64_t now_ms);

/// Call on the main thread to log the counts since the last call, and start again.
///
/// @param frames  How many frames that was.
void wsmod_far_faces_log(uint64_t frames);

#endif
