// test_light_job.c - host unit tests of `texture_jobs`'s `light_job`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// A fake host stands in for the game's side: memory from calloc, a pool of threads (or a list the test drains), a
// "wait on an address" made of a mutex and a condition variable, and fake work objects whose vtable is the four slots
// a light job calls (add a reference, release, start with the job, cancel).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/texture_jobs/light_job.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <threads.h>
#include <time.h>

// ---- the fake host ----------------------------------------------------------------------------------------------

static atomic_int g_allocations;
static atomic_int g_frees;
static atomic_int g_unexpected;
static atomic_int g_last_unexpected_slot;
static pthread_mutex_t g_wait_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_wait_changed = PTHREAD_COND_INITIALIZER;
static atomic_uint g_next_thread_id = 1;
static _Thread_local uint32_t t_thread_id;
static _Thread_local WSModLightJob* t_current_job; ///< what the game's thread record holds while a job's work runs

// the schedule: either a list the test drains itself, or the pool's queue
static bool g_pool_running;
static pthread_mutex_t g_queue_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_queue_ready = PTHREAD_COND_INITIALIZER;
static WSModLightJob* g_queue_first;
static WSModLightJob* g_queue_last;
static atomic_bool g_pool_stop;

/// calloc, counted.
///
/// @param size  Bytes.
/// @return Zeroed memory.
static void* fake_allocate(const size_t size) {
    atomic_fetch_add(&g_allocations, 1);
    return calloc(1, size);
}

/// free, counted.
///
/// @param memory  What fake_allocate gave.
static void fake_free(void* memory) {
    atomic_fetch_add(&g_frees, 1);
    free(memory);
}

/// Queues a job (for the test to drain, or for the pool).
///
/// @param job  The job.
static void fake_schedule(WSModLightJob* job) {
    pthread_mutex_lock(&g_queue_lock);
    job->next_queued = nullptr;
    if (g_queue_last != nullptr) {
        g_queue_last->next_queued = job;
    }
    else {
        g_queue_first = job;
    }
    g_queue_last = job;
    pthread_cond_signal(&g_queue_ready);
    pthread_mutex_unlock(&g_queue_lock);
}

/// Takes the next queued job, or nullptr.
///
/// @return The job.
static WSModLightJob* take_queued() {
    pthread_mutex_lock(&g_queue_lock);
    WSModLightJob* job = g_queue_first;
    if (job != nullptr) {
        g_queue_first = job->next_queued;
        if (g_queue_first == nullptr) {
            g_queue_last = nullptr;
        }
    }
    pthread_mutex_unlock(&g_queue_lock);
    return job;
}

/// Calls the work as the game's worker would: with the job as the thread's current job.
///
/// @param job  The job.
/// @return The work's hr.
static uint32_t fake_call(WSModLightJob* job) {
    WSModLightJob* previous = t_current_job;
    t_current_job = job;
    const uint32_t hr = job->function(job->context);
    t_current_job = previous;
    return hr;
}

/// Sleeps while *address == seen (up to timeout_ms, or 1 s at a time for no limit).
///
/// @param address     The word.
/// @param seen        Its value when looked at.
/// @param timeout_ms  The limit; -1 none.
static void fake_wait(_Atomic uint32_t* address, const uint32_t seen, const int32_t timeout_ms) {
    struct timespec until;
    timespec_get(&until, TIME_UTC);
    const int32_t ms = timeout_ms < 0 ? 1000 : timeout_ms;
    until.tv_sec += ms / 1000;
    until.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (until.tv_nsec >= 1000000000L) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000L;
    }
    pthread_mutex_lock(&g_wait_lock);
    if (atomic_load(address) == seen) {
        pthread_cond_timedwait(&g_wait_changed, &g_wait_lock, &until);
    }
    pthread_mutex_unlock(&g_wait_lock);
}

/// Wakes every waiter.
///
/// @param address  The word (any wakes all, here).
static void fake_wake(_Atomic uint32_t* address) {
    (void)address;
    pthread_mutex_lock(&g_wait_lock);
    pthread_cond_broadcast(&g_wait_changed);
    pthread_mutex_unlock(&g_wait_lock);
}

