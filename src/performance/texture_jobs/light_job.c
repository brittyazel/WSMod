// light_job.c - jobs kept without the game's job-system lock (see light_job.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "light_job.h"

/// How many slots the light jobs' vtable has (the game's job classes have 21).
#define SLOT_COUNT 21

static const WSModLightJobHost* g_host;
static _Atomic int64_t g_live;
static _Atomic uint32_t g_live_guard;
static WSModLightJob* g_live_first; ///< oldest
static WSModLightJob* g_live_last;

/// A work object's methods that light jobs call (its vtable slots 0, 1, 3).
///
/// @param work  The work object.
/// @return Whatever the game's method returns (unused).
typedef uint64_t WorkMethod(void* work);

/// A work object's start (its vtable slot 2): it gets the job its owner reports to.
///
/// @param work  The work object.
/// @param job   The job.
typedef void WorkStart(void* work, WSModLightJob* job);

/// A light job's cancel, as the game calls it on any job (slot 13).
///
/// @param job  The job.
typedef void JobCancel(WSModLightJob* job);

/// Calls one of a work object's methods.
///
/// @param work  The work object.
/// @param slot  The vtable slot.
static void call_work(void* work, const int slot) {
    WorkMethod* method = (WorkMethod*)(*(void* const* const*)work)[slot];
    (void)method(work);
}

/// Takes a spin flag (held for a few instructions only).
///
/// @param guard  The flag.
static void guard_lock(_Atomic uint32_t* guard) {
    uint32_t expected = 0;
    while (!atomic_compare_exchange_weak_explicit(guard, &expected, 1, memory_order_acquire, memory_order_relaxed)) {
        expected = 0;
        while (atomic_load_explicit(guard, memory_order_relaxed) != 0) {
#if defined(__x86_64__) || defined(__i386__)
            __builtin_ia32_pause();
#endif
        }
    }
}

/// Lets go of a spin flag.
///
/// @param guard  The flag.
static void guard_unlock(_Atomic uint32_t* guard) {
    atomic_store_explicit(guard, 0, memory_order_release);
}

static void complete(WSModLightJob* job);

/// Takes a reference on the job's dependency, if it still has one (under the job's guard, so it cannot be dropped
/// meanwhile).
///
/// @param job  The job.
/// @return The dependency with a reference the caller releases, or nullptr.
static WSModLightJob* hold_dependency(WSModLightJob* job) {
    guard_lock(&job->guard);
    WSModLightJob* dependency = job->dependency;
    if (dependency != nullptr) {
        wsmod_light_job_add_reference(dependency);
    }
    guard_unlock(&job->guard);
    return dependency;
}

/// Passes a cancel on to the job a job depends on, through its vtable as the game does.
///
/// @param job  The job.
static void cancel_dependency(WSModLightJob* job) {
    WSModLightJob* dependency = hold_dependency(job);
    if (dependency != nullptr) {
        JobCancel* cancel = (JobCancel*)dependency->vtable[13];
        cancel(dependency);
        wsmod_light_job_release(dependency);
    }
}

/// Ends a job that will never run: every result not in yet becomes "cancelled", then the job completes and drops the
/// reference it held for its result.
///
/// @param job  The job.
static void complete_cancelled(WSModLightJob* job) {
    for (uint32_t index = 0; index < job->result_count; index++) {
        uint32_t not_done = 0;
        if (atomic_compare_exchange_strong(&job->results[index].done, &not_done, 1)) {
            job->results[index].hr = WSMOD_LIGHT_JOB_CANCELLED;
        }
    }
    atomic_store(&job->results_due, 0);
    complete(job);
    wsmod_light_job_release(job);
}

/// The job's dependency is done (or it had none): a function job is handed to the host to run, an object job's work is
/// started, a cancelled object job ends.
///
/// The game starts a work object and cancels it under its global lock, so a cancel never reaches a work object that
/// is still being started (a read's cancel, FUN_1401da6b0, reads the job the start gives it). Here a cancel that comes
/// while the work is being started is held back and passed on once the start has returned. A reference is held across
/// the start: the work may report, and the job's owner let go, before the start returns.
///
/// @param job  The job.
static void dependency_done(WSModLightJob* job) {
    if (job->kind == WSMOD_LIGHT_JOB_FUNCTION) {
        atomic_store(&job->state, WSMOD_LIGHT_JOB_STARTED);
        g_host->schedule(job);
        return;
    }
    guard_lock(&job->guard);
    const bool cancelled = atomic_load(&job->cancelled) != 0;
    if (!cancelled) {
        atomic_store(&job->state, WSMOD_LIGHT_JOB_STARTED);
        job->starting = 1;
    }
    guard_unlock(&job->guard);
    if (cancelled) {
        complete_cancelled(job);
        return;
    }
    wsmod_light_job_add_reference(job);
    WorkStart* start = (WorkStart*)(*(void* const* const*)job->work)[2];
    start(job->work, job);
    guard_lock(&job->guard);
    job->starting = 0;
    const bool cancel_now = job->cancel_after_start != 0;
    guard_unlock(&job->guard);
    if (cancel_now && atomic_load(&job->state) < WSMOD_LIGHT_JOB_DONE) {
        call_work(job->work, 3);
    }
    wsmod_light_job_release(job);
}

