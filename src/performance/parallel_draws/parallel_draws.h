// parallel_draws - the game's draws recorded into D3D11 command lists, the step towards recording them on several
// threads
//
// The game issues every draw on its main thread, through one renderer object, onto the immediate context, and that
// thread is what limits the frame rate. D3D11 lets draws be recorded on other threads into deferred contexts and
// played back on the immediate one. This does that for the terrain, one tile at a time (FUN_140383920, called from
// the terrain loop FUN_1403613f0, build 16042): while the loop runs, each tile's draw is only noted; after it, the
// tiles are drawn through a copy of the renderer (renderer_copy) that records onto a deferred context given the
// immediate context's state (context_state), with every call the game makes on its renderer sent to the copy
// (router); then the command list is played back with the immediate context's state kept. For now it records on
// the main thread only, which checks that the copy draws what the game would have and measures what recording
// costs. Off by default.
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
