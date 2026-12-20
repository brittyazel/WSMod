// worker_pool.c - fork-join threads (see worker_pool.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "worker_pool.h"

#include "log.h"

#include <stdatomic.h>
#include <stdlib.h>

/// The most threads a pool has.
static constexpr size_t MAX_THREADS = 32;

/// One pool thread.
typedef struct {
    WSModWorkerPool* pool;
    size_t index; ///< From 1.
    HANDLE thread;
    HANDLE start; ///< Set to wake it for a run.
} Worker;

struct WSModWorkerPool {
    Worker workers[MAX_THREADS + 1]; ///< workers[0] unused: share 0 is the calling thread's.
    size_t threads;
    atomic_long pending; ///< Threads still running their share; the last one sets `done`.
    HANDLE done;
    WSModWorkerJob* job; ///< The run's, written before its threads are woken.
    void* context;
    size_t woken; ///< Threads woken by the last start that wsmod_worker_pool_finish has not waited for.
    SRWLOCK handoff_lock; ///< One hand-off at a time.
    HANDLE handoff_ready; ///< Set by a pool thread that hands work to the caller,
    HANDLE handoff_done; ///< and by the caller once it has done it.
    WSModCallerWork* handoff_work; ///< The hand-off's, written before handoff_ready is set.
    void* handoff_context;
    /// Set before handoff_ready and cleared by the caller that takes the hand-off: lets wsmod_worker_pool_serve look
    /// for one without a call into the system.
    atomic_bool handoff_pending;
};

/// A pool thread: runs its share each time it is woken, and the last one of a run to finish wakes the caller. Runs for
/// as long as the process does.
///
/// @param parameter  Its Worker.
/// @return Never returns.
[[noreturn]] static DWORD WINAPI worker_thread(void* parameter) {
    Worker* worker = parameter;
    WSModWorkerPool* pool = worker->pool;
    for (;;) {
        WaitForSingleObject(worker->start, INFINITE);
        pool->job(worker->index, pool->context);
        if (atomic_fetch_sub_explicit(&pool->pending, 1, memory_order_acq_rel) == 1) {
            SetEvent(pool->done);
        }
    }
}

/// Allocates the pool and its three events, then starts threads (at most MAX_THREADS), each waiting on its own start
/// event, until one cannot be started. Without the events, no thread is started.
WSModWorkerPool* wsmod_worker_pool_create(const size_t threads, const char* name) {
    WSModWorkerPool* pool = calloc(1, sizeof *pool);
    if (!pool) {
        return nullptr;
    }
    InitializeSRWLock(&pool->handoff_lock);
    pool->done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    pool->handoff_ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    pool->handoff_done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!pool->done || !pool->handoff_ready || !pool->handoff_done) {
        wsmod_log("worker_pool: no event for the %s threads (error %lu): none started", name, GetLastError());
        return pool;
    }
    const size_t wanted = threads < MAX_THREADS ? threads : MAX_THREADS;
    while (pool->threads < wanted) {
        Worker* worker = &pool->workers[pool->threads + 1];
        worker->pool = pool;
        worker->index = pool->threads + 1;
        worker->start = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        worker->thread = worker->start ? CreateThread(nullptr, 0, worker_thread, worker, 0, nullptr) : nullptr;
        if (!worker->thread) {
            wsmod_log("worker_pool: could not start a %s thread (error %lu): %zu started", name, GetLastError(),
                      pool->threads);
            if (worker->start) {
                CloseHandle(worker->start);
                worker->start = nullptr;
            }
            break;
        }
        pool->threads++;
    }
    return pool;
}

/// Returns how many threads were started.
size_t wsmod_worker_pool_threads(const WSModWorkerPool* pool) {
    return pool->threads;
}

/// GetThreadId of the thread's handle, for an index from 1 to the thread count.
DWORD wsmod_worker_pool_thread_id(const WSModWorkerPool* pool, const size_t index) {
    return index >= 1 && index <= pool->threads ? GetThreadId(pool->workers[index].thread) : 0;
}

/// Wakes the threads after writing the run (setting an event orders what was written before it).
size_t wsmod_worker_pool_start(WSModWorkerPool* pool, const size_t threads, WSModWorkerJob* job, void* context) {
    const size_t woken = threads < pool->threads ? threads : pool->threads;
    pool->job = job;
    pool->context = context;
    pool->woken = woken;
    atomic_store_explicit(&pool->pending, (long)woken, memory_order_release);
    for (size_t i = 1; i <= woken; i++) {
        SetEvent(pool->workers[i].start);
    }
    return woken;
}

/// Waits for the last thread, doing the work its threads hand over meanwhile. A thread that hands work over waits for
/// it, so its share, and the run, cannot end before it is done.
void wsmod_worker_pool_finish(WSModWorkerPool* pool) {
    const HANDLE events[2] = {pool->done, pool->handoff_ready};
    while (pool->woken > 0) {
        const DWORD signalled = WaitForMultipleObjects(2, events, FALSE, INFINITE);
        if (signalled != WAIT_OBJECT_0 + 1) {
            break; // done (or the wait failed, which an event wait does not)
        }
        atomic_store_explicit(&pool->handoff_pending, false, memory_order_relaxed);
        pool->handoff_work(pool->handoff_context);
        SetEvent(pool->handoff_done);
    }
    pool->woken = 0;
}

/// Looks at handoff_pending first; only when it is set takes handoff_ready without waiting (it may not be set yet: the
/// next call finds it), then does the work and sets handoff_done.
bool wsmod_worker_pool_serve(WSModWorkerPool* pool) {
    if (!atomic_load_explicit(&pool->handoff_pending, memory_order_acquire) ||
        WaitForSingleObject(pool->handoff_ready, 0) != WAIT_OBJECT_0) {
        return false;
    }
    atomic_store_explicit(&pool->handoff_pending, false, memory_order_relaxed);
    pool->handoff_work(pool->handoff_context);
    SetEvent(pool->handoff_done);
    return true;
}

/// Starts shares 1 and up on the threads, runs share 0 here (and any share the pool has no thread for), then waits.
void wsmod_worker_pool_run(WSModWorkerPool* pool, const size_t count, WSModWorkerJob* job, void* context) {
    const size_t threads = count > 1 ? wsmod_worker_pool_start(pool, count - 1, job, context) : 0;
    job(0, context);
    for (size_t i = threads + 1; i < count; i++) {
        job(i, context); // more shares than threads: here, after its own
    }
    wsmod_worker_pool_finish(pool);
}

/// Under handoff_lock, so one hand-off at a time: writes the work, sets handoff_ready for wsmod_worker_pool_finish to
/// see, and waits on handoff_done.
void wsmod_worker_pool_hand_to_caller(WSModWorkerPool* pool, WSModCallerWork* work, void* context) {
    AcquireSRWLockExclusive(&pool->handoff_lock);
    pool->handoff_work = work;
    pool->handoff_context = context;
    atomic_store_explicit(&pool->handoff_pending, true, memory_order_release);
    SetEvent(pool->handoff_ready);
    WaitForSingleObject(pool->handoff_done, INFINITE);
    ReleaseSRWLockExclusive(&pool->handoff_lock);
}
