// state_maps - the game's three maps of D3D11 state objects, shared by the recorders' copies of the renderer
//
// Before a draw, the renderer's state flush (FUN_140279030, build 16042) looks the rasterizer, depth-stencil, and
// blend states its cache wants up in three hash maps (headers at +0x1c38, +0x1ca0, +0x1df0), making and adding any
// it has not made yet. The copies share the maps through their copied headers. This hooks the flush: on a copy that
// wants a state, it first looks each one up itself, with the flush's own hash and compare functions; when all are
// there (nearly always) the flush only reads the maps and runs under a shared lock, alongside the other recorders'.
// Otherwise it may add to them, so it runs under the exclusive lock with the copy's headers taken from the game's
// renderer before and given back after, so an addition is seen by every renderer (and a map that grows is not left
// freed under one). While threads record, a flush on the game's own renderer (from another of the game's threads)
// does the same: shared when it only looks states up, exclusive otherwise.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_STATE_MAPS_H
#define WSMOD_PARALLEL_DRAWS_STATE_MAPS_H

#include "lock_cost.h"

#include "../../platform/hook.h"

/// Call once, from the feature's apply, before installing.
///
/// @return False if the flush is not the build this knows.
[[nodiscard]] bool wsmod_state_maps_known();

/// Call once, from the feature's apply: adds the flush to the feature's hooks, which the feature installs as one.
///
/// @param counting  Whether to count the lock's cost (debug_log_cost; the counters are shared by every thread).
/// @param hooks     The feature's hook list.
void wsmod_state_maps_install(bool counting, WSModHookList* hooks);

/// Call to read and restart the lock's cost.
///
/// @param out  Receives it.
void wsmod_state_maps_take_cost(WSModLockCost* out);

#endif
