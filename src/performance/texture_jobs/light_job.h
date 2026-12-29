// light_job - a job the game's code can wait on, cancel and release like one of its own, kept without the game's
// job-system lock. Pure C (host-testable).
//
// The game's texture loader makes five jobs a texture (two file reads, a header job, a decode job, the texture's
// making), each through the job system's one global lock (docs/performance/texture-jobs.md). A light job stands in for
// one: it has the game job's layout where the game's code reads a field directly (the results at +0x10/+0x14/+0x18,
// the state at +0x28, the job it depends on at +0x60) and a vtable of its own whose slots answer the calls the game's
// code makes (0 add a reference, 1 release, 2 results count, 3 state, 4 wait within a time limit, 5 a result's hr, 13
// cancel). Every other slot tells the host (it should never be called) and does nothing.
//
// Two kinds, as the game's: a function job runs `hr = function(context)` (the game's call type 2) on a host thread
// once the job it depends on is done; an object job starts a work object (its vtable slot 2, given the job), and the
// work's owner reports the result later (wsmod_light_job_report: the game's FUN_14019e200). A light job only ever
// depends on another light job, so no light job is ever in the game's dependency lists. Its state is guarded by atomics
// and a per-job spin flag held for a few instructions; waiting is on the state word (the host's wait on an address).
//
// Semantics copied from the game's job system: done = state 4; a job holds a reference on the job it depends on until
// it is done; a started job holds one more reference for its result, which the report releases; a cancelled object job
// that has not started ends with every result 0xa0230002, a started one has its work's slot 3 called; cancelling a
// function job that is still waiting passes the cancel on to the job it depends on, as the game's does.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHT_JOB_H
#define WSMOD_LIGHT_JOB_H

#include "../../platform/game/job_layout.h"
#include "../../platform/game/time_limit.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/// The game's hr for a result that is not in yet.
#define WSMOD_LIGHT_JOB_PENDING 0xa0230001u
/// The game's hr for a cancelled job's results.
#define WSMOD_LIGHT_JOB_CANCELLED 0xa0230002u
/// The game's states of a job (its slot 3), in the order a job goes through them: made, waiting for what it depends
/// on, started (its work handed on), running (its work called), done.
#define WSMOD_LIGHT_JOB_MADE 0u
#define WSMOD_LIGHT_JOB_WAITING 1u
#define WSMOD_LIGHT_JOB_STARTED 2u
#define WSMOD_LIGHT_JOB_RUNNING 3u
#define WSMOD_LIGHT_JOB_DONE 4u

/// One result, as the game keeps it.
typedef struct {
    _Atomic uint32_t done; ///< 1 once reported
    uint32_t hr; ///< the result
} WSModLightJobResult;

/// A function job's work: the game's call type 2.
///
/// @param context  The job's context (the texture loader).
/// @return The hr.
typedef uint32_t WSModLightJobFunction(void* context);

/// What kind of job.
typedef enum {
    WSMOD_LIGHT_JOB_FUNCTION = 1, ///< runs a function on a host thread
    WSMOD_LIGHT_JOB_OBJECT = 2, ///< starts a work object, whose owner reports
} WSModLightJobKind;

/// A light job. The fields up to `own` are at the offsets of the game's job (base class C_140b5f830, 0xa0 bytes).
typedef struct WSModLightJob {
    const void* const* vtable; ///< 0x00 the light jobs' vtable
    _Atomic int32_t references; ///< 0x08
    uint32_t flags; ///< 0x0c the game's kind flags (8 for an object job)
    uint32_t result_count; ///< 0x10
    _Atomic uint32_t results_due; ///< 0x14
    WSModLightJobResult* results; ///< 0x18
    void* event; ///< 0x20 always nullptr: a light job has no system event
    _Atomic uint32_t state; ///< 0x28 0 made, 1 waiting for its dependency, 2 started, 3 running, 4 done
    int32_t priority; ///< 0x2c
    _Atomic uint32_t cancelled; ///< 0x30
    uint32_t unused_34; ///< 0x34
    _Atomic uint32_t running_thread; ///< 0x38 the thread running a function job's work, else 0
    uint32_t unused_3c; ///< 0x3c
    void* unused_40[4]; ///< 0x40-0x5f: the game's completion function and dependency lists, unused
    struct WSModLightJob* dependency; ///< 0x60 the job this one depends on (the game's work reads it)
    void* work; ///< 0x68 an object job's work object
    void* context; ///< 0x70 a function job's context
    WSModLightJobFunction* function; ///< 0x78 a function job's function
    void* argument; ///< 0x80
    void* unused_88[3]; ///< 0x88-0x9f
    // WSMod's own, after the game's layout
    WSModLightJobKind kind;
    _Atomic uint32_t guard; ///< spin flag over `dependents` and the state's changes
    uint32_t starting; ///< an object job's work is being started (under `guard`)
    uint32_t cancel_after_start; ///< a cancel came while it was (under `guard`)
    struct WSModLightJob* dependents; ///< the jobs waiting for this one, linked by next_dependent
    struct WSModLightJob* next_dependent; ///< in the list of the job this one depends on
    struct WSModLightJob* next_queued; ///< for the host's queue
    struct WSModLightJob* live_previous; ///< in the list of live jobs, when the host tracks them
    struct WSModLightJob* live_next;
    uint64_t made_ms; ///< when it was made (the host's clock), when tracked
    WSModLightJobResult inline_result; ///< the one result (texture jobs have one)
} WSModLightJob;