/// Marks a job done: drops its dependency, sets the state, wakes its waiters and starts the jobs waiting for it.
///
/// @param job  The job, all of whose results are in.
static void complete(WSModLightJob* job) {
    guard_lock(&job->guard);
    WSModLightJob* dependency = job->dependency;
    job->dependency = nullptr;
    atomic_store(&job->state, WSMOD_LIGHT_JOB_DONE);
    WSModLightJob* waiting = job->dependents;
    job->dependents = nullptr;
    guard_unlock(&job->guard);
    g_host->wake(&job->state);
    while (waiting != nullptr) {
        WSModLightJob* next = waiting->next_dependent;
        waiting->next_dependent = nullptr;
        dependency_done(waiting);
        waiting = next;
    }
    if (dependency != nullptr) {
        wsmod_light_job_release(dependency);
    }
}

/// Frees a job whose last reference is gone, dropping what it held.
///
/// @param job  The job.
static void destroy(WSModLightJob* job) {
    // off the live list first: a visitor may look at the work
    if (g_host->now_ms != nullptr) {
        guard_lock(&g_live_guard);
        if (job->live_previous != nullptr) {
            job->live_previous->live_next = job->live_next;
        }
        else {
            g_live_first = job->live_next;
        }
        if (job->live_next != nullptr) {
            job->live_next->live_previous = job->live_previous;
        }
        else {
            g_live_last = job->live_previous;
        }
        guard_unlock(&g_live_guard);
    }
    if (job->dependency != nullptr) {
        wsmod_light_job_release(job->dependency);
    }
    if (job->work != nullptr) {
        call_work(job->work, 1);
    }
    atomic_fetch_sub(&g_live, 1);
    g_host->free(job);
}

// ---- the vtable: what the game's code calls -------------------------------------------------------------------

/// Slot 0: adds a reference.
///
/// @param job  The job.
/// @return The new count.
static uint32_t slot_add_reference(WSModLightJob* job) {
    return (uint32_t)(atomic_fetch_add(&job->references, 1) + 1);
}

/// Slot 1: drops a reference; the last frees the job.
///
/// @param job  The job.
/// @return The new count.
static uint32_t slot_release(WSModLightJob* job) {
    const int32_t left = atomic_fetch_sub(&job->references, 1) - 1;
    if (left == 0) {
        destroy(job);
    }
    return (uint32_t)left;
}

/// Slot 2: how many results the job has.
///
/// @param job  The job.
/// @return The count.
static uint32_t slot_result_count(WSModLightJob* job) {
    return job->result_count;
}

/// Slot 3: the state.
///
/// @param job  The job.
/// @return 0 made, 1 waiting, 2 started, 3 running, 4 done.
static uint32_t slot_state(WSModLightJob* job) {
    return atomic_load(&job->state);
}

/// Slot 4: waits for the job within a game budget (FUN_1401c6420's contract): 1 once done, or when the calling
/// thread is the one running it; 0 if the budget is 0 or runs out first.
///
/// @param job     The job.
/// @param budget  The game's budget: a 32-bit millisecond count (0 = only look, negative = no limit) and a start time.
/// @return 1 or 0.
static uint32_t slot_wait(WSModLightJob* job, void* budget) {
    if (atomic_load(&job->state) == WSMOD_LIGHT_JOB_DONE) {
        return 1;
    }
    const uint32_t thread = g_host->thread_id();
    if (atomic_load(&job->running_thread) == thread) {
        return 1;
    }
    if (budget == nullptr || *(const int32_t*)budget == 0) {
        return 0;
    }
    for (;;) {
        const int32_t remaining = g_host->remaining_ms(budget);
        const uint32_t seen = atomic_load(&job->state);
        if (seen == WSMOD_LIGHT_JOB_DONE) {
            return 1;
        }
        if (remaining == 0) {
            return 0;
        }
        g_host->wait(&job->state, seen, remaining);
    }
}

