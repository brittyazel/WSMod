// unseen_props - leaves out of the sun's shadow map the props whose shadows cannot show
//
// The shadow map covers far more ground than the camera sees, and the game draws every prop on it. The sunlight has one
// direction for a map, so where a prop's shadow can fall is known (utils/shadow_reach): while the world's shadow map
// renders (game/scene_view), a prop whose box and shadow are out of the camera's view, or stay farther from it than
// shadows show, is answered "not in view", as the game answers for one outside the map. The camera's view is not
// touched, so nothing that shows is ever left out of it. Ground tiles are left alone: leaving them out measured no
// gain. unseen_characters does the same for characters. The file wsmod\skip_unseen_shadows_off turns it off while the
// game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_POSE_CULL_UNSEEN_PROPS_H
#define WSMOD_POSE_CULL_UNSEEN_PROPS_H

#include <stdint.h>

/// Call once, from pose_cull's apply, to start leaving props out. Logs what happened; if it cannot, every prop is drawn
/// into the shadow map as before.
///
/// @param counting  Whether to count for the log.
/// @return Whether it is in.
[[nodiscard]] bool wsmod_unseen_props_install(bool counting);

/// Call on the main thread once a frame: looks at the switch.
///
/// @param now_ms  GetTickCount64 now.
void wsmod_unseen_props_look_at_switch(uint64_t now_ms);

/// Call on the main thread to log the counts since the last call, and start again.
///
/// @param frames  How many frames that was.
void wsmod_unseen_props_log(uint64_t frames);

#endif
