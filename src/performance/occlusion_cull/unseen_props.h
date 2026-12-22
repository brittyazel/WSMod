// unseen_props - leaves out of the sun's shadow map the props whose shadows cannot show (skip_unseen_shadows)
//
// The shadow map covers far more ground than the camera sees, and the game draws every prop on it. The sunlight has
// one direction, so where a prop's shadow can fall is known (utils/shadow_reach): while the world's shadow map renders
// (game/scene_view), a prop whose box and shadow are out of the camera's view, or stay farther from it than shadows
// show, is answered "not in view", as the game answers for one outside the map. The camera's view is not touched, so
// nothing that shows is ever left out of it; the depth map is not used either, since a prop hidden behind a wall can
// cast a shadow in front of it. Ground tiles are left alone: leaving them out measured no gain. The file
// wsmod\skip_unseen_shadows_off turns it off while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_CULL_UNSEEN_PROPS_H
#define WSMOD_OCCLUSION_CULL_UNSEEN_PROPS_H

#include "../../platform/game/scene_view.h"

#include <stdint.h>

/// Call once, from the feature's apply, to start leaving props out.
///
/// @param count_only  True to only count them.
/// @return False if the shadow map's render cannot be watched (logged): nothing is left out.
[[nodiscard]] bool wsmod_unseen_props_start(bool count_only);

/// Call on the main thread to pause it while the whole feature is off, and to go on after.
///
/// @param paused  True to leave nothing out.
void wsmod_unseen_props_pause(bool paused);

/// Call for a prop's box the game keeps while the world's shadow map is drawn, on any thread. Counts it.
///
/// @param camera  What the map is drawn for.
/// @param bounds  The box: smallest corner (three floats at 0), largest (at 4).
/// @return True to leave the prop out.
[[nodiscard]] bool wsmod_unseen_props_leave_out(const WSModShadowCamera* camera, const float* bounds);

/// Call on the main thread to log the counts since the last call, and start again.
void wsmod_unseen_props_log();

#endif
