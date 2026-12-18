// parallel_draws - the game's draws of the terrain and of the main scene's models, recorded on several threads into
// D3D11 command lists and played back
//
// The game issues every draw on its main thread, through one renderer object, onto the immediate context, and that
// thread is what limits the frame rate. D3D11 lets draws be recorded on other threads into deferred contexts and
// played back on the immediate one. This does that for two parts of the frame (build 16042):
//   - the terrain: while the terrain loop (FUN_1403613f0) runs, each tile's draw (FUN_140383920) is only noted;
//   - the main scene's models: while the render queue's runner (FUN_1407c2170) runs pass 0 of the main scene, each
//     batch a handler would draw is only noted, and the models' batches are recorded when they come in one run.
// The noted calls are then shared out among the main thread and the recording threads (`threads`, auto by default:
// as many as job_workers gives the game's job system). Each draws its share through its own copy of the renderer
// (renderer_copy), which records onto its own deferred context given the immediate context's state (platform's d3d11_state),
// with every call the game makes on its renderer sent to the calling thread's copy (router). The game's code that
// makes or loads things on first use runs under a lock while threads record (game_locks). The main thread then plays
// the command lists back in order, keeping the immediate context's state, and adds what the copies drew to the
// renderer's running counts, which later passes read. The shadow map's pass stays on the main thread. Off by
// default; the file wsmod\parallel_draws_off turns it off while the game runs.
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