/// Slot 5: a result's hr.
///
/// @param job    The job.
/// @param index  Which result.
/// @return The hr (WSMOD_LIGHT_JOB_PENDING until it is in), or E_INVALIDARG for an index out of range.
static uint32_t slot_result(WSModLightJob* job, const uint32_t index) {
    if (index >= job->result_count) {
        return 0x80070057u;
    }
    return job->results[index].hr;
}

/// Slot 13: cancel, as the game's FUN_1401c71f0 does. A function job still waiting passes it on to its dependency
/// (the game's function jobs do not cancel themselves); an object job not started yet ends cancelled once its
/// dependency is done (the cancel is passed on, so that is soon); a started one has its work's slot 3 called, after
/// the start has returned if it is still in it.
///
/// @param job  The job.
static void slot_cancel(WSModLightJob* job) {
    if (job->kind == WSMOD_LIGHT_JOB_FUNCTION) {
        if (atomic_load(&job->state) < WSMOD_LIGHT_JOB_STARTED) {
            cancel_dependency(job);
        }
        return;
    }
    guard_lock(&job->guard);
    const bool already = atomic_exchange(&job->cancelled, 1) != 0;
    const uint32_t state = atomic_load(&job->state);
    const bool starting = job->starting != 0;
    if (!already && starting) {
        job->cancel_after_start = 1;
    }
    guard_unlock(&job->guard);
    if (already || starting) {
        return;
    }
    if (state < WSMOD_LIGHT_JOB_STARTED) {
        cancel_dependency(job);
    }
    else if (state < WSMOD_LIGHT_JOB_DONE) {
        call_work(job->work, 3);
    }
}

/// Declares a slot the game is not expected to call: it tells the host and does nothing.
#define UNEXPECTED_SLOT(n) \
    static uint64_t slot_unexpected_##n(WSModLightJob* job) { \
        (void)job; \
        g_host->unexpected(n, __builtin_return_address(0)); \
        return 0; \
    }

UNEXPECTED_SLOT(6)
UNEXPECTED_SLOT(7)
UNEXPECTED_SLOT(8)
UNEXPECTED_SLOT(9)
UNEXPECTED_SLOT(10)
UNEXPECTED_SLOT(11)
UNEXPECTED_SLOT(12)
UNEXPECTED_SLOT(14)
UNEXPECTED_SLOT(15)
UNEXPECTED_SLOT(16)
UNEXPECTED_SLOT(17)
UNEXPECTED_SLOT(18)
UNEXPECTED_SLOT(19)
UNEXPECTED_SLOT(20)

static const void* const VTABLE[SLOT_COUNT] = {
        (const void*)slot_add_reference, (const void*)slot_release, (const void*)slot_result_count,
        (const void*)slot_state, (const void*)slot_wait, (const void*)slot_result,
        (const void*)slot_unexpected_6, (const void*)slot_unexpected_7, (const void*)slot_unexpected_8,
        (const void*)slot_unexpected_9, (const void*)slot_unexpected_10, (const void*)slot_unexpected_11,
        (const void*)slot_unexpected_12, (const void*)slot_cancel, (const void*)slot_unexpected_14,
        (const void*)slot_unexpected_15, (const void*)slot_unexpected_16, (const void*)slot_unexpected_17,
        (const void*)slot_unexpected_18, (const void*)slot_unexpected_19, (const void*)slot_unexpected_20,
    };

// ---- the API ------------------------------------------------------------------------------------------------

/// Keeps the host.
void wsmod_light_jobs_init(const WSModLightJobHost* host) {
    g_host = host;
}

/// Compares the vtable pointer.
bool wsmod_light_job_is(const void* job) {
    return job != nullptr && *(const void* const* const*)job == VTABLE;
}

