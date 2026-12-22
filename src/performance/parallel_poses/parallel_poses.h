// parallel_poses - the world update's bone lookups find their models' poses already evaluated, on other threads
//
// The world update's serial per-entity pass (FUN_140459330, on the main thread) asks models for bone positions
// (FUN_1402fb0f0, to place what an entity holds or wears), and each lookup evaluates its model's pose there when it
// is stale (FUN_140300dd0): ~50-300 poses a frame in a busy place, 1-5 ms of the main thread. This remembers the
// models looked up in a frame and, when the next frame's world update starts, has a pool of threads evaluate their
// poses while the main thread goes on (early_poses); a lookup waits only for its own model, if a thread is on it.
//
// Only a model looked up as its own entity's model, in the frame's first group of entities, is evaluated ahead:
// checked exact over ~1,000,000 lookups. Another entity's model can be changed by its owner's update earlier in the
// pass, and a later group's by the job the world update runs between groups, so those stay on demand; so do models
// whose pose comes from another model. The batch is finished before that first group job runs. On by default
// (experimental); the file wsmod\parallel_poses_off turns it off while the game runs. debug_check (diagnostics.ini)
// compares each pose evaluated ahead with one evaluated again the game's way.
//
// skip_unseen (on by default) also leaves out the poses of characters out of view whose shadows are too
// (unseen_characters).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_H
#define WSMOD_PARALLEL_POSES_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, or the threads cannot be
/// started, it logs that and the game runs as before.
extern const WSModFeature wsmod_parallel_poses_feature;

#endif
