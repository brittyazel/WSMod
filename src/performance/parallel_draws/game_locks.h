// game_locks - a lock around the game's code that makes or loads things the first time they are used, while more
// than one thread records
//
// The game only ever draws on one thread, so the code its draws reach may make things lazily without a lock: a
// texture's views and sampler, a shader set's shaders and input layouts, and finishing a resource's streamed load
// (a texture handle's, a texture's, a buffer's) the first time it is bound after the load is done. With draws
// recorded on several threads at once, two threads can reach the same one together, and both make it, or one frees
// what the other is reading. This hooks each such function and runs it under one lock while threads record (that
// lock can be taken again by the thread that holds it, as these functions call each other). Each first checks, the
// way the function itself does, whether there is anything to make or finish, and skips the lock when there is not,
// which after the first frames is nearly always: so the threads do not wait on each other for every bind.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_GAME_LOCKS_H
#define WSMOD_PARALLEL_DRAWS_GAME_LOCKS_H

#include <stdint.h>

/// Call once, from the feature's apply: checks the functions' code and hooks them all.
///
/// @return False if a function is not the build this knows or cannot be hooked; the reason is logged.
[[nodiscard]] bool wsmod_game_locks_install();

/// Call with true before more than one thread starts recording, and with false once they have all finished: the
/// functions are locked only in between.
///
/// @param on  Whether threads are recording.
void wsmod_game_locks_set_recording(bool on);

/// What the lock cost since the last call, for debug_log_cost; the counts start again from 0.
typedef struct {
    uint64_t taken; ///< Times a thread took it (not counting taking it again while holding it).
    uint64_t waited; ///< Times it was held by another thread, so the taker waited.
    int64_t wait_ticks; ///< Performance-counter ticks spent waiting, summed.
} WSModGameLocksCost;

/// Call to read and restart the lock's cost.
///
/// @param out  Receives it.
void wsmod_game_locks_take_cost(WSModGameLocksCost* out);

/// Whether threads are recording (as last set).
///
/// @return True between wsmod_game_locks_set_recording(true) and (false).
[[nodiscard]] bool wsmod_game_locks_recording();

#endif