/// A small id per thread, never 0.
///
/// @return It.
static uint32_t fake_thread_id() {
    if (t_thread_id == 0) {
        t_thread_id = atomic_fetch_add(&g_next_thread_id, 1);
    }
    return t_thread_id;
}

/// The test's budget is just the 32-bit count: negative = no limit (-1); else the count the first time, then 0 (used
/// up), as the game's helper zeroes a budget that has run out.
///
/// @param limit  The limit: only its count.
/// @return The milliseconds left.
static int32_t fake_remaining_ms(WSModGameTimeLimit* limit) {
    int32_t* ms = &limit->ms;
    if (*ms < 0) {
        return -1;
    }
    const int32_t left = *ms;
    *ms = 0;
    return left;
}

/// Counts unexpected slot calls.
///
/// @param slot    The slot.
/// @param caller  Unused.
static void fake_unexpected(const int slot, void* caller) {
    (void)caller;
    atomic_fetch_add(&g_unexpected, 1);
    atomic_store(&g_last_unexpected_slot, slot);
}

/// A clock for the live list.
///
/// @return Milliseconds.
static uint64_t fake_now_ms() {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u;
}

static const WSModLightJobHost HOST = {
        .allocate = fake_allocate,
        .free = fake_free,
        .schedule = fake_schedule,
        .call = fake_call,
        .wait = fake_wait,
        .wake = fake_wake,
        .thread_id = fake_thread_id,
        .remaining_ms = fake_remaining_ms,
        .unexpected = fake_unexpected,
        .now_ms = fake_now_ms,
    };

// ---- fake work objects ------------------------------------------------------------------------------------------

/// What a fake work object does when started.
typedef enum {
    WORK_HOLD, ///< keeps the job; the test reports it
    WORK_REPORT_AT_ONCE, ///< reports hr 0 inside its start
    WORK_CANCELED_WHILE_STARTING, ///< the job is canceled inside its start, before the work has kept the job
    WORK_DONE_AND_LET_GO_WHILE_STARTING, ///< reports, and the job's owner lets go, inside its start
} WorkMode;

/// A fake work object: a vtable of four slots, then its state.
typedef struct {
    const void* const* vtable;
    atomic_int references;
    WorkMode mode;
    WSModLightJob* job; ///< the job it was started with
    atomic_int started;
    atomic_int cancels;
} FakeWork;

/// Slot 0.
///
/// @param work  The work.
/// @return 0.
static uint64_t work_add_reference(FakeWork* work) {
    atomic_fetch_add(&work->references, 1);
    return 0;
}

static const FakeWork* g_watched; ///< A work whose job must be off the live list once it is let go.
static int g_watched_seen; ///< Live jobs found with it then.

/// Counts a live job that still has g_watched.
///
/// @param job      The job.
/// @param context  Unused.
static void find_watched(const WSModLightJob* job, void* context) {
    (void)context;
    if (job->work == g_watched) {
        g_watched_seen++;
    }
}

/// Slot 1.
///
/// @param work  The work.
/// @return 0.
static uint64_t work_release(FakeWork* work) {
    if (work == g_watched) {
        wsmod_light_jobs_visit(find_watched, nullptr);
    }
    atomic_fetch_sub(&work->references, 1);
    return 0;
}

/// Slot 2: keeps the job, or reports at once.
///
/// @param work  The work.
/// @param job   The job to report to.
static void work_start(FakeWork* work, WSModLightJob* job) {
    if (work->mode == WORK_CANCELED_WHILE_STARTING) {
        // as another thread's cancel could: the game's read would read its job before this start has kept it
        ((void (*)(WSModLightJob*))job->vtable[13])(job);
        CHECK(atomic_load(&work->cancels) == 0);
    }
    work->job = job;
    atomic_fetch_add(&work->started, 1);
    if (work->mode == WORK_REPORT_AT_ONCE || work->mode == WORK_DONE_AND_LET_GO_WHILE_STARTING) {
        CHECK(wsmod_light_job_report(job, 0, 0));
    }
    if (work->mode == WORK_DONE_AND_LET_GO_WHILE_STARTING) {
        ((uint32_t (*)(WSModLightJob*))job->vtable[1])(job); // the owner's reference
    }
}