static_assert(offsetof(WSModLightJob, references) == 0x08, "the game's reference count");
static_assert(offsetof(WSModLightJob, result_count) == 0x10, "the game's results count");
static_assert(offsetof(WSModLightJob, results) == 0x18, "the game's results");
static_assert(offsetof(WSModLightJob, state) == WSMOD_JOB_STATE, "the game's state");
static_assert(WSMOD_LIGHT_JOB_DONE == WSMOD_JOB_DONE, "the game's number for done");
static_assert(offsetof(WSModLightJob, running_thread) == 0x38, "the game's running thread");
static_assert(offsetof(WSModLightJob, dependency) == 0x60, "the game's dependency, read by the texture work");
static_assert(offsetof(WSModLightJob, work) == 0x68, "the game's work object");
static_assert(offsetof(WSModLightJob, kind) == 0xa0, "WSMod's fields start after the game's 0xa0 bytes");

/// What light jobs need from the code that hosts them: the feature in the game, or a test's fake.
typedef struct {
    /// Allocates zeroed memory, or returns nullptr.
    void* (*allocate)(size_t size);
    /// Frees what allocate gave.
    void (*free)(void* memory);
    /// Runs a function job whose dependency is done: queue it for a thread that calls wsmod_light_job_run.
    void (*schedule)(WSModLightJob* job);
    /// Calls a function job's function (the host sets up what the game's work expects of its thread).
    uint32_t (*call)(WSModLightJob* job);
    /// Sleeps while *address == seen, at most timeout_ms (-1: no limit); may return early.
    void (*wait)(_Atomic uint32_t* address, uint32_t seen, int32_t timeout_ms);
    /// Wakes every thread in wait on the address.
    void (*wake)(_Atomic uint32_t* address);
    /// The calling thread's id.
    uint32_t (*thread_id)();
    /// The milliseconds left of a time limit: -1 no limit, 0 used up.
    int32_t (*remaining_ms)(WSModGameTimeLimit* limit);
    /// A slot the game was not expected to call was called on a light job (slot number, the caller's address).
    void (*unexpected)(int slot, void* caller);
    /// The host's clock in milliseconds (for made_ms), or nullptr when the host does not track live jobs.
    uint64_t (*now_ms)();
} WSModLightJobHost;

/// Call once before making light jobs.
///
/// @param host  What the jobs need; kept by pointer, so it must stay valid.
void wsmod_light_jobs_init(const WSModLightJobHost* host);

/// Call to tell whether a game job pointer is a light job.
///
/// @param job  A job, or nullptr.
/// @return True for a light job.
[[nodiscard]] bool wsmod_light_job_is(const void* job);

/// Call to make a function job (not started). The caller owns the one reference.
///
/// @param flags       The game's kind flags for the job.
/// @param function    Its work.
/// @param context     The work's context.
/// @param argument    Kept at +0x80, as the game does.
/// @param dependency  The light job it runs after, or nullptr; it gets a reference.
/// @return The job, or nullptr if there is no memory.
[[nodiscard]] WSModLightJob* wsmod_light_job_function(uint32_t flags, WSModLightJobFunction* function, void* context,
                                                      void* argument, WSModLightJob* dependency);

/// Call to make an object job (not started). The caller owns the one reference.
///
/// @param work        The work object (a game object: its vtable slot 0 adds a reference, 1 releases, 2 starts it
///                    with the job, 3 cancels it); it gets a reference.
/// @param dependency  The light job it starts after, or nullptr; it gets a reference.
/// @return The job, or nullptr if there is no memory.
[[nodiscard]] WSModLightJob* wsmod_light_job_object(void* work, WSModLightJob* dependency);

/// Call once after making a job (and handing it to its owner) to start it: now, or when its dependency is done.
///
/// @param job  The job.
void wsmod_light_job_start(WSModLightJob* job);

/// Call on a host thread for a scheduled function job: runs its work and reports the result.
///
/// @param job  The job the host's schedule was given.
void wsmod_light_job_run(WSModLightJob* job);

/// Call when a job's result is in (the game's FUN_14019e200 for a light job). Releases the reference the started job
/// held for that result.
///
/// @param job    The job.
/// @param hr     The result.
/// @param index  Which result.
/// @return False if the index is out of range or the result was already reported (nothing changed).
[[nodiscard]] bool wsmod_light_job_report(WSModLightJob* job, uint32_t hr, uint32_t index);

/// Call to add a reference (the job's vtable slot 0).
///
/// @param job  The job.
void wsmod_light_job_add_reference(WSModLightJob* job);

/// Call to drop a reference (the job's vtable slot 1); the last frees the job.
///
/// @param job  The job.
void wsmod_light_job_release(WSModLightJob* job);

/// Call to learn how many light jobs exist.
///
/// @return The count.
[[nodiscard]] int64_t wsmod_light_jobs_live();

/// Call to learn how old a job is, by the host's clock (only when the host gives now_ms).
///
/// @param job     The job.
/// @param now_ms  The time now, or a little ago: the job may have been made since.
/// @return Its age in milliseconds; 0 for one made since.
[[nodiscard]] uint64_t wsmod_light_job_age_ms(const WSModLightJob* job, uint64_t now_ms);

/// Call to visit every live job (only when the host gives now_ms), oldest first, under the live list's guard: keep
/// `visit` short and do not make or release jobs in it. One just made may not have its work yet.
///
/// @param visit    Called for each job.
/// @param context  Passed to visit.
void wsmod_light_jobs_visit(void (*visit)(const WSModLightJob* job, void* context), void* context);

#endif