/// Allocates and fills the fields both kinds share; links it into the live list when the host tracks jobs.
///
/// @param kind        Which kind.
/// @param flags       The game's kind flags.
/// @param dependency  The job it depends on, or nullptr; it gets a reference.
/// @return The job, or nullptr if there is no memory.
static WSModLightJob* make(const WSModLightJobKind kind, const uint32_t flags, WSModLightJob* dependency) {
    WSModLightJob* job = g_host->allocate(sizeof *job);
    if (job == nullptr) {
        return nullptr;
    }
    job->vtable = VTABLE;
    atomic_store(&job->references, 1);
    job->flags = flags;
    job->result_count = 1;
    atomic_store(&job->results_due, 1);
    job->results = &job->inline_result;
    atomic_store(&job->inline_result.done, 0);
    job->inline_result.hr = WSMOD_LIGHT_JOB_PENDING;
    job->kind = kind;
    if (dependency != nullptr) {
        wsmod_light_job_add_reference(dependency);
        job->dependency = dependency;
    }
    atomic_fetch_add(&g_live, 1);
    if (g_host->now_ms != nullptr) {
        job->made_ms = g_host->now_ms();
        guard_lock(&g_live_guard);
        job->live_previous = g_live_last;
        if (g_live_last != nullptr) {
            g_live_last->live_next = job;
        }
        else {
            g_live_first = job;
        }
        g_live_last = job;
        guard_unlock(&g_live_guard);
    }
    return job;
}

/// Makes the job and keeps the work's fields.
WSModLightJob* wsmod_light_job_function(const uint32_t flags, WSModLightJobFunction* function, void* context,
                                        void* argument, WSModLightJob* dependency) {
    WSModLightJob* job = make(WSMOD_LIGHT_JOB_FUNCTION, flags, dependency);
    if (job != nullptr) {
        job->function = function;
        job->context = context;
        job->argument = argument;
    }
    return job;
}

/// Makes the job and takes a reference on the work.
WSModLightJob* wsmod_light_job_object(void* work, WSModLightJob* dependency) {
    WSModLightJob* job = make(WSMOD_LIGHT_JOB_OBJECT, 8, dependency);
    if (job != nullptr) {
        call_work(work, 0);
        job->work = work;
    }
    return job;
}

/// Takes the result's reference, then runs at once or joins the dependency's list (under its guard, so a dependency
/// finishing meanwhile either sees the job in its list or is seen done here).
void wsmod_light_job_start(WSModLightJob* job) {
    wsmod_light_job_add_reference(job);
    WSModLightJob* dependency = job->dependency;
    if (dependency != nullptr) {
        guard_lock(&dependency->guard);
        if (atomic_load(&dependency->state) != WSMOD_LIGHT_JOB_DONE) {
            atomic_store(&job->state, WSMOD_LIGHT_JOB_WAITING);
            job->next_dependent = dependency->dependents;
            dependency->dependents = job;
            guard_unlock(&dependency->guard);
            return;
        }
        guard_unlock(&dependency->guard);
    }
    dependency_done(job);
}

/// Marks the job running on this thread, has the host call its work, then reports the hr as result 0.
void wsmod_light_job_run(WSModLightJob* job) {
    atomic_store(&job->state, WSMOD_LIGHT_JOB_RUNNING);
    atomic_store(&job->running_thread, g_host->thread_id());
    const uint32_t hr = g_host->call(job);
    atomic_store(&job->running_thread, 0);
    if (!wsmod_light_job_report(job, hr, 0)) {
        g_host->unexpected(-1, __builtin_return_address(0));
    }
}

/// Claims the result (once), stores it, completes the job when it was the last, and drops the result's reference.
bool wsmod_light_job_report(WSModLightJob* job, const uint32_t hr, const uint32_t index) {
    if (index >= job->result_count) {
        return false;
    }
    uint32_t not_done = 0;
    if (!atomic_compare_exchange_strong(&job->results[index].done, &not_done, 1)) {
        return false;
    }
    job->results[index].hr = hr;
    if (atomic_fetch_sub(&job->results_due, 1) == 1) {
        complete(job);
    }
    wsmod_light_job_release(job);
    return true;
}

/// Slot 0's work.
void wsmod_light_job_add_reference(WSModLightJob* job) {
    (void)slot_add_reference(job);
}

/// Slot 1's work.
void wsmod_light_job_release(WSModLightJob* job) {
    (void)slot_release(job);
}

/// Reads the counter.
int64_t wsmod_light_jobs_live() {
    return atomic_load(&g_live);
}

/// From when it was made.
uint64_t wsmod_light_job_age_ms(const WSModLightJob* job, const uint64_t now_ms) {
    return job->made_ms < now_ms ? now_ms - job->made_ms : 0;
}

/// Walks the live list under its guard.
void wsmod_light_jobs_visit(void (*visit)(const WSModLightJob* job, void* context), void* context) {
    guard_lock(&g_live_guard);
    for (const WSModLightJob* job = g_live_first; job != nullptr; job = job->live_next) {
        visit(job, context);
    }
    guard_unlock(&g_live_guard);
}