/// Slot 3: cancels, which (like the game's read) ends in a report of "canceled".
///
/// @param work  The work.
/// @return 0.
static uint64_t work_cancel(FakeWork* work) {
    atomic_fetch_add(&work->cancels, 1);
    if (work->job != nullptr) {
        (void)wsmod_light_job_report(work->job, WSMOD_LIGHT_JOB_CANCELED, 0);
    }
    return 0;
}

static const void* const WORK_VTABLE[4] = {
        (const void*)work_add_reference, (const void*)work_release, (const void*)work_start,
        (const void*)work_cancel,
    };

/// Makes a fake work object with one reference (its maker's).
///
/// @param work  The object to fill.
/// @param mode  What it does when started.
static void work_init(FakeWork* work, const WorkMode mode) {
    work->vtable = WORK_VTABLE;
    atomic_store(&work->references, 1);
    work->mode = mode;
    work->job = nullptr;
    atomic_store(&work->started, 0);
    atomic_store(&work->cancels, 0);
}

// ---- calling a light job's slots as the game does ---------------------------------------------------------------

typedef uint32_t SlotNoArgument(WSModLightJob* job);
typedef uint32_t SlotWait(WSModLightJob* job, WSModGameTimeLimit* limit);
typedef uint32_t SlotResult(WSModLightJob* job, uint32_t index);
typedef void SlotCancel(WSModLightJob* job);

/// Calls slot 3 (the state).
///
/// @param job  The job.
/// @return The state.
static uint32_t state_of(WSModLightJob* job) {
    return ((SlotNoArgument*)job->vtable[3])(job);
}

/// Calls slot 4 with a budget.
///
/// @param job  The job.
/// @param ms   The budget: 0 only looks, negative has no limit.
/// @return 1 when done.
static uint32_t wait_for(WSModLightJob* job, const int32_t ms) {
    WSModGameTimeLimit limit = {.ms = ms};
    return ((SlotWait*)job->vtable[4])(job, &limit);
}

/// Calls slot 5.
///
/// @param job    The job.
/// @param index  Which result.
/// @return Its hr.
static uint32_t result_of(WSModLightJob* job, const uint32_t index) {
    return ((SlotResult*)job->vtable[5])(job, index);
}

/// Calls slot 13.
///
/// @param job  The job.
static void cancel(WSModLightJob* job) {
    ((SlotCancel*)job->vtable[13])(job);
}

/// Calls slot 1.
///
/// @param job  The job.
static void release(WSModLightJob* job) {
    (void)((SlotNoArgument*)job->vtable[1])(job);
}

/// Runs every queued job on this thread.
///
/// @return How many ran.
static int drain() {
    int ran = 0;
    for (WSModLightJob* job = take_queued(); job != nullptr; job = take_queued()) {
        wsmod_light_job_run(job);
        ran++;
    }
    return ran;
}

// ---- the work of the fake function jobs ---------------------------------------------------------------------------

static atomic_int g_function_runs;
static atomic_uint g_dependency_result_seen;

/// A header job's stand-in: reads the result of the job it depended on through its current job, as the game's work
/// does (current job +0x60, slot 5 result 0), and returns 7.
///
/// @param context  Unused.
/// @return 7.
static uint32_t function_reading_dependency(void* context) {
    (void)context;
    atomic_fetch_add(&g_function_runs, 1);
    WSModLightJob* dependency = t_current_job->dependency;
    atomic_store(&g_dependency_result_seen, dependency != nullptr ? result_of(dependency, 0) : 0xffffffffu);
    return 7;
}

// ---- the tests ----------------------------------------------------------------------------------------------------

