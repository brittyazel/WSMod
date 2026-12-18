// worker_pool - threads that each run a share of some work while the calling thread runs its own, then all join
//
// The pool's threads sleep until a run wakes the ones it needs. A run gives job(0) to the calling thread and job(i) to
// pool thread i, and returns once every share is done: whatever the threads wrote is then visible to the caller (the
// job and its context are written before a thread is woken, and each thread's results before it reports itself done,
// with acquire-release ordering). For work split so that no share waits for another's; a share that blocks on the
// calling thread would never end. Runs are made from one thread at a time. The pool lives as long as the process.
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

#endif
