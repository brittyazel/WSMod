// worker_pool - threads that each run a share of some work while the calling thread runs its own, then all join
//
// The pool's threads sleep until a run wakes the ones it needs. A run gives job(0) to the calling thread and job(i) to
// pool thread i, and returns once every share is done: whatever the threads wrote is then visible to the caller (the
// job and its context are written before a thread is woken, and each thread's results before it reports itself done,
// with acquire-release ordering). For work split so that no share waits for another's; a share that blocks on the
// calling thread would never end, except through wsmod_worker_pool_hand_to_caller, which the calling thread serves
// while it waits. A run can also be started without the calling thread waiting (wsmod_worker_pool_start), and waited
// for later (wsmod_worker_pool_finish); meanwhile the calling thread does the work handed over when it calls
// wsmod_worker_pool_serve. Runs are made from one thread at a time. The pool lives as long as the process.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WORKER_POOL_H
#define WSMOD_WORKER_POOL_H

#include <windows.h>

#include <stddef.h>

/// One share of a run: `index` is 0 on the calling thread and the pool thread's own (from 1) on the others.
///
/// @param index    Which share.
/// @param context  What the caller passed to the run.
typedef void WSModWorkerJob(size_t index, void* context);

/// A pool.
typedef struct WSModWorkerPool WSModWorkerPool;

/// Call once to start a pool of up to `threads` threads (as many as can be started).
///
/// @param threads  How many to start.
/// @param name     For the log: what the threads do.
/// @return The pool (with perhaps fewer threads than asked for, even none), or nullptr if there is no memory.
[[nodiscard]] WSModWorkerPool* wsmod_worker_pool_create(size_t threads, const char* name);

/// Call to ask how many threads the pool has.
///
/// @param pool  The pool.
/// @return The count (the calling thread of a run not counted).
[[nodiscard]] size_t wsmod_worker_pool_threads(const WSModWorkerPool* pool);

/// Call to get a pool thread's id (to tell its work apart, say).
///
/// @param pool   The pool.
/// @param index  The thread, from 1 to wsmod_worker_pool_threads().
/// @return Its id, or 0 for an index out of range.
[[nodiscard]] DWORD wsmod_worker_pool_thread_id(const WSModWorkerPool* pool, size_t index);

/// Call to run `count` shares of some work: share 0 on the calling thread, shares 1 to count - 1 on pool threads 1 to
/// count - 1 (a share the pool has no thread for on the calling thread too, after its own). Returns when all are done.
///
/// @param pool     The pool.
/// @param count    How many shares; at least 1 (wsmod_worker_pool_threads() + 1 to use every thread).
/// @param job      What each share runs.
/// @param context  Passed to `job`.
void wsmod_worker_pool_run(WSModWorkerPool* pool, size_t count, WSModWorkerJob* job, void* context);

/// Call to start shares 1 to `threads` of some work on pool threads 1 to `threads` and return at once, for work the
/// calling thread does not wait for. Shares the pool has no thread for are not run: `job` must leave nothing undone
/// for them (claim its pieces from a shared counter, say). Call wsmod_worker_pool_finish before the next start or run.
///
/// @param pool     The pool.
/// @param threads  How many pool threads to wake (more than wsmod_worker_pool_threads() wakes them all).
/// @param job      What each share runs.
/// @param context  Passed to `job`.
/// @return How many threads were woken (0 if the pool has none).
size_t wsmod_worker_pool_start(WSModWorkerPool* pool, size_t threads, WSModWorkerJob* job, void* context);

/// Call after wsmod_worker_pool_start, from the thread that started it, to wait until every share is done (doing the
/// work the pool threads hand over meanwhile). What the threads wrote is then visible.
///
/// @param pool  The pool.
void wsmod_worker_pool_finish(WSModWorkerPool* pool);

/// Call after wsmod_worker_pool_start, from the thread that started it, while it waits for something of the run's in a
/// loop of its own: does the work a pool thread has handed over, if any, and returns at once otherwise. A pool thread
/// that hands work over waits for it, so a loop that waits for that thread's work must call this in each round.
///
/// @param pool  The pool.
/// @return True if it did a hand-over's work.
bool wsmod_worker_pool_serve(WSModWorkerPool* pool);

/// Work that a pool thread hands to the thread running the pool.
///
/// @param context  What was passed to wsmod_worker_pool_hand_to_caller.
typedef void WSModCallerWork(void* context);

/// Call from a pool thread's share to have the thread that runs the pool do `work`, in wsmod_worker_pool_finish (which
/// wsmod_worker_pool_run calls once the calling thread's shares are done) while it waits for the others, or in
/// wsmod_worker_pool_serve. Returns when it has. For work that must not run on a pool thread, such as a wait that only
/// that thread can help along. `work` must not wait for any pool thread, nor for
/// anything the calling share holds. Requests from several pool threads are done one after another.
///
/// @param pool     The pool.
/// @param work     What to do.
/// @param context  Passed to `work`.
void wsmod_worker_pool_hand_to_caller(WSModWorkerPool* pool, WSModCallerWork* work, void* context);

#endif
