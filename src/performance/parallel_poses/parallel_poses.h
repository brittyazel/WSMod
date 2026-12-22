// parallel_poses - works out no pose of a character that nothing will show
//
// The game works out the skeletal poses of far more characters than it draws. This leaves two kinds out:
//   - a pose worked out only to tell how far away a character is, for the detail of its textures (distance_poses);
//   - with skip_unseen (on by default), those of characters out of view whose shadows cannot show, which are left out of
//     the shadow map too (unseen_characters).
// No pose is ever shown out of date: the game works out that of everything it lists for a view.
//
// (The name is from what it did up to 0.2.0: it worked those first poses out ahead, on other threads, before they
// turned out not to be needed. The settings file's section keeps it.)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_H
#define WSMOD_PARALLEL_POSES_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_parallel_poses_feature;

#endif