/// An object job with no dependency: starts its work at once, is not done until reported, then answers the game's
/// calls; the last release frees it and lets go of the work.
static void test_object_job() {
    FakeWork work;
    work_init(&work, WORK_HOLD);
    WSModLightJob* job = wsmod_light_job_object(&work, nullptr);
    CHECK(job != nullptr && wsmod_light_job_is(job) && !wsmod_light_job_is(&work) && !wsmod_light_job_is(nullptr));
    CHECK(job->flags == 8 && job->event == nullptr);
    CHECK(atomic_load(&work.references) == 2);
    wsmod_light_job_start(job);
    CHECK(atomic_load(&work.started) == 1 && work.job == job);
    CHECK(state_of(job) == 2 && wait_for(job, 0) == 0 && wait_for(job, 1) == 0);
    CHECK(result_of(job, 0) == WSMOD_LIGHT_JOB_PENDING && result_of(job, 1) == 0x80070057u);
    CHECK(((SlotNoArgument*)job->vtable[2])(job) == 1);
    CHECK(atomic_load(&job->references) == 2);

    CHECK(wsmod_light_job_report(job, 0x1234, 0));
    CHECK(!wsmod_light_job_report(job, 0x5678, 0));
    CHECK(!wsmod_light_job_report(job, 0, 1));
    CHECK(state_of(job) == WSMOD_LIGHT_JOB_DONE && wait_for(job, 0) == 1 && result_of(job, 0) == 0x1234);
    CHECK(atomic_load(&job->references) == 1);

    const int frees = atomic_load(&g_frees);
    release(job);
    CHECK(atomic_load(&g_frees) == frees + 1);
    CHECK(atomic_load(&work.references) == 1);
}

/// A function job made before its dependency is done waits; the dependency's report schedules it; its work sees the
/// dependency through its current job; its report completes it and drops the dependency.
static void test_function_after_object() {
    FakeWork work;
    work_init(&work, WORK_HOLD);
    WSModLightJob* read = wsmod_light_job_object(&work, nullptr);
    wsmod_light_job_start(read);
    WSModLightJob* header = wsmod_light_job_function(0xc, function_reading_dependency, nullptr, nullptr, read);
    CHECK(header != nullptr && header->dependency == read && atomic_load(&read->references) == 3);
    wsmod_light_job_start(header);
    CHECK(state_of(header) == 1 && drain() == 0);

    CHECK(wsmod_light_job_report(read, 0x42, 0));
    CHECK(state_of(header) == 2 && drain() == 1);
    CHECK(atomic_load(&g_dependency_result_seen) == 0x42);
    CHECK(state_of(header) == WSMOD_LIGHT_JOB_DONE && result_of(header, 0) == 7);
    CHECK(header->dependency == nullptr && atomic_load(&read->references) == 1);

    // the reader (the loader's header read) and the loader let go
    release(read);
    release(header);
    CHECK(wsmod_light_jobs_live() == 0);
}

/// A dependency already done: the function job is scheduled at once.
static void test_dependency_already_done() {
    FakeWork work;
    work_init(&work, WORK_REPORT_AT_ONCE);
    WSModLightJob* read = wsmod_light_job_object(&work, nullptr);
    wsmod_light_job_start(read);
    CHECK(state_of(read) == WSMOD_LIGHT_JOB_DONE);
    WSModLightJob* header = wsmod_light_job_function(0xc, function_reading_dependency, nullptr, nullptr, read);
    wsmod_light_job_start(header);
    CHECK(state_of(header) == 2 && drain() == 1 && state_of(header) == WSMOD_LIGHT_JOB_DONE);
    release(read);
    release(header);
    CHECK(wsmod_light_jobs_live() == 0);
}

/// An object job waiting on a dependency, canceled: the cancel goes on to the dependency, whose work reports
/// "canceled"; then the waiting job ends canceled without starting its work.
static void test_cancel_waiting_object() {
    FakeWork read_work;
    work_init(&read_work, WORK_HOLD);
    FakeWork make_work;
    work_init(&make_work, WORK_HOLD);
    WSModLightJob* read = wsmod_light_job_object(&read_work, nullptr);
    wsmod_light_job_start(read);
    WSModLightJob* making = wsmod_light_job_object(&make_work, read);
    wsmod_light_job_start(making);
    CHECK(state_of(making) == 1);
    cancel(making);
    CHECK(atomic_load(&read_work.cancels) == 1);
    CHECK(state_of(read) == WSMOD_LIGHT_JOB_DONE && result_of(read, 0) == WSMOD_LIGHT_JOB_CANCELED);
    CHECK(state_of(making) == WSMOD_LIGHT_JOB_DONE && result_of(making, 0) == WSMOD_LIGHT_JOB_CANCELED);
    CHECK(atomic_load(&make_work.started) == 0);
    cancel(making); // a second cancel does nothing
    CHECK(atomic_load(&read_work.cancels) == 1);
    release(read);
    release(making);
    CHECK(wsmod_light_jobs_live() == 0);
    CHECK(atomic_load(&read_work.references) == 1 && atomic_load(&make_work.references) == 1);
}

