// pose_cull - leaves out the work on characters and props that nothing will show
//
// The game works out the skeletal poses of far more characters than it draws. This leaves out:
//   - a pose worked out only to tell how far away a character is, for the detail of its textures (distance_poses);
//   - those of characters out of view whose shadows cannot show, which are left out of the shadow map too, and of
//     characters the game lists for the camera though they are beside its view (unseen_characters).
// Props whose shadows cannot show are left out of the shadow map as well (unseen_props).
// And the faces of characters far off, which nobody can make out, are worked out about twice a second (far_faces).
// And the ground under a character that hardly moves is not looked for again in every frame (ground_heights).
// No pose is ever shown out of date: the game works out that of everything it lists for a view.
//
// (Up to 0.2.0 this was parallel_poses, which worked those first poses out ahead on other threads, before they turned
// out not to be needed.)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_POSE_CULL_H
#define WSMOD_POSE_CULL_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_pose_cull_feature;

#endif
