// fork - whether noted draws are worth sharing out, and one fork of them: recorded, played back, added to the cost log
//
// What the terrain and the render queue's passes have in common, over recorders. If a command list cannot be finished
// the feature gives up (the router is gone then: another fork's threads would all draw through the game's renderer at
// once).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_FORK_H
#define WSMOD_PARALLEL_DRAWS_FORK_H

#include "record_cost.h"
#include "recorders.h"
#include "work_plan.h"

#include <stddef.h>

/// What is recorded: the terrain, or one of the render queue's passes.
typedef struct {
    WSModForkWay way; ///< Whether the order of its draws counts.
    const char* lost; ///< For the log when the feature gives up: "a command list of the terrain could not be finished".
    WSModRecordCost cost;
} WSModForkKind;

/// Call before drawing what was noted, to ask whether it may be recorded: not until the renderer has loaded its default
/// vertex shader, nor when a listener of d3d11/hooks needs the draws on the immediate context (frame_probe capturing).
///
/// @return True if it may.
[[nodiscard]] bool wsmod_fork_allowed();

/// Call to ask how many recorders a number of draws is worth.
///
/// @param drawing       The noted draws that draw something.
/// @param per_recorder  The fewest that are worth a recorder.
/// @return The recorders; 1: draw them on the thread that renders.
[[nodiscard]] size_t wsmod_fork_recorders(size_t drawing, size_t per_recorder);

/// Call on the thread that renders to record noted draws and play them back.
///
/// @param kind       What is recorded; its cost is added to.
/// @param count      The noted draws; at least `recorders`.
/// @param recorders  How many recorders (wsmod_fork_recorders); at least 2.
/// @param record     Draws a run of them, assuming nothing drawn before its first.
/// @param weight     Each one's weight, or nullptr for all alike.
/// @return False after giving up: nothing more may be recorded.
bool wsmod_fork(WSModForkKind* kind, size_t count, size_t recorders, WSModRecordRange* record,
                WSModWorkWeight* weight);

#endif
