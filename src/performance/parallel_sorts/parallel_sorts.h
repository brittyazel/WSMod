// parallel_sorts - the game's per-frame sorts, done without the game's job system
//
// Before the game draws a pass of its render queue, it sorts the pass's items (FUN_1407c2470) by splitting the list
// into pieces it sorts as jobs and merging those as jobs, and every job takes the job system's one global lock several
// times (to be made, started, finished and freed, its waiters woken while the lock is held), so every thread of the
// game queues behind them. In a busy city spot that was ~735 jobs a second (~10 a frame, ~14% of the job system's
// traffic; counted 2026-12-19). Two sorts of the scene's lists run the same job-based list sort, ~2,800 jobs a second
// more (FUN_140370f00, FUN_140371550).
//
// This sorts the render queue's lists instead with queue_sort: a stable merge sort over keys read once per item, the
// game's comparison (FUN_1407c23a0) called only for items whose keys are equal, so the order is the game's. It acts
// through game/render_sort, the hook it shares with parallel_draws (which leaves the shadow map's recorded pass
// unsorted; registered first, it decides first). One thread sorts at a time; a list sorted on another thread at the
// same moment, or with a comparison queue_sort does not know, is left to the game. Standing in the busy city spot with
// parallel_draws on, sorting the main scene's pass this way cut the threads' waits for the lock by a third (main
// thread) to two thirds (the others) and took the frame rate from ~67 to ~73. It did not change the frame rate's dip
// when running into a place for the first time in a session.
//
// The scene's two lists (scene_sort) have comparisons of a few fields, so the jobs cost more than the sorting: each
// list is sorted whole on the calling thread with the game's own list sort, as the game does for a list of 64 items
// or fewer, in the same order.
//
// Off by default: experimental. The file wsmod\parallel_sorts_off leaves every sort to the game while it is there
// (the scene's lists follow it from the next frame's render queue sort).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_SORTS_H
#define WSMOD_PARALLEL_SORTS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_parallel_sorts_feature;

#endif
