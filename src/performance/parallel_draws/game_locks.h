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
// A resolve whose streamed load is unfinished may wait for it, and the load can need the thread that renders, which
// meanwhile waits for the recording threads (a freeze seen while running into new areas). So on a recording thread
// such a resolve is not made: it answers "not ready" and the draw goes on without it, and once the recording is over
// the thread that renders gives it the resolve's finishing step, without waiting (wsmod_game_locks_finish_deferred).
// The game would do the same, as those who ask give it no time to wait: a texture handle, say, gives the level it has
// until a finer one is loaded. debug_log_cost counts the times the game would have waited instead (none seen).
//
// A shader set's resolve cannot answer "not ready": the bind goes on to read the set. While the set's file is still
// loading, it waits for the load job, which the game's job wait helps along only on the thread that renders. So a
// recording thread hands that resolve to the thread that renders, which does it while it waits for the recording
// threads (worker_pool's hand-over), as the game would have, and the recording thread waits for it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_GAME_LOCKS_H
#define WSMOD_PARALLEL_DRAWS_GAME_LOCKS_H

#include "lock_cost.h"
#include "router.h"

#include "../../platform/hook.h"
#include "../../platform/worker_pool.h"

#include <windows.h>

#include <stdint.h>

/// Call once, from the feature's apply: checks the functions' code and adds them to the feature's hooks, which the
/// feature installs as one.
///
/// @param hooks  The feature's hook list.
/// @return False if a function is not the build this knows (the reason is logged): nothing is added.
[[nodiscard]] bool wsmod_game_locks_install(WSModHookList* hooks);

/// Call with true before more than one thread starts recording, and with false once they have all finished: the
/// functions are locked only in between.
///
/// @param on  Whether threads are recording.
void wsmod_game_locks_set_recording(bool on);

/// Call to read and restart the lock's cost, for debug_log_cost (taking it again while holding it is not counted).
///
/// @param out  Receives it.
void wsmod_game_locks_take_cost(WSModLockCost* out);

/// What the recording threads left to the thread that renders since it was last read.
typedef struct {
    uint64_t asked; ///< Times a resource with an unfinished load was asked for (a draw may ask more than once).
    uint64_t no_limit; ///< Those of them for which the game would have waited however long it took.
    uint64_t no_room; ///< Those of them that found the set of resources full.
    uint64_t resources; ///< Resources left, each counted once a recording.
    uint64_t finished; ///< Those of them finished without waiting, right after the recording.
} WSModLeftCost;

/// Call on the thread that renders to read and restart those counts, for debug_log_cost.
///
/// @param out  Receives them.
void wsmod_game_locks_take_left(WSModLeftCost* out);

/// Call once, before threads first record. A thread that has set its copy with the router is recording: only those, and
/// the thread that renders, take the lock or leave resolves to the thread that renders; the game's own threads never
/// do.
///
/// @param router  The router the recording threads set their copies with.
/// @param pool    The pool they belong to: its caller, the thread that renders, takes the shader resolves they hand
///                over.
void wsmod_game_locks_set_threads(const WSModRouter* router, WSModWorkerPool* pool);

/// Call on the thread that renders after the recording threads have finished (with wsmod_game_locks_set_recording
/// false): gives the streamed loads that a recording thread found unfinished, and left, the resolve's finishing step
/// without waiting (so a recording thread never waits for a load, which can need this thread).
void wsmod_game_locks_finish_deferred();

/// Whether threads are recording (as last set).
///
/// @return True between wsmod_game_locks_set_recording(true) and (false).
[[nodiscard]] bool wsmod_game_locks_recording();

#endif