/// A started object job, canceled: its work's cancel runs (and reports "canceled"); a done job's cancel does
/// nothing.
static void test_cancel_started_object() {
    FakeWork work;
    work_init(&work, WORK_HOLD);
    WSModLightJob* job = wsmod_light_job_object(&work, nullptr);
    wsmod_light_job_start(job);
    cancel(job);
    CHECK(atomic_load(&work.cancels) == 1 && result_of(job, 0) == WSMOD_LIGHT_JOB_CANCELED);
    release(job);

    FakeWork done_work;
    work_init(&done_work, WORK_REPORT_AT_ONCE);
    WSModLightJob* done = wsmod_light_job_object(&done_work, nullptr);
    wsmod_light_job_start(done);
    cancel(done);
    CHECK(atomic_load(&done_work.cancels) == 0 && result_of(done, 0) == 0);
    release(done);
    CHECK(wsmod_light_jobs_live() == 0);
}

/// A function job still waiting, canceled: as the game's, it passes the cancel on and still runs afterward (its
/// work then sees the dependency's "canceled").
static void test_cancel_waiting_function() {
    FakeWork work;
    work_init(&work, WORK_HOLD);
    WSModLightJob* read = wsmod_light_job_object(&work, nullptr);
    wsmod_light_job_start(read);
    WSModLightJob* header = wsmod_light_job_function(0xc, function_reading_dependency, nullptr, nullptr, read);
    wsmod_light_job_start(header);
    cancel(header);
    CHECK(atomic_load(&work.cancels) == 1);
    CHECK(drain() == 1 && atomic_load(&g_dependency_result_seen) == WSMOD_LIGHT_JOB_CANCELED);
    CHECK(state_of(header) == WSMOD_LIGHT_JOB_DONE);
    release(read);
    release(header);
    CHECK(wsmod_light_jobs_live() == 0);
}

/// A cancel that comes while the work is being started is passed on once the start has returned (the work has kept
/// its job by then), and the job ends canceled.
static void test_cancel_while_starting() {
    FakeWork work;
    work_init(&work, WORK_CANCELED_WHILE_STARTING);
    WSModLightJob* job = wsmod_light_job_object(&work, nullptr);
    wsmod_light_job_start(job);
    CHECK(atomic_load(&work.cancels) == 1);
    CHECK(state_of(job) == WSMOD_LIGHT_JOB_DONE && result_of(job, 0) == WSMOD_LIGHT_JOB_CANCELED);
    release(job);
    CHECK(wsmod_light_jobs_live() == 0 && atomic_load(&work.references) == 1);
}

/// The work reports and the job's owner lets go before the start returns: the job lives until the start is over, then
/// is freed (AddressSanitizer would catch a use after the free).
static void test_done_and_let_go_while_starting() {
    FakeWork work;
    work_init(&work, WORK_DONE_AND_LET_GO_WHILE_STARTING);
    WSModLightJob* job = wsmod_light_job_object(&work, nullptr);
    wsmod_light_job_start(job);
    CHECK(wsmod_light_jobs_live() == 0 && atomic_load(&work.references) == 1);
}

/// A slot the game is not expected to call tells the host.
static void test_unexpected_slot() {
    FakeWork work;
    work_init(&work, WORK_REPORT_AT_ONCE);
    WSModLightJob* job = wsmod_light_job_object(&work, nullptr);
    wsmod_light_job_start(job);
    const int before = atomic_load(&g_unexpected);
    (void)((SlotNoArgument*)job->vtable[9])(job);
    (void)((SlotNoArgument*)job->vtable[14])(job);
    CHECK(atomic_load(&g_unexpected) == before + 2 && atomic_load(&g_last_unexpected_slot) == 14);
    release(job);
}

