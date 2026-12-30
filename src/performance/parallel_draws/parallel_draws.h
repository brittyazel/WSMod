// parallel_draws - the draws of the terrain, of the scene's models and buildings, of what is see-through, and of the
// shadow map, recorded on several threads into D3D11 command lists and played back
//
// The game issues every draw on its main thread, through one renderer object, onto the immediate context, and that
// thread is what limits the frame rate. D3D11 lets draws be recorded on other threads into deferred contexts and
// played back on the immediate one. How it works, which draws are recorded, and what each file does:
// docs/performance/parallel-draws.md. On by default (experimental); the file wsmod\parallel_draws_off turns it off
// while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_H
#define WSMOD_PARALLEL_DRAWS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, or anything it needs
/// cannot be made, it logs that and the game draws as before.
extern const WSModFeature wsmod_parallel_draws_feature;

#endif