/// What test_wait_from_another_thread's reporter gets.
typedef struct {
    WSModLightJob* job;
} Reporter;

/// Reports the job after a short sleep.
///
/// @param argument  The Reporter.
/// @return nullptr.
static void* report_later(void* argument) {
    Reporter* reporter = argument;
    const struct timespec pause = {.tv_sec = 0, .tv_nsec = 20 * 1000000L};
    thrd_sleep(&pause, nullptr);
    CHECK(wsmod_light_job_report(reporter->job, 3, 0));
    return nullptr;
}

/// A wait with no limit returns once another thread reports.
static void test_wait_from_another_thread() {
    FakeWork work;
    work_init(&work, WORK_HOLD);
    WSModLightJob* job = wsmod_light_job_object(&work, nullptr);
    wsmod_light_job_start(job);
    Reporter reporter = {.job = job};
    pthread_t thread;
    CHECK(pthread_create(&thread, nullptr, report_later, &reporter) == 0);
    CHECK(wait_for(job, -1) == 1 && result_of(job, 0) == 3);
    pthread_join(thread, nullptr);
    release(job);
    CHECK(wsmod_light_jobs_live() == 0);
}

// ---- many texture-like chains on threads ------------------------------------------------------------------------

static constexpr int CHAINS = 2000;
static constexpr int POOL_THREADS = 4;

/// One chain's state: read -> header (whose work makes the texture's making, an object job with no dependency).
typedef struct {
    FakeWork read_work;
    FakeWork make_work;
    WSModLightJob* read;
    WSModLightJob* header;
    _Atomic(WSModLightJob*) making;
} Chain;

static Chain* g_chains;
static atomic_int g_reads_to_report;

/// The header job's work: checks its read through its current job, then makes the texture's making (reported at
/// once by its work, as a fast loading thread would).
///
/// @param context  Its Chain.
/// @return 0.
static uint32_t chain_header_work(void* context) {
    Chain* chain = context;
    CHECK(t_current_job != nullptr && t_current_job->dependency == chain->read && result_of(chain->read, 0) == 0);
    work_init(&chain->make_work, WORK_REPORT_AT_ONCE);
    WSModLightJob* making = wsmod_light_job_object(&chain->make_work, nullptr);
    atomic_store(&chain->making, making);
    wsmod_light_job_start(making);
    return 0;
}

/// A pool thread: runs queued jobs until told to stop.
///
/// @param unused  Nothing.
/// @return nullptr.
static void* pool_thread(void* unused) {
    (void)unused;
    while (!atomic_load(&g_pool_stop)) {
        pthread_mutex_lock(&g_queue_lock);
        while (g_queue_first == nullptr && !atomic_load(&g_pool_stop)) {
            struct timespec until;
            timespec_get(&until, TIME_UTC);
            until.tv_nsec += 5 * 1000000L;
            if (until.tv_nsec >= 1000000000L) {
                until.tv_sec++;
                until.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&g_queue_ready, &g_queue_lock, &until);
        }
        pthread_mutex_unlock(&g_queue_lock);
        WSModLightJob* job = take_queued();
        if (job != nullptr) {
            wsmod_light_job_run(job);
        }
    }
    return nullptr;
}

/// The asset thread's stand-in: reports every chain's read, in reverse order, while the chains are being made.
///
/// @param unused  Nothing.
/// @return nullptr.
static void* asset_thread(void* unused) {
    (void)unused;
    for (int index = CHAINS - 1; index >= 0; index--) {
        Chain* chain = &g_chains[index];
        while (atomic_load(&chain->read_work.started) == 0) {}
        CHECK(wsmod_light_job_report(chain->read, 0, 0));
        atomic_fetch_sub(&g_reads_to_report, 1);
    }
    return nullptr;
}

/// 2,000 chains made on the test's thread, reads reported from another, headers run on a pool of four; the test's
/// thread waits for each header and making with no limit, then lets go; every job ends freed and nothing unexpected
/// is called.
static void test_many_chains() {
    g_chains = calloc(CHAINS, sizeof *g_chains);
    atomic_store(&g_reads_to_report, CHAINS);
    atomic_store(&g_pool_stop, false);
    g_pool_running = true;
    const int unexpected = atomic_load(&g_unexpected);
    const int runs = atomic_load(&g_function_runs);
    (void)runs;

    pthread_t pool[POOL_THREADS];
    for (int index = 0; index < POOL_THREADS; index++) {
        CHECK(pthread_create(&pool[index], nullptr, pool_thread, nullptr) == 0);
    }
    pthread_t asset;
    CHECK(pthread_create(&asset, nullptr, asset_thread, nullptr) == 0);

    for (int index = 0; index < CHAINS; index++) {
        Chain* chain = &g_chains[index];
        work_init(&chain->read_work, WORK_HOLD);
        chain->read = wsmod_light_job_object(&chain->read_work, nullptr);
        wsmod_light_job_start(chain->read);
        chain->header = wsmod_light_job_function(0xc, chain_header_work, chain, nullptr, chain->read);
        wsmod_light_job_start(chain->header);
        release(chain->read); // as the loader's header read does once the header job holds it
    }
    pthread_join(asset, nullptr);
    for (int index = 0; index < CHAINS; index++) {
        Chain* chain = &g_chains[index];
        CHECK(wait_for(chain->header, -1) == 1);
        WSModLightJob* making = atomic_load(&chain->making);
        CHECK(making != nullptr && wait_for(making, -1) == 1);
        release(chain->header);
        if (making != nullptr) {
            release(making);
        }
    }
    atomic_store(&g_pool_stop, true);
    for (int index = 0; index < POOL_THREADS; index++) {
        pthread_join(pool[index], nullptr);
    }
    g_pool_running = false;

    CHECK(wsmod_light_jobs_live() == 0);
    CHECK(atomic_load(&g_unexpected) == unexpected);
    CHECK(atomic_load(&g_allocations) == atomic_load(&g_frees));
    for (int index = 0; index < CHAINS; index++) {
        CHECK(atomic_load(&g_chains[index].read_work.references) == 1);
        CHECK(atomic_load(&g_chains[index].make_work.references) == 1);
    }
    free(g_chains);
}

/// Counts live jobs for test_live_list.
///
/// @param job      A job.
/// @param context  An int count.
static void count_job(const WSModLightJob* job, void* context) {
    (void)job;
    (*(int*)context)++;
}

/// The live list holds the jobs that exist, and none once released.
static void test_live_list() {
    FakeWork work;
    work_init(&work, WORK_HOLD);
    WSModLightJob* first = wsmod_light_job_object(&work, nullptr);
    WSModLightJob* second = wsmod_light_job_function(0xc, function_reading_dependency, nullptr, nullptr, first);
    int count = 0;
    wsmod_light_jobs_visit(count_job, &count);
    CHECK(count == 2 && first->made_ms != 0);
    CHECK(wsmod_light_job_age_ms(first, first->made_ms + 7) == 7);
    CHECK(wsmod_light_job_age_ms(first, first->made_ms - 1) == 0); // made after the time was read: not old
    // never started: the owners' releases free them, and no visitor finds a job whose work was let go
    release(second);
    g_watched = &work;
    g_watched_seen = 0;
    release(first);
    g_watched = nullptr;
    CHECK(g_watched_seen == 0);
    count = 0;
    wsmod_light_jobs_visit(count_job, &count);
    CHECK(count == 0 && wsmod_light_jobs_live() == 0);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    wsmod_light_jobs_init(&HOST);
    test_object_job();
    test_function_after_object();
    test_dependency_already_done();
    test_cancel_waiting_object();
    test_cancel_started_object();
    test_cancel_waiting_function();
    test_cancel_while_starting();
    test_done_and_let_go_while_starting();
    test_unexpected_slot();
    test_wait_from_another_thread();
    test_many_chains();
    test_live_list();
    CHECK(atomic_load(&g_allocations) == atomic_load(&g_frees));
    return check_report();
}
